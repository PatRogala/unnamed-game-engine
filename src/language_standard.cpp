// Fails the build if the engine is not compiled as exactly C++23.
// A higher value means a preview mode such as MSVC's /std:c++latest leaked in;
// a lower one usually means MSVC is missing /Zc:__cplusplus.
static_assert(__cplusplus == 202302L,
              "real_engine must be compiled as C++23 (expected __cplusplus == 202302L); "
              "check the /std flag and /Zc:__cplusplus");
