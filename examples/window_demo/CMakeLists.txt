# Opens a window and logs keyboard, mouse, and resize input. See README.md#running-the-demo.
add_executable(real_window_demo
    main.cpp)

target_link_libraries(real_window_demo
    PRIVATE
        real::engine)

real_set_warnings(real_window_demo)
