# ADR-0005: GLM for math types, with its defaults until the math conventions are decided

- Status: Accepted; defaults amended by [ADR-0006](0006-math-conventions.md)
- Date: 2026-12-05

## Context

The engine needs vector, matrix, and quaternion types. The project prefers a maintained library
over its own math types. The candidates:

1. **GLM.** Header-based, MIT-licensed, widely used in graphics code, available in vcpkg (1.0.3
   at the current baseline) with no dependencies. Its types and functions follow GLSL, so CPU and
   shader code read alike. Its default behavior (handedness, projection depth range, SIMD) is
   chosen with `GLM_FORCE_*` macros.
2. **DirectXMath.** Microsoft's SIMD-first library. Fast, but its API is built around load/store
   between storage types and register types, which makes everyday code verbose, and it ties the
   engine's math to Direct3D's conventions.
3. **Eigen.** A general linear algebra library. Much larger than a game engine needs, heavy on
   templates, and slow to compile.
4. **linalg.h.** A single small header. Less used and less maintained than GLM, with no
   quaternion utilities to speak of.

`CLAUDE.md` already names GLM as the starting point. The coordinate system, projection depth
range, and the rest of the math conventions depend on the graphics API, which is not chosen yet.

## Decision

The engine uses GLM from vcpkg and spells its types directly (`glm::vec3`, `glm::mat4`,
`glm::quat`), without engine aliases.

- `real::engine` links `glm::glm` **PRIVATE** while no public header uses a GLM type. The change
  that adds the first public header using one makes it PUBLIC.
- `GLM_FORCE_XYZW_ONLY` is defined, as a PUBLIC compile definition of `real::engine`. Without it,
  GLM declares each vector component as a union of names (`x`/`r`/`s`), and every `.x` trips the
  `cppcoreguidelines-pro-type-union-access` clang-tidy check. Reading a union member other than
  the one last written is also undefined behavior in C++. With it, components are plain members;
  the `rgba` and `stpq` names are gone. This macro does not depend on the graphics API.
- No other `GLM_FORCE_*` macros are defined yet, so GLM's defaults apply: right-handed helpers
  such as `glm::lookAt` and `glm::perspective`, a projection depth range of [-1, 1], angles in
  radians, and no forced SIMD. The math-conventions work chooses these before graphics
  integration.
- When such macros are added, they are set as compile definitions on the target in CMake, never
  with `#define` in a header. Every translation unit must see the same values: inline GLM
  functions compiled with different settings break the one-definition rule.
- `GLM_ENABLE_EXPERIMENTAL` is not defined, so the `glm/gtx/*` headers are unavailable. Engine
  code uses the stable headers (`glm/*.hpp`, `glm/ext/*`, `glm/gtc/*`).

## Consequences

- Code that includes GLM must be in `real::engine` or link `glm::glm` itself; the unit tests do.
  Either way it must also link `real::engine`, or set the same compile definitions, to see the
  same GLM configuration.
- Vector components are spelled `x`, `y`, `z`, `w` only, also for colors.
- The defaults above are provisional. Changing the handedness or depth range later changes the
  results of projection and look-at functions everywhere, so it has to happen before graphics
  code depends on them.
- Engine aliases can be added later if the engine needs a precision or type that GLM's defaults
  do not give; until then they would only rename GLM's types.
- SIMD (`GLM_FORCE_INTRINSICS`) is turned on only after profiling shows math costing frame time.
