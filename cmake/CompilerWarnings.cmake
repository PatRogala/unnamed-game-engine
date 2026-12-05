# Applies the project's warning policy to a target.
# MSVC and clang-cl share the MSVC-style command line; each also gets a short list
# of extra warnings that its /W4 leaves out but that catch real bugs.
# CompilerSetup.cmake has already rejected any other compiler.
#
# Third-party headers stay quiet without anything here: CMake passes include
# directories of imported targets (vcpkg packages) as external/system includes
# (/external:I with /external:W0 on MSVC, -imsvc on clang-cl). Third-party code
# added as source (FetchContent, add_subdirectory) must be declared SYSTEM to get
# the same treatment.
function(real_set_warnings target)
    set(warnings /W4 /permissive-)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
        # Off-by-default warnings, enabled at level 1 so /W4 reports them:
        #   C4062 enumerator not handled in a switch without default
        #   C4242 narrowing conversion, possible loss of data
        #   C4254 narrowing conversion of a bit-field
        #   C4263 member function does not override the base virtual it hides
        #   C4265 class has virtual functions but a non-virtual destructor
        #   C4296 comparison is always true or always false
        #   C4826 sign-extending pointer conversion
        list(APPEND warnings
            /w14062
            /w14242
            /w14254
            /w14263
            /w14265
            /w14296
            /w14826)
    else()
        list(APPEND warnings
            -Wshadow
            -Wconversion
            -Wsign-conversion
            -Wdouble-promotion
            -Wnon-virtual-dtor
            -Woverloaded-virtual
            -Wold-style-cast
            -Wcast-qual
            -Wnull-dereference
            -Wimplicit-fallthrough
            -Wextra-semi
            -Wformat=2)
    endif()

    target_compile_options(${target} PRIVATE ${warnings})

    # CMake's built-in property adds /WX and honours the standard escape hatch
    # `cmake --compile-no-warning-as-error`.
    set_target_properties(${target} PROPERTIES
        COMPILE_WARNING_AS_ERROR ${REAL_WARNINGS_AS_ERRORS})
endfunction()
