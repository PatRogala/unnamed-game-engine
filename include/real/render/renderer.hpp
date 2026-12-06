#ifndef REAL_RENDER_RENDERER_HPP
#define REAL_RENDER_RENDERER_HPP

#include "real/render/error.hpp"

#include <expected>
#include <memory>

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

// The owner of all GPU work (see CONTEXT.md). It picks the adapter, creates the Direct3D 12
// device, and owns the queue the GPU work is submitted to. Destroying it waits until the GPU has
// finished that work.
//
// In builds with assertions enabled, the Direct3D 12 debug layer is on and a validation error
// fails an assertion. An executable that creates a renderer must call real_use_agility_sdk() in
// CMake. See docs/adr/0010-graphics-device-initialization.md.
class Renderer {
  public:
    //   NoSuitableAdapter     no adapter meets the engine's baseline; each one's reasons are
    //                         logged
    //   DeviceCreationFailed  Direct3D 12 could not be started on the chosen adapter
    [[nodiscard]] static std::expected<Renderer, Error> create(const RendererDesc& desc = {});

    Renderer(Renderer&& other) noexcept;
    Renderer& operator=(Renderer&& other) noexcept;
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;
    ~Renderer();

  private:
    explicit Renderer(std::unique_ptr<detail::RendererState> state) noexcept;

    std::unique_ptr<detail::RendererState> m_state;
};

} // namespace real::render

#endif // REAL_RENDER_RENDERER_HPP
