#include "debug_layer.hpp"

#include "real/assert.hpp"
#include "real/log.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace real::render::detail {
namespace {

// Debug-layer warnings and errors mean the API is being misused, which is a programmer error
// (docs/adr/0012-validation-warnings-fail.md). They are logged first, so the message text is in
// the log when the assertion ends the program.
void logD3d12Message(D3D12_MESSAGE_SEVERITY severity, D3D12_MESSAGE_ID id,
                     std::string_view description) {
    switch (severity) {
    case D3D12_MESSAGE_SEVERITY_CORRUPTION:
        REAL_LOG_CRITICAL(Render, "D3D12 corruption #{}: {}", static_cast<int>(id), description);
        break;
    case D3D12_MESSAGE_SEVERITY_ERROR:
        REAL_LOG_ERROR(Render, "D3D12 error #{}: {}", static_cast<int>(id), description);
        break;
    case D3D12_MESSAGE_SEVERITY_WARNING:
        REAL_LOG_WARN(Render, "D3D12 warning #{}: {}", static_cast<int>(id), description);
        break;
    case D3D12_MESSAGE_SEVERITY_INFO:
        REAL_LOG_INFO(Render, "D3D12: {}", description);
        break;
    case D3D12_MESSAGE_SEVERITY_MESSAGE:
        REAL_LOG_DEBUG(Render, "D3D12: {}", description);
        break;
    }
    REAL_ASSERT(severity > D3D12_MESSAGE_SEVERITY_WARNING,
                "the Direct3D 12 debug layer reported a warning or an error; see the log");
}

void __stdcall onD3d12Message(D3D12_MESSAGE_CATEGORY /*category*/, D3D12_MESSAGE_SEVERITY severity,
                              D3D12_MESSAGE_ID id, LPCSTR description, void* /*context*/) {
    logD3d12Message(severity, id, description);
}

void logDxgiMessage(DXGI_INFO_QUEUE_MESSAGE_SEVERITY severity, DXGI_INFO_QUEUE_MESSAGE_ID id,
                    std::string_view description) {
    switch (severity) {
    case DXGI_INFO_QUEUE_MESSAGE_SEVERITY_CORRUPTION:
        REAL_LOG_CRITICAL(Render, "DXGI corruption #{}: {}", id, description);
        break;
    case DXGI_INFO_QUEUE_MESSAGE_SEVERITY_ERROR:
        REAL_LOG_ERROR(Render, "DXGI error #{}: {}", id, description);
        break;
    case DXGI_INFO_QUEUE_MESSAGE_SEVERITY_WARNING:
        REAL_LOG_WARN(Render, "DXGI warning #{}: {}", id, description);
        break;
    case DXGI_INFO_QUEUE_MESSAGE_SEVERITY_INFO:
        REAL_LOG_INFO(Render, "DXGI: {}", description);
        break;
    case DXGI_INFO_QUEUE_MESSAGE_SEVERITY_MESSAGE:
        REAL_LOG_DEBUG(Render, "DXGI: {}", description);
        break;
    }
    REAL_ASSERT(severity > DXGI_INFO_QUEUE_MESSAGE_SEVERITY_WARNING,
                "the DXGI debug layer reported a warning or an error; see the log");
}

// Records which commands the GPU was running and where it faulted, so that a removed device can
// be explained. It costs little and needs no debug layer, but must be set before the device is
// created.
void enableDred() {
    ComPtr<ID3D12DeviceRemovedExtendedDataSettings> dred;
    const HRESULT result = D3D12GetDebugInterface(IID_PPV_ARGS(&dred));
    if (FAILED(result)) {
        REAL_LOG_WARN(Render, "DRED is not available: {}", describe(result));
        return;
    }
    dred->SetAutoBreadcrumbsEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
    dred->SetPageFaultEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
}

std::string objectName(const wchar_t* name) {
    return name == nullptr ? std::string{"unnamed"} : toUtf8(name);
}

// One entry per command list the GPU had started: how many of its recorded operations completed,
// and the first one that did not, which is where to start looking.
void logBreadcrumbs(ID3D12DeviceRemovedExtendedData1& dred) {
    D3D12_DRED_AUTO_BREADCRUMBS_OUTPUT1 output{};
    if (const HRESULT result = dred.GetAutoBreadcrumbsOutput1(&output); FAILED(result)) {
        REAL_LOG_ERROR(Render, "DRED has no breadcrumbs: {}", describe(result));
        return;
    }
    for (const D3D12_AUTO_BREADCRUMB_NODE1* node = output.pHeadAutoBreadcrumbNode; node != nullptr;
         node = node->pNext) {
        const UINT completed =
            node->pLastBreadcrumbValue == nullptr ? 0 : *node->pLastBreadcrumbValue;
        if (completed >= node->BreadcrumbCount) {
            continue;
        }
        REAL_LOG_ERROR(Render,
                       "DRED: command list '{}' on queue '{}' completed {} of {} operations; "
                       "the next was operation type {}",
                       objectName(node->pCommandListDebugNameW),
                       objectName(node->pCommandQueueDebugNameW), completed, node->BreadcrumbCount,
                       static_cast<int>(node->pCommandHistory[completed]));
    }
}

void logPageFault(ID3D12DeviceRemovedExtendedData1& dred) {
    D3D12_DRED_PAGE_FAULT_OUTPUT1 output{};
    if (const HRESULT result = dred.GetPageFaultAllocationOutput1(&output); FAILED(result)) {
        REAL_LOG_ERROR(Render, "DRED has no page-fault data: {}", describe(result));
        return;
    }
    if (output.PageFaultVA == 0) {
        return;
    }
    REAL_LOG_ERROR(Render, "DRED: GPU page fault at virtual address {:#x}", output.PageFaultVA);
    for (const D3D12_DRED_ALLOCATION_NODE1* node = output.pHeadExistingAllocationNode;
         node != nullptr; node = node->pNext) {
        REAL_LOG_ERROR(Render, "DRED: the address is in existing object '{}'",
                       objectName(node->ObjectNameW));
    }
    for (const D3D12_DRED_ALLOCATION_NODE1* node = output.pHeadRecentFreedAllocationNode;
         node != nullptr; node = node->pNext) {
        REAL_LOG_ERROR(Render, "DRED: the address is in recently freed object '{}'",
                       objectName(node->ObjectNameW));
    }
}

} // namespace

void logDeviceRemoval(ID3D12Device& device) {
    REAL_LOG_ERROR(Render, "the device was removed: {}", describe(device.GetDeviceRemovedReason()));
    ComPtr<ID3D12DeviceRemovedExtendedData1> dred;
    if (FAILED(device.QueryInterface(IID_PPV_ARGS(&dred)))) {
        REAL_LOG_INFO(Render, "no DRED report: DRED is on only in builds with assertions enabled");
        return;
    }
    logBreadcrumbs(*dred.Get());
    logPageFault(*dred.Get());
}

DebugLayer DebugLayer::enable(bool gpuBasedValidation) {
    DebugLayer layer;

    ComPtr<ID3D12Debug1> debug;
    if (const HRESULT result = D3D12GetDebugInterface(IID_PPV_ARGS(&debug)); FAILED(result)) {
        REAL_LOG_WARN(Render, "the Direct3D 12 debug layer is not available: {}", describe(result));
    } else {
        debug->EnableDebugLayer();
        layer.m_d3d12Enabled = true;
        if (gpuBasedValidation) {
            debug->SetEnableGPUBasedValidation(TRUE);
            layer.m_gpuBasedValidationEnabled = true;
        }
    }

    enableDred();

    // DXGI's debug layer is part of Windows' optional Graphics Tools feature, not of the Agility
    // SDK, so it is often missing.
    if (const HRESULT result = DXGIGetDebugInterface1(0, IID_PPV_ARGS(&layer.m_dxgiInfoQueue));
        FAILED(result)) {
        REAL_LOG_WARN(Render,
                      "the DXGI debug layer is not available, install Windows' Graphics Tools "
                      "feature to get it: {}",
                      describe(result));
    }
    return layer;
}

UINT DebugLayer::factoryFlags() const noexcept {
    return dxgiEnabled() ? DXGI_CREATE_FACTORY_DEBUG : 0;
}

void DebugLayer::attach(ID3D12Device& device) const {
    if (!m_d3d12Enabled) {
        return;
    }
    ComPtr<ID3D12InfoQueue1> infoQueue;
    if (const HRESULT result = device.QueryInterface(IID_PPV_ARGS(&infoQueue)); FAILED(result)) {
        REAL_LOG_WARN(Render, "Direct3D 12 messages cannot be routed to the log: {}",
                      describe(result));
        return;
    }
    // The debug layer also writes each message to the debugger output itself, so with a debugger
    // attached they appear there twice. SetMuteDebugOutput would prevent that, but it silences
    // the callback as well.
    // The callback stays registered for as long as the device exists, so the cookie that would
    // unregister it is not kept.
    DWORD cookie = 0;
    if (const HRESULT result = infoQueue->RegisterMessageCallback(
            &onD3d12Message, D3D12_MESSAGE_CALLBACK_FLAG_NONE, nullptr, &cookie);
        FAILED(result)) {
        REAL_LOG_WARN(Render, "Direct3D 12 messages cannot be routed to the log: {}",
                      describe(result));
    }
}

void DebugLayer::logDxgiMessages() const {
    if (m_dxgiInfoQueue == nullptr) {
        return;
    }
    const UINT64 count = m_dxgiInfoQueue->GetNumStoredMessages(DXGI_DEBUG_DXGI);
    std::vector<std::byte> buffer;
    for (UINT64 index = 0; index < count; ++index) {
        SIZE_T size = 0;
        if (FAILED(m_dxgiInfoQueue->GetMessage(DXGI_DEBUG_DXGI, index, nullptr, &size))) {
            continue;
        }
        buffer.resize(size);
        // The message is a variable-length structure: its text follows it in the same buffer.
        auto* message = reinterpret_cast<DXGI_INFO_QUEUE_MESSAGE*>(buffer.data());
        if (SUCCEEDED(m_dxgiInfoQueue->GetMessage(DXGI_DEBUG_DXGI, index, message, &size))) {
            logDxgiMessage(message->Severity, message->ID, message->pDescription);
        }
    }
    m_dxgiInfoQueue->ClearStoredMessages(DXGI_DEBUG_DXGI);
}

} // namespace real::render::detail
