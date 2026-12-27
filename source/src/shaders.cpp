// Decompiled shader listings and the skeleton checker
#include "xenos.h"

static std::string floats(const std::vector<float>& v) { std::string s; for (size_t i = 0; i < v.size(); i++) s += strf("%s%g", i ? ", " : "", v[i]); return s; }

static std::string stateText(const std::map<int, u32>& st) {
    static const std::map<int, const char*> N = { { 0x28, "ZENABLE" }, { 0x2C, "ZFUNC" }, { 0x30, "ZWRITEENABLE" }, { 0x34, "FILLMODE" }, { 0x38, "CULLMODE" }, { 0x3C, "ALPHABLENDENABLE" }, { 0x40, "SEPARATEALPHABLENDENABLE" },
        { 0x44, "BLENDFACTOR" }, { 0x48, "SRCBLEND" }, { 0x4C, "DESTBLEND" }, { 0x50, "BLENDOP" }, { 0x54, "SRCBLENDALPHA" }, { 0x58, "DESTBLENDALPHA" }, { 0x5C, "BLENDOPALPHA" },
        { 0x60, "ALPHATESTENABLE" }, { 0x64, "ALPHAREF" }, { 0x68, "ALPHAFUNC" }, { 0x6C, "STENCILENABLE" }, { 0xD0, "DEPTHBIAS" }, { 0xD4, "COLORWRITEENABLE" } };
    static const std::map<u32, const char*> B = { { 0, "ZERO" }, { 1, "ONE" }, { 4, "SRCCOLOR" }, { 5, "INVSRCCOLOR" }, { 6, "SRCALPHA" }, { 7, "INVSRCALPHA" }, { 8, "DESTCOLOR" }, { 9, "INVDESTCOLOR" }, { 10, "DESTALPHA" }, { 11, "INVDESTALPHA" } };
    std::string s;
    for (auto& q : st) {
        auto n = N.find(q.first);
        s += "    " + (n == N.end() ? strf("state 0x%X", q.first) : std::string(n->second)) + " = ";
        bool blend = q.first == 0x48 || q.first == 0x4C || q.first == 0x54 || q.first == 0x58;
        if (blend && B.count(q.second)) s += B.at(q.second);
        else if (q.first == 0x38) s += q.second == 0 ? "NONE" : q.second == 2 ? "CW" : q.second == 6 ? "CCW" : strf("%u", q.second);
        else if (q.first == 0xD0) { float f; memcpy(&f, &q.second, 4); s += strf("%g", f); }
        else s += strf("%u", q.second);
        s += "\n";
    }
    return s.empty() ? "    (defaults)\n" : s;
}

std::vector<ShaderFile> decompileMaterial(Archive& a, const Material& m) {
    std::vector<ShaderFile> out;
    std::map<u64, std::string> seen;
    Effect e = a.loadEffect(m.id);
    std::string info = "Material: " + m.name + "\nTechnique: " + (e.technique.empty() ? "(default)" : e.technique) + strf("\nPasses: %d\n\nTextures\n", int(e.passes.size()));
    for (auto& t : m.tex) { auto* x = a.find(t.second); info += "    " + t.first + " = " + (x ? x->name : "?") + "\n"; }
    info += "\nParameters\n";
    for (auto& p : m.params) info += "    " + p.first + " = " + floats(p.second) + "\n";
    int n = 0;
    for (auto& P : e.passes) {
        info += strf("\nPass %d\n", ++n);
        for (int stage = 0; stage < 2; stage++) {
            u64 id = stage ? P.ps : P.vs;
            if (!seen.count(id)) {
                Bytes v = a.raw(P.vs), f = a.raw(P.ps);
                XenosShader V = translateXenos(v.data(), v.size()), F = translateXenos(f.data(), f.size());
                const XenosShader& S = stage ? F : V;
                std::string name = (seen.size() < 2 ? std::string() : strf("_pass%d", n)) + (stage ? ".frag" : ".vert");
                std::string head = strf("// %s\n// %s shader of the Xbox 360 version (id %08X%08X), decompiled from Xenos microcode to GLSL.\n// Constant registers:\n", m.name.c_str(), stage ? "Pixel" : "Vertex", u32(id >> 32), u32(id));
                for (auto& k : S.consts) head += strf("//   %c%-3d %s%s%s\n", "bics"[k.set & 3], k.reg, k.name.c_str(), k.count > 1 ? strf("[%d]", k.count).c_str() : "", k.def.empty() ? "" : (" = " + floats(k.def)).c_str());
                std::string g = glslSource(S, stage ? V : F);
                size_t nl = g.find('\n') + 1;                   // #version has to stay on the first line
                out.push_back({ name, g.substr(0, nl) + head + g.substr(nl), stage == 1 });
                seen[id] = name;
            }
            info += std::string("  ") + (stage ? "pixel shader:  " : "vertex shader: ") + "<material>" + seen[id] + "\n";
        }
        for (auto& p : P.params) info += "    " + p.first + " = " + floats(p.second) + "\n";
        for (auto& t : P.tex) { auto* x = a.find(t.second); info += "    " + t.first + " = " + (x ? x->name : "?") + "\n"; }
        info += "  render states\n" + stateText(P.state);
    }
    out.push_back({ ".txt", info, false });
    return out;
}

std::vector<SkeletonIssue> checkSkeleton(const Model& m, std::vector<int>* vertsPerBone) {
    std::vector<SkeletonIssue> r;
    const int n = int(m.bones.size());
    std::vector<int> use(n, 0);
    auto at = [&](int i) { auto& w = m.bones[i].world.m; return V3{ float(w[0][3]), float(w[1][3]), float(w[2][3]) }; };
    int roots = 0;
    for (int i = 0; i < n; i++) {
        const Bone& b = m.bones[i];
        if (b.repaired) r.push_back({ 1, i, b.name + " is broken in the game file (uninitialised memory); placed between its children" });
        if (b.parent < 0) { if (roots++) r.push_back({ 1, i, b.name + " is an extra root bone" }); }
        else if (b.parent >= i) r.push_back({ 2, i, b.name + " comes before its parent" });
        bool finite = true; double worst = 0;
        for (int c = 0; c < 3; c++) {
            double l = 0;
            for (int k = 0; k < 3; k++) { finite &= std::isfinite(b.world.m[k][c]); l += b.world.m[k][c] * b.world.m[k][c]; }
            finite &= std::isfinite(b.world.m[c][3]);
            worst = std::max(worst, fabs(sqrt(l) - 1));
            for (int e = 0; e < c; e++) { double d = 0; for (int k = 0; k < 3; k++) d += b.world.m[k][c] * b.world.m[k][e]; worst = std::max(worst, fabs(d)); }
        }
        if (!finite) r.push_back({ 2, i, b.name + " has an invalid matrix" });
        else {
            if (worst > 0.01) r.push_back({ 1, i, b.name + strf(" is scaled or sheared (%.1f%% off)", worst * 100) });
            if (b.world.det3() < 0) r.push_back({ 2, i, b.name + " is mirrored" });
        }
        if (b.parent >= 0 && b.parent < n && !m.nodeTree) { V3 d = at(i) - at(b.parent); if (dot(d, d) < 1e-12f) r.push_back({ 0, i, b.name + " sits exactly on its parent" }); }
    }
    int range = 0, sum = 0, loose = 0; float off = 0;
    for (auto& me : m.meshes) {
        if (me.bone >= 0 && me.bone < n) { use[me.bone] += int(me.geo->pos.size()); continue; }
        if (me.geo->skin.empty()) { loose++; continue; }
        for (auto& s : me.geo->skin) {
            float t = 0; bool bad = false;
            for (int k = 0; k < 4; k++) if (s.w[k] > 0) { t += s.w[k]; if (s.j[k] >= n) bad = true; else use[s.j[k]]++; }
            range += bad;
            if (fabsf(t - 1) > 0.02f) { sum++; off = std::max(off, fabsf(t - 1)); }
        }
    }
    if (range) r.push_back({ 2, -1, strf("%d vertices are weighted to bones that do not exist", range) });
    if (sum) r.push_back({ 1, -1, strf("%d vertices have weights that do not add up to 1 (up to %.0f%% off)", sum, off * 100) });
    if (loose && n) r.push_back({ 0, -1, strf("%d of %d meshes are rigid, without weights", loose, int(m.meshes.size())) });
    int idle = 0;
    for (int i = 0; i < n; i++) if (!use[i]) idle++;
    if (idle && idle < n) r.push_back({ 0, -1, strf("%d of %d bones have no vertices of their own (helpers, roots, ends)", idle, n) });
    std::stable_sort(r.begin(), r.end(), [](const SkeletonIssue& x, const SkeletonIssue& y) { return x.level > y.level; });
    if (vertsPerBone) *vertsPerBone = use;
    return r;
}
