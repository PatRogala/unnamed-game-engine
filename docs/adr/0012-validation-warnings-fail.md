# ADR-0012: Validation warnings fail like errors

- Status: Accepted
- Date: 2026-12-06
- Supersedes: the "Validation errors end the program" decision of
  [ADR-0010](0010-graphics-device-initialization.md)

## Context

[ADR-0010](0010-graphics-device-initialization.md) made debug-layer messages of severity ERROR and
CORRUPTION fail an assertion and only logged warnings. Direct3D 12 and DXGI also use warnings for
real misuse, such as clearing a render target with a colour that differs from its optimized clear
value, or a resource in an unexpected state. A warning that only reaches the log gets scrolled past,
and at that point the renderer records just a clear, so it reports no warnings at all: the
stricter rule costs nothing now and gets harder to switch on with every command added.

## Decision

- **A Direct3D 12 or DXGI debug-layer message of severity WARNING, ERROR or CORRUPTION is a
  programmer error.** It is logged under the `render` category and then fails an assertion. INFO
  and MESSAGE are only logged.
- ADR-0010's rule for noise is kept: a message ID that proves to be noise is suppressed
  individually, with the reason next to it.

## Considered options

- **Keep failing on errors only.** Leaves real misuse that the debug layer reports as a warning
  to be found later, when it is harder to trace back.
- **Fail on warnings only in tests.** The sandbox and tests would then disagree about what a
  correct frame is.

## Consequences

- A new warning from a driver or Agility SDK update stops debug builds until the cause is fixed or
  the message is suppressed with a reason.
- GPU-based validation's messages follow the same rule; the `sandbox.gpu_validation` test runs the
  sandbox with it on.
