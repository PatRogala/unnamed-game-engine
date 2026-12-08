# Compiles HLSL to DXIL at build time with DXC, so that a broken shader fails the build
# (docs/adr/0007-direct3d-12-on-windows.md). Each shader becomes a header holding the compiled
# bytes as an array, which the target compiles in (docs/adr/0013-drawing-the-first-triangle.md):
#
#   real_compile_shader(my_target
#       SOURCE shaders/thing.hlsl
#       ENTRY vertexMain
#       PROFILE vs_6_6
#       NAME kThingVertexShader
#       DEFINES THING_VARIANT=1
#       DEPENDS shaders/shared.hlsl)
#
# makes `#include "shaders/kThingVertexShader.h"` define `kThingVertexShader`, an array of
# unsigned char. DEFINES, optional, are preprocessor definitions, so that one source can be
# compiled into variants of a shader. DEPENDS lists the files SOURCE includes, so that changing one
# recompiles it. The headers are generated outside src/, so clang-tidy does not analyse them.

find_package(directx-dxc CONFIG REQUIRED)

set(REAL_SHADER_OUTPUT_DIR "${PROJECT_BINARY_DIR}/generated")

function(real_compile_shader target)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "SOURCE;ENTRY;PROFILE;NAME" "DEFINES;DEPENDS")
    foreach(required IN ITEMS SOURCE ENTRY PROFILE NAME)
        if(NOT arg_${required})
            message(FATAL_ERROR "real_compile_shader: ${required} is required")
        endif()
    endforeach()

    cmake_path(ABSOLUTE_PATH arg_SOURCE BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        OUTPUT_VARIABLE source)
    set(header "${REAL_SHADER_OUTPUT_DIR}/shaders/${arg_NAME}.h")
    set(dependencies "")
    foreach(dependency IN LISTS arg_DEPENDS)
        cmake_path(ABSOLUTE_PATH dependency BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
        list(APPEND dependencies "${dependency}")
    endforeach()

    # -WX: shader warnings fail the build, like C++ warnings. -HV 2021: the HLSL version.
    set(flags -nologo -HV 2021 -WX)
    foreach(definition IN LISTS arg_DEFINES)
        list(APPEND flags -D "${definition}")
    endforeach()
    # Debug info embedded in the shader, so PIX can show the source. Only in builds with
    # assertions enabled, which also run the debug layer.
    if(REAL_ENABLE_ASSERTS)
        list(APPEND flags -Zi -Qembed_debug)
    endif()

    add_custom_command(
        OUTPUT "${header}"
        COMMAND "${DIRECTX_DXC_TOOL}" ${flags}
            -T "${arg_PROFILE}" -E "${arg_ENTRY}" -Vn "${arg_NAME}" -Fh "${header}" "${source}"
        DEPENDS "${source}" ${dependencies}
        COMMENT "Compiling shader ${arg_NAME}"
        VERBATIM)

    target_sources(${target} PRIVATE "${header}")
    target_include_directories(${target} PRIVATE "${REAL_SHADER_OUTPUT_DIR}")
endfunction()
