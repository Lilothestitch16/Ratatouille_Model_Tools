// OpenGL 3.3 renderer for the 3D view
#pragma once
#include "../src/core.h"

enum ViewMode { VM_MATERIAL, VM_DIFFUSE, VM_NORMALS, VM_NORMALMAP, VM_UV, VM_VCOLOR, VM_LIGHTMAP, VM_WEIGHTS, VM_CLAY, VM_GAME, VM_COUNT };
extern const char* VIEW_MODE_NAMES[VM_COUNT];

struct Camera {
    V3 target{ 0, 0, 0 };
    float yaw = 0.6f, pitch = 0.25f, dist = 5, radius = 1;
    bool film = false;                              // use the camera of a cinematic instead
    V3 filmEye{ 0, 0, 0 }, filmDir{ 0, 0, 1 }, filmUp{ 0, 1, 0 };
    float filmFov = 0.66f;                          // vertical, radians
    V3 forward() const;
    V3 eye() const;
    void view(float m[16]) const;                   // column-major
    void proj(float m[16], float aspect) const;
};
struct RenderOptions {
    int mode = VM_MATERIAL;
    bool wire = false, cull = true, grid = true, bones = false, normals = false, tangents = false, baked = false, normalMap = true, specular = true;
    float lineLen = 0.02f, lightYaw = 0.9f, lightPitch = 0.8f;
    float bg[3] = { 0.16f, 0.17f, 0.19f };
    int bone = -1;                                  // bone shown in the weight view
    int highlight = -1;                             // mesh drawn with a tint
    int uvSet = 0;
    const LightKit* kit = nullptr;                  // lights for the game shaders
    float kitYaw = 0, exposure = 1, time = 0;
    std::vector<Mat4> pose, skin;                   // posed bone matrices and what they do to the vertices, empty = bind pose
    bool boneAxes = true;
};
struct SceneItem { const Model* model; const Pose* pose; bool baked; };      // more models in the same view
struct RenderStats { int gameMeshes = 0, fallback = 0; std::string note; };
extern RenderStats renderStats;                     // of the last frame, for the Game shaders mode
struct GpuTexture { unsigned id = 0; int w = 0, h = 0, alpha = 0; bool failed = false, clear = false; };

bool renderInit(std::string& err);
void renderClear();                                 // drop everything belonging to the current archive
const LightKit& defaultLightKit();
V3 lightDirection(const float angle[3], float yaw); // towards the light
GpuTexture* gpuTexture(Archive& a, u64 id);
unsigned renderScene(Archive& a, const Model& m, const std::vector<char>& hidden, const Camera& c, const RenderOptions& o, int w, int h,
                     const std::vector<SceneItem>& more = {});
void project(const Camera& c, V3 p, float w, float h, float& x, float& y, float& z);
bool saveView(const std::string& path);             // last rendered frame as PNG
