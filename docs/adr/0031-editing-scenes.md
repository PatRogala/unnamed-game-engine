# ADR-0031: Editing scenes

- Status: Accepted
- Date: 2026-12-08

## Context

The renderer draws lit, shadowed, environment-lit, cut-out and transparent glTF models, but there
is nothing to place them in. The sandbox builds its test scene in code, shows at most one model
given on the command line, and its `main.cpp` has grown to about 1,600 lines of panels, camera
steering and test geometry. Every milestone since "See a real model" has left "a scene graph or
entities, an `apps/editor`, a file dialog" for later. Point lights, physics and gameplay would each
need somewhere to put things, so the scene comes first.

The terms **scene**, **scene object**, **editor**, **selection**, **picking**, **gizmo**,
**outliner** and **inspector** are defined in `CONTEXT.md`.

## Decision

- **A new `real::scene` subsystem** holds `Scene`, `SceneObject` and `ObjectId`, as data only. It
  depends on neither `render` nor `editor`, so it is tested without a GPU, and a game can later run
  the same scene without the tool UI.
- **A scene is a flat list of scene objects,** with no parent and child. A scene object is a model
  file path, a name and a transform. The directional light, environment and ambient light stay
  settings of the frame, not objects.
- **No ECS yet.** Every object has the same shape, so components would split one struct in two.
  EnTT is reconsidered when objects start to differ, such as lights or physics bodies.
- **`ObjectId` is a stable 32-bit number,** increasing, never reused within a scene, with 0
  meaning none. Picking, the outliner and the inspector refer to objects by it, so deleting one
  never changes another's identity.
- **The model's file path is its identity.** The editor keeps a model cache, keyed by path, that
  owns each loaded `asset::Model` and its GPU meshes and textures; objects showing the same file
  share them. The editor turns the scene into drawables every frame. Unused models stay cached.
- **A new `apps/editor`** edits scenes. The sandbox stays the renderer's test bench. What both need
  (camera steering, the stats overlay, the lighting and environment panels) moves into
  `real::editor` first. The editor starts with an empty scene, the default sun and an environment;
  each model path on the command line becomes one object at the origin, and the camera frames
  the scene.
- **Picking on the GPU:** on the frame after a click, the renderer also draws every drawable's
  object ID into an integer target and reads back the pixel under the cursor. It is exact for any
  shape, cut-out holes included, and answers a frame or two later.
- **The selection is outlined:** the renderer draws drawables marked as selected into a mask and
  draws an edge around it after tone mapping. This is separate from picking, so no ID target is
  drawn on frames without a click.
- **The gizmo is ImGuizmo.** W, E and R choose move, rotate and scale; a toggle chooses local or
  world axes; Ctrl snaps to 0.25 m, 15° and 0.1. ImGuizmo is given its own ordinary projection
  (same field of view and aspect, finite near and far, not reversed-Z), which places the gizmo on
  screen exactly where the camera's reversed-Z projection would. A gizmo drag owns the mouse as a
  camera drag does ([ADR-0018](0018-input-ownership-between-tool-ui-and-fly-camera.md)).
- **Models are added through SDL3's file dialog,** wrapped by `platform`. A model that fails to
  load is logged and shown in a message the user dismisses; no object is added.
- **Editing actions:** select by clicking or in the outliner, move, rotate and scale with the
  gizmo, edit the transform as numbers in the inspector, rename, delete, duplicate, and frame the
  selection. One object is selected at a time.

## Considered options

- **EnTT from the start.** The engine's likely ECS, but with one kind of object it adds a
  dependency and indirection for no behaviour. Cheap to adopt once objects differ.
- **A parent and child hierarchy, as in glTF.** Needed eventually, but it brings relative
  transforms, reparenting and world-or-local edits in the gizmo, and nothing needs it yet.
- **The scene in `real::editor`.** Simpler now, but a game runs scenes without an editor.
- **Objects holding GPU handles.** Ties the scene to `render` and leaves nothing to save; the path
  will be written as-is when scenes are saved.
- **Growing the sandbox into the editor.** Keeps one app, but mixes the renderer's test geometry
  and material panels into the scene editor.
- **Picking by a CPU ray cast.** Needs CPU copies of every mesh's triangles; worth it once physics
  needs ray casts anyway. Picking by bounds alone picks empty space around large meshes.
- **Drawing the ID target every frame and outlining from it.** One pass serves both, but costs a
  pass on every frame to save one on frames with a click.
- **Writing our own gizmo.** A solved problem; ImGuizmo already draws through Dear ImGui.
- **An asset browser panel.** Useful once there is a project folder to browse; there is none.
- **Saving and loading in this milestone.** The scene's shape changes while editing is built;
  a file format fixed now would be migrated at once.

## Consequences

- `vcpkg.json` gains `imguizmo`.
- `render::Drawable` gains an object ID and a selected flag; the renderer gains an ID target, a
  readback of one pixel, a selection mask and an outline pass.
- `platform` gains an open-file dialog, which answers later, through a callback.
- The sandbox's `main.cpp` shrinks as its shared pieces move to `real::editor`.
- Saving and loading, undo and redo, a hierarchy, an ECS, multi-selection, an asset browser,
  lights as scene objects and evicting unused models are left for later.
