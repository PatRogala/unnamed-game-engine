#include "real/render/renderer.hpp"

#include "real/log.hpp"
#include "real/render/adapter.hpp"

#include <directx/d3dx12_check_feature_support.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "d3d12.hpp"
#include "debug_layer.hpp"

namespace real::render {

namespace detail {

struct RendererState {
    RendererState() = default;
    RendererState(const RendererState&) = delete;
    RendererState& operator=(const RendererState&) = delete;
    RendererState(RendererState&&) = delete;
    RendererState& operator=(RendererState&&) = delete;
    ~RendererState();

    // Declared first so that it is destroyed last, after every object that reports to it.
    DebugLayer debugLayer;
    ComPtr<IDXGIFactory6> factory;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12Fence> fence;
    // The value the queue was last told to signal the fence with.
    UINT64 lastFenceValue = 0;
};

// The GPU may still be using what the renderer owns, and releasing an object the GPU is using is
// undefined behaviour. Signalling the fence after all submitted work and waiting for it ensures
// the GPU is done.
RendererState::~RendererState() {
    if (queue != nullptr && fence != nullptr) {
        ++lastFenceValue;
        if (const HRESULT result = queue->Signal(fence.Get(), lastFenceValue); FAILED(result)) {
            REAL_LOG_ERROR(Render, "could not signal the fence at shutdown: {}", describe(result));
        } else if (fence->GetCompletedValue() < lastFenceValue) {
            // A null event makes the call block until the fence reaches the value. On a removed
            // device the fence reports every value as reached, so this cannot hang.
            static_cast<void>(fence->SetEventOnCompletion(lastFenceValue, nullptr));
        }
    }
    if (device != nullptr) {
        if (const HRESULT reason = device->GetDeviceRemovedReason(); FAILED(reason)) {
            REAL_LOG_ERROR(Render, "the device had been removed: {}", describe(reason));
        }
    }
    debugLayer.logDxgiMessages();
}

} // namespace detail

namespace {

using detail::ComPtr;
using detail::describe;

// Builds with assertions enabled validate every Direct3D call; see debug_layer.hpp.
constexpr bool kValidate = REAL_ENABLE_ASSERTS != 0;

constexpr std::uint64_t kMebibyte = std::uint64_t{1024} * 1024;

// An adapter the operating system listed, with what it reported.
struct ProbedAdapter {
    AdapterCandidate candidate;
    ComPtr<IDXGIAdapter1> adapter;
    // Empty unless a device could be created; kept for the adapter that is chosen.
    ComPtr<ID3D12Device> device;
    std::uint64_t dedicatedVideoMemory = 0;
};

ApiVersion toApiVersion(D3D_FEATURE_LEVEL level) {
    const auto value = static_cast<int>(level);
    return {.major = (value >> 12) & 0xf, .minor = (value >> 8) & 0xf};
}

ApiVersion toApiVersion(D3D_SHADER_MODEL model) {
    const auto value = static_cast<int>(model);
    return {.major = (value >> 4) & 0xf, .minor = value & 0xf};
}

// Creates a device at Direct3D 12's lowest feature level, so that an adapter too old for the
// engine still reports what it supports and can be named in the log with its reasons.
void probe(ProbedAdapter& probed) {
    if (probed.candidate.software) {
        return;
    }
    ComPtr<ID3D12Device> device;
    if (const HRESULT result =
            D3D12CreateDevice(probed.adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device));
        FAILED(result)) {
        // A hardware adapter without any Direct3D 12 device usually means the runtime itself is
        // broken, for example the Agility SDK's DLLs are missing, so this is worth a warning.
        REAL_LOG_WARN(Render, "no Direct3D 12 device on {}: {}", probed.candidate.name,
                      describe(result));
        return;
    }
    CD3DX12FeatureSupport features;
    if (const HRESULT result = features.Init(device.Get()); FAILED(result)) {
        REAL_LOG_WARN(Render, "could not query the features of {}: {}", probed.candidate.name,
                      describe(result));
        return;
    }
    probed.candidate.capabilities = AdapterCapabilities{
        .featureLevel = toApiVersion(features.MaxSupportedFeatureLevel()),
        .shaderModel = toApiVersion(features.HighestShaderModel()),
        .resourceBindingTier = static_cast<int>(features.ResourceBindingTier()),
        .enhancedBarriers = features.EnhancedBarriersSupported() != FALSE,
    };
    probed.device = std::move(device);
}

// Lists the adapters in the operating system's high-performance order, probing each one.
// Returns nothing if DXGI could not list them.
std::optional<std::vector<ProbedAdapter>> probeAdapters(IDXGIFactory6& factory) {
    std::vector<ProbedAdapter> adapters;
    for (UINT index = 0;; ++index) {
        ComPtr<IDXGIAdapter1> adapter;
        const HRESULT result = factory.EnumAdapterByGpuPreference(
            index, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter));
        if (result == DXGI_ERROR_NOT_FOUND) {
            return adapters;
        }
        if (FAILED(result)) {
            REAL_LOG_ERROR(Render, "EnumAdapterByGpuPreference failed: {}", describe(result));
            return std::nullopt;
        }

        DXGI_ADAPTER_DESC1 desc{};
        if (const HRESULT descResult = adapter->GetDesc1(&desc); FAILED(descResult)) {
            REAL_LOG_ERROR(Render, "IDXGIAdapter1::GetDesc1 failed: {}", describe(descResult));
            return std::nullopt;
        }
        ProbedAdapter& probed = adapters.emplace_back();
        // DXGI null-terminates the name inside its fixed-size array.
        probed.candidate.name = detail::toUtf8(std::wstring_view{
            std::ranges::begin(desc.Description), std::ranges::find(desc.Description, L'\0')});
        probed.candidate.software = (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0;
        probed.adapter = std::move(adapter);
        probed.dedicatedVideoMemory = desc.DedicatedVideoMemory;
        probe(probed);
    }
}

std::string joined(const std::vector<std::string>& reasons) {
    std::string result;
    for (const std::string& reason : reasons) {
        if (!result.empty()) {
            result += "; ";
        }
        result += reason;
    }
    return result;
}

// Every adapter considered, and why it was or was not used: at Info when none could be used, so
// the reasons are always there next to the failure, and at Debug otherwise.
void logAdapters(const std::vector<ProbedAdapter>& adapters, std::optional<std::size_t> chosen) {
    if (!chosen) {
        REAL_LOG_INFO(Render, "{} adapter(s) found, none meets the baseline", adapters.size());
    }
    for (std::size_t index = 0; index < adapters.size(); ++index) {
        const AdapterCandidate& candidate = adapters.at(index).candidate;
        const std::vector<std::string> unmet = unmetRequirements(candidate);
        std::string verdict;
        if (index == chosen) {
            verdict = "chosen";
        } else if (unmet.empty()) {
            verdict = "suitable, but an earlier adapter is preferred";
        } else {
            verdict = joined(unmet);
        }
        if (chosen) {
            REAL_LOG_DEBUG(Render, "adapter {}: {}: {}", index, candidate.name, verdict);
        } else {
            REAL_LOG_INFO(Render, "adapter {}: {}: {}", index, candidate.name, verdict);
        }
    }
}

// The user-mode driver's version, such as 32.0.15.6094, as Windows' Device Manager shows it.
std::string driverVersion(IDXGIAdapter1& adapter) {
    LARGE_INTEGER version{};
    if (FAILED(adapter.CheckInterfaceSupport(__uuidof(IDXGIDevice), &version))) {
        return "unknown";
    }
    const auto high = static_cast<std::uint32_t>(version.HighPart);
    const auto low = static_cast<std::uint32_t>(version.LowPart);
    return std::format("{}.{}.{}.{}", high >> 16U, high & 0xffffU, low >> 16U, low & 0xffffU);
}

// Where the loaded Direct3D 12 runtime came from. Without the exports from real_use_agility_sdk(),
// Direct3D uses the operating system's runtime without saying so, and this is the only place that
// shows. (With the exports but without the DLLs, device creation fails instead.)
void logRuntime(ID3D12Device& device) {
    // Exported by the executable through real_use_agility_sdk(); see agility_sdk_exports.cpp.
    const auto* requested =
        reinterpret_cast<const UINT*>(GetProcAddress(GetModuleHandleW(nullptr), "D3D12SDKVersion"));

    std::optional<UINT> loaded;
    if (ComPtr<ID3D12DeviceConfiguration> configuration;
        SUCCEEDED(device.QueryInterface(IID_PPV_ARGS(&configuration)))) {
        loaded = configuration->GetDesc().SDKVersion;
    }

    std::wstring path(MAX_PATH, L'\0');
    const HMODULE core = GetModuleHandleW(L"D3D12Core.dll");
    path.resize(core == nullptr
                    ? 0
                    : GetModuleFileNameW(core, path.data(), static_cast<DWORD>(path.size())));
    const std::string corePath = path.empty() ? "an unknown location" : detail::toUtf8(path);
    const std::string loadedText = loaded ? std::to_string(*loaded) : "unknown";

    if (requested == nullptr) {
        REAL_LOG_WARN(Render,
                      "the executable does not export D3D12SDKVersion, so the operating system's "
                      "Direct3D 12 runtime is used; call real_use_agility_sdk() on its CMake "
                      "target");
    } else if (loaded != *requested) {
        REAL_LOG_WARN(Render,
                      "the executable asks for Agility SDK version {} but version {} was loaded "
                      "from {}; check the D3D12 folder next to the executable",
                      *requested, loadedText, corePath);
    }
    REAL_LOG_INFO(Render, "Direct3D 12 runtime: SDK version {} from {}", loadedText, corePath);
}

std::expected<void, Error> createQueue(detail::RendererState& state) {
    const D3D12_COMMAND_QUEUE_DESC queueDesc{
        .Type = D3D12_COMMAND_LIST_TYPE_DIRECT,
        .Priority = D3D12_COMMAND_QUEUE_PRIORITY_NORMAL,
        .Flags = D3D12_COMMAND_QUEUE_FLAG_NONE,
        .NodeMask = 0,
    };
    if (const HRESULT result =
            state.device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&state.queue));
        FAILED(result)) {
        REAL_LOG_ERROR(Render, "CreateCommandQueue failed: {}", describe(result));
        return std::unexpected(Error::DeviceCreationFailed);
    }
    if (const HRESULT result = state.device->CreateFence(
            state.lastFenceValue, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&state.fence));
        FAILED(result)) {
        REAL_LOG_ERROR(Render, "CreateFence failed: {}", describe(result));
        return std::unexpected(Error::DeviceCreationFailed);
    }
    // The names appear in debug-layer messages and in PIX.
    state.queue->SetName(L"direct queue");
    state.fence->SetName(L"frame fence");
    return {};
}

} // namespace

std::expected<Renderer, Error> Renderer::create(const RendererDesc& desc) {
    auto state = std::make_unique<detail::RendererState>();

    if constexpr (kValidate) {
        state->debugLayer = detail::DebugLayer::enable(desc.gpuBasedValidation);
    } else if (desc.gpuBasedValidation) {
        REAL_LOG_WARN(Render, "GPU-based validation needs a build with assertions enabled; "
                              "it stays off");
    }

    if (const HRESULT result =
            CreateDXGIFactory2(state->debugLayer.factoryFlags(), IID_PPV_ARGS(&state->factory));
        FAILED(result)) {
        REAL_LOG_ERROR(Render, "CreateDXGIFactory2 failed: {}", describe(result));
        return std::unexpected(Error::DeviceCreationFailed);
    }

    auto adapters = probeAdapters(*state->factory.Get());
    if (!adapters) {
        return std::unexpected(Error::DeviceCreationFailed);
    }
    std::vector<AdapterCandidate> candidates;
    candidates.reserve(adapters->size());
    for (const ProbedAdapter& probed : *adapters) {
        candidates.push_back(probed.candidate);
    }
    const std::optional<std::size_t> chosen = selectAdapter(candidates);
    logAdapters(*adapters, chosen);
    if (!chosen) {
        return std::unexpected(Error::NoSuitableAdapter);
    }

    ProbedAdapter& adapter = adapters->at(*chosen);
    state->device = std::move(adapter.device);
    state->debugLayer.attach(*state->device.Get());
    if (auto queue = createQueue(*state); !queue) {
        return std::unexpected(queue.error());
    }

    logRuntime(*state->device.Get());
    REAL_LOG_INFO(Render, "using {} ({} MiB dedicated video memory, driver {})",
                  adapter.candidate.name, adapter.dedicatedVideoMemory / kMebibyte,
                  driverVersion(*adapter.adapter.Get()));
    REAL_LOG_INFO(Render,
                  "validation: Direct3D 12 debug layer {}, GPU-based validation {}, DXGI "
                  "debug layer {}",
                  state->debugLayer.d3d12Enabled() ? "on" : "off",
                  state->debugLayer.gpuBasedValidationEnabled() ? "on" : "off",
                  state->debugLayer.dxgiEnabled() ? "on" : "off");
    state->debugLayer.logDxgiMessages();

    return Renderer{std::move(state)};
}

Renderer::Renderer(std::unique_ptr<detail::RendererState> state) noexcept
    : m_state(std::move(state)) {}

Renderer::Renderer(Renderer&& other) noexcept = default;
Renderer& Renderer::operator=(Renderer&& other) noexcept = default;
Renderer::~Renderer() = default;

} // namespace real::render
