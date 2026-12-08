# C++ conventions

Engine-wide conventions for types and interfaces. They deliberately add no custom type framework:
the standard library already provides what the engine needs, so these rules mostly say which
standard facility to use where.

Formatting and naming are enforced by `.clang-format` and `.clang-tidy`; the rules below are
enforced by those checks where possible and by code review otherwise.

## Numeric types

- Use the standard types directly: `std::int32_t`, `std::uint64_t`, etc. from `<cstdint>`, and
  `float` / `double`. The engine defines no aliases such as `u32` or `f32`.
- Fixed-width types are required where the exact layout matters: GPU-visible data, file formats,
  and anything hashed or serialized. Elsewhere, plain `int` and `float` are fine.
- Container sizes and indices use `std::size_t`, matching the standard library. Use signed types
  only for values that can genuinely be negative, such as offsets and deltas.

## Errors

See [ADR-0001](adr/0001-std-expected-for-recoverable-errors.md) and
[ADR-0004](adr/0004-subsystem-error-enums.md).

- **Recoverable failures** (missing file, unsupported format, device unavailable) are returned as
  `std::expected<T, E>`, where `E` is the subsystem's own error type.
- Each subsystem declares `enum class Error` in its namespace, with
  `[[nodiscard]] std::string_view toString(Error) noexcept` next to it. It becomes a struct with
  a code and detail only when a caller needs detail the enum cannot carry.
- A subsystem returns only its own error type. When a call into another subsystem fails, map
  that error to one of your own instead of passing it on. Hold the other subsystem's error inside
  yours only when a caller needs that cause, and say why next to the type.
- The pattern, from `real/io/file.hpp`, and a caller in another subsystem:

  ```cpp
  [[nodiscard]] std::expected<std::vector<std::byte>, io::Error>
  readFile(const std::filesystem::path& path);

  std::expected<Shader, asset::Error> loadShader(const std::filesystem::path& path) {
      return io::readFile(path)
          .transform_error([](io::Error error) {
              return error == io::Error::NotFound ? asset::Error::SourceMissing
                                                  : asset::Error::SourceUnreadable;
          })
          .and_then(parseShader);
  }
  ```
- **Programmer errors** (broken preconditions, violated invariants) are not reported as errors;
  they are caught with `REAL_ASSERT(condition)` or `REAL_ASSERT(condition, "message")` from
  `real/assert.hpp`, and code that must never run is marked `REAL_UNREACHABLE()`. See
  [ADR-0002](adr/0002-own-assertion-macro.md). Do not use `assert` from `<cassert>`.
- A failed assertion always ends the program. Never use an assertion to handle a recoverable
  failure, and never write code that relies on an assertion's condition having run: with
  `REAL_ENABLE_ASSERTS` off, the condition is not evaluated.
- Engine APIs do not deliberately let exceptions escape. Where a standard library call has a
  non-throwing overload (for example the `std::error_code` overloads in `std::filesystem`), use it
  and convert the failure to `std::expected`.
- Where a library reports a recoverable failure only by throwing (a parser on malformed input,
  for example), catch that specific exception type at the call site and convert it to
  `std::expected` there. Never write `catch (...)`, and never let such an exception travel past
  the call that threw it.
- `std::bad_alloc` and other unexpected exceptions are treated as fatal and are not caught.
  Exception support is not disabled, because the standard library and third-party code rely on it.

## Logging

See [ADR-0003](adr/0003-spdlog-for-logging.md).

- Log with `REAL_LOG_TRACE`, `REAL_LOG_DEBUG`, `REAL_LOG_INFO`, `REAL_LOG_WARN`, `REAL_LOG_ERROR`,
  or `REAL_LOG_CRITICAL` from `real/log.hpp`. Do not call spdlog directly or use spdlog's global
  registry or default logger.
- Every message names a log category from `real::log::Category`. When a new subsystem logs, add a
  category for it (the enum in `real/log.hpp` and its name in `src/log.cpp`) rather than borrowing
  another subsystem's. The one category that is not a subsystem is `Application`, for the
  application built on the engine.
- Logging is not error handling. A recoverable failure is still returned as `std::expected`; the
  caller decides whether it is worth logging. A programmer error is still an assertion.
- A log call evaluates its arguments even when its level is filtered out, so keep expensive work
  out of trace and debug messages in hot code.

## Math

See [ADR-0005](adr/0005-glm-for-math.md).

- Vectors, matrices, and quaternions are GLM's types, spelled directly: `glm::vec3`,
  `glm::mat4`, `glm::quat`. The engine defines no aliases for them.
- Use only GLM's stable headers (`glm/*.hpp`, `glm/ext/*`, `glm/gtc/*`). `GLM_ENABLE_EXPERIMENTAL`
  is not defined, so `glm/gtx/*` does not compile.
- Vector components are `x`, `y`, `z`, `w`, also for colors: `GLM_FORCE_XYZW_ONLY` removes the
  `rgba` and `stpq` names.
- GLM's configuration macros (`GLM_FORCE_*`) are set only as compile definitions of the
  `real_glm` CMake target, never with `#define` in a header, so every translation unit sees the
  same values. Project targets that use GLM link `real_glm` (directly, or through `real::engine`
  or `real::scene`), not `glm::glm`.
- Coordinate system, units, angles, matrix layout, and projection depth follow
  [`math-conventions.md`](math-conventions.md): right-handed, +Y up, −Z forward, metres,
  radians, column vectors, NDC depth [0, 1], reversed-Z for the camera. Call GLM's unsuffixed projection and view
  functions (`glm::perspective`, `glm::lookAt`), not the `RH_ZO`-style variants.

## Time

- Durations and points in time are `std::chrono` types, which carry their unit in the type.
  Durations measured by the engine, such as frame time, are `std::chrono::nanoseconds`.
- Real time is read from `std::chrono::steady_clock`, which never goes backwards. Use
  `system_clock` only for calendar time, such as timestamps shown to people.
- Convert to `float` or `double` seconds only where a calculation needs it, not in an interface.
- Code that applies rules to time, such as `real::FrameClock`, takes the current time as an
  argument instead of reading the clock, so tests can pass in made-up time points.

## Function annotations

- `[[nodiscard]]` on functions whose result is a bug to ignore, which includes every function
  returning `std::expected`.
- `noexcept` on destructors, move operations, and functions that genuinely cannot fail. It is not
  a default: an exception leaving a `noexcept` function terminates the program.

## Text and paths

- Text is UTF-8 in `std::string` and `std::string_view`. Do not use `char8_t` or
  `std::u8string`; most libraries do not accept them. The build compiles with `/utf-8`.
- Filesystem paths are `std::filesystem::path`.
- Wide strings appear only at the Win32 call sites that require them.

## Ownership and borrowing

| In a signature       | Meaning                                             |
|----------------------|-----------------------------------------------------|
| `std::unique_ptr<T>` | Sole ownership.                                     |
| `std::shared_ptr<T>` | Shared ownership, only when it is genuinely shared. |
| `T&` / `const T&`    | Borrowed, never null.                               |
| `T*` / `const T*`    | Borrowed, may be null. Never owning.                |
| `std::span<T>`       | Borrowed contiguous range.                          |
| `std::string_view`   | Borrowed text.                                      |

No raw owning pointers, `gsl::not_null`, or custom smart pointers.

COM interfaces (Direct3D 12, DXGI, DXC) are owned by `Microsoft::WRL::ComPtr<T>` from
`<wrl/client.h>`, inside the `render` subsystem only; see
[ADR-0007](adr/0007-direct3d-12-on-windows.md). Never call `AddRef` or `Release` by hand.

## Files and namespaces

- Public headers live in `include/real/`, implementation in `src/`, mirroring the header path.
- File names are `snake_case.hpp` / `snake_case.cpp`.
- Namespaces match directories: `include/real/platform/window.hpp` declares
  `real::platform::Window`. Code at the top level of `include/real/` is in `real`.
- Implementation details that must appear in headers go in a nested `detail` namespace.

## IDs

- An ID that names one thing among many, such as a scene object's `real::scene::ObjectId`, is a
  scoped enum over a fixed-width integer: `enum class ObjectId : std::uint32_t {};`. It does not
  mix with plain integers or other IDs without a cast, and it compares and hashes as its number
  does, so no wrapper class is needed. The value 0 means none, and has a `k` constant of its own.

## Not yet decided

These are left for the work that needs them:

- CPU-to-GPU data layout: with the first rendering code (see
  [`math-conventions.md`](math-conventions.md#graphics-api-conventions)).
- Resource handles: when a resource system needs them.
