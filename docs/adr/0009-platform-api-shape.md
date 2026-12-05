# ADR-0009: Shape of the platform subsystem's API

- Status: Accepted
- Date: 2026-12-05

## Context

[ADR-0008](0008-sdl3-for-windowing-and-input.md) chose SDL3 for windowing and input and put it in
the `platform` subsystem. It did not say what `platform` shows its callers: SDL's own types, or
the engine's. Nor did it say how input reaches gameplay code, who owns SDL's process-wide setup,
or how many windows there can be. The first change that uses SDL has to settle all four.

## Decision

- **No SDL type or header appears in `platform`'s public headers**, and `real::engine` links SDL3
  `PRIVATE`. The one exception is a forward declaration of `SDL_Window`, which lets `Window` own
  its handle without including SDL. Callers need neither SDL's headers nor its library.
- **Keys are physical keys, in the engine's own `Key` enum, whose values are USB HID usage IDs.**
  SDL's scancodes use the same values, so translation is a cast, and `static_assert`s check that
  every named key agrees with SDL. Keys without a name still have a value and can be queried by
  casting it. Mouse buttons follow the same pattern with SDL's button numbers.
- **Input is read as state, window and lifecycle changes arrive as events.** Each frame,
  `Platform::pollEvents()` updates an `InputState` (held, pressed, and released keys and mouse
  buttons; mouse position and motion; wheel motion) and returns the other events as a list of
  `std::variant`. Keyboard and mouse events are not in that list until something, such as UI or
  text input, needs their exact order.
- **A `Platform` object owns SDL's process-wide setup and teardown.** Only one exists at a time,
  windows are created from it, and every window must be destroyed before it. Both rules are
  assertions, checked against SDL's own state.
- **There is one window at a time.** Events therefore carry no window identifier, and closing the
  window arrives as SDL's quit event, which becomes `QuitRequested`. The platform never ends the
  application itself.

The options considered for exposing SDL:

1. **Expose SDL's types directly** (`SDL_Event`, `SDL_Scancode`). No translation code, but every
   caller would depend on SDL, and ADR-0008's promise that replacing SDL touches only `platform`
   and the main loop would not hold.
2. **Own types, translated with a lookup table.** Hides SDL, but the table has to be maintained by
   hand and can silently drift.
3. **Own types whose values are a published standard SDL also follows.** Hides SDL, and the
   translation is a cast that the compiler checks. Chosen.

For input, events alone would make every caller rebuild "is this key down?" itself, and state
alone would lose window events, which are naturally one-off. Keeping `InputState` free of SDL also
makes the held, pressed, and released rules testable without a window.

## Consequences

- Supporting several windows later means adding window identifiers to events and routing close
  requests per window; the change stays inside `platform` and the main loop.
- A gamepad, text input, or a key that needs a name is added to the engine's own types, not
  passed through from SDL.
- `InputState`'s rules are covered by unit tests that need no window. The translation from SDL is
  covered by tests that run on SDL's offscreen video driver, which needs no display or GPU.
- A key that SDL reports as repeating while held is ignored; key repeat matters to text input,
  which is not part of this decision.
