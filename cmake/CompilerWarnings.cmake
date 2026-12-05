# Applies the project's warning policy to a target.
# MSVC and clang-cl share the MSVC-style command line; clang-cl additionally
# accepts Clang's -W flags, which catch issues /W4 does not.
function(real_set_warnings target)
    if(MSVC)
        set(warnings /W4 /permissive-)
        if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
            list(APPEND warnings
                -Wshadow
                -Wconversion
                -Wsign-conversion
                -Wnon-virtual-dtor
                -Wold-style-cast
                -Wnull-dereference)
        endif()
        if(REAL_WARNINGS_AS_ERRORS)
            list(APPEND warnings /WX)
        endif()
    else()
        message(FATAL_ERROR "Unsupported compiler: only MSVC and clang-cl are supported")
    endif()

    target_compile_options(${target} PRIVATE ${warnings})
endfunction()
