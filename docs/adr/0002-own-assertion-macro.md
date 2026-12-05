# ADR-0002: Own assertion macro instead of `<cassert>` or libassert

- Status: Accepted
- Date: 2026-12-05

## Context

ADR-0001 leaves programmer errors to assertions. `<cassert>` was the placeholder, but on Windows a
failed `assert` in a Debug build calls `abort()`, which opens a modal "Abort / Retry / Ignore"
dialog in the Debug CRT. That hangs unattended runs such as CI and `ctest`, and `assert` cannot be
enabled independently of `NDEBUG`, which third-party code also reads.

The options considered:

1. **`<cassert>`.** No code to write, but it has the problems above and cannot break into a
   debugger or carry a message.
2. **libassert.** Mature and MIT-licensed, with decomposed expressions (`a == b` prints both
   values) and stack traces. It pulls in cpptrace and is more than the engine needs today.
3. **A small engine macro.** About 30–40 lines that report the failure, break into an attached
   debugger, and end the process.

## Decision

The engine defines its own `REAL_ASSERT` and `REAL_UNREACHABLE`. The project prefers established
libraries, but the behavior needed here is small and stable, and a dependency would cost more than
the macro. A failed assertion is always fatal: it reports the failure, breaks into the debugger if
one is attached, and aborts without a dialog. There is no "ignore" and no replaceable handler.

Assertions are controlled by the engine's own `REAL_ENABLE_ASSERTS` switch, not by `NDEBUG`. A
disabled assertion does not evaluate its expression but still type-checks it. It is never turned
into `[[assume]]` or `std::unreachable()`, so a false condition in a build without assertions is a
missed check, not undefined behavior.

## Consequences

- Revisit libassert if value decomposition or stack traces become worth a dependency; the call
  sites can stay the same.
- `<cassert>` is no longer used in engine code.
- `REAL_ENABLE_ASSERTS` has one value for the whole project. Translation units compiled with
  different values would give inline functions that assert two different definitions (an ODR
  violation), so the setting is not overridden per file or per target.
