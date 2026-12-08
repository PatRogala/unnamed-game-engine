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

**Camera**:
The point of view a frame is rendered from: where it is and which way it faces in world space,
and how wide an angle it sees, and its exposure. It defines view space. The application says where
the camera is; the renderer decides how its view becomes clip space.
_Avoid_: Eye, viewpoint, viewer

**Exposure**:
How much of the scene's light a camera lets through, as a real camera's aperture, shutter and
sensitivity do. Light is in physical units, so a sunny scene and a dim room are both visible only
because each is seen at a different exposure. Given as one exposure value at ISO 100 (EV100):
a higher value lets less light through.
_Avoid_: Brightness, gain, gamma

**Transform**:
Where an object is placed in world space: how its local space is moved, rotated and scaled to
become world space.
_Avoid_: Model matrix, world matrix

### Platform and input

**Application**:
The program built on the engine. It owns the main loop, creates the platform and its window, and
alone decides when to stop.
_Avoid_: Game (it may not be one), app, client

**Platform**:
The engine's single, process-wide connection to the operating system's windowing and input. It
exists before any window is created and outlives every window.
_Avoid_: Context, system, runtime, app

**Frame**:
One pass of the main loop. Each frame begins by collecting everything the operating system
reported since the previous frame.
_Avoid_: Tick, update, step

**Frame time**:
The real time between the start of the previous frame and the start of this one. It is zero for
the first frame, and a stall, such as a debugger breakpoint, shows up in it unchanged.
_Avoid_: Delta time, dt, elapsed time, tick

**CPU time**:
The part of a frame's frame time the CPU spends on the frame's own work, leaving out the time it
waits for the GPU or the display. With vsync, frame time follows the display's refresh rate, but
CPU time still shows how much work the frame took.
_Avoid_: Frame time (which includes the waiting), CPU frame time, update time

**Key**:
A physical key, identified by its position on the keyboard rather than the character the
keyboard layout prints on it. The key above S is the same key on QWERTY and AZERTY layouts.
_Avoid_: Keycode, character, button (for keyboard keys)

**Held**:
A key or mouse button that is down at the start of the current frame.
_Avoid_: Down, pressed (for this meaning)

**Pressed**:
A key or mouse button that went down since the previous frame began. It is pressed for exactly
one frame, even if it is still held afterwards.
_Avoid_: Down, triggered, just pressed

**Released**:
A key or mouse button that went up since the previous frame began. Like pressed, it lasts
exactly one frame. A key tapped quickly enough to go down and up between two frames is both
pressed and released in the next frame, without being held.
_Avoid_: Up, just released

**Quit request**:
A request from the user or the operating system to end the application, such as closing the
window. The platform reports it; the application decides whether to stop.
_Avoid_: Close event, exit

### Rendering

**Renderer**:
The owner of all GPU work for one window: it turns each frame the engine describes into an
image on that window. There is one per window.
_Avoid_: Graphics device, RHI, backend, render system

**Adapter**:
A GPU the renderer can run on, as the operating system lists it. The renderer uses the first
high-performance hardware adapter that supports everything the engine requires, and fails if
none does.
_Avoid_: GPU (when the listed device is meant), video card, physical device

**Window size**:
A window's size as the operating system lays it out, in the units mouse coordinates use. Used for
layout and mouse coordinates, never for rendering. Whether it differs from pixel size depends on
the operating system: on Windows they are the same, and the display scale says how much to
enlarge content instead.
_Avoid_: Resolution, screen size

**Pixel size**:
The number of pixels a window actually has. On some operating systems, such as macOS, it is
larger than the window size on a scaled display. The renderer only ever works in pixel size.
_Avoid_: Resolution (on its own), framebuffer size, drawable size

**Display scale**:
How much the operating system asks content to be enlarged in a window to look the right physical
size, such as 2.0 at 200 % scaling. It can change when the window moves to another display. The
tool UI is enlarged by it.
_Avoid_: DPI (a related but different number), content scale, zoom

**Swap chain**:
The set of images the renderer draws into and the operating system shows in a window, taking
turns. There is one per renderer, and its images always have the window's pixel size.
_Avoid_: Surface, framebuffer, presentation path

**Back buffer**:
One image of the swap chain: the one the renderer draws the current frame into, while another
image is on the display.
_Avoid_: Framebuffer, render target (which can be any image the GPU draws into)

**Clear colour**:
The colour every pixel of the back buffer gets at the start of a frame, before anything is drawn.
It is always given as a linear colour, never sRGB-encoded.
_Avoid_: Background colour, fill colour

**Present**:
To hand a finished back buffer to the operating system to show on the window, at the display's
next refresh.
_Avoid_: Flip, swap, display

**Vsync**:
Presenting in step with the display: each frame is handed to the display at its next refresh, and
once the swap chain is full the renderer waits for one, so frames run no faster than the display
refreshes. With vsync off, the renderer presents as soon as a frame is finished and the display
shows the newest finished frame at each refresh; the frames in between are never shown, and the
image does not tear.
_Avoid_: Frame cap, frame limiter, sync interval (Direct3D's parameter)

**Front face**:
The side of a triangle from which its three corners appear in counterclockwise order. Unless its
material is double-sided, only front faces are drawn; a triangle seen from behind is not drawn at
all.
_Avoid_: Front side, visible side, outward side

**Double-sided**:
A material whose triangles are drawn from behind as well as from the front. Seen from behind, a
surface is lit as if it faced the other way, so a leaf is lit on whichever side faces the viewer.
_Avoid_: Two-sided, no culling, backface

**Mesh**:
Triangles in their own local space that the renderer keeps on the GPU across frames, from when the
application creates it until the application lets it go. Every corner of every mesh carries the
same data: a position, a normal and a texture coordinate.
_Avoid_: Geometry, model, vertex buffer

**Drawable**:
Something the application asks the renderer to draw in one frame: a mesh, the material it is drawn
with, and the transform that places it. The drawable lasts only for that frame; the mesh it names stays.
_Avoid_: Object, entity, instance, model

**Material**:
How a surface looks, in glTF's metallic-roughness terms: a base colour, how metallic the surface is
and how rough, each of which a texture may vary across the surface. A dielectric (metallic 0)
scatters its base colour diffusely and reflects a little light specularly, uncoloured; a metal
(metallic 1) reflects only specularly, in its base colour. Roughness spreads the specular
highlight from sharp (0) to wide (1). A material may also give off light of its own (emission, in
nits), and may darken the ambient light where little of the sky and ground reach (occlusion).
_Avoid_: Shader, surface, appearance

**Coverage**:
How much of a point a surface covers, from 0, none, to 1, all, given by its base colour's alpha.
Where a surface covers only part of a point, what lies behind it shows through the rest.
_Avoid_: Opacity, transparency (for the number), alpha (on its own)

**Cut-out**:
A material that is drawn only where its coverage reaches a threshold, and not at all elsewhere,
such as a leaf cut out of a rectangle. It hides what is behind it and casts shadows, exactly as
an opaque surface does, but only in the shape the threshold cuts.
_Avoid_: Alpha test (the technique), masked, stencil

**Transparent**:
A material whose coverage lets what lies behind it show through, such as tinted glass or a decal
that fades out. Its highlights and its emission fade with its coverage too. It is drawn over what
is behind it, never casts a shadow, and is drawn correctly only when transparent surfaces do not
cross one another.
_Avoid_: Translucent (which lets light through scattered), see-through, alpha-blended

**Texture**:
An image the GPU samples while drawing, together with smaller copies of it, each half the size of
the previous one, used where the surface is seen from far away. It holds either sRGB-encoded
colour, such as a base colour or emission, or linear numbers, such as metallic, roughness and
occlusion.
_Avoid_: Image (which is the decoded pixels before they reach the GPU), bitmap, map

**Model**:
Everything loaded from one model file: its meshes, the materials they use, and where each mesh is
placed relative to the others. A model is not drawn as one piece; each placed mesh becomes its own
drawable.
_Avoid_: Asset (which also covers images and other files), scene, prefab, object

**Directional light**:
Light that arrives from one direction everywhere in the scene, as sunlight does, with one colour
and strength. How brightly it lights a surface depends only on the angle between the surface and
that direction, not on where the surface is. Its strength is the illuminance it gives a surface
facing it, in lux.
_Avoid_: Sun, light (on its own), point light (which comes from one place)

**Shadow map**:
A depth image rendered from the directional light, recording how far the light gets before it
hits something. A point the camera sees is in shadow when the shadow map records something nearer
the light than the point. Only the directional light casts shadows; ambient light never does.
Transparent surfaces cast none.
_Avoid_: Shadow texture, depth map (which could be the camera's), light map (which is baked light)

**Cascade**:
One slice of the camera's view, between two distances from the camera, with a shadow map of its
own. Nearer cascades cover less of the scene with the same number of texels, so shadows close to
the camera are sharper than far ones.
_Avoid_: Split (which is the distance between two cascades), level, LOD

**Shadow distance**:
How far in front of the camera shadows reach, measured along its line of sight. Beyond it,
everything is lit as if nothing blocked the directional light.
_Avoid_: Shadow range, far plane (which belongs to the camera)

**Shadow acne**:
Stripes of false shadow on a lit surface, where the surface shadows itself because the shadow map
cannot store its depth precisely enough. It is avoided by comparing a point with the shadow map as
if it were slightly nearer the light than it is.
_Avoid_: Self-shadowing (which can be correct), z-fighting (which is between two surfaces)

**Ambient light**:
Light that arrives from every direction at once, standing in for the light the sky and the ground
scatter back into the scene. It has a sky colour for surfaces facing up and a ground colour for
surfaces facing down, each a luminance in nits (cd/m²). It lights a frame that has no
environment; a frame with one is lit by the environment instead.
_Avoid_: Ambient colour, environment light (which is an image of the surroundings), skylight

**Environment**:
An image of everything around the scene, as if infinitely far away, that lights the scene from
every direction and is seen behind it where nothing else is drawn. Rough surfaces see it blurred,
smooth ones reflect it sharply. Like ambient light, it is never shadowed.
_Avoid_: Skybox (which is only the background), HDRI or panorama (which is the file it is made
from), environment map, IBL, reflection probe (which is local to a place in the scene)

**Tone mapping**:
Turning the exposed scene, whose colours may be far brighter than a display can show, into
colours the display can show, compressing highlights instead of clipping them.
_Avoid_: Colour grading (which changes the look on purpose), gamma correction, post-processing

**Frame capture**:
A copy of a back buffer's pixels, exactly as they are handed to the display, taken just before the
frame is presented. Used to check what the renderer actually produced.
_Avoid_: Screenshot (which suggests the whole screen or the window's decorations), readback (the
GPU mechanism, not the result)

**GPU capture**:
A recording of all the GPU work in one frame, made by an external graphics debugger such as
RenderDoc, that can be replayed and inspected call by call: every command, pipeline state and
resource the frame used. Unlike a frame capture, it records how the image was made, not just the
image.
_Avoid_: Frame capture (which is only the pixels), trace, RenderDoc capture

**Device loss**:
The GPU or its driver stops accepting the renderer's work, for example after a driver crash, a
driver update, or a fault in the renderer's own commands. Nothing the renderer made survives it.
_Avoid_: Device removal (Direct3D's term), GPU crash, TDR

**Frame in flight**:
A frame the CPU has finished recording that the GPU may still be executing. The number of frames
in flight limits how far the CPU can run ahead of the GPU.
_Avoid_: Buffered frame, queued frame

**GPU time**:
How long the GPU spends executing one frame's work, from its first command to its last, tool UI
included. It is known only once the GPU has finished that frame, so it arrives a frame or two
after the CPU recorded it.
_Avoid_: GPU frame time, render time, draw time

### Scenes

**Scene**:
Everything placed in one world: a list of scene objects, without any parent and child between
them, and the lighting they are seen in: the directional light, the ambient light, the environment
and the exposure that suits them. Where the camera stands is not part of it.
_Avoid_: Level, map, world (which is the space), scene graph (it has no hierarchy)

**Scene object**:
One model placed in a scene: which model file it shows, the transform that places it, and a name.
It keeps an identity of its own that no other object in the scene ever gets, even after it is
deleted. Several scene objects may show the same model; each becomes its own drawables every frame.
_Avoid_: Entity, actor, node, instance, game object, drawable (which lasts one frame)

**Scene file**:
A scene written to disk, so that it opens again as it was saved: its objects with their identities,
and its lighting. It names each object's model file rather than containing it. A model file it names
that cannot be loaded leaves that object in the scene, undrawn, rather than losing it.
_Avoid_: Level file, project, save game, map

**Unsaved changes**:
Edits to the scene since it was last saved or opened, which closing it would lose. Moving the camera
or changing the selection is not one.
_Avoid_: Dirty flag (how it is tracked), modified

### Tools

**Editor**:
The application for building scenes: adding models, placing them and changing them, with the tool
UI. Unlike the sandbox, it shows only the scene it is editing.
_Avoid_: Sandbox (the renderer's test bench), level editor, tool (on its own)

**Selection**:
The one scene object the editor's edits apply to, or none. It is chosen by clicking the object in
the window or in the outliner, and it is drawn with an outline.
_Avoid_: Focus, active object, highlight (which is how it looks)

**Picking**:
Finding which scene object is drawn under a point of the window, exactly as drawn: clicking
through the hole in a cut-out picks what is behind it. It answers a frame or two after the click.
_Avoid_: Hit testing, ray casting (a different technique), selection (which is the result)

**Gizmo**:
Handles drawn over the selection that move, rotate or scale it when dragged, along its own axes or
the world's. While a gizmo drag runs it owns the mouse, as a camera drag does, and the two never
run at once.
_Avoid_: Manipulator, handle (which is one part of it), widget

**Outliner**:
The panel listing every scene object by name, where one can be selected.
_Avoid_: Hierarchy (there is none), scene tree, object list

**Inspector**:
The panel showing the selection's name and transform as numbers that can be edited.
_Avoid_: Properties, details panel

**Tool UI**:
The windows and controls the engine shows to the people building with it, to inspect and change
what is running. It is never part of what a player of the game sees.
_Avoid_: Debug UI, editor UI, GUI, HUD (which is in-game UI)

**Panel**:
One window of the tool UI, with its own title, showing one area of the engine, such as the camera.
_Avoid_: Window (kept for the operating-system window), widget, view

**Stats overlay**:
A small piece of tool UI fixed in a corner of the window, without a title, showing how fast frames
run: frames per second, frame time, CPU time and GPU time, and whether vsync is off. Unlike a
panel, it cannot be moved, docked or clicked.
_Avoid_: Panel (which has a title and can be clicked), HUD, FPS counter, debug text

**Fly camera**:
A way of steering the camera through world space while the right mouse button is held: the mouse
turns it, keys move it along its own axes. The camera never rolls, and it cannot look past
straight up or straight down.
_Avoid_: Free camera, noclip, FPS camera

**Pivot**:
The point in world space the camera orbits around. It lies straight ahead of the camera, at a
distance the camera keeps, so it moves with the camera when the camera flies or pans.
_Avoid_: Focus point, target, look-at point, orbit centre

**Orbit**:
Turning the camera around the pivot while the left mouse button, pressed with Alt held, stays
held: the mouse turns it, the pivot stays where it is, and the camera stays the same distance from
it, still looking at it. Like the fly camera, it never rolls and cannot look past straight up or
straight down.
_Avoid_: Tumble, arcball, rotate (on its own)

**Pan**:
Sliding the camera along its own right and up axes while the middle button stays held, without
turning it: the scene follows the cursor, so a point at the pivot's distance stays under it. The
pivot moves with the camera.
_Avoid_: Truck, track, strafe, scroll

**Dolly**:
Moving the camera straight towards or away from the pivot with the mouse wheel, while the pivot
stays where it is. Each notch changes the distance to the pivot by the same proportion, and the
camera stops at a minimum distance instead of passing through the pivot.
_Avoid_: Zoom (which changes the field of view), scroll

**Camera drag**:
A fly, an orbit or a pan in progress, from the button press that starts it until that button is
released. Only one runs at a time, and while it runs it owns the mouse and the keyboard: the tool
UI and the application's shortcuts get neither.
_Avoid_: Navigation mode, camera mode, steering (on its own)

**Mouse capture**:
While it lasts, the cursor is hidden and held still, and the mouse reports only how far it moved.
When it ends, the cursor reappears where it was when capture began.
_Avoid_: Mouse lock, relative mode, grab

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
