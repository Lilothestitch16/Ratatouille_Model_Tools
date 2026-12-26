# Ratatouille (Xbox 360) model tools

| | |
|---|---|
| `RatatouilleViewer.exe` | Model viewer and exporter, 64-bit Windows 10 or later, OpenGL 3.3. Nothing to install. |
| `ratatouille_ho_blender.zip` | Blender addon (3.3 or later; tested on 4.0 and 5.0) |
| `Ratatouille_HO_Importer.ms` | 3ds Max script (written for 2012 or later) |
| `docs/FORMAT.md` | How the .ho files work |
| `source/` | Viewer source; `build.sh` builds it with MinGW-w64 |

All three read the `.ho` archives directly.

## Viewer
Open a `.ho` file or a whole folder, or drop either onto the window.

* Views (keys 1-9): lit material, diffuse, game normals, normals + normal map, UV checker, vertex colours, lightmap, skin weights, clay. Key 0: game shaders.
* Overlays: wireframe, normal and tangent lines, skeleton, grid. UV map and texture tabs are next to the 3D view.
* "Whole level" assembles the level geometry and every placed object. The hubs hold the actual scenery: CT1X courtyard, KD1X and KN1X kitchen, MK1X market, SW1X sewer, MB1X cottage.
* Mouse: drag orbits, right-drag pans, wheel zooms. WASD/QE move, F frames.

### Game shaders
Tick **Game shaders** (or press 0) to draw with the game's own Xbox 360 shaders: shell fur, normal, parallax and reflection maps, baked light, glowing windows, the original blending. The viewer translates the compiled shaders to OpenGL while loading.

* **Light kit** picks one of the light setups stored in the archive. Archives without one use the courtyard player lights from CT1X. **Turn** rotates the lights, **Exposure** brightens the picture.
* **Shader code...** shows the decompiled vertex and pixel shaders of a material and saves them as files.
* Not reproduced: point lights and spot lights of a level, shadows, fog, bloom, and the outline around usable objects. They are set by the running game.

### Checking a skeleton
Tick **Skeleton**, or View > Check skeleton. The Skeleton section on the right reports bad parents, matrices, weights and bone numbers. Click a joint (or a name in the tree) to select it, tick **Weights** to see what it moves, and use **Rotate** or **Swing** to bend it. Exports keep the original pose.

Command line: `RatatouilleViewer --export glb PLYR.ho out --model Remy_Bound`. Also `--shaders <file.ho> <folder>` and `--check-skeleton <file.ho>`; run it with `--help` for the rest.

## Export formats
| Format | Contents and notes |
|---|---|
| BRRES | MDL0 version 9 and TEX0 version 1. Skeleton, blended weights, normals, UVs, diffuse texture. DXT1 textures convert to CMPR losslessly. Materials are built from the game's shaders, see below. |
| FBX | 7.4 binary; normals, tangents, both UV sets, skeleton, materials |
| DAE, glTF, GLB | Skeleton, both UV sets, materials. GLB has its textures inside. |
| SMD | Z-up, with `.qc` and TGA textures |
| PMX | With `.fxsub` (shared shader), one `.fx` per material (normal and specular maps) and an `.emd` that assigns them in MikuMikuEffect |

Vertex colours hold baked lighting, so they are only exported when you tick the option (not available for SMD and PMX).

### Shaders in BRRES
The Wii has no pixel shaders, so Xbox 360 shader code cannot run from a `.brres`. With **Decompiled shaders** ticked (the default) the exporter does two things:

* It sets up the Wii's TEV stages from what each game shader does: diffuse x vertex colour, x light map, brightened by the bright map, with the second UV set and the game's blending, depth, alpha test and culling.
* It writes the complete decompiled code to a `shaders` folder next to the `.brres`: `.vert` and `.frag` (GLSL) per material, and a `.txt` with textures, values, passes, render states and what the TEV version leaves out.

Real-time lights, normal, specular, reflection and parallax maps and fur have no TEV counterpart here; those surfaces show their unlit texture. The bright map is an approximation (multiply by 1 + map instead of divide by 1 - map x scale).

## Blender
Preferences > Add-ons > Install from Disk, pick the zip, enable it. Then File > Import > Ratatouille archive, or the Ratatouille tab in the 3D View sidebar (N).

## 3ds Max
Scripting > Run Script, pick the `.ms`. Textures are written as `.dds` into `<archive>_textures` next to the archive.

## Known limits
* Bones are numbered; the files contain no bone names.
* Animations, sounds and collision meshes are not read.
* The fur of Remy, Emile, Git and others appears in the Game shaders view only. Exports contain the skin mesh and texture.
* Game shaders: the lights' colours and height come from the files, but which way they face was inferred from the levels' baked light. Use Turn if a model looks lit from the wrong side.
* In "Whole level", objects tilted about two axes at once may be turned wrongly: the rotation order for those could not be proven from the files. Positions and all ordinary models are unaffected.
* Only the Xbox 360 (big-endian) archives are supported.

Third-party code in the viewer: Dear ImGui (MIT) and stb_image_write (public domain). The shader translator follows the Xbox 360 shader format as documented by the Xenia and XenosRecomp projects.
