find_package(fastgltf CONFIG REQUIRED)
find_package(glm CONFIG REQUIRED)
find_package(imgui CONFIG REQUIRED)
find_package(imguizmo CONFIG REQUIRED)
find_package(mikktspace CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(SDL3 CONFIG REQUIRED)
# directx-headers is found by cmake/AgilitySdk.cmake.
find_package(spdlog CONFIG REQUIRED)
find_package(Stb REQUIRED)

# GLM with the engine's configuration. Every project target that uses GLM links this rather than
# glm::glm, so that every translation unit sees the same GLM configuration. XYZW_ONLY declares vector
# components as plain members instead of x/r/s unions (docs/adr/0005-glm-for-math.md).
# DEPTH_ZERO_TO_ONE makes projections map depth to [0, 1], as Vulkan and Direct3D expect
# (docs/adr/0006-math-conventions.md).
add_library(real_glm INTERFACE)

target_link_libraries(real_glm
    INTERFACE
        glm::glm)

target_compile_definitions(real_glm
    INTERFACE
        GLM_FORCE_XYZW_ONLY
        GLM_FORCE_DEPTH_ZERO_TO_ONE)

# Assertions and the io subsystem: what every other library of the engine may use, and which itself
# uses nothing but the standard library and Windows. It is its own library so that real_scene can
# read and write files without linking real_engine.
add_library(real_core STATIC
    assert.cpp
    io/error.cpp
    io/file.cpp
    io/utf8_path.cpp)

add_library(real::core ALIAS real_core)

target_include_directories(real_core
    PUBLIC
        "${PROJECT_SOURCE_DIR}/include")

target_compile_features(real_core PUBLIC cxx_std_23)

# PUBLIC because the assertion macros expand in the code that uses them. Every
# translation unit must see the same value: inline functions that assert would
# otherwise have different definitions in different translation units.
target_compile_definitions(real_core
    PUBLIC
        REAL_ENABLE_ASSERTS=$<BOOL:${REAL_ENABLE_ASSERTS}>)

real_set_warnings(real_core)

# The scene subsystem: its data and its files, so it depends on GLM, real_core and nlohmann/json,
# and nothing else of the engine's (docs/adr/0031-editing-scenes.md). It is its own library, apart
# from real_engine, so that a program can use scenes without linking render, platform or tool_ui,
# and the scene's tests prove it does not need them.
add_library(real_scene STATIC
    scene/error.cpp
    scene/scene.cpp
    scene/scene_file.cpp)

add_library(real::scene ALIAS real_scene)

target_include_directories(real_scene
    PUBLIC
        "${PROJECT_SOURCE_DIR}/include")

target_compile_features(real_scene PUBLIC cxx_std_23)

target_link_libraries(real_scene
    PUBLIC
        real_glm
        real::core)

# PRIVATE because nlohmann/json appears only in src/scene/scene_file.cpp; no public header includes
# it. See docs/adr/0032-saving-and-loading-scenes.md.
target_link_libraries(real_scene
    PRIVATE
        nlohmann_json::nlohmann_json)

real_set_warnings(real_scene)

add_library(real_engine STATIC
    asset/error.cpp
    asset/hdr_image.cpp
    asset/image.cpp
    asset/model.cpp
    editor/camera_steering.cpp
    editor/editor_camera.cpp
    editor/environments.cpp
    editor/error.cpp
    editor/framing.cpp
    editor/gizmo.cpp
    editor/input_ownership.cpp
    editor/inspector.cpp
    editor/light_direction.cpp
    editor/lighting.cpp
    editor/lighting_panel.cpp
    editor/model_cache.cpp
    editor/outliner.cpp
    editor/picking.cpp
    editor/scene_file_names.cpp
    editor/scene_shortcuts.cpp
    editor/stats_overlay.cpp
    editor/transform_components.cpp
    editor/unsaved_changes.cpp
    frame_clock.cpp
    frame_stats.cpp
    language_standard.cpp
    log.cpp
    platform/error.cpp
    platform/file_dialog.cpp
    platform/input_state.cpp
    platform/platform.cpp
    platform/window.cpp
    render/adapter.cpp
    render/camera.cpp
    render/d3d12.cpp
    render/debug_layer.cpp
    render/error.cpp
    render/panorama.cpp
    render/pipeline.cpp
    render/renderer.cpp
    render/shadow_fitting.cpp
    render/tool_ui_backend.cpp
    tool_ui/context.cpp
    tool_ui/error.cpp
    version.cpp)

add_library(real::engine ALIAS real_engine)

target_include_directories(real_engine
    PUBLIC
        "${PROJECT_SOURCE_DIR}/include")

target_compile_features(real_engine PUBLIC cxx_std_23)

# PUBLIC because the logging macros in real/log.hpp expand to spdlog calls in the code
# that uses them.
target_link_libraries(real_engine
    PUBLIC
        spdlog::spdlog)

# PUBLIC because the platform headers use GLM vectors for sizes and positions, and the scene's
# headers use GLM matrices. real::core and real::scene are separate targets so that the scene links
# without render, platform or tool_ui (docs/adr/0031-editing-scenes.md); every engine subsystem
# still comes with real::engine.
target_link_libraries(real_engine
    PUBLIC
        real_glm
        real::core
        real::scene)

# PUBLIC because applications build the tool UI with ImGui's own functions, and FrameDesc carries
# ImGui's draw data. The port also builds ImGui's SDL3 and Direct3D 12 backends, which only
# tool_ui/*.cpp and render/*.cpp use. See docs/adr/0015-dear-imgui-for-the-tool-ui.md.
target_link_libraries(real_engine
    PUBLIC
        imgui::imgui)

# PRIVATE because SDL appears only in the platform subsystem's implementation; its public
# headers neither include SDL nor use its types. See docs/adr/0009-platform-api-shape.md. Of the
# other subsystems, only tool_ui talks to SDL, through src/platform/sdl_access.hpp.
target_link_libraries(real_engine
    PRIVATE
        SDL3::SDL3)

# PRIVATE because fastgltf appears only in src/asset/model.cpp; the asset subsystem's public headers
# hold only the engine's own types. It brings simdjson and simdutf with it.
# See docs/adr/0023-fastgltf-and-the-asset-subsystem.md.
target_link_libraries(real_engine
    PRIVATE
        fastgltf::fastgltf)

# PRIVATE because MikkTSpace appears only in src/asset/model.cpp, which generates the tangents of
# meshes with normal textures. See docs/adr/0027-mikktspace-for-tangents.md.
target_link_libraries(real_engine
    PRIVATE
        mikktspace::mikktspace)

# PRIVATE because ImGuizmo appears only in src/editor/gizmo.cpp; real/editor/gizmo.hpp holds only
# the engine's own types. See docs/adr/0031-editing-scenes.md.
target_link_libraries(real_engine
    PRIVATE
        imguizmo::imguizmo)

# fastgltf's headers convert 16-bit floats with _Float16 when the compiler has it. On x86, clang
# turns those conversions into calls to helpers in its own runtime library, compiler-rt, which
# clang-cl does not link by default; MSVC has no _Float16, so fastgltf converts in plain C++ there.
if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    execute_process(
        COMMAND "${CMAKE_CXX_COMPILER}" /clang:-print-libgcc-file-name /clang:--rtlib=compiler-rt
        OUTPUT_VARIABLE real_clang_builtins
        OUTPUT_STRIP_TRAILING_WHITESPACE
        COMMAND_ERROR_IS_FATAL ANY)
    if(NOT EXISTS "${real_clang_builtins}")
        message(FATAL_ERROR "clang's builtins library was not found at '${real_clang_builtins}'")
    endif()
    target_link_libraries(real_engine
        PRIVATE
            "${real_clang_builtins}")
endif()

# PRIVATE because stb appears only in src/asset/image.cpp, the one file that compiles its
# implementations; no public header includes it. See docs/adr/0024-stb-image-for-decoding-images.md.
# The port provides only an include directory, not an imported target, so it is marked SYSTEM here
# to keep stb's own warnings out of the build, as imported targets' includes are.
target_include_directories(real_engine
    SYSTEM PRIVATE
        "${Stb_INCLUDE_DIR}")

# PRIVATE because Direct3D 12 appears only in the render subsystem's implementation; its public
# headers include no Windows or D3D12 header. See docs/adr/0007-direct3d-12-on-windows.md.
# DirectX-Headers provides the Agility SDK's d3d12.h, newer than the Windows SDK's, and
# DirectX-Guids the interface IDs that go with it. d3d12.lib, dxgi.lib, and dxguid.lib (for
# DXGI's debug IDs) come from the Windows SDK.
target_link_libraries(real_engine
    PRIVATE
        Microsoft::DirectX-Headers
        Microsoft::DirectX-Guids
        d3d12
        dxgi
        dxguid)

target_compile_definitions(real_engine
    PRIVATE
        REAL_VERSION_STRING="${PROJECT_VERSION}")

real_compile_shader(real_engine
    SOURCE render/shaders/mesh.hlsl
    ENTRY vertexMain
    PROFILE vs_6_6
    NAME kMeshVertexShader
    DEPENDS render/shaders/brdf.hlsl)

real_compile_shader(real_engine
    SOURCE render/shaders/mesh.hlsl
    ENTRY pixelMain
    PROFILE ps_6_6
    NAME kMeshPixelShader
    DEPENDS render/shaders/brdf.hlsl)

# The same pixel shader for cut-out materials, which discards pixels below the alpha cutoff; the
# one above has no discard, so that opaque surfaces keep early depth testing
# (docs/adr/0030-cut-out-and-transparent-materials.md).
real_compile_shader(real_engine
    SOURCE render/shaders/mesh.hlsl
    ENTRY pixelMain
    PROFILE ps_6_6
    NAME kMeshCutoutPixelShader
    DEFINES CUTOUT=1
    DEPENDS render/shaders/brdf.hlsl)

# And for transparent materials, which writes the coverage as alpha for the blend to use.
real_compile_shader(real_engine
    SOURCE render/shaders/mesh.hlsl
    ENTRY pixelMain
    PROFILE ps_6_6
    NAME kMeshTransparentPixelShader
    DEFINES TRANSPARENT=1
    DEPENDS render/shaders/brdf.hlsl)

real_compile_shader(real_engine
    SOURCE render/shaders/mesh.hlsl
    ENTRY shadowVertexMain
    PROFILE vs_6_6
    NAME kShadowVertexShader
    DEPENDS render/shaders/brdf.hlsl)

real_compile_shader(real_engine
    SOURCE render/shaders/mesh.hlsl
    ENTRY shadowCutoutPixelMain
    PROFILE ps_6_6
    NAME kShadowCutoutPixelShader
    DEPENDS render/shaders/brdf.hlsl)

# Picking's, which write each drawable's object ID; the cut-out one discards below the alpha cutoff
# (docs/adr/0031-editing-scenes.md). They share the shadow pass's vertex shader.
real_compile_shader(real_engine
    SOURCE render/shaders/mesh.hlsl
    ENTRY pickPixelMain
    PROFILE ps_6_6
    NAME kPickPixelShader
    DEPENDS render/shaders/brdf.hlsl)

real_compile_shader(real_engine
    SOURCE render/shaders/mesh.hlsl
    ENTRY pickPixelMain
    PROFILE ps_6_6
    NAME kPickCutoutPixelShader
    DEFINES CUTOUT=1
    DEPENDS render/shaders/brdf.hlsl)

# The selection mask's, which mark selected drawables' pixels for the outline; the cut-out one
# discards below the alpha cutoff (docs/adr/0031-editing-scenes.md). They too share the shadow
# pass's vertex shader.
real_compile_shader(real_engine
    SOURCE render/shaders/mesh.hlsl
    ENTRY selectionMaskPixelMain
    PROFILE ps_6_6
    NAME kSelectionMaskPixelShader
    DEPENDS render/shaders/brdf.hlsl)

real_compile_shader(real_engine
    SOURCE render/shaders/mesh.hlsl
    ENTRY selectionMaskPixelMain
    PROFILE ps_6_6
    NAME kSelectionMaskCutoutPixelShader
    DEFINES CUTOUT=1
    DEPENDS render/shaders/brdf.hlsl)

real_compile_shader(real_engine
    SOURCE render/shaders/brdf_lookup_table.hlsl
    ENTRY computeMain
    PROFILE cs_6_6
    NAME kBrdfLookupTableShader
    DEPENDS render/shaders/brdf.hlsl render/shaders/importance_sampling.hlsl)

real_compile_shader(real_engine
    SOURCE render/shaders/environment.hlsl
    ENTRY panoramaToCubeMain
    PROFILE cs_6_6
    NAME kPanoramaToCubeShader
    DEPENDS render/shaders/brdf.hlsl render/shaders/importance_sampling.hlsl)

real_compile_shader(real_engine
    SOURCE render/shaders/environment.hlsl
    ENTRY downsampleMain
    PROFILE cs_6_6
    NAME kDownsampleCubeShader
    DEPENDS render/shaders/brdf.hlsl render/shaders/importance_sampling.hlsl)

real_compile_shader(real_engine
    SOURCE render/shaders/environment.hlsl
    ENTRY copyMain
    PROFILE cs_6_6
    NAME kCopyCubeShader
    DEPENDS render/shaders/brdf.hlsl render/shaders/importance_sampling.hlsl)

real_compile_shader(real_engine
    SOURCE render/shaders/environment.hlsl
    ENTRY specularMain
    PROFILE cs_6_6
    NAME kPrefilterSpecularShader
    DEPENDS render/shaders/brdf.hlsl render/shaders/importance_sampling.hlsl)

real_compile_shader(real_engine
    SOURCE render/shaders/environment.hlsl
    ENTRY irradianceMain
    PROFILE cs_6_6
    NAME kConvolveIrradianceShader
    DEPENDS render/shaders/brdf.hlsl render/shaders/importance_sampling.hlsl)

real_compile_shader(real_engine
    SOURCE render/shaders/background.hlsl
    ENTRY vertexMain
    PROFILE vs_6_6
    NAME kBackgroundVertexShader)

real_compile_shader(real_engine
    SOURCE render/shaders/background.hlsl
    ENTRY pixelMain
    PROFILE ps_6_6
    NAME kBackgroundPixelShader)

real_compile_shader(real_engine
    SOURCE render/shaders/tone_map.hlsl
    ENTRY vertexMain
    PROFILE vs_6_6
    NAME kToneMapVertexShader)

real_compile_shader(real_engine
    SOURCE render/shaders/tone_map.hlsl
    ENTRY pixelMain
    PROFILE ps_6_6
    NAME kToneMapPixelShader)

# The selection outline's, drawn with the tone map pass's vertex shader.
real_compile_shader(real_engine
    SOURCE render/shaders/outline.hlsl
    ENTRY pixelMain
    PROFILE ps_6_6
    NAME kOutlinePixelShader)

real_set_warnings(real_engine)
