// PMX 2.0 plus MikuMikuEffect shaders: <name>.fxsub (shared code) and one small .fx per material.
#include "export.h"

static void text(Out& o, const std::string& s) {            // UTF-16LE; every name we write is ASCII
    o.i32(s.size() * 2);
    for (char c : s) o.i16((unsigned char)c);
}

static const char* FXSUB = R"FX(// Ratatouille (Xbox 360) material shader for MikuMikuEffect.
// Included by the per-material .fx files, which set the texture names and values below first.
#ifndef NORMAL_STRENGTH
#define NORMAL_STRENGTH 1.0
#endif
#ifndef SPECULAR_POWER
#define SPECULAR_POWER 20.0
#endif
#ifndef SPECULAR_STRENGTH
#define SPECULAR_STRENGTH 0.5
#endif
#ifndef ALPHA_CUTOUT
#define ALPHA_CUTOUT 0.0
#endif
#define SHADOW_SIZE 1024
#define SKII1 1500
#define SKII2 8000

float4x4 WorldViewProjMatrix      : WORLDVIEWPROJECTION;
float4x4 WorldMatrix              : WORLD;
float4x4 LightWorldViewProjMatrix : WORLDVIEWPROJECTION < string Object = "Light"; >;
float3 LightDirection : DIRECTION < string Object = "Light"; >;
float3 CameraPosition : POSITION  < string Object = "Camera"; >;
float4 MaterialDiffuse  : DIFFUSE  < string Object = "Geometry"; >;
float3 MaterialAmbient  : AMBIENT  < string Object = "Geometry"; >;
float3 MaterialEmmisive : EMISSIVE < string Object = "Geometry"; >;
float3 LightDiffuse     : DIFFUSE  < string Object = "Light"; >;
float3 LightAmbient     : AMBIENT  < string Object = "Light"; >;
float3 LightSpecular    : SPECULAR < string Object = "Light"; >;
float4 EdgeColor        : EDGECOLOR;
static float3 AmbientColor = saturate(MaterialAmbient * LightAmbient + MaterialEmmisive);
static float4 DiffuseColor = float4(MaterialDiffuse.rgb * LightDiffuse, MaterialDiffuse.a);
bool parthf;    // self shadow, wide mode
bool transp;    // half transparent

#define SAMPLER_STATE MINFILTER = ANISOTROPIC; MAGFILTER = LINEAR; MIPFILTER = LINEAR; MAXANISOTROPY = 8; ADDRESSU = WRAP; ADDRESSV = WRAP;
texture ObjectTexture : MATERIALTEXTURE;
sampler ObjTexSampler = sampler_state { texture = <ObjectTexture>; SAMPLER_STATE };
#ifdef NORMAL_MAP
texture2D NormalTexture < string ResourceName = NORMAL_MAP; int MipLevels = 0; >;
sampler NormalSampler = sampler_state { texture = <NormalTexture>; SAMPLER_STATE };
#endif
#ifdef SPECULAR_MAP
texture2D SpecularTexture < string ResourceName = SPECULAR_MAP; int MipLevels = 0; >;
sampler SpecularSampler = sampler_state { texture = <SpecularTexture>; SAMPLER_STATE };
#endif
sampler DefSampler : register(s0);  // self shadow map, provided by MMD

struct VS_OUTPUT {
    float4 Pos    : POSITION;
    float2 Tex    : TEXCOORD0;
    float3 Normal : TEXCOORD1;
    float3 WPos   : TEXCOORD2;
    float4 ZTex   : TEXCOORD3;
};

VS_OUTPUT Object_VS(float4 Pos : POSITION, float3 Normal : NORMAL, float2 Tex : TEXCOORD0)
{
    VS_OUTPUT Out = (VS_OUTPUT)0;
    Out.Pos = mul(Pos, WorldViewProjMatrix);
    Out.WPos = mul(Pos, WorldMatrix).xyz;
    Out.Normal = normalize(mul(Normal, (float3x3)WorldMatrix));
    Out.ZTex = mul(Pos, LightWorldViewProjMatrix);
    Out.Tex = Tex;
    return Out;
}

float3 SurfaceNormal(VS_OUTPUT IN)
{
    float3 N = normalize(IN.Normal);
#ifdef NORMAL_MAP
    // Tangent frame from screen derivatives, so no tangents are needed in the PMX.
    float3 dp1 = ddx(IN.WPos), dp2 = ddy(IN.WPos);
    float2 du1 = ddx(IN.Tex), du2 = ddy(IN.Tex);
    float3 dp2perp = cross(dp2, N), dp1perp = cross(N, dp1);
    float3 T = dp2perp * du1.x + dp1perp * du2.x;
    float3 B = dp2perp * du1.y + dp1perp * du2.y;
    float invmax = 1.0 / sqrt(max(max(dot(T, T), dot(B, B)), 1e-20));
    float side = sign(dot(cross(dp1, dp2), N) + 1e-20);
    float3 n = tex2D(NormalSampler, IN.Tex).xyz * 2.0 - 1.0;
    n.xy *= NORMAL_STRENGTH;
    // green points up in the image, V points down
    N = normalize(T * (invmax * side * n.x) - B * (invmax * side * n.y) + N * n.z);
#endif
    return N;
}

float4 Shade(VS_OUTPUT IN, float shadow, bool useTexture)
{
    float4 Color = float4(1, 1, 1, DiffuseColor.a);
    if (useTexture) Color *= tex2D(ObjTexSampler, IN.Tex);
    clip(Color.a - ALPHA_CUTOUT);
    float3 N = SurfaceNormal(IN);
    float3 L = -normalize(LightDirection);
    float3 V = normalize(CameraPosition - IN.WPos);
    float3 light = AmbientColor + DiffuseColor.rgb * saturate(dot(N, L)) * shadow;
    float3 spec = pow(saturate(dot(N, normalize(L + V))), SPECULAR_POWER) * SPECULAR_STRENGTH * LightSpecular * shadow;
#ifdef SPECULAR_MAP
    spec *= tex2D(SpecularSampler, IN.Tex).rgb;
#else
    spec *= 0.2;
#endif
    Color.rgb = Color.rgb * saturate(light) + spec;
    return Color;
}

float SelfShadow(float4 ZTex)
{
    ZTex /= ZTex.w;
    float2 uv = float2(1.0 + ZTex.x, 1.0 - ZTex.y) * 0.5;
    float2 inside = step(abs(uv - 0.5), 0.5);       // outside the shadow map counts as lit
    float d = max(ZTex.z - tex2D(DefSampler, uv).r, 0.0) * inside.x * inside.y;
    float k = parthf ? SKII2 * uv.y : SKII1;
    return 1.0 - saturate(d * k - 0.3);
}

float4 Object_PS(VS_OUTPUT IN, uniform bool useTexture) : COLOR0 { return Shade(IN, 1.0, useTexture); }
float4 ObjectSS_PS(VS_OUTPUT IN, uniform bool useTexture) : COLOR0
{
    float s = SelfShadow(IN.ZTex);
    if (transp) s = 1.0 - (1.0 - s) * 0.5;
    return Shade(IN, s, useTexture);
}

#define OBJECT_TECHNIQUE(NAME, PASSNAME, TEXFLAG, PS) \
technique NAME < string MMDPass = PASSNAME; bool UseTexture = TEXFLAG; > { \
    pass DrawObject { VertexShader = compile vs_3_0 Object_VS(); PixelShader = compile ps_3_0 PS(TEXFLAG); } }
OBJECT_TECHNIQUE(MainTec0,   "object",    false, Object_PS)
OBJECT_TECHNIQUE(MainTec1,   "object",    true,  Object_PS)
OBJECT_TECHNIQUE(MainTecSS0, "object_ss", false, ObjectSS_PS)
OBJECT_TECHNIQUE(MainTecSS1, "object_ss", true,  ObjectSS_PS)

// outline
float4 Edge_VS(float4 Pos : POSITION) : POSITION { return mul(Pos, WorldViewProjMatrix); }
float4 Edge_PS() : COLOR { return EdgeColor; }
technique EdgeTec < string MMDPass = "edge"; > {
    pass DrawEdge { VertexShader = compile vs_3_0 Edge_VS(); PixelShader = compile ps_3_0 Edge_PS(); }
}

// depth for the self shadow map
struct Z_OUTPUT { float4 Pos : POSITION; float4 ZTex : TEXCOORD0; };
Z_OUTPUT ZPlot_VS(float4 Pos : POSITION)
{
    Z_OUTPUT Out = (Z_OUTPUT)0;
    Out.Pos = mul(Pos, LightWorldViewProjMatrix);
    Out.ZTex = Out.Pos;
    return Out;
}
float4 ZPlot_PS(float4 ZTex : TEXCOORD0) : COLOR { return float4(ZTex.z / ZTex.w, 0, 0, 1); }
technique ZplotTec < string MMDPass = "zplot"; > {
    pass ZValuePlot { AlphaBlendEnable = FALSE; VertexShader = compile vs_3_0 ZPlot_VS(); PixelShader = compile ps_3_0 ZPlot_PS(); }
}
)FX";

void exportPMX(const Scene& s, const std::string& path) {
    std::string stem = path.substr(0, path.find_last_of('.')), base = baseName(path);
    Out o;
    size_t nv = 0, ni = 0;
    for (auto& e : s.meshes) { nv += e.pos.size(); ni += e.tris.size(); }
    std::vector<Bone> bones = s.bones;
    bool rigged = !bones.empty();
    if (!rigged) bones.push_back({ "center", -1, Mat4::identity() });
    int vs = nv <= 0xFF ? 1 : nv <= 0xFFFF ? 2 : 4, bs = bones.size() <= 0x7F ? 1 : bones.size() <= 0x7FFF ? 2 : 4;
    auto bone = [&](int b) { bs == 1 ? o.i8(b) : bs == 2 ? o.i16(b) : o.i32(b); };
    int ts = 4;
    o.raw("PMX ", 4); o.f32(2.0); o.i8(8);
    for (int v : { 0, 0, vs, ts, 4, bs, 1, 1 }) o.i8(v);    // UTF-16, no extra UVs, index sizes
    text(o, s.name); text(o, s.name);
    std::string note = "Ratatouille (Xbox 360), exported by Ratatouille Model Viewer";
    text(o, note); text(o, note);

    // MMD is left-handed with characters facing -Z: mirror Z, flip winding
    o.i32(nv);
    for (auto& e : s.meshes) for (size_t i = 0; i < e.pos.size(); i++) {
        o.f32(e.pos[i].x); o.f32(e.pos[i].y); o.f32(-e.pos[i].z);
        o.f32(e.nrm[i].x); o.f32(e.nrm[i].y); o.f32(-e.nrm[i].z);
        o.f32(e.uv0[i].x); o.f32(1 - e.uv0[i].y);
        int n = 1;
        if (!e.skin.empty()) for (n = 4; n > 1 && e.skin[i].w[n - 1] <= 0; n--) {}
        if (n == 1) { o.i8(0); bone(e.skin.empty() ? 0 : e.skin[i].j[0]); }
        else if (n == 2) { o.i8(1); bone(e.skin[i].j[0]); bone(e.skin[i].j[1]); o.f32(e.skin[i].w[0]); }
        else { o.i8(2); for (int k = 0; k < 4; k++) bone(e.skin[i].j[k]); for (int k = 0; k < 4; k++) o.f32(e.skin[i].w[k]); }
        o.f32(1);                                           // edge scale
    }
    std::vector<int> order;                                 // materials that are used, opaque before blended
    for (int pass = 0; pass < 2; pass++) for (size_t m = 0; m < s.mats.size(); m++)
        if ((s.mats[m].alpha == 2) == (pass == 1) && std::any_of(s.meshes.begin(), s.meshes.end(), [&](const EMesh& e) { return e.mat == int(m); })) order.push_back(int(m));
    std::vector<u32> first;
    { u32 b = 0; for (auto& e : s.meshes) { first.push_back(b); b += u32(e.pos.size()); } }
    std::vector<int> faces;
    o.i32(ni);
    for (int m : order) {
        int n = 0;
        for (size_t k = 0; k < s.meshes.size(); k++) if (s.meshes[k].mat == m) {
            auto& t = s.meshes[k].tris;
            for (size_t i = 0; i < t.size(); i += 3) for (int c : { 0, 2, 1 }) { u32 v = first[k] + t[i + c]; vs == 1 ? o.i8(v) : vs == 2 ? o.i16(v) : o.i32(v); }
            n += int(t.size());
        }
        faces.push_back(n);
    }
    o.i32(s.tex.size());
    for (auto& t : s.tex) text(o, "textures\\" + t.file + ".png");
    o.i32(order.size());
    for (size_t k = 0; k < order.size(); k++) {
        const EMat& m = s.mats[order[k]];
        text(o, m.name); text(o, m.name);
        for (float f : { 1.f, 1.f, 1.f, 1.f, 0.2f, 0.2f, 0.2f, m.specPower, 0.5f, 0.5f, 0.5f }) o.f32(f);   // diffuse+alpha, specular+power, ambient
        o.i8((m.alpha ? 1 : 0) | 0x0E);                     // two-sided if it has alpha; ground, self shadow map, self shadow
        for (float f : { 0.f, 0.f, 0.f, 1.f, 1.f }) o.f32(f);
        o.i32(m.diffuse); o.i32(-1); o.i8(0);
        o.i8(0); o.i32(-1);                                 // no toon texture
        text(o, m.normal >= 0 ? "normal: " + s.tex[m.normal].file : "");
        o.i32(faces[k]);
    }
    o.i32(bones.size());
    for (size_t i = 0; i < bones.size(); i++) {
        text(o, bones[i].name); text(o, bones[i].name);
        o.f32(bones[i].world.m[0][3]); o.f32(bones[i].world.m[1][3]); o.f32(-bones[i].world.m[2][3]);
        bone(bones[i].parent); o.i32(0);
        int child = -1;
        for (size_t k = i + 1; k < bones.size() && child < 0; k++) if (bones[k].parent == int(i)) child = int(k);
        o.i16((child >= 0 ? 1 : 0) | 0x1A | (bones[i].parent < 0 ? 4 : 0));     // tail is a bone, rotate, visible, enabled, move (roots)
        if (child >= 0) bone(child); else { o.f32(0); o.f32(0); o.f32(0); }
    }
    o.i32(0);                                               // morphs
    o.i32(bones.size() > 1 ? 3 : 2);
    text(o, "Root"); text(o, "Root"); o.i8(1); o.i32(1); o.i8(0); bone(0);
    { Out jp; for (int c : { 0x8868, 0x60C5 }) jp.i16(c); o.i32(4); o.raw(jp.b.data(), 4); }
    text(o, "Exp"); o.i8(1); o.i32(0);
    if (bones.size() > 1) {
        text(o, "Bones"); text(o, "Bones"); o.i8(0); o.i32(bones.size() - 1);
        for (size_t i = 1; i < bones.size(); i++) { o.i8(0); bone(int(i)); }
    }
    o.i32(0); o.i32(0);                                     // rigid bodies, joints
    writeFile(path, o.b.data(), o.b.size());

    // effects
    writeFile(stem + ".fxsub", FXSUB, strlen(FXSUB));
    std::string emd = "[Info]\r\nVersion = 3\r\n\r\n[Effect]\r\nObj = " + base + ".fx\r\n";
    std::string whole = "// Whole-model effect: diffuse texture only.  Use the numbered .fx files for normal and specular maps.\r\n#include \"" + base + ".fxsub\"\r\n";
    writeFile(stem + ".fx", whole.data(), whole.size());
    for (size_t k = 0; k < order.size(); k++) {
        const EMat& m = s.mats[order[k]];
        std::string f = strf("%s_%02d_%s.fx", base.c_str(), int(k), m.name.c_str());
        std::string t = strf("// Material %d: %s\r\n", int(k), m.name.c_str());
        if (m.normal >= 0) t += "#define NORMAL_MAP \"textures/" + s.tex[m.normal].file + ".png\"\r\n" + strf("#define NORMAL_STRENGTH %.3f\r\n", m.bump);
        if (m.specular >= 0) t += "#define SPECULAR_MAP \"textures/" + s.tex[m.specular].file + ".png\"\r\n";
        t += strf("#define SPECULAR_POWER %.1f\r\n", m.specPower);
        t += strf("#define SPECULAR_STRENGTH %.3f\r\n", m.specStrength);
        if (m.alpha == 1) t += "#define ALPHA_CUTOUT 0.5\r\n";
        t += "#include \"" + base + ".fxsub\"\r\n";
        writeFile(stem.substr(0, stem.size() - base.size()) + f, t.data(), t.size());
        emd += strf("Obj[%d] = %s\r\n", int(k), f.c_str());
    }
    writeFile(stem + ".emd", emd.data(), emd.size());
}
