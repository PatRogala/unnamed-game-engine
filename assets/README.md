# Sample assets

Files the engine's tests and the sandbox load. Each is listed with where it came from and its
licence. The build copies this folder next to the sandbox's executable.

## AlphaBlendModeTest.glb

From the Khronos [glTF Sample Assets](https://github.com/KhronosGroup/glTF-Sample-Assets)
(`Models/AlphaBlendModeTest/glTF-Binary/AlphaBlendModeTest.glb`). © 2018 Analytical Graphics,
Inc., by Ed Mackey, licensed under
[CC BY 4.0](https://creativecommons.org/licenses/by/4.0/legalcode) (SPDX: `CC-BY-4.0`).
Unchanged. Double-sided panels on a bed: one blended, three cut out at cutoffs of 0.25, 0.75 and
the default 0.5, and one opaque; the asset tests check that each one's alpha mode and cutoff are
imported.

## Avocado.glb

From the Khronos [glTF Sample Assets](https://github.com/KhronosGroup/glTF-Sample-Assets)
(`Models/Avocado/glTF-Binary/Avocado.glb`). © 2017 Microsoft, dedicated to the public domain under
[CC0 1.0 Universal](https://creativecommons.org/publicdomain/zero/1.0/legalcode) (SPDX: `CC0-1.0`).
Unchanged. The sandbox shows it by default.

## BoomBox.glb

From the Khronos [glTF Sample Assets](https://github.com/KhronosGroup/glTF-Sample-Assets)
(`Models/BoomBox/glTF-Binary/BoomBox.glb`). © 2017 Microsoft, dedicated to the public domain under
[CC0 1.0 Universal](https://creativecommons.org/publicdomain/zero/1.0/legalcode) (SPDX: `CC0-1.0`).
Unchanged. A portable stereo whose dials and display glow through an emissive texture, with
occlusion packed into its metallic-roughness texture's red channel; the asset tests check that
both are imported, and it is the sample to check emission and occlusion on by eye.

## Box.glb

From the Khronos [glTF Sample Assets](https://github.com/KhronosGroup/glTF-Sample-Assets)
(`Models/Box/glTF-Binary/Box.glb`). © 2017 Cesium, licensed under
[CC BY 4.0](https://creativecommons.org/licenses/by/4.0/legalcode) (SPDX: `CC-BY-4.0`).
Unchanged.

## BoxTextured.glb

From the Khronos [glTF Sample Assets](https://github.com/KhronosGroup/glTF-Sample-Assets)
(`Models/BoxTextured/glTF-Binary/BoxTextured.glb`). © 2017 Cesium, licensed under
[CC BY 4.0](https://creativecommons.org/licenses/by/4.0/legalcode) (SPDX: `CC-BY-4.0`).
Unchanged.

Its texture shows the Cesium logo, a mark owned by Cesium and used by permission under Cesium's
Legal Mark Usage Guidelines. The model's licence grants no rights to the mark: it may not be used
in any other context.

## CompareAlphaCoverage.glb

From the Khronos [glTF Sample Assets](https://github.com/KhronosGroup/glTF-Sample-Assets)
(`Models/CompareAlphaCoverage/glTF-Binary/CompareAlphaCoverage.glb`). © 2024 Eric Chadwick and DGG,
dedicated to the public domain under
[CC0 1.0 Universal](https://creativecommons.org/publicdomain/zero/1.0/legalcode) (SPDX:
`CC0-1.0`). Unchanged. The same fur, its coverage in its base colour texture's alpha, drawn
opaque, cut out at 0.2 and blended side by side; the asset tests check that each keeps its alpha
mode and its texture.

It shows the glTF logo, a trademark of the Khronos Group, which the model's licence does not cover.

## MetalRoughSpheres.glb

From the Khronos [glTF Sample Assets](https://github.com/KhronosGroup/glTF-Sample-Assets)
(`Models/MetalRoughSpheres/glTF-Binary/MetalRoughSpheres.glb`). © 2017 Analytical Graphics, Inc.,
by Ed Mackey, licensed under
[CC BY 4.0](https://creativecommons.org/licenses/by/4.0/legalcode) (SPDX: `CC-BY-4.0`).
Unchanged. A grid of spheres whose metallic-roughness texture runs from dielectric to metal one way
and from smooth to rough the other; the asset tests check that its texture is imported as linear
numbers.

## NormalTangentMirrorTest.glb

From the Khronos [glTF Sample Assets](https://github.com/KhronosGroup/glTF-Sample-Assets)
(`Models/NormalTangentMirrorTest/glTF-Binary/NormalTangentMirrorTest.glb`). © 2018 Analytical
Graphics, Inc., by Ed Mackey, licensed under
[CC BY 4.0](https://creativecommons.org/licenses/by/4.0/legalcode) (SPDX: `CC-BY-4.0`).
Unchanged. Spheres whose normal texture is mirrored between their halves, with the tangents in the
file; the asset tests check that they are kept. Lit correctly, both halves of every sphere show the
same bumps, lit from the same side.

## NormalTangentTest.glb

From the Khronos [glTF Sample Assets](https://github.com/KhronosGroup/glTF-Sample-Assets)
(`Models/NormalTangentTest/glTF-Binary/NormalTangentTest.glb`). © 2018 Analytical Graphics, Inc.,
by Ed Mackey, dedicated to the public domain under
[CC0 1.0 Universal](https://creativecommons.org/publicdomain/zero/1.0/legalcode) (SPDX:
`CC0-1.0`). Unchanged. The same spheres as NormalTangentMirrorTest without tangents in the file, so
that the importer generates them with MikkTSpace; the asset tests check that it does.

## qwantani_noon_puresky_2k.hdr

From [Poly Haven](https://polyhaven.com/a/qwantani_noon_puresky)
(`HDRIs/hdr/2k/qwantani_noon_puresky_2k.hdr`). Photographed by Greg Zaal and processed by Jarod
Guest, dedicated to the public domain under
[CC0 1.0 Universal](https://creativecommons.org/publicdomain/zero/1.0/legalcode) (SPDX: `CC0-1.0`).
Unchanged. An equirectangular panorama of a clear sky at noon with the sun in view, 2048 × 1024; the
asset tests check that the sun is far brighter than 1. The sandbox's outdoor environment.

## studio_small_09_2k.hdr

From [Poly Haven](https://polyhaven.com/a/studio_small_09) (`HDRIs/hdr/2k/studio_small_09_2k.hdr`).
By Sergej Majboroda, dedicated to the public domain under
[CC0 1.0 Universal](https://creativecommons.org/publicdomain/zero/1.0/legalcode) (SPDX: `CC0-1.0`).
Unchanged. An equirectangular panorama of a small photo studio lit by softboxes and umbrellas,
2048 × 1024. The sandbox's indoor environment.
