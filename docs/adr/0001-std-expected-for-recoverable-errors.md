# ADR-0001: `std::expected` for recoverable errors

- Status: Accepted, amended by [ADR-0004](0004-subsystem-error-enums.md) (error type)
- Date: 2026-12-05

## Context

The engine needs one way for functions to report failures a caller can handle, such as a missing
file or an unsupported format. Once many APIs exist, changing the style means touching every
caller, so it is decided before the first fallible API is written.

The options considered:

1. **Exceptions.** Built into the language and used by the standard library, but failure paths are
   invisible in signatures, and many game engines avoid them in frame-time code.
2. **`std::expected<T, E>` (C++23).** The failure is part of the return type, the caller must deal
   with it to get the value, and no allocation or unwinding is involved.
3. **`bool` or an error code plus an out-parameter.** Works everywhere, but the result is easy to
   ignore and the value can be left half-initialized.

## Decision

Recoverable failures are returned as `std::expected<T, E>`, and such functions are
`[[nodiscard]]`.

- Programmer errors (broken preconditions and invariants) are assertions, not `std::expected`
  errors.
- Exceptions are not used for engine control flow, and engine APIs do not deliberately let them
  escape. Non-throwing standard library overloads are preferred and their failures converted.
  `std::bad_alloc` and other unexpected exceptions are fatal.
- Exception support stays enabled, because the standard library and third-party code rely on it.
- The error type `E` is **not** defined yet. It is chosen together with the first fallible API,
  most likely a per-module `enum class`, with a shared engine-wide type introduced only once
  errors need to cross module boundaries. Designing it earlier would mean guessing at needs no
  code has yet.

## Consequences

- Fallible APIs show their failure mode in their signature.
- Callers that only propagate an error write a little more code than with exceptions;
  `std::expected`'s monadic operations (`and_then`, `transform`, `or_else`) keep this manageable.
- Constructors cannot return `std::expected`; types whose construction can fail need a factory
  function that returns `std::expected<T, E>`.
