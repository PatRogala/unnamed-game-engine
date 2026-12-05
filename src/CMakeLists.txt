add_library(real_engine STATIC
    assert.cpp
    language_standard.cpp
    version.cpp)

add_library(real::engine ALIAS real_engine)

target_include_directories(real_engine
    PUBLIC
        "${PROJECT_SOURCE_DIR}/include")

target_compile_features(real_engine PUBLIC cxx_std_23)

# PUBLIC because the assertion macros expand in the code that uses them. Every
# translation unit must see the same value: inline functions that assert would
# otherwise have different definitions in different translation units.
target_compile_definitions(real_engine
    PUBLIC
        REAL_ENABLE_ASSERTS=$<BOOL:${REAL_ENABLE_ASSERTS}>
    PRIVATE
        REAL_VERSION_STRING="${PROJECT_VERSION}")

real_set_warnings(real_engine)
