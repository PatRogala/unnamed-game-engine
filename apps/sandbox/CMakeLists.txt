# The application the engine is developed against. See README.md#running-the-sandbox.
add_executable(real_sandbox
    main.cpp)

target_link_libraries(real_sandbox
    PRIVATE
        real::engine)

real_set_warnings(real_sandbox)
