# Ratatouille Xbox 360 .ho format

Big-endian. Asset ids are 64-bit. Space is right-handed, Y-up. Images are stored bottom row first, so v = 0 is the bottom of the picture.

## Archive
* `0x000` `HEB\x1A`. `0x800` `MAST`. `0x820` `SECT`; u32 at `0x83C` is the section page. Offsets given in pages are multiplied by 2048.
* At the section: `SECT`, u32 layer count, then at +0x20 one 64-byte record per layer. In a record, +28 is the data page and +56 the sub-header offset (from the section).
* Sub-header `PSL\0`: size, count, 0, then count x {kind, start, size, align}. Kind 0 is an asset table: u32 count, 0x20 header, then 32-byte entries {u32 size, u32 offset, u32 dataSize, u32 align, u64 id, u32 type, u32}. Offsets are from the layer's data.
* Sub-header `PSLD`: size, count, dataStart. u32 sizes[count], then records {u64 id, 24 bytes, name}.
* Localised layers repeat ids. This reader uses the first copy.

## Types
| Type | Asset | | Type | Asset |
|---|---|---|---|---|
| A580A148 | Model | | 92527C4C | Effect |
| 8B6A4513 | Static geometry | | C3CF6C25 | Shader pair |
| 1A2BE19E | Skinned geometry | | E02D3191 | Vertex declaration |
| 517F2609 | Skeleton | | E9AA3502 | Texture header |
| B25B2452 | Material | | 4DB6973E | Raw data |

Placed objects: 0011731B BSP, AF4D6221 SimpleObject, 9D5F550F Platform.

## Model
u16 geometries, draws, nodes, references; +0x0A u8 point lights, +0x0B u8 spot lights; +0x10 u64 skeleton; +0x18 u64 collision mesh. From +0x20: nodes x 3x4 row-major local matrices, 16 bytes per point light, 32 per spot light, u64 geometry ids, u64 referenced model ids, then u16 tables: draw -> geometry, node -> parent (0 = root, node i is i+1), draw -> node, reference -> node.

## Geometry
| Offset | |
|---|---|
| 00, 08 | u64 material, u64 index buffer |
| 10, 20 | bounding sphere, bounding box |
| 3C, 3E, 40 | u16 index, vertex, primitive count |
| 45, 46 | u8 stream count, u16 stream map size |
| 50, 54 | u32 stream table, u32 stream map |
| 70, 72, 74 | skinned: u16 joints, u8 influence sections, u32 section table |

Indices are one u16 triangle strip with FFFF restarts. A stream is {u64 buffer, u8 stride, 7 pad}. The stream map has, for each shader of the effect in turn, one byte per stream in that shader's vertex declaration, giving the geometry stream to use.

Vertex declaration: u8 elements, u8 streams, elements x {stream, offset, usage, index, type}, strides. Usage 0 is position, 5 is texcoord.

| Type | Encoding |
|---|---|
| 1, 2, 3 | float2, float3, float4 (float4 = baked light) |
| 4 | colour, bytes A R G B |
| 8 | 4 bytes, low byte first: weights, then joint indices. Alone: joint in the low byte |
| 15 | 2 half floats (UV; the second set is for lightmaps) |
| 43 | signed 11:11:10 normal, x in the low bits |
| 44 | signed 10:10:10:2 tangent |

**Fur characters** have a pre-skinning buffer (another stream has id 0). Sections {u16 vertices, u8 influences, u8} hold blocks of 4 vertices: 4 x {float3 position, u32 w}, [4 normals if more than 1 influence], [4 tangents if the id-0 stream's stride is 8], 4 indices. With one influence w is the normal and the index is joint x 48; otherwise w is 4 weight bytes and the index 4 joint bytes, low byte first. Normals and tangents are 10:10:10.

## Skeleton
| At | |
|---|---|
| 01 | u8, 1 in the full header, 0 in a shorter one without the root-motion channel |
| 04 | u16 joints; 06 u16 animation channels (joints + 1 with root motion) |
| 10 | u32 parent table (u8, FF = root); at 0C in the short header |
| 18 | u32 inverse bind matrices (3x4 row-major) |
| 1C | u32 the same matrices without scale, for normals; equal to 18 when no joint is scaled |
| 20, 24 | u32 mesh order table (u8), u32 mesh count (full header) |

There are no joint names anywhere in the archives. Joint 12 of Celine's skeleton is uninitialised memory in both tables; the tools place it between its two children (the whiskers). The corners of Linguini's lower lip and Celine's whiskers carry an even scale.

## Animation clip (0x9B14DD74)
f32 length in seconds, u32 track groups (always 3), u32 offset of their 40-byte records: position, rotation, scale. One track per joint; with the full skeleton header track 0 is root motion and joint i uses track i + 1.

| At | Track group |
|---|---|
| 00 | u8 kind (0 position, 1 rotation, 2 scale), u8, u8, u8 |
| 04 | u8 components, u8 bytes per value, u8 tracks, u8 default tracks, u8 constant tracks |
| 0C, 10 | f32 seconds per frame, f32 frames per second (30) |
| 14, 18 | u32 default value, u32 constant values |
| 1C | u32 track order (u8 each): default ones, constant ones, keyed ones |
| 20, 24 | u32 key blocks, u32 block table |

A block is {u32 offset, u32 keys, u16 bytes per key, u16 tracks, u32}. It holds the next tracks of the order list, which share their key frames. A key is u32 frame, then the values. Everything is plain floats; rotations are quaternions x y z w. Values between keys are interpolated by the viewer (linear, the short way round for rotations).

Transforms are relative to the parent. A joint's scale moves its children but is not passed on to them, as with Maya's segment scale compensation: position = parent position + parent rotation x (parent scale x offset). The skinning matrix is that times the stored inverse bind matrix. This rule is not written in the files; it was found by testing which one keeps gripping hands still.

A character asset (0x098E112C) starts with the u64 model id and names its animation set at +0x30. Sets (0x6188B5F2) and lists (0x69DCEB73) name clips by a short id: the top 8 bits are the upper half of the full id, the low 24 the lower half.

## Cinematic (0xC5087DAD)
u32 actors, u32 shots, u32 header size, u32 shot table; then {size, offset} per actor. An actor record starts with the u64 model id. The shot table has {offset, size} per shot, counted from the end of the header.

A shot: u32 actors, u32 camera size, u32 camera offset, f32 seconds; then {u32 actor, u32 size, u32 offset} for each actor in it, whose data is an ordinary clip in level coordinates. Camera: f32 frames per second, u32 frames, u32, u32 size, then per frame a quaternion, a position and the vertical field of view in radians. It looks along its +Z axis with +Y up.

## Material and effect
Material: u64 effect; +0x14 u8 parameter count; +0x18 {u8 type, u8 semantic, u16 count, u32 offset}. Type 3 is a texture, with its id at offset + 8; type 0 is floats. Parameter i is named by entry i of the effect's table (u32 table offset at 0, u8 count at 4, 12-byte entries starting with a name offset). Effect +0x1E is the u16 shader count, +0x28 has 32-byte records starting with the shader pair id. The shader pair's vertex declaration id is at +0x10.

`specular` is (power, strength). `lightMap` and `brightMap` use the second UV set. Normal maps are +X right, +Y up.

## Texture
u64 data id; at +0x24 the six dwords of the Xenos texture fetch constant. Formats: 18 DXT1, 20 DXT5, 6 ARGB8. Data is tiled and endian-swapped (8-in-16 for DXT, 8-in-32 for ARGB). When the smaller side is 16 or less the base level sits inside the packed mip tail, 16 texels in.

## Placed objects
+0x10 yaw, pitch, roll (radians), +0x1C position, +0x28 scale, +0x50 u64 model. Applied as Y(yaw) X(pitch) Z(roll); the order is a best fit, see the README.

## Effect (0x92527C4C)
Offsets are from the start of the asset.

| At | |
|---|---|
| 0x00 | u32 offset of the parameter table, u8 count. 12 bytes each: u32 name, u8 type (3 = texture), u8 semantic, 2 bytes shape, u16 size, u16 offset. Same order as the material's values. |
| 0x18 | u8 techniques, u8 slots, u16 features, u16 passes, u16 shader records |
| 0x28 | shader records, 32 bytes: u64 shader pair, u64 render state (0 = defaults), parameter mapping |
| then | techniques, 12 bytes: u32 name, u8 slot[4], u32 flags. Slots: depth prepass, shadow depth, unused, lit. |
| then | features, 8 bytes: u16 first pass, u8 passes, u8 0, u32 light variant (0 = no extra point lights) |
| then | slots, 4 bytes: u16 first feature, u16 count |
| then | pass list: u16 shader record |

The first technique is the normal one; the others are wireframe, id, shadow and decal passes. A fur material's lit feature has 15 passes: the skin, then 14 shells.

A material may name a render state of its own at 0x08.

## Shader pair (0xC3CF6C25)
u64 vertex shader, u64 pixel shader, u64 vertex declaration. At 0x38: u32 name table, u8 number of values fixed by this pass; the values follow at 0x48 as {u8 type, u24 count, u32 offset}. This is where the fur shells keep `fPassIndex` and their own `FurOpacityThresh` texture.

Vertex declaration: u8 elements, u8 streams, then 5 bytes each: stream, offset, usage, usage index, type.

## Render state (0xFFF701AC)
u8 sort group, u8, u8 count, u8, then 8 bytes each: u16 state, u8, u8 priority, u32 value. States and blend factors use the Xbox 360 numbers (0x3C alpha blend, 0x48/0x4C source/destination, 0x30 depth write, 0x38 culling, 0x64 alpha reference...). The higher priority wins between pass and material.

## Shader (0x14F0B536)
u32, u32 offset (8), then an Xbox 360 shader container (0x102A1100 pixel, 0x102A1101 vertex) with a D3D constant table and Xenos microcode. Vertex fetches carry no format; inputs are matched to the vertex declaration through the usage table in the shader header.

Constants the engine fills in: `g_ambientColor`; `g_lightKit` = {intensity, key colour, key direction, then red, green, blue, x, y, z of four fill lights}, only the first or last part in smaller variants; `g_lightDynamic` = 3 registers per point or spot light {colour + cone scale, position + 1/range, direction + cone offset}; `bonePalette`, a 2048 wide float texture with 3 texels (matrix rows) per bone.

## Light kit (0xB604E800)
33 floats: ambient colour, then five lights of colour and yaw, pitch, roll. The fifth is the key light.
