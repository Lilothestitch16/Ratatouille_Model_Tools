// Translates Xbox 360 (Xenos) shader microcode to GLSL 3.30.
#pragma once
#include "core.h"

struct XenosShader {
    struct Const { std::string name; int set, reg, count; std::vector<float> def; };     // set: 0 bool, 1 int, 2 float4, 3 sampler
    struct Semantic { int usage, index; };                          // D3DDECLUSAGE
    bool pixel = false;
    std::vector<Const> consts;
    std::map<int, V4> literals;                                     // float4 registers with values baked into the shader
    std::vector<Semantic> inputs;                                   // vertex shader: attributes in location order
    std::vector<Semantic> varyings;
    std::map<int, int> samplers;                                    // register -> dimension (1 = 2D, 2 = 3D, 3 = cube)
    int floatRegs = 1;                                              // size of the uniform array
    std::set<int> temps;                                            // temporary registers in use
    std::string decls, body;                                        // body: contents of main()
    const Const* find(const char* n) const { for (auto& c : consts) if (c.name == n) return &c; return nullptr; }
};
XenosShader translateXenos(const u8* asset, size_t size);
std::string semanticName(XenosShader::Semantic s);
// Complete GLSL.  other: the shader it is linked with.  attribute: expression for each vertex input (default: plain inputs).
// viewer: add the alpha test, exposure and highlight that the model viewer applies.
std::string glslSource(const XenosShader& s, const XenosShader& other, const std::function<std::string(XenosShader::Semantic)>& attribute = nullptr, bool viewer = false);
