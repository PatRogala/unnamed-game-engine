# real-engine

A custom 3D game engine written in C++23. See `CLAUDE.md` for project conventions.

## Prerequisites

- Visual Studio 2022 or newer (or Build Tools) with the **Desktop development with C++**
  workload, including **C++ Clang tools for Windows** for the clang-cl presets.
  These provide MSVC, clang-cl, CMake (3.28+), and Ninja.
- Supported compilers (configure fails otherwise):
  - MSVC 19.52 or newer (Visual Studio 18).
  - clang-cl 22 or newer. The clang-cl shipped with Visual Studio is the tested one; a
    standalone LLVM install of the same or newer major version should work but is not tested.
- Target platform: Windows x64 only.
- [vcpkg](https://github.com/microsoft/vcpkg), with the `VCPKG_ROOT` environment variable
  pointing at it. Either a local clone or the copy bundled with Visual Studio works; note that
  the Visual Studio developer shell sets `VCPKG_ROOT` to its bundled copy.

The engine is compiled as exactly C++23 (`/std:c++23` on MSVC, `-std=c++23` on clang-cl).
`src/language_standard.cpp` fails the build if any other language mode is used.

## Dependencies

Third-party libraries are declared in `vcpkg.json` and installed automatically during configure
(vcpkg manifest mode) into `build/<preset>/vcpkg_installed/`, for the `x64-windows` triplet.

Versions are pinned by the manifest's `builtin-baseline`, a commit of the vcpkg registry, so
every machine installs the same versions regardless of which vcpkg instance it uses. To move to
newer versions, run `vcpkg x-update-baseline` in the repository root and commit the change.

Test-only dependencies (Catch2) live in the manifest's `tests` feature, which is installed only
when `REAL_BUILD_TESTS` is `ON`.

## Building

The compilers and Ninja are only on `PATH` inside a Visual Studio developer environment, so run
these commands from **Developer PowerShell for VS** (Start menu), or load it into an existing
PowerShell session:

```powershell
& "C:\Program Files\Microsoft Visual Studio\18\Community\Common7\Tools\Launch-VsDevShell.ps1" -Arch amd64 -HostArch amd64
```

Then configure, build, and test with a preset:

```powershell
cmake --preset msvc-debug
cmake --build --preset msvc-debug
ctest --preset msvc-debug
```

Available presets: `msvc-debug`, `msvc-release`, `clang-cl-debug`, `clang-cl-release`.
Build output goes to `build/<preset>/`.

### Options

| Option                    | Default | Effect                                                      |
|---------------------------|---------|-------------------------------------------------------------|
| `REAL_BUILD_TESTS`        | `ON`¹   | Build the Catch2 unit tests and install their dependencies. |
| `REAL_WARNINGS_AS_ERRORS` | `ON`¹   | Fail the build on compiler warnings in project targets.     |

¹ `OFF` when real-engine is added to another project with `add_subdirectory` or FetchContent.

Pass options at configure time, for example `cmake --preset msvc-debug -DREAL_WARNINGS_AS_ERRORS=OFF`.

### Compiler warnings

`cmake/CompilerWarnings.cmake` defines the warning policy; every project target opts in with
`real_set_warnings(<target>)`. Both compilers use `/W4 /permissive-` plus a short list of extra
warnings that catch real bugs (see the module for the list and reasons). Warnings are errors by
default. To get past one temporarily without changing options, configure with
`cmake --preset <preset> --compile-no-warning-as-error`.

Third-party headers do not produce warnings: include directories of vcpkg packages are passed as
external includes (`/external:I` with `/external:W0` on MSVC, `-imsvc` on clang-cl). Third-party
code added as source (FetchContent, `add_subdirectory`) must be declared `SYSTEM` to get the same
treatment.

## Layout

| Path        | Contents                                              |
|-------------|-------------------------------------------------------|
| `include/`  | Public engine headers, under `include/real/`.         |
| `src/`      | Engine implementation (`real_engine` static library). |
| `tests/`    | Catch2 unit tests.                                    |
| `cmake/`    | CMake helper modules (e.g. warning policy).           |
| `assets/`   | Runtime assets.                                       |
| `examples/` | Sample applications using the engine.                 |

## Code style

Formatting follows `.clang-format`; static analysis follows `.clang-tidy`. Both tools ship with
Visual Studio's Clang component:

```powershell
clang-format -i include/real/*.hpp src/*.cpp tests/*.cpp
clang-tidy -p build/clang-cl-debug src/*.cpp tests/*.cpp
```
