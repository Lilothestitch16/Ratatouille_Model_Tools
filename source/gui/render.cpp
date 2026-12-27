#include <windows.h>
#include <GL/gl.h>
#include "render.h"
#include "../src/xenos.h"

#ifndef APIENTRYP
#define APIENTRYP APIENTRY*
#endif
typedef char GLchar;
typedef ptrdiff_t GLsizeiptr_;
#define GLFUNCS \
 X(void, GenVertexArrays, (GLsizei, GLuint*)) X(void, BindVertexArray, (GLuint)) X(void, DeleteVertexArrays, (GLsizei, const GLuint*)) \
 X(void, GenBuffers, (GLsizei, GLuint*)) X(void, BindBuffer, (GLenum, GLuint)) X(void, DeleteBuffers, (GLsizei, const GLuint*)) \
 X(void, BufferData, (GLenum, GLsizeiptr_, const void*, GLenum)) X(void, VertexAttribPointer, (GLuint, GLint, GLenum, GLboolean, GLsizei, const void*)) \
 X(void, VertexAttribIPointer, (GLuint, GLint, GLenum, GLsizei, const void*)) X(void, EnableVertexAttribArray, (GLuint)) \
 X(GLuint, CreateShader, (GLenum)) X(void, ShaderSource, (GLuint, GLsizei, const GLchar* const*, const GLint*)) X(void, CompileShader, (GLuint)) \
 X(void, GetShaderiv, (GLuint, GLenum, GLint*)) X(void, GetShaderInfoLog, (GLuint, GLsizei, GLsizei*, GLchar*)) X(GLuint, CreateProgram, ()) \
 X(void, AttachShader, (GLuint, GLuint)) X(void, DeleteProgram, (GLuint)) X(void, LinkProgram, (GLuint)) X(void, GetProgramiv, (GLuint, GLenum, GLint*)) \
 X(void, GetProgramInfoLog, (GLuint, GLsizei, GLsizei*, GLchar*)) X(void, UseProgram, (GLuint)) X(GLint, GetUniformLocation, (GLuint, const GLchar*)) \
 X(void, Uniform1i, (GLint, GLint)) X(void, Uniform1f, (GLint, GLfloat)) X(void, Uniform3f, (GLint, GLfloat, GLfloat, GLfloat)) \
 X(void, Uniform2f, (GLint, GLfloat, GLfloat)) X(void, Uniform4fv, (GLint, GLsizei, const GLfloat*)) X(void, Uniform1iv, (GLint, GLsizei, const GLint*)) \
 X(void, Uniform4f, (GLint, GLfloat, GLfloat, GLfloat, GLfloat)) X(void, UniformMatrix4fv, (GLint, GLsizei, GLboolean, const GLfloat*)) \
 X(void, UniformMatrix3fv, (GLint, GLsizei, GLboolean, const GLfloat*)) X(void, ActiveTexture_, (GLenum)) X(void, GenerateMipmap, (GLenum)) \
 X(void, GenFramebuffers, (GLsizei, GLuint*)) X(void, BindFramebuffer, (GLenum, GLuint)) X(void, FramebufferTexture2D, (GLenum, GLenum, GLenum, GLuint, GLint)) \
 X(void, GenRenderbuffers, (GLsizei, GLuint*)) X(void, BindRenderbuffer, (GLenum, GLuint)) X(void, RenderbufferStorageMultisample, (GLenum, GLsizei, GLenum, GLsizei, GLsizei)) \
 X(void, FramebufferRenderbuffer, (GLenum, GLenum, GLenum, GLuint)) X(GLenum, CheckFramebufferStatus, (GLenum)) \
 X(void, BlitFramebuffer, (GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum))
#define X(r, n, a) static r (APIENTRY* p##n) a;
GLFUNCS
#undef X

const char* VIEW_MODE_NAMES[VM_COUNT] = { "Material (lit)", "Diffuse texture", "Game normals", "Normals + normal map", "UV checker", "Vertex colours", "Lightmap", "Skin weights", "Clay", "Game shaders" };
RenderStats renderStats;

static const char* VS = R"(#version 330 core
layout(location=0) in vec3 aPos; layout(location=1) in vec3 aNrm; layout(location=2) in vec3 aTan; layout(location=3) in vec4 aUV;
layout(location=4) in vec4 aCol; layout(location=5) in ivec4 aJ; layout(location=6) in vec4 aW;
uniform mat4 uModel, uVP; uniform mat3 uNM; uniform int uBone, uRigid; uniform sampler2D uPal; uniform bool uSkin;
vec3 posed(vec4 p) {
    if (!uSkin) return p.xyz;
    vec3 o = vec3(0.0);
    for (int i = 0; i < 4; i++) if (aJ[i] >= 0) { int k = aJ[i] * 3; o += aW[i] * vec3(dot(texelFetch(uPal, ivec2(k, 0), 0), p), dot(texelFetch(uPal, ivec2(k + 1, 0), 0), p), dot(texelFetch(uPal, ivec2(k + 2, 0), 0), p)); }
    return o;
}
out vec3 vP, vN, vT; out vec4 vUV, vC; out float vW;
void main() {
    vec4 p = uModel * vec4(posed(vec4(aPos, 1.0)), 1.0); vP = p.xyz; vN = uNM * posed(vec4(aNrm, 0.0)); vT = mat3(uModel) * posed(vec4(aTan, 0.0)); vUV = aUV; vC = aCol;
    vW = 0.0; for (int i = 0; i < 4; i++) if (aJ[i] == uBone) vW += aW[i];
    if (uRigid >= 0) vW = uRigid == uBone ? 1.0 : 0.0;
    gl_Position = uVP * p;
})";
static const char* FS = R"(#version 330 core
in vec3 vP, vN, vT; in vec4 vUV, vC; in float vW; out vec4 o;
uniform int uMode, uHas, uUVSet; uniform vec3 uEye, uLight; uniform vec4 uTint, uSpec; uniform float uCut; uniform bool uBlend;
uniform sampler2D tDiff, tNrm, tSpec, tLight, tBright;
vec3 bump(vec3 N) {
    if ((uHas & 2) == 0) return N;
    vec2 a = dFdx(vUV.xy), b = dFdy(vUV.xy); vec3 p = dFdx(vP), q = dFdy(vP);
    vec3 T = dot(vT, vT) > 1e-6 ? normalize(vT - N * dot(N, vT)) : vec3(0.0);
    float det = a.x * b.y - a.y * b.x; vec3 dPdv = (q * a.x - p * b.x) * (det < 0.0 ? -1.0 : 1.0);
    if (dot(T, T) < 0.5) { T = (p * b.y - q * a.y) * (det < 0.0 ? -1.0 : 1.0); T = T - N * dot(N, T); if (dot(T, T) < 1e-20) return N; T = normalize(T); }
    vec3 B = cross(N, T); if (dot(B, dPdv) < 0.0) B = -B;
    vec3 n = texture(tNrm, vUV.xy).xyz * 2.0 - 1.0; n.xy *= uSpec.z;
    return normalize(T * n.x + B * n.y + N * n.z);
}
void main() {
    vec3 N = normalize(vN); if (!gl_FrontFacing) N = -N;
    vec4 d = (uHas & 1) != 0 ? texture(tDiff, vUV.xy) : vec4(0.75, 0.75, 0.75, 1.0);
    if (uCut > 0.0 && d.a < uCut) discard;
    float a = uBlend ? d.a : 1.0; vec3 L = normalize(uLight), V = normalize(uEye - vP), c;
    if (uMode == 0) {
        N = bump(N); vec3 base = d.rgb;
        if ((uHas & 32) != 0) base *= vC.rgb * 2.0;
        if ((uHas & 64) != 0) base *= texture(tLight, vUV.zw).rgb * 2.0;
        float dif = max(dot(N, L), 0.0), fill = 0.5 + 0.5 * N.y;
        vec3 s = (uHas & 4) != 0 ? texture(tSpec, vUV.xy).rgb : vec3(0.0);
        c = base * (0.32 + 0.22 * fill + 0.62 * dif) + s * pow(max(dot(N, normalize(L + V)), 0.0), uSpec.x) * uSpec.y * 0.45;
        if ((uHas & 16) != 0) c += base * texture(tBright, vUV.zw).rgb;
    } else if (uMode == 1) c = d.rgb;
    else if (uMode == 2) c = N * 0.5 + 0.5;
    else if (uMode == 3) c = bump(N) * 0.5 + 0.5;
    else if (uMode == 4) {
        vec2 uv = uUVSet == 1 ? vUV.zw : vUV.xy; vec2 g = floor(uv * 8.0); float k = mod(g.x + g.y, 2.0);
        c = mix(vec3(0.22), vec3(fract(uv), 0.55), k * 0.75 + 0.2) * (0.6 + 0.4 * max(dot(N, L), 0.0));
    } else if (uMode == 5) c = (uHas & 8) != 0 ? vC.rgb : vec3(0.25, 0.1, 0.25);
    else if (uMode == 6) c = (uHas & 128) != 0 ? texture(tLight, vUV.zw).rgb : vec3(0.25, 0.1, 0.25);
    else if (uMode == 7) { c = clamp(vec3(vW * 2.0 - 0.6, 1.0 - abs(vW * 2.0 - 1.0), 0.9 - vW * 1.8), 0.0, 1.0); c = mix(vec3(0.05, 0.05, 0.3), c, min(1.0, vW * 8.0)) * (0.5 + 0.5 * max(dot(N, L), 0.0)); }
    else c = vec3(0.72, 0.70, 0.67) * (0.35 + 0.65 * max(dot(N, L), 0.0));
    if (uMode != 0 && uMode != 1) a = 1.0;
    o = vec4(mix(c, uTint.rgb, uTint.a), a);
})";
static const char* LINE_VS = R"(#version 330 core
layout(location=0) in vec3 aPos; layout(location=1) in vec3 aNrm; layout(location=2) in vec3 aTan;
layout(location=5) in ivec4 aJ; layout(location=6) in vec4 aW;
uniform mat4 uModel; uniform mat3 uNM; uniform int uWhich; uniform sampler2D uPal; uniform bool uSkin; out vec3 gN;
vec3 posed(vec4 p) {
    if (!uSkin) return p.xyz;
    vec3 o = vec3(0.0);
    for (int i = 0; i < 4; i++) if (aJ[i] >= 0) { int k = aJ[i] * 3; o += aW[i] * vec3(dot(texelFetch(uPal, ivec2(k, 0), 0), p), dot(texelFetch(uPal, ivec2(k + 1, 0), 0), p), dot(texelFetch(uPal, ivec2(k + 2, 0), 0), p)); }
    return o;
}
void main() { gl_Position = uModel * vec4(posed(vec4(aPos, 1.0)), 1.0); vec3 n = uWhich == 0 ? uNM * posed(vec4(aNrm, 0.0)) : mat3(uModel) * posed(vec4(aTan, 0.0)); gN = dot(n, n) > 0.0 ? normalize(n) : vec3(0.0); })";
static const char* LINE_GS = R"(#version 330 core
layout(points) in; layout(line_strip, max_vertices=2) out; in vec3 gN[]; uniform mat4 uVP; uniform float uLen;
void main() { gl_Position = uVP * gl_in[0].gl_Position; EmitVertex(); gl_Position = uVP * (gl_in[0].gl_Position + vec4(gN[0] * uLen, 0.0)); EmitVertex(); EndPrimitive(); })";
static const char* FLAT_VS = "#version 330 core\nlayout(location=0) in vec3 aPos; layout(location=4) in vec4 aCol; uniform mat4 uVP; out vec4 vC; void main(){ gl_Position = uVP * vec4(aPos, 1.0); vC = aCol; }";
static const char* FLAT_FS = "#version 330 core\nin vec4 vC; out vec4 o; void main(){ o = vC; }";
static const char* SOLID_FS = "#version 330 core\nuniform vec4 uTint; out vec4 o; void main(){ o = uTint; }";

struct GpuMesh { GLuint vao, vbo, ibo; GLsizei n, verts; };
static GLuint progMain, progWire, progLine, progFlat, lineVao, lineVbo, white, flatNormal, blackCube, palette;
static GLuint fboMs, rbCol, rbDepth, fboTex, colTex;
static int fbW, fbH, samples = 4;
static std::map<u64, GpuMesh> meshes;
static std::map<u64, GpuTexture> textures;
static std::map<std::pair<GLuint, std::string>, GLint> locs;

static GLint U(GLuint p, const char* n) {
    auto k = std::make_pair(p, std::string(n));
    auto i = locs.find(k);
    return i != locs.end() ? i->second : locs[k] = pGetUniformLocation(p, n);
}
static void gameClear();
static GLuint program(std::initializer_list<std::pair<GLenum, const char*>> parts, std::string& err) {
    GLuint p = pCreateProgram();
    char log[2048] = "";
    GLint ok;
    for (auto& s : parts) {
        GLuint h = pCreateShader(s.first);
        pShaderSource(h, 1, &s.second, nullptr);
        pCompileShader(h);
        pGetShaderiv(h, 0x8B81, &ok);
        if (!ok) { pGetShaderInfoLog(h, sizeof log, nullptr, log); err += log; }
        pAttachShader(p, h);
    }
    pLinkProgram(p);
    pGetProgramiv(p, 0x8B82, &ok);
    if (!ok) { pGetProgramInfoLog(p, sizeof log, nullptr, log); err += log; }
    return p;
}
bool renderInit(std::string& err) {
#define X(r, n, a) { std::string s = std::string("gl") + #n; if (s.back() == '_') s.pop_back(); p##n = (decltype(p##n))(void*)wglGetProcAddress(s.c_str()); if (!p##n) { err = s + " is missing: OpenGL 3.3 is required"; return false; } }
    GLFUNCS
#undef X
    progMain = program({ { 0x8B31, VS }, { 0x8B30, FS } }, err);
    progWire = program({ { 0x8B31, VS }, { 0x8B30, SOLID_FS } }, err);
    progLine = program({ { 0x8B31, LINE_VS }, { 0x8DD9, LINE_GS }, { 0x8B30, SOLID_FS } }, err);
    progFlat = program({ { 0x8B31, FLAT_VS }, { 0x8B30, FLAT_FS } }, err);
    if (!err.empty()) return false;
    pGenVertexArrays(1, &lineVao); pGenBuffers(1, &lineVbo);
    pBindVertexArray(lineVao); pBindBuffer(0x8892, lineVbo);
    pVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 28, nullptr); pEnableVertexAttribArray(0);
    pVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, 28, (void*)12); pEnableVertexAttribArray(4);
    pBindVertexArray(0);
    glGenTextures(1, &white); glBindTexture(GL_TEXTURE_2D, white);
    u32 px = 0xFFFFFFFF; glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, &px);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glGenTextures(1, &flatNormal); glBindTexture(GL_TEXTURE_2D, flatNormal);
    px = 0xFFFF8080; glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, &px); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glGenTextures(1, &blackCube); glBindTexture(0x8513, blackCube);
    px = 0xFF000000; for (int f = 0; f < 6; f++) glTexImage2D(0x8515 + f, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, &px);
    glTexParameteri(0x8513, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glGenTextures(1, &palette); glBindTexture(GL_TEXTURE_2D, palette);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, 0x8814, 2048, 1, 0, GL_RGBA, GL_FLOAT, nullptr);
    GLint ms = 0; glGetIntegerv(0x8D57, &ms); samples = std::min(4, ms);
    pGenFramebuffers(1, &fboMs); pGenFramebuffers(1, &fboTex); pGenRenderbuffers(1, &rbCol); pGenRenderbuffers(1, &rbDepth); glGenTextures(1, &colTex);
    return true;
}
void renderClear() {
    for (auto& m : meshes) { pDeleteVertexArrays(1, &m.second.vao); pDeleteBuffers(1, &m.second.vbo); pDeleteBuffers(1, &m.second.ibo); }
    for (auto& t : textures) if (t.second.id) glDeleteTextures(1, &t.second.id);
    meshes.clear(); textures.clear();
    gameClear();
}
GpuTexture* gpuTexture(Archive& a, u64 id) {
    if (!id) return nullptr;
    auto it = textures.find(id);
    if (it != textures.end()) return it->second.failed ? nullptr : &it->second;
    GpuTexture& t = textures[id];
    try {
        Image im = a.loadTexture(id);
        Bytes f(im.rgba.size());
        for (int y = 0; y < im.h; y++) memcpy(&f[size_t(y) * im.w * 4], &im.rgba[size_t(im.h - 1 - y) * im.w * 4], im.w * 4);
        t.w = im.w; t.h = im.h; t.alpha = im.alpha; t.clear = im.clear;
        glGenTextures(1, &t.id); glBindTexture(GL_TEXTURE_2D, t.id);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1); glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, im.w, im.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, f.data());
        pGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameterf(GL_TEXTURE_2D, 0x84FE, 8.0f);
        return &t;
    } catch (std::exception&) { t.failed = true; return nullptr; }
}
static GpuMesh& gpuMesh(const Geometry& g) {
    auto it = meshes.find(g.id);
    if (it != meshes.end()) return it->second;
    struct V { V3 p, n, t; float tw; float uv[4]; V4 c; s32 j[4]; float w[4]; };
    std::vector<V> v(g.pos.size());
    for (size_t i = 0; i < v.size(); i++) {
        V& x = v[i];
        memset(&x, 0, sizeof x);
        x.p = g.pos[i]; x.n = g.nrm[i]; if (!g.tan.empty()) x.t = g.tan[i];
        x.tw = i < g.tanW.size() ? g.tanW[i] : 1;
        x.uv[0] = g.uv0[i].x; x.uv[1] = g.uv0[i].y;
        if (!g.uv1.empty()) { x.uv[2] = g.uv1[i].x; x.uv[3] = g.uv1[i].y; }
        x.c = g.col.empty() ? V4{ 1, 1, 1, 1 } : g.col[i];
        if (!g.skin.empty()) for (int k = 0; k < 4; k++) { x.j[k] = g.skin[i].w[k] > 0 ? g.skin[i].j[k] : -1; x.w[k] = g.skin[i].w[k]; } else x.w[0] = 1;
    }
    GpuMesh m{};
    m.n = GLsizei(g.tris.size()); m.verts = GLsizei(v.size());
    pGenVertexArrays(1, &m.vao); pGenBuffers(1, &m.vbo); pGenBuffers(1, &m.ibo);
    pBindVertexArray(m.vao);
    pBindBuffer(0x8892, m.vbo); pBufferData(0x8892, v.size() * sizeof(V), v.data(), 0x88E4);
    pBindBuffer(0x8893, m.ibo); pBufferData(0x8893, g.tris.size() * 4, g.tris.data(), 0x88E4);
    int off = 0, k = 0;
    for (int c : { 3, 3, 4, 4, 4 }) { pVertexAttribPointer(k, c, GL_FLOAT, GL_FALSE, sizeof(V), (void*)(size_t)off); pEnableVertexAttribArray(k++); off += c * 4; }
    pVertexAttribIPointer(5, 4, GL_INT, sizeof(V), (void*)(size_t)off); pEnableVertexAttribArray(5); off += 16;
    pVertexAttribPointer(6, 4, GL_FLOAT, GL_FALSE, sizeof(V), (void*)(size_t)off); pEnableVertexAttribArray(6);
    pBindVertexArray(0);
    return meshes[g.id] = m;
}

// ---- camera ----
V3 Camera::eye() const { return film ? filmEye : target + V3{ sinf(yaw) * cosf(pitch), sinf(pitch), cosf(yaw) * cosf(pitch) } * dist; }
V3 Camera::forward() const { return film ? filmDir : normalize(target - eye()); }
void Camera::view(float m[16]) const {
    V3 f = forward(), s = normalize(cross(f, film ? filmUp : V3{ 0, 1, 0 })), u = cross(s, f), e = eye();
    float r[16] = { s.x, u.x, -f.x, 0, s.y, u.y, -f.y, 0, s.z, u.z, -f.z, 0, -dot(s, e), -dot(u, e), dot(f, e), 1 };
    memcpy(m, r, sizeof r);
}
void Camera::proj(float m[16], float aspect) const {
    float n = std::max(dist * 0.01f, radius * 0.0005f), f = dist * 4 + radius * 40, t = 1 / tanf(0.4f);
    if (film) { n = 0.1f; f = 4000; t = 1 / tanf(filmFov / 2); }
    float r[16] = { t / aspect, 0, 0, 0, 0, t, 0, 0, 0, 0, (f + n) / (n - f), -1, 0, 0, 2 * f * n / (n - f), 0 };
    memcpy(m, r, sizeof r);
}
static void mul(const float a[16], const float b[16], float o[16]) {
    for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++) { o[c * 4 + r] = 0; for (int k = 0; k < 4; k++) o[c * 4 + r] += a[k * 4 + r] * b[c * 4 + k]; }
}
void project(const Camera& c, V3 p, float w, float h, float& x, float& y, float& z) {
    float v[16], pr[16], m[16];
    c.view(v); c.proj(pr, w / h); mul(pr, v, m);
    float q[4];
    for (int r = 0; r < 4; r++) q[r] = m[r] * p.x + m[4 + r] * p.y + m[8 + r] * p.z + m[12 + r];
    z = q[3];
    if (fabsf(z) < 1e-9f) z = 1e-9f;
    x = (q[0] / z * 0.5f + 0.5f) * w; y = (0.5f - q[1] / z * 0.5f) * h;
}

// ---- the game's own shaders ----
struct GameProg { GLuint p = 0; XenosShader vs, ps; std::string err; };
static std::map<std::string, GameProg> gameProgs;               // shader pair + vertex layout
static std::map<u64, Effect> effects;                           // by material
static std::map<u64, std::string> effectErr;
static std::map<u64, GLuint> cubes;
static void gameClear() {
    for (auto& g : gameProgs) if (g.second.p) pDeleteProgram(g.second.p);
    for (auto& c : cubes) if (c.second != blackCube) glDeleteTextures(1, &c.second);
    gameProgs.clear(); effects.clear(); effectErr.clear(); cubes.clear(); locs.clear();
}
static GLuint gpuCube(Archive& a, u64 id) {
    auto it = cubes.find(id);
    if (it != cubes.end()) return it->second;
    GLuint t = blackCube;
    try {
        if (id && a.texInfo(id).dim == 3) {
            Image im[6];
            for (int f = 0; f < 6; f++) im[f] = a.loadTexture(id, f);
            glGenTextures(1, &t); glBindTexture(0x8513, t); glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
            for (int f = 0; f < 6; f++) {                       // rows in the order they are stored, like every other texture here
                Bytes b(im[f].rgba.size());
                for (int y = 0; y < im[f].h; y++) memcpy(&b[size_t(y) * im[f].w * 4], &im[f].rgba[size_t(im[f].h - 1 - y) * im[f].w * 4], im[f].w * 4);
                glTexImage2D(0x8515 + f, 0, GL_RGBA, im[f].w, im[f].h, 0, GL_RGBA, GL_UNSIGNED_BYTE, b.data());
            }
            pGenerateMipmap(0x8513);
            glTexParameteri(0x8513, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR); glTexParameteri(0x8513, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(0x8513, GL_TEXTURE_WRAP_S, 0x812F); glTexParameteri(0x8513, GL_TEXTURE_WRAP_T, 0x812F); glTexParameteri(0x8513, 0x8072, 0x812F);
        }
    } catch (std::exception&) { t = blackCube; }
    return cubes[id] = t;
}
static std::string layoutKey(u64 pair, const std::vector<std::pair<u8, u8>>& in) {
    std::string k = strf("%08X%08X", u32(pair >> 32), u32(pair));
    for (auto& i : in) k += strf(",%d:%d", i.first, i.second);
    return k;
}
static GameProg& gameProg(Archive& a, const FxPass& P, const std::vector<std::pair<u8, u8>>& in) {
    std::string key = layoutKey(P.pair, in);
    auto it = gameProgs.find(key);
    if (it != gameProgs.end()) return it->second;
    GameProg& G = gameProgs[key];
    try {
        Bytes v = a.raw(P.vs), f = a.raw(P.ps);
        G.vs = translateXenos(v.data(), v.size()); G.ps = translateXenos(f.data(), f.size());
        const bool own = G.vs.find("bonePalette") != nullptr;   // the shader skins by itself; other skinned meshes were posed on the CPU
        auto attr = [&](XenosShader::Semantic s) -> std::string {
            int role = VR_NONE;
            for (auto& i : in) if (i.first == (s.usage << 4 | s.index)) role = i.second;
            switch (role) {
            case VR_POS: return own ? "vec4(aPos, 1.0)" : "vec4(posed(vec4(aPos, 1.0)), 1.0)";
            case VR_NRM: return own ? "vec4(aNrm, 1.0)" : "vec4(posed(vec4(aNrm, 0.0)), 1.0)";
            case VR_TAN: return own ? "aTan" : "vec4(posed(vec4(aTan.xyz, 0.0)), aTan.w)";
            case VR_UV0: return "vec4(aUV.xy, 0.0, 1.0)";
            case VR_UV1: return "vec4(aUV.zw, 0.0, 1.0)";
            case VR_COL: return "aCol";
            case VR_WEIGHTS: return "aW";
            case VR_JOINTS: return "vec4(max(aJ, ivec4(0)))";
            }
            return "vec4(0.0, 0.0, 0.0, 1.0)";                  // what Direct3D supplies for a missing stream
        };
        std::string vsrc = glslSource(G.vs, G.ps, attr, true), fsrc = glslSource(G.ps, G.vs, nullptr, true);
        G.p = program({ { 0x8B31, vsrc.c_str() }, { 0x8B30, fsrc.c_str() } }, G.err);
        if (!G.err.empty()) { pDeleteProgram(G.p); G.p = 0; }
    } catch (std::exception& e) { G.err = e.what(); }
    return G;
}
V3 lightDirection(const float a[3], float yaw) {
    // the angles are yaw, pitch and roll; the key lights of all kits then shine downwards, and the facing follows the levels' baked light
    V3 d{ -cosf(a[1]) * sinf(a[0]), -sinf(a[1]), -cosf(a[1]) * cosf(a[0]) };
    float c = cosf(yaw), s = sinf(yaw);
    return { d.x * c + d.z * s, d.y, d.z * c - d.x * s };
}
const LightKit& defaultLightKit() {
    // CTXX_CourtyardPlayer from CT1X.ho, for archives that hold no light kit
    static const LightKit k = { "Courtyard player lights (from CT1X)", { .107f, .111f, .121f }, {
        { { .392f, .4f, .335f }, { 2.168f, 1.535f, .785f } }, { { .265f, .282f, .32f }, { -1.604f, -.845f, -.17f } }, { { .241f, .266f, .32f }, { -2.889f, -.932f, -.672f } },
        { { .32f, .307f, .295f }, { 2.381f, -.854f, -.83f } }, { { .36f, .36f, .36f }, { 0, -.49f, -.576f } } } };
    return k;
}
struct GameFrame { const float* vp; V3 eye; const RenderOptions* o; };
static void setConstants(const XenosShader& s, const char* name, GLuint prog, const GameFrame& F, const MeshInst& mi, const Material& mt, const FxPass& P) {
    std::vector<float> c(size_t(s.floatRegs) * 4, 0.f);
    for (auto& l : s.literals) if (l.first < s.floatRegs) memcpy(&c[l.first * 4], &l.second, 16);
    int bools[8] = {};
    const LightKit& kit = F.o->kit ? *F.o->kit : defaultLightKit();
    for (auto& k : s.consts) {
        if (k.set != 2 || k.reg >= s.floatRegs) continue;
        float* d = &c[k.reg * 4];
        const int room = std::min(k.count, s.floatRegs - k.reg) * 4;
        for (int i = 0; i < room && i < int(k.def.size()); i++) d[i] = k.def[i];
        auto put = [&](int r, float x, float y, float z, float w) { if (4 * r + 3 < room) { d[4 * r] = x; d[4 * r + 1] = y; d[4 * r + 2] = z; d[4 * r + 3] = w; } };
        const std::vector<float>* v = nullptr;
        auto i1 = P.params.find(k.name); if (i1 != P.params.end()) v = &i1->second;
        auto i2 = mt.params.find(k.name); if (!v && i2 != mt.params.end()) v = &i2->second;
        const std::string& n = k.name;
        if (v) for (int i = 0; i < room && i < int(v->size()); i++) d[i] = (*v)[i];
        else if (n == "worldMatrix" || n == "vsObjectMat") for (int r = 0; r < 3; r++) put(r, float(mi.matrix.m[r][0]), float(mi.matrix.m[r][1]), float(mi.matrix.m[r][2]), float(mi.matrix.m[r][3]));
        else if (n == "viewProj" || n == "vsViewProjMat") {     // rows, with Direct3D's 0..w depth range
            for (int r = 0; r < 4; r++) { const float* m = F.vp; if (r == 2) put(r, (m[2] + m[3]) / 2, (m[6] + m[7]) / 2, (m[10] + m[11]) / 2, (m[14] + m[15]) / 2); else put(r, m[r], m[4 + r], m[8 + r], m[12 + r]); }
        }
        else if (n == "worldCameraPos") put(0, F.eye.x, F.eye.y, F.eye.z, 1);
        else if (n == "FogLerpParams") put(0, 1, 0, 0, 0);      // no fog
        else if (n == "FogColor") put(0, 0, 0, 0, 0);
        else if (n == "boneOffset") put(0, .5f / 2048, .5f, 3.f / 2048, 0);
        else if (n == "time") put(0, F.o->time, F.o->time, F.o->time, F.o->time);
        else if (n == "uvMatrix1") { put(0, 1, 0, 0, 0); put(1, 0, 1, 0, 0); }
        else if (n == "g_ambientColor") put(0, kit.ambient[0], kit.ambient[1], kit.ambient[2], 0);
        else if (n == "g_lightKit") {
            int fill = k.count == 3 ? -1 : k.count == 6 ? 0 : 3;
            if (k.count != 6) {
                V3 q = lightDirection(kit.light[4].angle, F.o->kitYaw);
                put(0, 1, 1, 1, 1); put(1, kit.light[4].color[0], kit.light[4].color[1], kit.light[4].color[2], 0); put(2, q.x, q.y, q.z, 0);
            }
            if (fill >= 0) for (int l = 0; l < 4; l++) {        // four lights side by side: r, g, b, x, y, z
                V3 q = lightDirection(kit.light[l].angle, F.o->kitYaw);
                const float e[6] = { kit.light[l].color[0], kit.light[l].color[1], kit.light[l].color[2], q.x, q.y, q.z };
                for (int r = 0; r < 6; r++) if (4 * (fill + r) + l < room) d[4 * (fill + r) + l] = e[r];
            }
        } else if (k.def.empty() && n == "colorMultiplier") put(0, 1, 1, 1, 1);
    }
    pUniform4fv(U(prog, (std::string(name) + "C[0]").c_str()), s.floatRegs, c.data());
    pUniform1iv(U(prog, (std::string(name) + "B[0]").c_str()), 8, bools);
}
static void bindSamplers(Archive& a, const XenosShader& s, const Material& mt, const FxPass& P, GLuint prog) {
    for (auto& q : s.samplers) {
        const int unit = s.pixel ? q.first : 15;
        std::string n;
        for (auto& k : s.consts) if (k.set == 3 && k.reg == (s.pixel ? q.first : q.first - 16)) n = k.name;
        pUniform1i(U(prog, strf("%sS%d", s.pixel ? "ps" : "vs", q.first).c_str()), unit);
        if (!s.pixel) continue;                                 // the bone palette stays bound
        u64 id = 0;
        auto i1 = P.tex.find(n); if (i1 != P.tex.end()) id = i1->second;
        auto i2 = mt.tex.find(n); if (!id && i2 != mt.tex.end()) id = i2->second;
        pActiveTexture_(0x84C0 + unit);
        if (q.second == 3) glBindTexture(0x8513, gpuCube(a, id));
        else { GpuTexture* t = gpuTexture(a, id); glBindTexture(GL_TEXTURE_2D, t ? t->id : n == "normalMap" ? flatNormal : white); }
    }
}
static GLenum blendFactor(u32 v) {
    switch (v) { case 0: return GL_ZERO; case 1: return GL_ONE; case 4: return GL_SRC_COLOR; case 5: return GL_ONE_MINUS_SRC_COLOR; case 6: return GL_SRC_ALPHA; case 7: return GL_ONE_MINUS_SRC_ALPHA;
                 case 8: return GL_DST_COLOR; case 9: return GL_ONE_MINUS_DST_COLOR; case 10: return GL_DST_ALPHA; case 11: return GL_ONE_MINUS_DST_ALPHA; }
    return GL_ONE;
}
// Draws every mesh its effect allows; returns which meshes were handled.
static std::vector<char> drawGame(Archive& a, const Model& m, const std::vector<char>& hidden, const Camera& cam, const RenderOptions& o, const std::vector<Mat4>& skin, int highlight, const float vp[16], bool blended, std::vector<char> done) {
    GameFrame F{ vp, cam.eye(), &o };
    std::vector<std::pair<float, size_t>> order;
    V3 fwd = cam.forward();
    if (done.empty()) done.assign(m.meshes.size(), 0);
    for (size_t i = 0; i < m.meshes.size(); i++) {
        if (i < hidden.size() && hidden[i]) continue;
        const Material& mt = m.materials[m.meshes[i].material];
        if (!effects.count(mt.id)) { try { effects[mt.id] = a.loadEffect(mt.id); } catch (std::exception& e) { effects[mt.id]; effectErr[mt.id] = e.what(); } }
        const Effect& E = effects[mt.id];
        if (E.passes.empty()) { if (!blended) { renderStats.fallback++; renderStats.note = effectErr.count(mt.id) ? effectErr[mt.id] : "no lit pass"; } continue; }
        auto s = E.passes[0].state.find(0x3C);
        bool isBlend = s != E.passes[0].state.end() && s->second;
        if (isBlend != blended) continue;
        const Geometry& g = *m.meshes[i].geo;
        order.push_back({ isBlend ? -dot(m.meshes[i].matrix.point(g.pos[g.pos.size() / 2]) - F.eye, fwd) : 0.f, i });
    }
    std::stable_sort(order.begin(), order.end(), [](const std::pair<float, size_t>& x, const std::pair<float, size_t>& y) { return x.first < y.first; });
    for (auto& q : order) {
        MeshInst mi = m.meshes[q.second];
        if (mi.bone >= 0 && size_t(mi.bone) < skin.size()) mi.matrix = skin[mi.bone] * mi.matrix;
        const Geometry& g = *mi.geo;
        const Material& mt = m.materials[mi.material];
        const Effect& E = effects[mt.id];
        GpuMesh& gm = gpuMesh(g);
        // the outline passes only run while the game highlights an object
        const size_t passes = E.technique == "Standard_with_Outline" ? 1 : E.passes.size();
        for (size_t k = 0; k < passes; k++) {
            const FxPass& P = E.passes[k];
            if (size_t(P.record) >= g.inputs.size()) continue;
            GameProg& G = gameProg(a, P, g.inputs[P.record]);
            if (!G.p) { renderStats.note = G.err; if (k == 0) { renderStats.fallback++; break; } continue; }
            if (k == 0) { done[q.second] = 1; renderStats.gameMeshes++; }
            auto st = [&](int key, u32 def) { auto s = P.state.find(key); return s == P.state.end() ? def : s->second; };
            pUseProgram(G.p);
            pUniform1i(U(G.p, "uPal"), 15); pUniform1i(U(G.p, "uSkin"), !g.skin.empty() && !skin.empty());
            pUniform1f(U(G.p, "uExposure"), o.exposure);
            if (int(q.second) == highlight) pUniform4f(U(G.p, "uTint"), 1, .55f, .1f, .35f); else pUniform4f(U(G.p, "uTint"), 0, 0, 0, 0);
            GpuTexture* dt = gpuTexture(a, mt.diffuse());
            float ref = dt && dt->clear && !mt.renderState ? 0 : st(0x60, 1) ? float(st(0x64, 0) & 255) : 0;
            pUniform2f(U(G.p, "uAlphaTest"), ref > 0 ? (ref + (st(0x68, 6) == 4 ? .5f : -.5f)) / 255.f : -1.f, 0);
            setConstants(G.vs, "vs", G.p, F, mi, mt, P); setConstants(G.ps, "ps", G.p, F, mi, mt, P);
            bindSamplers(a, G.vs, mt, P, G.p); bindSamplers(a, G.ps, mt, P, G.p);
            if (st(0x28, 1)) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
            glDepthMask(st(0x30, 1) ? GL_TRUE : GL_FALSE); glDepthFunc(GL_LEQUAL);
            if (st(0x3C, 0)) { glEnable(GL_BLEND); glBlendFunc(blendFactor(st(0x48, 1)), blendFactor(st(0x4C, 0))); } else glDisable(GL_BLEND);
            u32 cw = st(0xD4, 15), cull = st(0x38, 2);
            glColorMask(cw & 1, cw >> 1 & 1, cw >> 2 & 1, GL_FALSE);
            if (cull && (o.cull || P.state.count(0x38))) { glEnable(GL_CULL_FACE); glCullFace(GL_BACK); glFrontFace((mi.matrix.det3() < 0) != (cull == 6) ? GL_CW : GL_CCW); } else glDisable(GL_CULL_FACE);
            bool bias = st(0xD0, 0) != 0;
            if (bias) { glEnable(0x8037); glPolygonOffset(-1, -2); } else if (o.wire) { glEnable(0x8037); glPolygonOffset(1, 1); } else glDisable(0x8037);
            pBindVertexArray(gm.vao);
            glDrawElements(GL_TRIANGLES, gm.n, GL_UNSIGNED_INT, nullptr);
        }
    }
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE); glDepthMask(GL_TRUE); glDepthFunc(GL_LEQUAL); glEnable(GL_DEPTH_TEST); glDisable(GL_BLEND); glDisable(0x8037); glDisable(GL_CULL_FACE); glFrontFace(GL_CCW);
    pActiveTexture_(0x84C0);
    return done;
}

static void target(int w, int h) {
    if (w == fbW && h == fbH) return;
    fbW = w; fbH = h;
    pBindRenderbuffer(0x8D41, rbCol); pRenderbufferStorageMultisample(0x8D41, samples, GL_RGBA8, w, h);
    pBindRenderbuffer(0x8D41, rbDepth); pRenderbufferStorageMultisample(0x8D41, samples, 0x81A6, w, h);
    pBindFramebuffer(0x8D40, fboMs);
    pFramebufferRenderbuffer(0x8D40, 0x8CE0, 0x8D41, rbCol); pFramebufferRenderbuffer(0x8D40, 0x8D00, 0x8D41, rbDepth);
    glBindTexture(GL_TEXTURE_2D, colTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    pBindFramebuffer(0x8D40, fboTex); pFramebufferTexture2D(0x8D40, 0x8CE0, GL_TEXTURE_2D, colTex, 0);
}

unsigned renderScene(Archive& a, const Model& m, const std::vector<char>& hidden, const Camera& cam, const RenderOptions& o, int w, int h, const std::vector<SceneItem>& more) {
    target(w, h);
    // resolve textures before binding the framebuffer
    struct Mat { GLuint t[5]; int has, alpha; float spec, strength, bump; };
    struct Item { const Model& m; const std::vector<char>& hidden; const std::vector<Mat4>& skin; bool baked; int highlight; std::vector<Mat> mats; std::vector<float> pal; std::vector<char> done; };
    static const std::vector<char> none;
    static const std::vector<Mat4> still;
    std::vector<Item> items;
    items.push_back({ m, hidden, o.skin, o.baked, o.highlight, {}, {}, {} });
    for (auto& e : more) items.push_back({ *e.model, none, e.pose ? e.pose->skin : still, e.baked, -1, {}, {}, {} });
    for (auto& it : items) for (auto& mt : it.m.materials) {
        Mat x{};
        const u64 ids[5] = { mt.diffuse(), mt.role("normalMap"), mt.role("specularMap"), mt.role("lightMap"), mt.role("brightMap") };
        const int bit[5] = { 1, 2, 4, 128, 16 };
        for (int k = 0; k < 5; k++) { GpuTexture* t = gpuTexture(a, ids[k]); x.t[k] = t ? t->id : white; if (t) x.has |= bit[k]; if (t && k == 0) x.alpha = t->clear && !mt.renderState ? 0 : t->alpha; }
        if (!o.normalMap) x.has &= ~2;
        if (!o.specular) x.has &= ~4;
        auto p = mt.params.find("specular"), b = mt.params.find("bumpDepth");
        x.spec = p != mt.params.end() && !p->second.empty() ? std::max(1.f, p->second[0]) : 20;
        x.strength = p != mt.params.end() && p->second.size() > 1 ? std::min(4.f, std::max(0.f, p->second[1])) : 0.5f;
        x.bump = b != mt.params.end() && !b->second.empty() ? b->second[0] : 1;
        it.mats.push_back(x);
    }
    float view[16], proj[16], vp[16];
    cam.view(view); cam.proj(proj, float(w) / h); mul(proj, view, vp);
    pBindFramebuffer(0x8D40, fboMs);
    glViewport(0, 0, w, h);
    glDisable(GL_SCISSOR_TEST); glEnable(0x809D); glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE); glDepthFunc(GL_LEQUAL); glDisable(GL_BLEND);
    glClearColor(o.bg[0], o.bg[1], o.bg[2], 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    V3 e = cam.eye();
    auto matrices = [&](GLuint p, const Mat4& M) {
        float f[16], n[9];
        Mat4 N = M.normalMatrix();
        for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++) f[c * 4 + r] = float(M.m[r][c]);
        for (int c = 0; c < 3; c++) for (int r = 0; r < 3; r++) n[c * 3 + r] = float(N.m[r][c]);
        pUniformMatrix4fv(U(p, "uModel"), 1, GL_FALSE, f); pUniformMatrix3fv(U(p, "uNM"), 1, GL_FALSE, n);
    };
    // bone matrices: three texels (matrix rows) per bone, bind pose = identity
    for (auto& it : items) {
        it.pal.assign(2048 * 4, 0.f);
        for (int j = 0; j < 682; j++) for (int r = 0; r < 3; r++) for (int c = 0; c < 4; c++) it.pal[(j * 3 + r) * 4 + c] = size_t(j) < it.skin.size() ? float(it.skin[j].m[r][c]) : float(r == c);
    }
    auto bones = [&](const Item& it) {
        pActiveTexture_(0x84C0 + 15); glBindTexture(GL_TEXTURE_2D, palette);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 2048, 1, GL_RGBA, GL_FLOAT, it.pal.data());
        pActiveTexture_(0x84C0);
    };
    auto skinning = [&](GLuint p, const Item& it, const Geometry& g) { pUniform1i(U(p, "uPal"), 15); pUniform1i(U(p, "uSkin"), !it.skin.empty() && !g.skin.empty()); };
    auto placed = [&](const Item& it, const MeshInst& mi) { return mi.bone >= 0 && size_t(mi.bone) < it.skin.size() ? it.skin[mi.bone] * mi.matrix : mi.matrix; };    // rigid parts follow their bone
    const int mode = o.mode == VM_GAME ? VM_MATERIAL : o.mode;
    renderStats = RenderStats();
    // opaque meshes of every model, then blended ones; whatever has no usable game shader is left to the viewer's material shading
    for (int pass = 0; pass < 2; pass++) for (auto& it : items) {
    const Model& m = it.m;
    const std::vector<char>& hidden = it.hidden;
    bones(it);
    if (o.mode == VM_GAME) {
        it.done = drawGame(a, m, hidden, cam, o, it.skin, it.highlight, vp, pass == 1, it.done);
        glEnable(GL_DEPTH_TEST);
        if (!pass) continue;                        // only then it is known what is left over
    }
    pUseProgram(progMain);
    pUniformMatrix4fv(U(progMain, "uVP"), 1, GL_FALSE, vp);
    pUniform3f(U(progMain, "uEye"), e.x, e.y, e.z);
    pUniform3f(U(progMain, "uLight"), sinf(o.lightYaw + cam.yaw) * cosf(o.lightPitch), sinf(o.lightPitch), cosf(o.lightYaw + cam.yaw) * cosf(o.lightPitch));
    pUniform1i(U(progMain, "uMode"), mode); pUniform1i(U(progMain, "uBone"), o.bone); pUniform1i(U(progMain, "uUVSet"), o.uvSet);
    const char* samp[5] = { "tDiff", "tNrm", "tSpec", "tLight", "tBright" };
    for (int k = 0; k < 5; k++) pUniform1i(U(progMain, samp[k]), k);
    if (o.wire) { glEnable(0x8037); glPolygonOffset(1, 1); }
    int lastMat = -1;
    for (int part = o.mode == VM_GAME ? 0 : pass; part <= pass; part++) {
        const bool blend = part == 1;
        if (blend) { glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE); }
        for (size_t i = 0; i < m.meshes.size(); i++) {
            const MeshInst& mi = m.meshes[i];
            if (i < hidden.size() && hidden[i]) continue;
            if (i < it.done.size() && it.done[i]) continue;
            const Mat& mt = it.mats[mi.material];
            bool isBlend = mt.alpha == 2 && mode <= VM_DIFFUSE;
            if (isBlend != blend) continue;
            if (o.cull && !mt.alpha) { glEnable(GL_CULL_FACE); glFrontFace(mi.matrix.det3() < 0 ? GL_CW : GL_CCW); } else glDisable(GL_CULL_FACE);
            if (lastMat != mi.material) for (int k = 0; k < 5; k++) { pActiveTexture_(0x84C0 + k); glBindTexture(GL_TEXTURE_2D, mt.t[k]); }
            lastMat = mi.material;
            int has = mt.has;
            bool fur = m.materials[mi.material].isFur();
            if (!mi.geo->col.empty() && !fur) has |= 8 | (it.baked ? 32 : 0);
            if (it.baked && (has & 128) && !mi.geo->uv1.empty()) has |= 64;
            if (mi.geo->uv1.empty()) has &= ~(128 | 16);
            if (!it.baked) has &= ~16;
            pUniform1i(U(progMain, "uHas"), has);
            pUniform1f(U(progMain, "uCut"), mt.alpha == 1 ? 0.5f : 0); pUniform1i(U(progMain, "uBlend"), isBlend);
            pUniform4f(U(progMain, "uSpec"), mt.spec, mt.strength, mt.bump, 0);
            if (int(i) == it.highlight) pUniform4f(U(progMain, "uTint"), 1, .55f, .1f, .35f); else pUniform4f(U(progMain, "uTint"), 0, 0, 0, 0);
            pUniform1i(U(progMain, "uRigid"), mi.bone); matrices(progMain, placed(it, mi)); skinning(progMain, it, *mi.geo);
            GpuMesh& g = gpuMesh(*mi.geo);
            pBindVertexArray(g.vao);
            glDrawElements(GL_TRIANGLES, g.n, GL_UNSIGNED_INT, nullptr);
        }
    }
    glDepthMask(GL_TRUE); glDisable(GL_CULL_FACE); glDisable(0x8037); glDisable(GL_BLEND);
    pActiveTexture_(0x84C0);
    }
    bones(items[0]);
    auto overlay = [&](GLuint p, float r, float g, float b, float al, auto draw) {
        pUseProgram(p);
        pUniformMatrix4fv(U(p, "uVP"), 1, GL_FALSE, vp); pUniform4f(U(p, "uTint"), r, g, b, al);
        glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        for (size_t i = 0; i < m.meshes.size(); i++) {
            if (i < hidden.size() && hidden[i]) continue;
            matrices(p, placed(items[0], m.meshes[i])); skinning(p, items[0], *m.meshes[i].geo);
            GpuMesh& gm = gpuMesh(*m.meshes[i].geo);
            pBindVertexArray(gm.vao);
            draw(gm);
        }
    };
    if (o.wire) {
        glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
        overlay(progWire, 0.02f, 0.02f, 0.02f, 0.55f, [](GpuMesh& g) { glDrawElements(GL_TRIANGLES, g.n, GL_UNSIGNED_INT, nullptr); });
        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    }
    for (int k = 0; k < 2; k++) if (k ? o.tangents : o.normals) {
        pUseProgram(progLine); pUniform1i(U(progLine, "uWhich"), k); pUniform1f(U(progLine, "uLen"), o.lineLen * cam.radius);
        overlay(progLine, k ? 1.f : .25f, k ? .45f : .85f, k ? .3f : 1.f, 1, [](GpuMesh& g) { glDrawArrays(GL_POINTS, 0, g.verts); });
    }
    struct L { V3 p; float c[4]; };
    std::vector<L> ln, bl;
    if (o.grid) {
        float step = powf(10, floorf(log10f(std::max(cam.radius, 1e-3f))));
        for (int i = -20; i <= 20; i++) {
            float al = i % 10 ? 0.10f : 0.28f, s = i * step, x = 20 * step;
            L q[4] = { { { s, 0, -x }, { 1, 1, 1, al } }, { { s, 0, x }, { 1, 1, 1, al } }, { { -x, 0, s }, { 1, 1, 1, al } }, { { x, 0, s }, { 1, 1, 1, al } } };
            if (!i) { q[0] = { { 0, 0, -x }, { .3f, .5f, 1, .6f } }; q[1] = { { 0, 0, x }, { .3f, .5f, 1, .6f } }; q[2] = { { -x, 0, 0 }, { 1, .35f, .3f, .6f } }; q[3] = { { x, 0, 0 }, { 1, .35f, .3f, .6f } }; }
            ln.insert(ln.end(), q, q + 4);
        }
    }
    auto pt = [](const Mat4& b) { return V3{ float(b.m[0][3]), float(b.m[1][3]), float(b.m[2][3]) }; };
    if (o.bones) for (size_t i = 0; i < m.bones.size(); i++) {
        const Mat4& W = i < o.pose.size() ? o.pose[i] : m.bones[i].world;
        V3 p = pt(W);
        const int par = m.bones[i].parent;
        bool sel = int(i) == o.bone, chain = false;
        for (int k = int(i), n = 0; k >= 0 && n < 256; k = m.bones[k].parent, n++) chain |= k == o.bone;     // the selected bone and everything it moves
        if (par >= 0) {                             // a four-sided bone from the parent, wide end first
            V3 q = pt(size_t(par) < o.pose.size() ? o.pose[par] : m.bones[par].world), d = p - q;
            float len = sqrtf(dot(d, d));
            if (len > 1e-7f) {
                V3 z = d * (1 / len), x = normalize(cross(z, fabsf(z.y) < .9f ? V3{ 0, 1, 0 } : V3{ 1, 0, 0 })), y = cross(z, x), c = q + d * .15f;
                float wd = std::min(len * .1f, cam.radius * .02f);
                V3 k[4] = { c + x * wd, c + y * wd, c - x * wd, c - y * wd };
                V4 col = par == o.bone ? V4{ 1, .35f, .2f, 1 } : chain ? V4{ 1, .6f, .25f, 1 } : V4{ 1, .85f, .3f, .85f };
                auto seg = [&](V3 s, V3 e) { bl.push_back({ s, { col.x, col.y, col.z, col.w } }); bl.push_back({ e, { col.x, col.y, col.z, col.w } }); };
                for (int s = 0; s < 4; s++) { seg(q, k[s]); seg(k[s], p); seg(k[s], k[(s + 1) & 3]); }
            }
        }
        if (!o.boneAxes && !sel) continue;
        float s = cam.radius * (sel ? 0.08f : 0.012f);
        for (int k = 0; k < 3; k++) {
            V3 ax = normalize(V3{ float(W.m[0][k]), float(W.m[1][k]), float(W.m[2][k]) });
            L q{ p, { k == 0 ? 1.f : .2f, k == 1 ? 1.f : .2f, k == 2 ? 1.f : .3f, 1 } };
            bl.push_back(q); q.p = p + ax * s; bl.push_back(q);
        }
    }
    pUseProgram(progFlat); pUniformMatrix4fv(U(progFlat, "uVP"), 1, GL_FALSE, vp);
    pBindVertexArray(lineVao); pBindBuffer(0x8892, lineVbo);
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    for (auto* v : { &ln, &bl }) {
        if (v->empty()) continue;
        if (v == &bl) glDisable(GL_DEPTH_TEST);
        pBufferData(0x8892, v->size() * sizeof(L), v->data(), 0x88E8);
        glDrawArrays(GL_LINES, 0, GLsizei(v->size()));
    }
    pBindVertexArray(0); pUseProgram(0);
    glDisable(GL_DEPTH_TEST);
    pBindFramebuffer(0x8CA8, fboMs); pBindFramebuffer(0x8CA9, fboTex);
    pBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    pBindFramebuffer(0x8D40, 0);
    return colTex;
}
bool saveView(const std::string& path) {
    if (!fbW) return false;
    Image im;
    im.w = fbW; im.h = fbH; im.rgba.resize(size_t(fbW) * fbH * 4);
    Bytes t(im.rgba.size());
    glBindTexture(GL_TEXTURE_2D, colTex); glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, t.data());
    for (int y = 0; y < fbH; y++) memcpy(&im.rgba[size_t(y) * fbW * 4], &t[size_t(fbH - 1 - y) * fbW * 4], fbW * 4);
    Bytes b = encodePNG(im);
    writeFile(path, b.data(), b.size());
    return true;
}
