# Real Engine

A custom 3D game engine. This glossary fixes the meaning of terms the engine's code and docs use
in a specific sense.

## Language

### Structure

**Subsystem**:
A self-contained area of the engine with its own namespace and directory under `real`, such as
io or platform. A subsystem owns its error type and its log category.
_Avoid_: Module (it means something else in C++20), component, layer

### Errors

**Recoverable failure**:
A failure caused by something outside the program's control, such as a missing file or an
unavailable device, that a caller is expected to handle.
_Avoid_: Error (on its own), exception

**Programmer error**:
A bug in the calling or the called code, such as a broken precondition or a violated invariant.
It is never handled at runtime; it is fixed in the code.
_Avoid_: Logic error, fatal error

**Subsystem error**:
The kind of recoverable failure a subsystem reports to its callers, described in that
subsystem's own terms. When a failure passes from one subsystem up to another, the higher one
restates it in its own terms instead of passing the lower one's along.
_Avoid_: Error code, status

**Assertion**:
A check for a programmer error that runs only in builds with assertions enabled. A failed
assertion always ends the program; it is never ignored or recovered from. An assertion does not
go through logging.
_Avoid_: Check, verify, guard

### Spaces

**Local space**:
The coordinate system an object's own geometry is authored in, before the object is placed in
the scene.
_Avoid_: Model space, object space

**World space**:
The one coordinate system the whole scene shares. One unit is one metre.
_Avoid_: Global space, scene space

**View space**:
World space as seen from a camera: the camera sits at the origin and looks along its forward
axis.
_Avoid_: Camera space, eye space

**Clip space**:
The coordinates a projection produces, before the division by w. The graphics API clips
geometry against them.
_Avoid_: Projection space

**Normalized device coordinates (NDC)**:
Clip space after the division by w: the visible volume becomes a fixed box whose depth range
the engine chooses.
_Avoid_: Screen space (which means pixels)

### Rendering

**Renderer**:
The owner of all GPU work for one window: it turns each frame the engine describes into an
image on that window. There is one per window.
_Avoid_: Graphics device, RHI, backend, render system

**Window size**:
A window's size as the operating system lays it out, in logical units that DPI scaling
enlarges. Used for layout and mouse coordinates, never for rendering.
_Avoid_: Resolution, screen size

**Pixel size**:
The number of pixels a window actually has. On a scaled display it is larger than the window
size: a 1280×720 window at 200 % scaling is 2560×1440 pixels. The renderer only ever works in
pixel size.
_Avoid_: Resolution (on its own), framebuffer size, drawable size

**Frame in flight**:
A frame the CPU has finished recording that the GPU may still be executing. The number of frames
in flight limits how far the CPU can run ahead of the GPU.
_Avoid_: Buffered frame, queued frame

### Logging

**Log category**:
The engine subsystem a log message comes from, such as core or platform. The engine defines a
fixed list of categories; a category is added when a subsystem that logs is added.
_Avoid_: Channel, tag, logger (for the category itself)

**Log level**:
How severe a log message is: trace, debug, info, warn, error, or critical. Independent of the
log category.
_Avoid_: Priority, verbosity (for a single message)

**Log sink**:
A destination log messages are written to, such as the console or the debugger output.
_Avoid_: Appender, target, output
