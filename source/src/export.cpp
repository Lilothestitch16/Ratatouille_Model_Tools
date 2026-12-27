// Shared export preparation: bakes transforms, unifies names, collects textures.
#include "export.h"
#include "xenos.h"

const ExportFormat EXPORT_FORMATS[] = {
    { "brres", "Wii BRRES, MDL0 version 9 (.brres)", "brres" }, { "fbx", "Autodesk FBX 7.4 binary (.fbx)", "fbx" },
    { "dae", "COLLADA 1.4.1 (.dae)", "dae" }, { "gltf", "glTF 2.0 (.gltf + .bin)", "gltf" }, { "glb", "glTF 2.0 binary (.glb)", "glb" },
    { "smd", "Source SMD (.smd + .qc)", "smd" }, { "pmx", "MikuMikuDance PMX + .fx / .fxsub", "pmx" } };
const int EXPORT_FORMAT_COUNT = 7;

void toEuler(const Mat4& m, double r[3]) {
    double sy = -m.m[2][0];
    if (fabs(sy) < 0.9999999) {
        r[0] = atan2(m.m[2][1], m.m[2][2]); r[1] = asin(sy); r[2] = atan2(m.m[1][0], m.m[0][0]);
    } else { r[0] = atan2(-m.m[1][2], m.m[1][1]); r[1] = sy > 0 ? M_PI / 2 : -M_PI / 2; r[2] = 0; }
}

bool formatHasAnimation(const std::string& f) { return f == "fbx" || f == "gltf" || f == "glb" || f == "dae" || f == "smd"; }

static std::string unique(std::set<std::string>& used, std::string n) {
    std::string base = n;
    for (int i = 1; !used.insert(n).second; i++) n = base + strf("_%d", i);
    return n;
}

Scene buildScene(Archive& a, const Model& m, const ExportOptions& o) {
    Scene s;
    s.name = safeName(m.name);
    std::set<std::string> texNames, matNames, meshNames;
    std::map<u64, int> texIdx;
    auto tex = [&](u64 id) -> int {
        if (!id || !o.textures) return -1;
        auto it = texIdx.find(id);
        if (it != texIdx.end()) return it->second;
        try {
            Image im = a.loadTexture(id);
            s.tex.push_back({ id, unique(texNames, safeName(a.find(id)->name)), std::move(im) });
            return texIdx[id] = int(s.tex.size()) - 1;
        } catch (std::exception&) { return texIdx[id] = -1; }
    };
    for (auto& mt : m.materials) {
        EMat e;
        e.name = unique(matNames, safeName(mt.name));
        e.diffuse = tex(mt.diffuse());
        e.normal = tex(mt.role("normalMap"));
        e.specular = tex(mt.role("specularMap"));
        e.light = tex(mt.role("lightMap"));
        e.bright = tex(mt.role("brightMap"));
        if (e.diffuse >= 0) e.alpha = s.tex[e.diffuse].im.clear && !mt.renderState ? 0 : s.tex[e.diffuse].im.alpha;
        auto p = mt.params.find("specular");
        if (p != mt.params.end() && !p->second.empty()) e.specPower = std::min(500.f, std::max(1.f, p->second[0]));
        if (p != mt.params.end() && p->second.size() > 1) e.specStrength = std::max(0.f, p->second[1]);
        p = mt.params.find("bumpDepth");
        if (p != mt.params.end() && !p->second.empty()) e.bump = p->second[0];
        s.mats.push_back(e);
    }
    if (o.skeleton) {
        s.bones = m.bones;
        for (auto& b : s.bones) for (int i = 0; i < 3; i++) b.world.m[i][3] *= o.scale;
    }
    for (auto& mi : m.meshes) {
        const Geometry& g = *mi.geo;
        if (g.tris.empty()) continue;
        EMesh e;
        e.name = unique(meshNames, safeName(mi.name));
        e.mat = mi.material;
        Mat4 N = mi.matrix.normalMatrix();
        size_t n = g.pos.size();
        e.pos.resize(n); e.nrm.resize(n); e.uv0 = g.uv0; e.uv1 = g.uv1;
        for (size_t i = 0; i < n; i++) { e.pos[i] = mi.matrix.point(g.pos[i]) * o.scale; e.nrm[i] = normalize(N.dir(g.nrm[i])); }
        e.tris = g.tris;
        if (mi.matrix.det3() < 0) for (size_t i = 0; i < e.tris.size(); i += 3) std::swap(e.tris[i], e.tris[i + 1]);
        if (g.tan.size() == n) {
            std::vector<V3> bt(n, V3{ 0, 0, 0 });
            for (size_t i = 0; i < e.tris.size(); i += 3) {
                u32 A = e.tris[i], B = e.tris[i + 1], C = e.tris[i + 2];
                V3 e1 = e.pos[B] - e.pos[A], e2 = e.pos[C] - e.pos[A];
                float u1 = g.uv0[B].x - g.uv0[A].x, u2 = g.uv0[C].x - g.uv0[A].x, v1 = g.uv0[B].y - g.uv0[A].y, v2 = g.uv0[C].y - g.uv0[A].y;
                V3 b = e2 * u1 - e1 * u2;
                if (u1 * v2 - u2 * v1 < 0) b = b * -1.f;
                for (u32 k : { A, B, C }) bt[k] = bt[k] + b;
            }
            for (size_t i = 0; i < n; i++) {
                V3 t = mi.matrix.dir(g.tan[i]), nn = e.nrm[i];
                t = t - nn * dot(nn, t);
                if (dot(t, t) < 1e-10f) t = fabsf(nn.x) < 0.9f ? cross(nn, V3{ 1, 0, 0 }) : cross(nn, V3{ 0, 1, 0 });
                t = normalize(t);
                e.tan.push_back({ t.x, t.y, t.z, dot(cross(nn, t), bt[i]) < 0 ? -1.f : 1.f });
            }
        }
        if (o.vertexColors && g.col.size() == n && !m.materials[mi.material].isFur()) {
            e.col = g.col;
            for (auto& c : e.col) for (float* f : { &c.x, &c.y, &c.z, &c.w }) *f = std::min(1.f, std::max(0.f, *f));
        }
        if (!s.bones.empty()) {
            e.skin = g.skin;
            if (e.skin.size() != n || mi.bone >= 0) e.skin.assign(n, Geometry::Skin{ { u16(std::max(0, mi.bone)), 0, 0, 0 }, { 1, 0, 0, 0 } });
            for (auto& k : e.skin) {
                for (int i = 0; i < 4; i++) for (int j = i + 1; j < 4; j++) {
                    if (k.w[j] > 0 && k.j[i] == k.j[j]) { k.w[i] += k.w[j]; k.w[j] = 0; k.j[j] = 0; }
                    if (k.w[j] > k.w[i]) { std::swap(k.w[i], k.w[j]); std::swap(k.j[i], k.j[j]); }
                }
                float t = k.w[0] + k.w[1] + k.w[2] + k.w[3];
                if (t <= 0) { k = { { 0, 0, 0, 0 }, { 1, 0, 0, 0 } }; continue; }
                for (float& w : k.w) w /= t;
            }
        }
        s.meshes.push_back(std::move(e));
    }
    if (s.meshes.empty()) throw std::runtime_error("This model has no geometry to export");
    return s;
}

static int gxFactor(u32 v, bool src) {
    switch (v) { case 0: return 0; case 1: return 1; case 4: case 8: return 2; case 5: case 9: return 3; case 6: return 4; case 7: return 5; case 10: return 6; case 11: return 7; }
    return src ? 4 : 5;
}
void applyGameShaders(Archive& a, const Model& m, Scene& s, const std::string& dir) {
    std::map<u64, XenosShader> vs, ps;
    auto get = [&](std::map<u64, XenosShader>& c, u64 id) -> const XenosShader& {
        auto it = c.find(id);
        if (it == c.end()) { Bytes b = a.raw(id); it = c.emplace(id, translateXenos(b.data(), b.size())).first; }
        return it->second;
    };
    std::vector<Effect> fx(m.materials.size());
    std::vector<std::string> notes(m.materials.size());
    for (size_t i = 0; i < m.materials.size(); i++) {
        EMat& e = s.mats[i];
        fx[i] = a.loadEffect(m.materials[i].id);
        const Effect& E = fx[i];
        if (E.passes.empty()) continue;
        const XenosShader& P = get(ps, E.passes[0].ps);
        auto has = [&](const char* n) { return P.find(n) != nullptr; };
        e.game = true;
        if (!has("lightMap")) e.light = -1;
        if (!has("brightMap")) e.bright = -1;
        const bool outline = E.technique == "Standard_with_Outline";
        const FxPass& first = E.passes[0];
        const FxPass& last = !outline && E.passes.size() == 2 ? E.passes[1] : first;    // depth pass first, then the visible one
        auto st = [](const FxPass& p, int k, u32 d) { auto i2 = p.state.find(k); return i2 == p.state.end() ? d : i2->second; };
        e.blend = st(last, 0x3C, 0) != 0;
        if (e.blend) { e.src = gxFactor(st(last, 0x48, 1), true); e.dst = gxFactor(st(last, 0x4C, 0), false); }
        e.depthWrite = st(last, 0x30, 1) || (&last != &first && st(first, 0x30, 1));
        u32 cull = st(first, 0x38, 99);
        e.cull = &last != &first && st(last, 0x38, 99) != cull ? 0 : cull == 99 ? (e.alpha ? 0 : 1) : cull == 0 ? 0 : cull == 6 ? 2 : 1;
        e.alphaRef = st(last, 0x60, 1) ? int(st(last, 0x64, 0) & 255) : 0;
        e.alpha = e.blend ? 2 : e.alpha ? 1 : 0;
        // summary for the text file
        std::string& n = notes[i];
        n = "\nIn the .brres\n    The Wii has no pixel shaders, so its TEV stages stand in for the code above:\n    stage 1: diffuse texture x vertex colour\n";
        int k = 2;
        if (e.light >= 0) n += strf("    stage %d: x light map (second UV set)\n", k++);
        if (e.bright >= 0) n += strf("    stage %d: brightened by the bright map (game: divide by 1 - map x scale; TEV: multiply by 1 + map)\n", k++);
        std::string lost;
        auto miss = [&](const char* w) { lost += (lost.empty() ? "" : ", ") + std::string(w); };
        if (P.find("g_lightKit")) miss("real-time lights");
        if (has("normalMap")) miss("normal map");
        if (has("specularMap")) miss("specular highlights");
        if (has("cubeMap")) miss("reflections");
        if (has("parallaxMap")) miss("parallax");
        if (has("FurColor")) miss("fur shells");
        if (!lost.empty()) n += "    not carried over: " + lost + "\n";
    }
    // vertex colours and second UV sets, where the shader reads them
    std::vector<bool> col(s.mats.size());
    size_t k = 0;
    for (auto& mi : m.meshes) {
        const Geometry& g = *mi.geo;
        if (g.tris.empty()) continue;
        EMesh& e = s.meshes[k++];
        const Effect& E = fx[mi.material];
        if (E.passes.empty() || m.materials[mi.material].isFur()) continue;
        const FxPass& P = E.passes[0];
        bool reads = false;
        if (size_t(P.record) < g.inputs.size()) for (auto& in : get(vs, P.vs).inputs) for (auto& r : g.inputs[P.record]) reads |= r.second == VR_COL && r.first == (in.usage << 4 | in.index);
        if (reads && g.col.size() == e.pos.size()) {
            e.col = g.col;
            for (auto& c : e.col) for (float* f : { &c.x, &c.y, &c.z, &c.w }) *f = std::min(1.f, std::max(0.f, *f));
            col[e.mat] = true;
        } else e.col.clear();
    }
    for (auto& e : s.meshes) if (col[e.mat] && e.col.empty()) e.col.assign(e.pos.size(), V4{ 1, 1, 1, 1 });
    makeDirs(dir);
    for (size_t i = 0; i < m.materials.size(); i++) for (auto& f : decompileMaterial(a, m.materials[i])) {
        std::string t = f.text + (f.suffix == ".txt" ? notes[i] : "");
        writeFile(dir + "/" + s.mats[i].name + f.suffix, t.data(), t.size());
    }
}

void saveTextures(const Scene& s, const std::string& dir, bool tga) {
    if (s.tex.empty()) return;
    makeDirs(dir);
    for (auto& t : s.tex) {
        Bytes b = tga ? encodeTGA(t.im) : encodePNG(t.im);
        writeFile(dir + "/" + t.file + (tga ? ".tga" : ".png"), b.data(), b.size());
    }
}

std::string exportModel(Archive& a, const Model& m, const std::string& fmt, const std::string& dir, const std::string& name, const ExportOptions& o) {
    const ExportFormat* f = nullptr;
    for (auto& x : EXPORT_FORMATS) if (fmt == x.key) f = &x;
    if (!f) throw std::runtime_error("Unknown export format: " + fmt);
    Scene s = buildScene(a, m, o);
    makeDirs(dir);
    std::string path = dir + "/" + name + "." + f->ext;
    std::vector<EAnim> anims;
    if (formatHasAnimation(fmt)) anims = buildAnims(a, m, o, fmt == "smd");
    if (fmt == "gltf" || fmt == "glb") exportGLTF(s, anims, path, fmt == "glb");
    else if (fmt == "dae") {                                // one animation per file is all that most programs read
        const bool one = o.clips == 1 && anims.size() == 1;
        exportDAE(s, one ? &anims[0] : nullptr, path, "textures/");
        if (!one && !anims.empty()) makeDirs(dir + "/animations");
        if (!one) for (auto& e : anims) exportDAE(s, &e, dir + "/animations/" + e.name + ".dae", "../textures/");
    }
    else if (fmt == "fbx") exportFBX(s, anims, path);
    else if (fmt == "smd") exportSMD(s, anims, path);
    else if (fmt == "pmx") exportPMX(s, path);
    else { if (o.shaders) applyGameShaders(a, m, s, dir + "/shaders"); exportBRRES(a, s, path); }
    if (fmt != "glb" && fmt != "brres") saveTextures(s, dir + "/textures", fmt == "smd");
    return path;
}
