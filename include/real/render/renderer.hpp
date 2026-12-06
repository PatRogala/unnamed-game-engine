#ifndef REAL_RENDER_RENDERER_HPP
#define REAL_RENDER_RENDERER_HPP

#include "real/render/error.hpp"

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include <cstdint>
#include <expected>
#include <memory>
#include <vector>

namespace real::platform {
class Window;
} // namespace real::platform

namespace real::render {

namespace detail {
// Holds the Direct3D 12 objects. Defined in renderer.cpp, so that this header needs no Windows or
// Direct3D headers (docs/adr/0007-direct3d-12-on-windows.md).
struct RendererState;
} // namespace detail

struct RendererDesc {
    // Has the GPU check shader resource accesses as well. Much slower; only takes effect in builds
    // with assertions enabled, where the debug layer is on.
    bool gpuBasedValidation = false;
};

// What the application wants in one frame.
struct FrameDesc {
    // Linear, not sRGB-encoded: the back buffer's view encodes it for the display
    // (docs/adr/0011-presenting-to-the-window.md).
    glm::vec4 clearColor{0.0F, 0.0F, 0.0F, 1.0F};
};

// A frame capture (see CONTEXT.md): a back buffer's pixels as the display gets them.
struct FrameCapture {
    // The window's pixel size when the frame was rendered; zero if it had no pixels.
    glm::ivec2 pixelSize{0, 0};
    // Four bytes per pixel, red, green, blue, alpha, with the colour sRGB-encoded. Rows run from
    // the top of the window down, with no padding between them.
    std::vector<std::uint8_t> pixels;
};

// The owner of all GPU work for one window (see CONTEXT.md). It picks the adapter, creates the
// Direct3D 12 device and the window's swap chain, and presents a frame to the window on each
// renderFrame(). Destroying it waits until the GPU has finished its work.
//
// The renderer borrows the window it was created for: the window must be neither destroyed nor
// moved while the renderer exists. See docs/adr/0011-presenting-to-the-window.md.
//
// In builds with assertions enabled, the Direct3D 12 debug layer is on and a validation warning or
// error fails an assertion (docs/adr/0012-validation-warnings-fail.md). An executable that creates
// a renderer must call real_use_agility_sdk() in CMake. See
// docs/adr/0010-graphics-device-initialization.md.
class Renderer {
  public:
    //   NoSuitableAdapter     no adapter meets the engine's baseline; each one's reasons are
    //                         logged
    //   DeviceCreationFailed     Direct3D 12 could not be started on the chosen adapter
    //   SwapChainCreationFailed  the window cannot be presented to, for example because it has
    //                            no operating-system window
    [[nodiscard]] static std::expected<Renderer, Error> create(const platform::Window& window,
                                                               const RendererDesc& desc = {});

    Renderer(Renderer&& other) noexcept;
    Renderer& operator=(Renderer&& other) noexcept;
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;
    ~Renderer();

    // Records the frame, presents it, and returns once the CPU may describe the next one. With
    // vsync this paces the main loop to the display. While the window's pixel size is zero,
    // nothing is drawn and this succeeds. The swap chain follows the window's pixel size by
    // itself.
    //
    //   DeviceLost               the GPU stopped accepting work; the reason and DRED's report
    //                            are logged, and the renderer cannot be used any further
    //   SwapChainCreationFailed  the swap chain could not be resized to the window
    //   FrameFailed              a Direct3D call failed for another reason; it is logged
    [[nodiscard]] std::expected<void, Error> renderFrame(const FrameDesc& frame);

    // Like renderFrame(), and also returns a frame capture of what was presented. It waits until
    // the GPU has finished the frame, so it is slow: use it for tests and screenshots, not every
    // frame. While the window's pixel size is zero, it returns an empty capture. Fails as
    // renderFrame() does.
    [[nodiscard]] std::expected<FrameCapture, Error> captureFrame(const FrameDesc& frame);

  private:
    explicit Renderer(std::unique_ptr<detail::RendererState> state) noexcept;

    std::unique_ptr<detail::RendererState> m_state;
};

} // namespace real::render

#endif // REAL_RENDER_RENDERER_HPP
