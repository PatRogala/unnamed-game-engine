add_library(real_engine STATIC
    language_standard.cpp
    version.cpp)

add_library(real::engine ALIAS real_engine)

target_include_directories(real_engine
    PUBLIC
        "${PROJECT_SOURCE_DIR}/include")

target_compile_features(real_engine PUBLIC cxx_std_23)

target_compile_definitions(real_engine
    PRIVATE
        REAL_VERSION_STRING="${PROJECT_VERSION}")

real_set_warnings(real_engine)
