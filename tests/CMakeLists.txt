find_package(Catch2 3 CONFIG REQUIRED)
include(Catch)

add_executable(real_engine_tests
    version_tests.cpp)

target_link_libraries(real_engine_tests
    PRIVATE
        real::engine
        Catch2::Catch2WithMain)

target_compile_definitions(real_engine_tests
    PRIVATE
        REAL_EXPECTED_VERSION="${PROJECT_VERSION}")

real_set_warnings(real_engine_tests)

catch_discover_tests(real_engine_tests)
