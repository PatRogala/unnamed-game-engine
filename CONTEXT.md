# Real Engine

A custom 3D game engine. This glossary fixes the meaning of terms the engine's code and docs use
in a specific sense.

## Language

### Errors

**Recoverable failure**:
A failure caused by something outside the program's control, such as a missing file or an
unavailable device, that a caller is expected to handle.
_Avoid_: Error (on its own), exception

**Programmer error**:
A bug in the calling or the called code, such as a broken precondition or a violated invariant.
It is never handled at runtime; it is fixed in the code.
_Avoid_: Logic error, fatal error

**Assertion**:
A check for a programmer error that runs only in builds with assertions enabled. A failed
assertion always ends the program; it is never ignored or recovered from.
_Avoid_: Check, verify, guard
