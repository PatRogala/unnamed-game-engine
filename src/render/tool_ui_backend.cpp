#include "tool_ui_backend.hpp"

#include "real/assert.hpp"
#include "real/log.hpp"

namespace real::render::detail {

ToolUiBackend::ToolUiBackend(ID3D12DescriptorHeap& shaderHeap, UINT firstDescriptor)
    : m_heapCpuStart(shaderHeap.GetCPUDescriptorHandleForHeapStart()),
      m_heapGpuStart(shaderHeap.GetGPUDescriptorHandleForHeapStart()) {
    // Handed out from the lowest index up.
    m_freeDescriptors.reserve(kToolUiDescriptorCount);
    for (UINT offset = kToolUiDescriptorCount; offset > 0; --offset) {
        m_freeDescriptors.push_back(firstDescriptor + offset - 1);
    }
}

std::expected<std::unique_ptr<ToolUiBackend>, Error>
ToolUiBackend::create(ID3D12Device& device, ID3D12CommandQueue& queue,
                      ID3D12DescriptorHeap& shaderHeap, UINT firstDescriptor, UINT framesInFlight,
                      DXGI_FORMAT renderTargetFormat) {
    REAL_ASSERT(ImGui::GetCurrentContext() != nullptr,
                "create the tool UI context before a renderer that draws it");

    // Not make_unique: the constructor is private.
    std::unique_ptr<ToolUiBackend> backend{new ToolUiBackend(shaderHeap, firstDescriptor)};
    backend->m_descriptorSize =
        device.GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

    ImGui_ImplDX12_InitInfo info;
    info.Device = &device;
    info.CommandQueue = &queue;
    info.NumFramesInFlight = static_cast<int>(framesInFlight);
    info.RTVFormat = renderTargetFormat;
    // The tool UI is drawn over the finished scene, without depth testing.
    info.DSVFormat = DXGI_FORMAT_UNKNOWN;
    info.UserData = backend.get();
    info.SrvDescriptorHeap = &shaderHeap;
    info.SrvDescriptorAllocFn = &ToolUiBackend::allocateDescriptor;
    info.SrvDescriptorFreeFn = &ToolUiBackend::freeDescriptor;
    if (!ImGui_ImplDX12_Init(&info)) {
        REAL_LOG_ERROR(Render, "ImGui's Direct3D 12 backend could not be started");
        return std::unexpected(Error::PipelineCreationFailed);
    }
    backend->m_started = true;

    // Created now rather than on the first frame, so that a failure is reported here.
    if (!ImGui_ImplDX12_CreateDeviceObjects()) {
        REAL_LOG_ERROR(Render, "ImGui's Direct3D 12 backend could not create its pipeline");
        return std::unexpected(Error::PipelineCreationFailed);
    }
    return backend;
}

ToolUiBackend::~ToolUiBackend() {
    if (m_started) {
        REAL_ASSERT(ImGui::GetCurrentContext() != nullptr,
                    "destroy the renderer before the tool UI context");
        ImGui_ImplDX12_Shutdown();
    }
}

// Not const: drawing advances the backend's own state, which this object owns, even though none
// of its members change.
// NOLINTNEXTLINE(readability-make-member-function-const)
void ToolUiBackend::record(ID3D12GraphicsCommandList& list, ImDrawData& drawData) {
    REAL_ASSERT(m_started, "the tool UI backend has not started");
    // The backend keeps one vertex and index buffer per frame in flight and uses the next one on
    // each call. The renderer has waited for the frame in flight before the previous one, so the
    // buffer about to be refilled was last used by a frame the GPU has finished, even if frames
    // without the tool UI came between.
    ImGui_ImplDX12_RenderDrawData(&drawData, &list);
}

void ToolUiBackend::allocateDescriptor(ImGui_ImplDX12_InitInfo* info,
                                       D3D12_CPU_DESCRIPTOR_HANDLE* cpuHandle,
                                       D3D12_GPU_DESCRIPTOR_HANDLE* gpuHandle) {
    auto& backend = *static_cast<ToolUiBackend*>(info->UserData);
    REAL_ASSERT(!backend.m_freeDescriptors.empty(),
                "ImGui needs more texture descriptors than kToolUiDescriptorCount");
    const UINT index = backend.m_freeDescriptors.back();
    backend.m_freeDescriptors.pop_back();
    const auto offset = static_cast<UINT64>(index) * backend.m_descriptorSize;
    cpuHandle->ptr = backend.m_heapCpuStart.ptr + static_cast<SIZE_T>(offset);
    gpuHandle->ptr = backend.m_heapGpuStart.ptr + offset;
}

void ToolUiBackend::freeDescriptor(ImGui_ImplDX12_InitInfo* info,
                                   D3D12_CPU_DESCRIPTOR_HANDLE cpuHandle,
                                   D3D12_GPU_DESCRIPTOR_HANDLE /*gpuHandle*/) {
    auto& backend = *static_cast<ToolUiBackend*>(info->UserData);
    const auto index =
        static_cast<UINT>((cpuHandle.ptr - backend.m_heapCpuStart.ptr) / backend.m_descriptorSize);
    backend.m_freeDescriptors.push_back(index);
}

} // namespace real::render::detail
