#pragma once
#include "core.h"

struct ETex { u64 id; std::string file; Image im; };        // file: name without folder or extension
struct EMat {
    std::string name;
    int diffuse = -1, normal = -1, specular = -1, light = -1, bright = -1;   // -> Scene::tex
    int alpha = 0;
    float specPower = 20, specStrength = 0.5f, bump = 1;
    bool game = false;                                      // the fields below come from the game's shader and render states
    bool blend = false, depthWrite = true;
    int src = 4, dst = 5, cull = 1, alphaRef = 1;           // GX blend factors; cull 0 none, 1 back, 2 front
};
struct EMesh {
    std::string name;
    std::vector<V3> pos, nrm;
    std::vector<V4> tan;                                    // w = handedness
    std::vector<V2> uv0, uv1;
    std::vector<V4> col;
    std::vector<u32> tris;
    std::vector<Geometry::Skin> skin;                       // weights normalised, biggest first
    int mat = 0;
};
struct Scene {
    std::string name;
    std::vector<EMesh> meshes;
    std::vector<EMat> mats;
    std::vector<ETex> tex;
    std::vector<Bone> bones;                                // world bind matrices, unit scale axes
    Mat4 local(int i) const { return bones[i].parent < 0 ? bones[i].world : bones[bones[i].parent].world.inverse() * bones[i].world; }
};

struct AnimKey { double t[3] = { 0, 0, 0 }, q[4] = { 0, 0, 0, 1 }, s[3] = { 1, 1, 1 }; Mat4 matrix() const; };      // relative to the parent
struct EAnim {
    std::string name;
    float fps = 30;
    int frames = 0, bones = 0;
    std::vector<AnimKey> key;                               // [frame * bones + bone]
    const AnimKey& at(int f, int b) const { return key[size_t(f) * bones + b]; }
    bool still(int bone, int what) const;                   // 0 position, 1 rotation, 2 scale: does not change
};
struct Out {                                                // little- or big-endian byte sink
    Bytes b;
    bool be = false;
    size_t pos() const { return b.size(); }
    void raw(const void* p, size_t n) { b.insert(b.end(), (const u8*)p, (const u8*)p + n); }
    void i8(int v) { b.push_back(u8(v)); }
    void i16(int v) { u8 a = u8(v), c = u8(v >> 8); if (be) { i8(c); i8(a); } else { i8(a); i8(c); } }
    void i32(long long v) { if (be) { i16(int(v >> 16)); i16(int(v)); } else { i16(int(v)); i16(int(v >> 16)); } }
    void f32(double d) { float f = float(d); u32 v; memcpy(&v, &f, 4); i32(v); }
    void zero(size_t n) { b.resize(b.size() + n); }
    void align(size_t a) { while (b.size() % a) b.push_back(0); }
    void set32(size_t at, u32 v) { for (int i = 0; i < 4; i++) b[at + i] = u8(v >> (be ? 24 - 8 * i : 8 * i)); }
    void set16(size_t at, u32 v) { b[at] = u8(be ? v >> 8 : v); b[at + 1] = u8(be ? v : v >> 8); }
};
void toEuler(const Mat4& m, double r[3]);                   // R = Rz * Ry * Rx, radians
Scene buildScene(Archive& a, const Model& m, const ExportOptions& o);
// What the Wii's TEV can take over from the game's shaders; writes the decompiled code to dir.
void applyGameShaders(Archive& a, const Model& m, Scene& s, const std::string& dir);
void saveTextures(const Scene& s, const std::string& dir, bool tga);

EAnim bakeClip(const Clip& c, const Model& m, const ExportOptions& o, bool noScale);
std::vector<EAnim> buildAnims(const Archive& a, const Model& m, const ExportOptions& o, bool noScale);
void exportGLTF(const Scene&, const std::vector<EAnim>&, const std::string& path, bool binary);
void exportDAE(const Scene&, const EAnim* anim, const std::string& path, const std::string& texDir);
void exportFBX(const Scene&, const std::vector<EAnim>&, const std::string& path);
void exportSMD(const Scene&, const std::vector<EAnim>&, const std::string& path);
void exportPMX(const Scene&, const std::string& path);
void exportBRRES(Archive& a, const Scene&, const std::string& path);
