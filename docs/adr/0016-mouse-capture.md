# ADR-0016: Mouse capture

- Status: Accepted
- Date: 2026-12-06

## Context

The fly camera (#18) turns the camera with the mouse while the right button is held. If the cursor
kept moving it would stop at the window's edge, and so would the camera. **Mouse capture** (see
`CONTEXT.md`) hides the cursor and keeps reporting motion. SDL3 provides this as relative mouse
mode, but several of its defaults do not match the engine's definition:

- When relative mode ends, SDL puts the cursor where its own record of the mouse position says.
  That record drifts with the motion during capture.
- Relative motion is the mouse's raw motion. It ignores the pointer speed and acceleration the user
  chose, so it is in different units from the cursor's motion outside capture.
- When the window loses focus, SDL only pauses relative mode, and it resumes when focus returns.

## Decision

- **`Platform::beginMouseCapture()` and `Platform::endMouseCapture()` start and end it, and
  `InputState::isMouseCaptured()` tells whether it lasts.** The platform owns it because it
  changes what the input state reports. Beginning it can fail (`Error::MouseCaptureFailed`) on a
  video driver without relative mode, such as SDL's offscreen driver. Ending it cannot.
- **During capture, `mousePosition()` stays where the cursor was when capture began, and
  `mouseDelta()` keeps adding up the motion.** When capture ends, the platform warps SDL's
  position record to that spot before it turns relative mode off, as SDL's documentation advises.
  The cursor reappears where it disappeared.
- **`SDL_HINT_MOUSE_RELATIVE_SYSTEM_SCALE` is on.** SDL applies the operating system's pointer speed
  and acceleration to relative motion, so `mouseDelta()` stays in window size units. A
  sensitivity in radians per window size unit means the same thing with or without capture.
- **Losing focus ends capture.** `pollEvents()` ends it when the window loses focus or is
  destroyed, and puts the cursor back as `endMouseCapture()` does. The application sees
  `isMouseCaptured()` turn false and has to begin capture again. It never finds the mouse captured
  without having asked.

## Consequences

- Captured motion is accelerated like the cursor, not raw. A game that wants raw mouse input for
  aiming needs another option later, with its own units.
- If the window loses focus while the right button is held, the fly camera stops even though the
  button may still be held. The user presses it again to steer.
- Tests that need capture run on SDL's dummy video driver, which supports relative mode and, like
  the offscreen driver, needs no display.
