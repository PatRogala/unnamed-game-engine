#ifndef REAL_RENDER_RENDERER_HPP
#define REAL_RENDER_RENDERER_HPP

#include "real/render/camera.hpp"
#include "real/render/error.hpp"

#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <array>
#include <chrono>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <vector>

// Declared, not included: only an application that draws the tool UI needs ImGui's headers.
struct ImDrawData;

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
    // Starts ImGui's Direct3D 12 backend, so that frames can draw the tool UI (FrameDesc::ui). The
    // tool UI context must already exist, and must outlive the renderer
    // (docs/adr/0015-dear-imgui-for-the-tool-ui.md).
    bool toolUi = false;
};

// One corner of a triangle. The renderer copies it to the GPU byte for byte, so its layout is
// fixed (docs/adr/0013-drawing-the-first-triangle.md).
struct Vertex {
    // In the local space of the drawable the triangle belongs to, in metres
    // (docs/adr/0014-camera-and-transforms-on-the-gpu.md).
    glm::vec3 position{0.0F, 0.0F, 0.0F};
    // Linear, not sRGB-encoded. Between the corners the colour is blended across the triangle.
    glm::vec4 color{0.0F, 0.0F, 0.0F, 1.0F};
};

// Only drawn if its corners appear counterclockwise on the window: see "front face" in
// CONTEXT.md.
struct Triangle {
    std::array<Vertex, 3> corners{};
};

// Triangles and the transform that places them in world space, for one frame (see "drawable" in
// CONTEXT.md).
struct Drawable {
    // In local space. Borrowed only until renderFrame() or captureFrame() returns: the renderer
    // copies them. An empty span draws nothing.
    // The initializer lets a drawable be described without clang warning that triangles is
    // missing; clang-tidy calls it redundant.
    std::span<const Triangle> triangles{}; // NOLINT(readability-redundant-member-init)
    // Maps the triangles' local space to world space.
    glm::mat4 transform{1.0F};
};

// What the application wants in one frame.
struct FrameDesc {
    // Linear, not sRGB-encoded: the back buffer's view encodes it for the display
    // (docs/adr/0011-presenting-to-the-window.md).
    glm::vec4 clearColor{0.0F, 0.0F, 0.0F, 1.0F};
    // Where the drawables are seen from. The renderer fits its view to the window's shape.
    Camera camera{};
    // Drawn over the clear colour with a depth test: where triangles overlap, the nearer one
    // covers the others whatever their order, and of two at the same depth the one drawn first
    // stays (docs/adr/0017-depth-buffer-with-reversed-z.md). Borrowed only until renderFrame() or
    // captureFrame() returns.
    // The initializer lets a frame be described as {.clearColor = ...} without clang warning that
    // drawables is missing; clang-tidy calls it redundant.
    std::span<const Drawable> drawables{}; // NOLINT(readability-redundant-member-init)
    // The tool UI, from tool_ui::Context::endFrame(), drawn over the drawables; nothing if null.
    // Needs a renderer created with RendererDesc::toolUi. Unlike every other colour here, its
    // colours are sRGB-encoded, as ImGui makes them. Not const, because drawing it updates the
    // textures it points to.
    ImDrawData* ui = nullptr;
    // With vsync (see CONTEXT.md), presenting waits for the display, which paces the main loop to
    // its refresh rate. Without it, frames run as fast as the GPU and CPU allow and the display
    // shows the newest one at each refresh, without tearing. It may change on any frame
    // (docs/adr/0020-turning-vsync-off.md).
    bool vsync = true;
};

// What the renderer measured during one renderFrame() or captureFrame() call.
struct FrameReport {
    // The GPU time (see CONTEXT.md) of an earlier frame, one or two frames back, measured with
    // timestamp queries around all of its commands, tool UI included. A frame's GPU time is known
    // only once the GPU has finished it, which the call waits for before it reuses that frame's
    // resources, so each frame's GPU time is reported exactly once. Empty when no earlier frame
    // finished during the call, as in the first frames and while the window's pixel size is zero.
    std::optional<std::chrono::nanoseconds> gpuTime;
    // How long the call was blocked, waiting for the GPU to finish an earlier frame or for the
    // display to take this one. The rest of the time between two frames is CPU time.
    std::chrono::nanoseconds waitTime{0};
};

// A frame capture (see CONTEXT.md): a back buffer's pixels as the display gets them.
struct FrameCapture {
    // The window's pixel size when the frame was rendered; zero if it had no pixels.
    glm::ivec2 pixelSize{0, 0};
    // Four bytes per pixel, red, green, blue, alpha, with the colour sRGB-encoded. Rows run from
    // the top of the window down, with no padding between them.
    std::vector<std::uint8_t> pixels;
    // What renderFrame() would have reported for the frame. Its wait includes waiting for the
    // GPU to finish the captured frame.
    FrameReport report;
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
    //   PipelineCreationFailed   the device could not create what drawing needs, ImGui's backend
    //                            included
    [[nodiscard]] static std::expected<Renderer, Error> create(const platform::Window& window,
                                                               const RendererDesc& desc = {});

    Renderer(Renderer&& other) noexcept;
    Renderer& operator=(Renderer&& other) noexcept;
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;
    ~Renderer();

    // Records the frame, presents it, and returns once the CPU may describe the next one, with
    // what it measured. With vsync this paces the main loop to the display. While the window's
    // pixel size is zero, nothing is drawn and this succeeds. The swap chain follows the window's
    // pixel size by itself.
    //
    //   DeviceLost               the GPU stopped accepting work; the reason and DRED's report
    //                            are logged, and the renderer cannot be used any further
    //   SwapChainCreationFailed  the swap chain could not be resized to the window
    //   FrameFailed              a Direct3D call failed for another reason, such as running out
    //                            of memory for the frame's triangles; it is logged
    [[nodiscard]] std::expected<FrameReport, Error> renderFrame(const FrameDesc& frame);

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
