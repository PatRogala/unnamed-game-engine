# The application the engine is developed against. See README.md#running-the-sandbox.
add_executable(real_sandbox
    main.cpp)

target_link_libraries(real_sandbox
    PRIVATE
        real::engine)

real_use_agility_sdk(real_sandbox)

real_set_warnings(real_sandbox)

# The sandbox finds its default model in an assets folder next to the executable, so that it does
# not depend on the working directory it is started from. Copied after every build, so that a
# changed asset reaches it without reconfiguring.
add_custom_command(TARGET real_sandbox POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_directory_if_different
        "${PROJECT_SOURCE_DIR}/assets"
        "$<TARGET_FILE_DIR:real_sandbox>/assets"
    COMMENT "Copying assets next to real_sandbox"
    VERBATIM)
