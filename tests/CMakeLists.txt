find_package(Catch2 3 CONFIG REQUIRED)
find_package(SDL3 CONFIG REQUIRED)
find_package(Stb REQUIRED)
include(Catch)

add_executable(real_engine_tests
    assert_tests.cpp
    asset_image_tests.cpp
    asset_model_tests.cpp
    editor_camera_steering_tests.cpp
    editor_camera_tests.cpp
    editor_environments_tests.cpp
    editor_framing_tests.cpp
    editor_gizmo_tests.cpp
    editor_input_ownership_tests.cpp
    editor_inspector_tests.cpp
    editor_light_direction_tests.cpp
    editor_lighting_tests.cpp
    editor_model_cache_tests.cpp
    editor_picking_tests.cpp
    editor_scene_file_names_tests.cpp
    editor_scene_shortcuts_tests.cpp
    editor_stats_overlay_tests.cpp
    editor_transform_components_tests.cpp
    editor_unsaved_changes_tests.cpp
    frame_clock_tests.cpp
    frame_stats_tests.cpp
    io_file_tests.cpp
    io_utf8_path_tests.cpp
    log_tests.cpp
    math_conventions_tests.cpp
    math_tests.cpp
    platform_input_state_tests.cpp
    platform_tests.cpp
    render_adapter_tests.cpp
    render_camera_tests.cpp
    render_panorama_tests.cpp
    render_shading_tests.cpp
    render_shadow_fitting_tests.cpp
    tool_ui_tests.cpp
    version_tests.cpp)

# SDL3::SDL3 is listed here because real::engine links it PRIVATE (see src/CMakeLists.txt). Only
# the platform and tool UI tests use it, to choose SDL's offscreen video driver and to inject events.
target_link_libraries(real_engine_tests
    PRIVATE
        real::engine
        SDL3::SDL3
        Catch2::Catch2WithMain)

# The image tests encode their PNG and JPEG inputs with stb_image_write. SYSTEM for the same reason
# as in src/CMakeLists.txt: the port has no imported target to mark its headers as external.
target_include_directories(real_engine_tests
    SYSTEM PRIVATE
        "${Stb_INCLUDE_DIR}")

target_compile_definitions(real_engine_tests
    PRIVATE
        REAL_EXPECTED_VERSION="${PROJECT_VERSION}"
        REAL_ASSETS_DIR="${PROJECT_SOURCE_DIR}/assets")

real_set_warnings(real_engine_tests)

catch_discover_tests(real_engine_tests)

# The scene's tests link real::scene alone, without real::engine, which proves that the scene subsystem
# links without render (docs/adr/0031-editing-scenes.md).
add_executable(real_scene_tests
    scene_file_tests.cpp
    scene_tests.cpp)

target_link_libraries(real_scene_tests
    PRIVATE
        real::scene
        Catch2::Catch2WithMain)

real_set_warnings(real_scene_tests)

catch_discover_tests(real_scene_tests)

# Tests that create a renderer. They need a real (hidden) window and a GPU that meets the engine's
# baseline, so they live apart from real_engine_tests, which runs on CI. The gpu label lets CI
# leave them out, as it does sandbox.lifecycle.
add_executable(real_render_gpu_tests
    render_gpu_tests.cpp)

target_link_libraries(real_render_gpu_tests
    PRIVATE
        real::engine
        Catch2::Catch2WithMain)

# The environment tests make one from a panorama in assets/.
target_compile_definitions(real_render_gpu_tests
    PRIVATE
        REAL_ASSETS_DIR="${PROJECT_SOURCE_DIR}/assets")

real_use_agility_sdk(real_render_gpu_tests)

real_set_warnings(real_render_gpu_tests)

catch_discover_tests(real_render_gpu_tests
    PROPERTIES
        LABELS gpu)

# Assertions compiled out, whatever REAL_ENABLE_ASSERTS is. This is the one deliberate
# exception to the project-wide setting: the executable does not link the engine, so it
# shares no code that could see the other value.
add_executable(real_assert_disabled_tests
    assert_disabled_tests.cpp)

target_include_directories(real_assert_disabled_tests
    PRIVATE
        "${PROJECT_SOURCE_DIR}/include")

target_compile_definitions(real_assert_disabled_tests
    PRIVATE
        REAL_ENABLE_ASSERTS=0)

target_link_libraries(real_assert_disabled_tests
    PRIVATE
        Catch2::Catch2WithMain)

real_set_warnings(real_assert_disabled_tests)

catch_discover_tests(real_assert_disabled_tests)

# Failures end the process, so they are checked from outside it.
add_executable(real_assert_probe
    assert_probe.cpp)

target_link_libraries(real_assert_probe
    PRIVATE
        real::engine)

real_set_warnings(real_assert_probe)

# REAL_UNREACHABLE is fatal in every build; REAL_ASSERT only when assertions are on.
set(probe_modes unreachable)
if(REAL_ENABLE_ASSERTS)
    list(APPEND probe_modes assert)
endif()

foreach(mode IN LISTS probe_modes)
    add_test(NAME "assert_probe.${mode}"
        COMMAND "${CMAKE_COMMAND}"
            -D "PROBE=$<TARGET_FILE:real_assert_probe>"
            -D "MODE=${mode}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckAssertProbe.cmake")
endforeach()

# Runs the sandbox through startup, enough frames to reuse every frame in flight and every back
# buffer several times, and shutdown. A failed startup, a failed frame, or a failed assertion, such
# as a window outliving the platform or a Direct3D 12 validation warning, gives a non-zero exit
# code. Presenting needs a real window, so unlike the platform tests this one does not use SDL's
# offscreen video driver; --hidden keeps that window off the screen. It also needs a DirectX 12
# Ultimate GPU (docs/adr/0010-graphics-device-initialization.md). The gpu label lets CI, whose
# runners have neither, leave it out; locally it still fails when no suitable GPU is found.
if(TARGET real_sandbox)
    add_test(NAME sandbox.lifecycle
        COMMAND real_sandbox --max-frames 10 --hidden)
    set_tests_properties(sandbox.lifecycle
        PROPERTIES
            LABELS gpu)

    # The same with GPU-based validation, so that a run of the gpu tests also has the GPU check
    # the frame's commands (docs/adr/0012-validation-warnings-fail.md).
    add_test(NAME sandbox.gpu_validation
        COMMAND real_sandbox --max-frames 10 --gpu-validation --hidden)
    set_tests_properties(sandbox.gpu_validation
        PROPERTIES
            LABELS gpu)

    # The same without vsync, so that presenting without waiting for the display is run end to
    # end (docs/adr/0020-turning-vsync-off.md).
    add_test(NAME sandbox.no_vsync
        COMMAND real_sandbox --max-frames 10 --no-vsync --hidden)
    set_tests_properties(sandbox.no_vsync
        PROPERTIES
            LABELS gpu)
endif()

# Runs the editor as sandbox.lifecycle runs the sandbox, with two objects showing one model, so
# that they share it, another model, and a model that does not exist, which must leave the editor
# running with a message instead.
if(TARGET real_editor)
    add_test(NAME editor.lifecycle
        COMMAND real_editor
            "$<TARGET_FILE_DIR:real_editor>/assets/BoomBox.glb"
            "$<TARGET_FILE_DIR:real_editor>/assets/BoomBox.glb"
            "$<TARGET_FILE_DIR:real_editor>/assets/Avocado.glb"
            "$<TARGET_FILE_DIR:real_editor>/assets/Missing.glb"
            --max-frames 10 --hidden)
    set_tests_properties(editor.lifecycle
        PROPERTIES
            LABELS gpu)
endif()

# Runs the editor with a scene file to open from the command line, holding two objects that share a
# model, one whose model does not exist and an environment the editor does not offer, each of which
# must leave the editor running with a message instead; and a model to add to it.
if(TARGET real_editor)
    set(editor_assets "$<TARGET_FILE_DIR:real_editor>/assets")
    set(editor_test_scene "${CMAKE_CURRENT_BINARY_DIR}/editor_open.scene.json")
    file(GENERATE OUTPUT "${editor_test_scene}" CONTENT [[{
    "version": 1,
    "lastId": 4,
    "objects": [
        { "id": 1, "name": "BoomBox", "model": "$<TARGET_FILE_DIR:real_editor>/assets/BoomBox.glb",
          "transform": [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1] },
        { "id": 3, "name": "BoomBox 2", "model": "$<TARGET_FILE_DIR:real_editor>/assets/BoomBox.glb",
          "transform": [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 1, 0, 0, 1] },
        { "id": 4, "name": "Missing", "model": "$<TARGET_FILE_DIR:real_editor>/assets/Missing.glb",
          "transform": [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1] }
    ],
    "lighting": {
        "light": { "elevation": 0.7, "azimuth": 2.0, "color": [1, 1, 1], "illuminance": 100000 },
        "ambient": { "skyColor": [0.6, 0.8, 1], "skyLuminance": 6500,
                     "groundColor": [1, 0.9, 0.7], "groundLuminance": 2500 },
        "environment": { "panorama": "not_offered.hdr", "yaw": 0, "shown": true,
                         "illuminance": 16000, "luminanceCeiling": 1.5 },
        "ev100": 15
    }
}
]])
    add_test(NAME editor.open_scene
        COMMAND real_editor "${editor_test_scene}" "${editor_assets}/Avocado.glb"
            --max-frames 10 --hidden)
    set_tests_properties(editor.open_scene
        PROPERTIES
            LABELS gpu)

    # Only one scene can be opened.
    add_test(NAME editor.two_scenes_refused
        COMMAND real_editor a.scene.json b.scene.json --max-frames 1 --hidden)
    set_tests_properties(editor.two_scenes_refused
        PROPERTIES
            WILL_FAIL TRUE)
endif()
