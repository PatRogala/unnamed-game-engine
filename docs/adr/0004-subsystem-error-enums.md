# ADR-0004: Per-subsystem error enums, translated at subsystem boundaries

- Status: Accepted
- Date: 2026-12-05

## Context

[ADR-0001](0001-std-expected-for-recoverable-errors.md) chose `std::expected<T, E>` for
recoverable failures but left the error type `E` open until the first fallible API. That API is
`real::io::readFile`. Deciding `E` also decides how a failure travels when one subsystem calls
another, for example a future asset loader calling `readFile`. Once many APIs exist, changing
either is expensive.

Options for the shape of `E`:

1. **A plain `enum class` per subsystem.** Cheap to copy, easy to `switch` on, no allocation, but
   it carries no detail such as the operating system's exact error.
2. **A struct per subsystem**, holding an enum code plus detail. More to write and copy; worth it
   only when a caller needs the detail.
3. **`std::error_code` with a custom `std::error_category` per subsystem.** The standard's
   mechanism, but every subsystem's errors share one C++ type, so a signature no longer says
   which failures can occur.

Options for crossing a subsystem boundary:

1. **Translate.** A subsystem returns only its own error type; when a lower subsystem's call
   fails, it maps that error to one of its own.
2. **Wrap.** The higher error type holds the lower one, for example in a `std::variant`. Nothing
   is lost, but the higher subsystem's public API now depends on the lower one's error type.
3. **One engine-wide error type.** Simple to propagate, but it becomes a list every subsystem
   edits, and most of its values mean nothing to most callers.

## Decision

- Each subsystem has its own error type, starting as a plain `enum class Error` in its namespace,
  for example `real::io::Error`. It becomes a struct with a code and detail only when a real
  caller needs detail the enum cannot carry.
- Each error type has `[[nodiscard]] std::string_view toString(Error) noexcept` for log messages.
- A subsystem returns only its own error type. Errors are translated at subsystem boundaries.
  Wrapping the lower error is allowed only where a caller needs the lower-level cause, and the
  reason is stated next to the type.
- A third-party or standard library API that throws for a recoverable condition is called inside
  a `try` that catches that specific exception type at the call site and converts it to
  `std::expected`. `catch (...)` is not used. A non-throwing overload is still preferred.

## Consequences

- A signature says exactly which failures a caller can see, in that subsystem's terms.
- Subsystem dependencies stay one-way: a higher subsystem's errors do not mention a lower one's.
- Translating loses detail. Debugging a failure deep in a call chain may need logging at the
  point of translation, or moving that subsystem's error to a struct.
- Each new subsystem writes a small enum, a `toString`, and its mapping code.
