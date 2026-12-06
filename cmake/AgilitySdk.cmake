# Makes an executable load the Direct3D 12 Agility SDK runtime instead of the operating system's.
# Call it for every executable that creates a real::render::Renderer:
#
#   real_use_agility_sdk(my_app)
#
# It adds the exports the D3D12 loader looks for, which must be in the executable itself: in the
# static engine library nothing would reference them and the linker would drop them. It also
# copies the runtime's DLLs into a D3D12/ folder next to the executable, where those exports point.
# See docs/adr/0010-graphics-device-initialization.md.

find_package(directx-headers CONFIG REQUIRED)
find_package(directx12-agility CONFIG REQUIRED)

function(real_use_agility_sdk target)
    target_sources(${target}
        PRIVATE
            "${PROJECT_SOURCE_DIR}/src/render/agility_sdk_exports.cpp")

    target_link_libraries(${target}
        PRIVATE
            Microsoft::DirectX-Headers)

    # The debug layer DLL is copied in every configuration: builds with assertions enabled use it
    # whatever their optimization level.
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:${target}>/D3D12"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "$<TARGET_FILE:Microsoft::DirectX12-Core>"
            "$<TARGET_FILE:Microsoft::DirectX12-Layers>"
            "$<TARGET_FILE_DIR:${target}>/D3D12"
        VERBATIM)
endfunction()
