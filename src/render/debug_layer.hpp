#ifndef REAL_RENDER_DEBUG_LAYER_HPP
#define REAL_RENDER_DEBUG_LAYER_HPP

#include "d3d12.hpp"

namespace real::render::detail {

// Direct3D 12's and DXGI's validation, and DRED, for builds with assertions enabled. Messages go
// to the Render log category; a WARNING, ERROR or CORRUPTION message fails an assertion, because
// it means the engine misused the API. See docs/adr/0010-graphics-device-initialization.md and
// docs/adr/0012-validation-warnings-fail.md.
class DebugLayer {
  public:
    // Turns on everything that is available. Must be called before the DXGI factory and the first
    // device are created, which is when Direct3D reads these settings. A part that is not
    // available is reported as a warning and left off.
    [[nodiscard]] static DebugLayer enable(bool gpuBasedValidation);

    // Off: no validation and no DRED.
    DebugLayer() = default;

    // The flags to create the DXGI factory with.
    [[nodiscard]] UINT factoryFlags() const noexcept;

    // Routes the device's validation messages to the log. Messages Direct3D reports before this
    // call, while the device is being created, reach only an attached debugger.
    void attach(ID3D12Device& device) const;

    // DXGI keeps its messages until asked, so they are logged at the points the renderer calls
    // this, after it has used DXGI.
    void logDxgiMessages() const;

    [[nodiscard]] bool d3d12Enabled() const noexcept {
        return m_d3d12Enabled;
    }
    [[nodiscard]] bool gpuBasedValidationEnabled() const noexcept {
        return m_gpuBasedValidationEnabled;
    }
    [[nodiscard]] bool dxgiEnabled() const noexcept {
        return m_dxgiInfoQueue != nullptr;
    }

  private:
    ComPtr<IDXGIInfoQueue> m_dxgiInfoQueue;
    bool m_d3d12Enabled = false;
    bool m_gpuBasedValidationEnabled = false;
};

// Logs why the device was removed and, if DRED was on (see DebugLayer::enable), which commands
// the GPU had and had not finished and what memory a page fault hit.
void logDeviceRemoval(ID3D12Device& device);

} // namespace real::render::detail

#endif // REAL_RENDER_DEBUG_LAYER_HPP
