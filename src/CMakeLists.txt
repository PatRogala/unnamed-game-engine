find_package(glm CONFIG REQUIRED)
find_package(spdlog CONFIG REQUIRED)

add_library(real_engine STATIC
    assert.cpp
    io/error.cpp
    io/file.cpp
    language_standard.cpp
    log.cpp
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

# PRIVATE while no public header uses a GLM type; it becomes PUBLIC in the change
# that adds the first one. See docs/adr/0005-glm-for-math.md.
target_link_libraries(real_engine
    PRIVATE
        glm::glm)

# PUBLIC so that every translation unit that includes GLM alongside the engine sees
# the same GLM configuration. XYZW_ONLY declares vector components as plain members
# instead of x/r/s unions (docs/adr/0005-glm-for-math.md). DEPTH_ZERO_TO_ONE makes
# projections map depth to [0, 1], as Vulkan and Direct3D expect
# (docs/adr/0006-math-conventions.md).
target_compile_definitions(real_engine
    PUBLIC
        GLM_FORCE_XYZW_ONLY
        GLM_FORCE_DEPTH_ZERO_TO_ONE)

# PUBLIC because the assertion macros expand in the code that uses them. Every
# translation unit must see the same value: inline functions that assert would
# otherwise have different definitions in different translation units.
target_compile_definitions(real_engine
    PUBLIC
        REAL_ENABLE_ASSERTS=$<BOOL:${REAL_ENABLE_ASSERTS}>
    PRIVATE
        REAL_VERSION_STRING="${PROJECT_VERSION}")

real_set_warnings(real_engine)
