# The application for building scenes. See README.md#running-the-editor.
add_executable(real_editor
    main.cpp)

target_link_libraries(real_editor
    PRIVATE
        real::engine)

real_use_agility_sdk(real_editor)

real_set_warnings(real_editor)

# The editor finds its environments' panoramas in an assets folder next to the executable, so that
# it does not depend on the working directory it is started from. Copied after every build, so that
# a changed asset reaches it without reconfiguring.
add_custom_command(TARGET real_editor POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_directory_if_different
        "${PROJECT_SOURCE_DIR}/assets"
        "$<TARGET_FILE_DIR:real_editor>/assets"
    COMMENT "Copying assets next to real_editor"
    VERBATIM)
