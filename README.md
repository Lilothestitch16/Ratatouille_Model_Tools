# Ratatouille (Xbox 360) model tools

| | |
|---|---|
| `RatatouilleViewer.exe` | Model viewer and exporter, 64-bit Windows 10 or later, OpenGL 3.3. Nothing to install. |
| `ratatouille_ho_blender.zip` | Blender addon (3.3 or later; tested on 4.0, 4.4 and 5.0) |
| `Ratatouille_HO_Importer.ms` | 3ds Max script (written for 2012 or later) |
| `docs/FORMAT.md` | How the .ho files work |
| `docs/BONES.txt` | Every bone of every rigged model |
| `docs/ANIMATIONS.tsv` | Every clip with the models it plays on, and every cinematic |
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

### Animations
Pick a model with a skeleton and click a clip under **Animations** on the right. The bar under the view plays, pauses (space), scrubs, steps (`,` and `.`), loops and changes the speed. **Root motion** moves the model through space where the clip does; **Stop** returns to the bind pose. Up and down arrows step through the list.

The list has the clips the game assigns to the character, then those that fit its skeleton. **Others with this many bones** adds the rest, which were probably made for something else.

The **Scenes** tab on the left holds the archive's cinematics. They play with their own camera, inside the level. Drag in the view for a free camera, press F to go back. Untick actors on the right to hide them; click one to open its model.

### Exporting animations
In the export window, under **Animations**, pick **All** or the clip that is playing. FBX and glTF/GLB keep all clips of a model in one file; DAE writes one file per clip into `animations`, SMD one per clip into `<model>_anims` with a `$sequence` line each in the .qc. Every frame is keyed at 30 fps. **Root motion** keeps the movement through space, otherwise clips stay in place.

In the game a stretched joint does not pass its scale on to its children; in these formats it does. The export corrects for it: joints are always in the right place, but skin around strongly squashed joints can differ slightly (typically nothing, about 1% of the model's size in the most stretched 5% of clips, and one fire effect is clearly off). SMD has no scale at all. The Blender addon and the Max script reproduce the game's motion exactly.

On the command line add `--clip all` or `--clip <name>`, and `--root-motion`.

### Checking a skeleton
Tick **Skeleton**, or View > Check skeleton. The Skeleton section on the right reports bad parents, matrices, weights and bone numbers. Click a joint (or a name in the tree) to select it, tick **Weights** to see what it moves, and use **Rotate** or **Swing** to bend it. Exports keep the original pose.

Level scenery without a skeleton (49 models) shows its node tree here instead; exports and the Blender addon use it as a skeleton, with every part attached to its node.

Command line: `RatatouilleViewer --export glb PLYR.ho out --model Remy_Bound`. Also `--shaders <file.ho> <folder>`, `--check-skeleton <file.ho>`, `--bones <file.ho>` and `--animations <file.ho>`; run it with `--help` for the rest.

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

**Animations:** import a model, keep its skeleton selected, and choose clips in the Ratatouille tab (**List animations** if the list is empty). Each clip becomes an action, so you can switch between them in the Action Editor. The scene is set to 30 fps and to the length of the clip.

### Game shaders in Blender
**Materials: Game shaders** (the default) rebuilds each material from the game's own compiled Xbox 360 shaders as nodes. Look at them in Material Preview or Rendered view, in Eevee or Cycles.

* The shaders do their own lighting, so lamps you add have no effect. The game's lights are in the node group **Ratatouille Lights** inside every material: change a colour, direction or **Turn all lights** once and all materials follow. Pick **Principled BSDF** instead if you want to light the model yourself or export it from Blender.
* The importer sets the scene's view transform to **Standard**. With AgX or Filmic the colours are not the game's.
* Material values such as `specular.x` are named Value nodes.
* Fur characters get a second mesh, `..._Fur`, with the game's 7 or 14 fur layers. It follows the skeleton. Untick **Fur layers** to leave it out.
* Reflection maps are converted to panoramas.
* Same limits as in the viewer: no point or spot lights, shadows, fog, bloom or outlines. Transparent parts blend slightly differently, because Blender mixes in linear light; light beams and glows come out a little fainter. Objects that exist only as an outline are invisible.

## 3ds Max
Scripting > Run Script, pick the `.ms`. Textures are written as `.dds` into `<archive>_textures` next to the archive.

Bones are drawn as yellow wire links (Object Properties > Link Replaces Object turns that off). The game's normals are explicit normals in an Edit Normals modifier under Skin; the "Game normals" box skips them. Normal maps have Flip Green switched on, because the game stores green as up.

**Animations:** select one model in the list and its animations appear below. Select one or more and press **Import animations**; the model is imported first if it is not in the scene yet. Several clips are placed one after another on the timeline, with their frame ranges printed in the MAXScript Listener. The timeline is set to 30 fps. **Bind pose** removes the animation again. Importing another clip replaces the keys on that skeleton.

## Known limits
* The files contain no bone names. The names here are descriptive ones, worked out for each of the 150 skeletons from its hierarchy, symmetry, position and the vertices each bone moves (`docs/BONES.txt` lists them). They are not the developers' names, and small face or cloth bones could be named differently.
* Animations are exported to FBX, glTF/GLB, DAE and SMD, not to BRRES or PMX. Scenes cannot be exported. Scenes have no sound, particles or subtitles, and show the level as placed at the start, so an object can appear twice.
* 17 of the 1,185 differently named clips cannot be played: 15 only mark where a carried object sits, and two fit no rig in their archives. A few clips are stored in archives without their character; open another archive that has both.
* 2,800 of the 3,332 models are plain objects without any bones.
* 3ds Max: scenery node trees are not imported as bones.
* Animations, sounds and collision meshes are not read.
* The fur of Remy, Emile, Git and others appears in the Game shaders view only. Exports contain the skin mesh and texture.
* Game shaders: the lights' colours and height come from the files, but which way they face was inferred from the levels' baked light. Use Turn if a model looks lit from the wrong side.
* In "Whole level", objects tilted about two axes at once may be turned wrongly: the rotation order for those could not be proven from the files. Positions and all ordinary models are unaffected.
* Only the Xbox 360 (big-endian) archives are supported.

Third-party code in the viewer: Dear ImGui (MIT) and stb_image_write (public domain). The shader translator follows the Xbox 360 shader format as documented by the Xenia and XenosRecomp projects.
