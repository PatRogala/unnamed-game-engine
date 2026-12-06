#ifndef REAL_RENDER_TOOL_UI_BACKEND_HPP
#define REAL_RENDER_TOOL_UI_BACKEND_HPP

#include "real/render/error.hpp"

#include <expected>
#include <memory>
#include <vector>

// d3d12.hpp before ImGui's backend header, which includes <d3d12.h>, which must find the Agility
// SDK's version already included.
#include "d3d12.hpp"
#include <imgui.h>
#include <imgui_impl_dx12.h>

namespace real::render::detail {

// How many descriptors of the shader heap are kept for the textures of ImGui's Direct3D 12
// backend, such as its font atlas. Running out is a programmer error: raise the number. See
// docs/adr/0015-dear-imgui-for-the-tool-ui.md.
inline constexpr UINT kToolUiDescriptorCount = 64;

// ImGui's Direct3D 12 backend, running for the current ImGui context, which must exist for as
// long as this does. It draws the tool UI through a non-sRGB view of the back buffer: ImGui's
// colours are already sRGB-encoded, and it blends them as they are.
class ToolUiBackend {
  public:
    // Hands the backend the descriptors [firstDescriptor, firstDescriptor + kToolUiDescriptorCount)
    // of the shader heap. renderTargetFormat is the format of the view the tool UI is drawn
    // through.
    //
    //   PipelineCreationFailed  the backend could not create its pipeline or root signature
    [[nodiscard]] static std::expected<std::unique_ptr<ToolUiBackend>, Error>
    create(ID3D12Device& device, ID3D12CommandQueue& queue, ID3D12DescriptorHeap& shaderHeap,
           UINT firstDescriptor, UINT framesInFlight, DXGI_FORMAT renderTargetFormat);

    ToolUiBackend(const ToolUiBackend&) = delete;
    ToolUiBackend& operator=(const ToolUiBackend&) = delete;
    ToolUiBackend(ToolUiBackend&&) = delete;
    ToolUiBackend& operator=(ToolUiBackend&&) = delete;
    // The GPU must have finished every frame that drew the tool UI.
    ~ToolUiBackend();

    // Records drawing the tool UI. The shader heap and the render target must already be set on
    // the list. Uploads changed textures first, waiting on the queue until they are done.
    void record(ID3D12GraphicsCommandList& list, ImDrawData& drawData);

  private:
    ToolUiBackend(ID3D12DescriptorHeap& shaderHeap, UINT firstDescriptor);

    static void allocateDescriptor(ImGui_ImplDX12_InitInfo* info,
                                   D3D12_CPU_DESCRIPTOR_HANDLE* cpuHandle,
                                   D3D12_GPU_DESCRIPTOR_HANDLE* gpuHandle);
    static void freeDescriptor(ImGui_ImplDX12_InitInfo* info, D3D12_CPU_DESCRIPTOR_HANDLE cpuHandle,
                               D3D12_GPU_DESCRIPTOR_HANDLE gpuHandle);

    D3D12_CPU_DESCRIPTOR_HANDLE m_heapCpuStart{};
    D3D12_GPU_DESCRIPTOR_HANDLE m_heapGpuStart{};
    UINT m_descriptorSize = 0;
    // Indices into the shader heap that no texture uses, the next one to hand out last.
    std::vector<UINT> m_freeDescriptors;
    bool m_started = false;
};

} // namespace real::render::detail

#endif // REAL_RENDER_TOOL_UI_BACKEND_HPP
