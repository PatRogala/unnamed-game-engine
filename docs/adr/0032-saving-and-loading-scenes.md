# ADR-0032: Saving and loading scenes

- Status: Accepted
- Date: 2026-12-08

## Context

The editor builds a scene ([ADR-0031](0031-editing-scenes.md)) and loses it when it closes. The
scene's shape has settled: a flat list of objects, each a model file path, a name, a transform and
a stable ID. Saving is the first time the engine writes the user's work to disk, so the file format
is also the first one others will hand-edit, diff and keep in version control.

ADR-0031 kept the lighting out of the scene, as settings of the frame. A saved scene that reopens
under the default noon sun does not look as it was saved, so that changes here.

The terms **scene**, **scene file** and **unsaved changes** are defined in `CONTEXT.md`.

## Decision

- **Scene files are JSON,** named `*.scene.json`, read and written with **nlohmann/json**. It is
  used only inside `real::scene`'s implementation; no public header includes it. It reports
  malformed input by throwing `nlohmann::json::exception`, which `scene::load` catches and returns
  as a `scene::Error`, as `docs/conventions.md` allows.
- **The scene owns its lighting:** the directional light (elevation, azimuth, colour,
  illuminance), the ambient light's sky and ground, the environment and the exposure, as plain
  data in `real::scene`. The editor turns them into `render::FrameDesc` every frame. The camera's
  position is not saved; the exposure is, because the lighting presets set it with the light.
- **The environment is named by its panorama's file name,** with its yaw, whether it is shown, and
  its brightness. A name the editor does not offer gives no environment and a message.
- **Model paths are written relative to the scene file's folder,** with forward slashes, in UTF-8;
  a path on another drive stays absolute. Loading resolves them against that folder. The editor's
  model cache is keyed by the absolute, normalized path, so one file never loads twice.
- **IDs survive saving:** each object's ID and the scene's last ID are written, so an ID is never
  reused, across sessions included.
- **Every file has `"version": 1`.** A newer version, malformed JSON or a value of the wrong type
  refuses the whole file and leaves the open scene untouched. Migration code waits for version 2.
- **Saving is atomic:** written to a temporary file next to the target, then renamed over it, so a
  crash mid-save leaves the old file whole. `real::io` gains this.
- **A model that fails to load keeps its object:** it is not drawn, the outliner marks it, one
  message lists every file that failed, and saving writes the object back unchanged.
- **The editor's File menu:** New (Ctrl+N), Open (Ctrl+O), Save (Ctrl+S), Save As (Ctrl+Shift+S);
  Add model moves to Ctrl+I. Saving a scene never saved acts as Save As. `platform` gains a
  save-file dialog beside the open one. `real_editor path.scene.json` opens that scene.
- **Unsaved changes are tracked** and shown as `*` in the window title. New, Open and closing the
  window ask Save, Don't save or Cancel first. Adding, deleting, duplicating, renaming and
  transforming objects, and editing the lighting, environment or exposure, are changes; a drag is
  one change, when it is let go. Moving the camera and changing the selection are not.

## Considered options

- **glaze.** Faster, without exceptions, and it writes structs without hand-written code, but
  through heavy compile-time reflection with long build times and hard error messages; a scene of
  hundreds of objects does not need the speed.
- **TOML or a binary format.** TOML suits settings, not long lists of matrices; binary is
  unreadable, needs more code, and loads faster than a scene this size needs.
- **Lighting stays out of the file.** Keeps ADR-0031's split, but a reopened scene looks different.
- **Saving the camera too.** Convenient, but where you look from is a view of the scene, not part
  of it.
- **Model paths as given or always absolute.** As given depends on the working directory; absolute
  breaks when the folder is moved or cloned.
- **Renumbering IDs on load.** Simpler, but breaks the promise that an ID is never reused, which
  undo will rely on.
- **Dropping objects whose model is missing, or refusing the file.** The first loses work silently
  on the next save; the second loses access to all of it over one moved file.
- **The transform as position, rotation and scale.** Easier to read by hand, but decomposing and
  recomposing a matrix drifts; the matrix round-trips exactly.

## Consequences

- `vcpkg.json` gains `nlohmann-json`.
- `real::scene` gains lighting data, `save`, `load` and its own `Error`; `real::io` gains an atomic
  write; `platform` gains a save-file dialog.
- The editor's lighting and environment panels edit the scene rather than settings of their own.
- Undo and redo, autosave, recent files, saving the camera and migrating old versions are left for
  later.
