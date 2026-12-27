// Ratatouille (Xbox 360) .ho archive reader - shared types
#pragma once
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <cmath>
#include <string>
#include <vector>
#include <map>
#include <set>
#include <unordered_map>
#include <memory>
#include <stdexcept>
#include <algorithm>
#include <functional>

typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;
typedef int16_t s16; typedef int32_t s32;
typedef std::vector<u8> Bytes;

struct V2 { float x, y; };
struct V3 { float x, y, z; };
struct V4 { float x, y, z, w; };

struct Mat4 {                       // row-major, column vectors: p' = M p
    double m[4][4];
    static Mat4 identity() { Mat4 r{}; for (int i = 0; i < 4; i++) r.m[i][i] = 1; return r; }
    Mat4 operator*(const Mat4& o) const {
        Mat4 r{};
        for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) for (int k = 0; k < 4; k++) r.m[i][j] += m[i][k] * o.m[k][j];
        return r;
    }
    V3 point(V3 p) const {
        return { float(m[0][0]*p.x + m[0][1]*p.y + m[0][2]*p.z + m[0][3]), float(m[1][0]*p.x + m[1][1]*p.y + m[1][2]*p.z + m[1][3]),
                 float(m[2][0]*p.x + m[2][1]*p.y + m[2][2]*p.z + m[2][3]) };
    }
    V3 dir(V3 p) const {
        return { float(m[0][0]*p.x + m[0][1]*p.y + m[0][2]*p.z), float(m[1][0]*p.x + m[1][1]*p.y + m[1][2]*p.z),
                 float(m[2][0]*p.x + m[2][1]*p.y + m[2][2]*p.z) };
    }
    double det3() const {
        return m[0][0]*(m[1][1]*m[2][2]-m[1][2]*m[2][1]) - m[0][1]*(m[1][0]*m[2][2]-m[1][2]*m[2][0]) + m[0][2]*(m[1][0]*m[2][1]-m[1][1]*m[2][0]);
    }
    Mat4 inverse() const;           // affine
    Mat4 normalMatrix() const;      // inverse transpose of the 3x3 part
};
V3 normalize(V3 v);
V3 cross(V3 a, V3 b);
inline float dot(V3 a, V3 b) { return a.x*b.x + a.y*b.y + a.z*b.z; }
inline V3 operator-(V3 a, V3 b) { return { a.x-b.x, a.y-b.y, a.z-b.z }; }
inline V3 operator+(V3 a, V3 b) { return { a.x+b.x, a.y+b.y, a.z+b.z }; }
inline V3 operator*(V3 a, float s) { return { a.x*s, a.y*s, a.z*s }; }

enum : u32 {
    T_MODEL = 0xA580A148, T_STATIC = 0x8B6A4513, T_SKIN = 0x1A2BE19E, T_SKELETON = 0x517F2609,
    T_MATERIAL = 0xB25B2452, T_EFFECT = 0x92527C4C, T_TEXTURE = 0xE9AA3502, T_BLOB = 0x4DB6973E,
    T_SHADER = 0x14F0B536, T_SHADERPAIR = 0xC3CF6C25, T_RENDERSTATE = 0xFFF701AC, T_LIGHTKIT = 0xB604E800,
    T_CLIP = 0x9B14DD74, T_ANIMSET = 0x6188B5F2, T_CHARACTER = 0x098E112C, T_CINEMATIC = 0xC5087DAD,
    T_BSP = 0x0011731B, T_SIMPLEOBJECT = 0xAF4D6221, T_PLATFORM = 0x9D5F550F
};

struct Asset { u64 id; u32 type, size; u64 off; std::string name; };

struct Geometry {                   // one draw call worth of vertices, as stored by the game
    u64 id = 0, material = 0;
    std::vector<V3> pos, nrm, tan;
    std::vector<V2> uv0, uv1;       // v points up (v = 0 is the bottom of the image)
    std::vector<V4> col;
    std::vector<u32> tris;          // counter-clockwise
    struct Skin { u16 j[4]; float w[4]; };
    std::vector<Skin> skin;
    std::vector<float> tanW;        // handedness of the bitangent
    std::vector<std::vector<std::pair<u8, u8>>> inputs;     // per effect pass: vertex shader input (usage << 4 | index) -> VertexRole
};
enum VertexRole : u8 { VR_NONE, VR_POS, VR_NRM, VR_TAN, VR_UV0, VR_UV1, VR_COL, VR_WEIGHTS, VR_JOINTS };
typedef std::shared_ptr<Geometry> GeometryP;

struct Material {
    u64 id = 0;
    std::string name;
    std::map<std::string, u64> tex; // role -> texture asset
    std::map<std::string, std::vector<float>> params;
    u64 renderState = 0;            // replaces the effect's own states, usually to blend
    bool isFur() const { return tex.count("FurColor") > 0; }
    u64 diffuse() const;
    u64 role(const char* r) const { auto i = tex.find(r); return i == tex.end() ? 0 : i->second; }
};

struct Bone { std::string name; int parent; Mat4 world; bool repaired = false; Mat4 inv = Mat4::identity(); };     // inv: the inverse bind matrix as stored, with its scale
struct MeshInst { std::string name; GeometryP geo; int material; Mat4 matrix; int bone = -1; };   // bone: rigidly attached to it

struct Model {
    std::string name;
    u64 id = 0;
    std::vector<MeshInst> meshes;
    std::vector<Material> materials;
    std::vector<Bone> bones;
    bool nodeTree = false;          // bones are the nodes of a jointless model (level scenery)
    bool rootTrack = true;          // clips carry a root motion track in front of the joints
    u64 skeleton = 0;
    int missing = 0;
    size_t triCount() const { size_t n = 0; for (auto& m : meshes) n += m.geo->tris.size() / 3; return n; }
    size_t vertCount() const { size_t n = 0; for (auto& m : meshes) n += m.geo->pos.size(); return n; }
};

struct FxPass {                     // one draw of a mesh with the game's own shaders
    int record = 0;                 // index into Geometry::inputs
    u64 pair = 0, vs = 0, ps = 0;
    std::map<std::string, std::vector<float>> params;   // values fixed by the pass (fur shell number...)
    std::map<std::string, u64> tex;
    std::map<int, u32> state;       // Direct3D render states by Xbox 360 number
};
struct Effect { std::string technique; std::vector<FxPass> passes; };
struct LightKit { std::string name; float ambient[3]; struct { float color[3], angle[3]; } light[5]; };   // the last light is the key light

struct TexInfo { u64 image; int width, height, format, endian, dim, pitch; bool tiled, packed; };
struct Image {
    int w = 0, h = 0;
    Bytes rgba;                     // top row first
    int alpha = 0;                  // 0 opaque, 1 cut-out, 2 blended
    bool clear = false;             // no opaque part at all: such an alpha channel is a mask for something else unless the material blends
};

// ---- animation ---------------------------------------------------------
struct Track {                      // position, rotation or scale of every joint
    int comps = 3;
    std::vector<float> rest;        // value per joint where nothing is keyed
    struct Block { std::vector<int> joint; std::vector<u32> key; std::vector<float> v; };   // joints that share their key frames; v[key][joint][comp]
    std::vector<Block> blocks;
};
struct Clip {
    std::string name;
    u64 id = 0;
    float fps = 30, length = 0;     // length in frames
    int tracks = 0, keys = 0;
    Track part[3];
};
struct Pose { std::vector<Mat4> world, skin; };     // per bone: posed matrix, and the matrix that moves the bound vertices
struct ClipRef { u64 id; std::string name; int tracks; float frames; int fit; };    // fit: 2 linked by the game, 1 matches the skeleton, 0 only the number of joints
struct Cinematic {
    std::string name;
    std::vector<u64> actors;        // model ids
    struct Shot { float start, length; std::vector<float> cam; std::vector<std::pair<int, Clip>> actor; };     // cam: 8 floats a frame: rotation, position, field of view
    std::vector<Shot> shots;
    float fps = 30, length = 0;     // seconds
};
Clip parseClip(const u8* p, size_t n);
void poseClip(const Clip& c, const Model& m, float frame, bool rootMotion, Pose& out);

class Archive {
public:
    explicit Archive(const std::string& utf8path);
    std::string path;
    std::vector<Asset> assets;
    const Asset* find(u64 id) const { auto i = index.find(id); return i == index.end() ? nullptr : &assets[i->second]; }
    std::vector<const Asset*> byType(u32 t) const;
    Model loadModel(u64 id, int depth = 0);
    Model loadLevel();              // every placed BSP / SimpleObject / Platform
    size_t placementCount() const;
    GeometryP loadGeometry(u64 id);
    Material loadMaterial(u64 id);
    Effect loadEffect(u64 material);                // the lit passes the game draws the material with
    std::vector<LightKit> lightKits() const;
    Clip loadClip(u64 id) const;
    std::vector<ClipRef> clipsFor(const Model& m) const;      // best fits first
    Cinematic loadCinematic(u64 id) const;
    Bytes raw(u64 id) const { Span s = data(id); return Bytes(s.p, s.p + s.n); }
    TexInfo texInfo(u64 id) const;
    Image loadTexture(u64 id, int face = 0) const;
    Bytes rawBC1(u64 id, int& bw, int& bh) const;   // untiled, little-endian BC1 blocks as stored (bottom row first)
private:
    Bytes file;
    std::unordered_map<u64, size_t> index;
    std::unordered_map<u64, GeometryP> geoCache;
    struct Span { const u8* p; size_t n; };
    Span data(u64 id) const;
    Bytes blocks(const TexInfo& i, int block, int bpb, int face, int& bw, int& bh) const;
    std::vector<Bone> loadSkeleton(u64 id);
};

// ---- utilities ---------------------------------------------------------
FILE* openFile(const std::string& utf8, const char* mode);
void writeFile(const std::string& utf8, const void* p, size_t n);
void makeDirs(const std::string& utf8);
bool fileExists(const std::string& utf8);
Bytes encodePNG(const Image& im);
Bytes encodeTGA(const Image& im);
std::string safeName(const std::string& s);
std::string strf(const char* fmt, ...);
std::string baseName(const std::string& p);

// ---- shaders and skeleton checks ---------------------------------------
struct ShaderFile { std::string suffix, text; bool pixel; };        // ".vert", ".frag", "_pass2.frag", ".txt" (summary)
std::vector<ShaderFile> decompileMaterial(Archive& a, const Material& m);
struct SkeletonIssue { int level, bone; std::string text; };        // 0 note, 1 warning, 2 error; bone -1 = whole model
std::vector<SkeletonIssue> checkSkeleton(const Model& m, std::vector<int>* vertsPerBone = nullptr);

// ---- export ------------------------------------------------------------
struct ExportOptions {
    float scale = 1.0f;
    bool textures = true;
    bool skeleton = true;
    bool vertexColors = false;
    int clips = 0;                  // animations: 0 none, 1 one (clip or clipName), 2 all that belong to the model
    u64 clip = 0;
    std::string clipName;
    bool rootMotion = false;        // keep the movement through space
    bool shaders = true;            // BRRES: build the materials from the game's shaders and save the decompiled code
};
struct ExportFormat { const char* key; const char* label; const char* ext; };
extern const ExportFormat EXPORT_FORMATS[];
extern const int EXPORT_FORMAT_COUNT;
bool formatHasAnimation(const std::string& format);
// Writes <dir>/<name>.<ext> plus side files; returns the main file's path.
std::string exportModel(Archive& a, const Model& m, const std::string& format, const std::string& dir, const std::string& name,
                        const ExportOptions& o);
