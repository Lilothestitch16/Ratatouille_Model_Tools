#include "export.h"

void exportGLTF(const Scene& s, const std::vector<EAnim>& anims, const std::string& path, bool glb) {
    Out bin;
    std::string views, accs, meshes, nodes, mats, texs, imgs, skins, sceneNodes;
    int nv = 0, na = 0, nn = 0;
    auto add = [](std::string& l, const std::string& x) { if (!l.empty()) l += ",\n"; l += x; };
    auto view = [&](size_t at, int target) {
        add(views, strf("{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":%zu%s}", at, bin.pos() - at, target ? strf(",\"target\":%d", target).c_str() : ""));
        return nv++;
    };
    auto acc = [&](int v, int comp, size_t count, const char* type, const std::string& extra = "") {
        add(accs, strf("{\"bufferView\":%d,\"componentType\":%d,\"count\":%zu,\"type\":\"%s\"%s}", v, comp, count, type, extra.c_str()));
        return na++;
    };
    // joints first so node index == bone index
    std::vector<std::string> kids(s.bones.size());
    for (size_t i = 0; i < s.bones.size(); i++) {
        if (s.bones[i].parent >= 0) kids[s.bones[i].parent] += strf("%s%zu", kids[s.bones[i].parent].empty() ? "" : ",", i);
        else sceneNodes += strf("%s%zu", sceneNodes.empty() ? "" : ",", i);
    }
    for (size_t i = 0; i < s.bones.size(); i++, nn++) {
        Mat4 l = s.local(int(i));
        double e[3];
        toEuler(l, e);                                      // animated nodes may not use a matrix
        const double cx = cos(e[0] / 2), sx = sin(e[0] / 2), cy = cos(e[1] / 2), sy = sin(e[1] / 2), cz = cos(e[2] / 2), sz = sin(e[2] / 2);
        std::string m = strf("\"translation\":[%.9g,%.9g,%.9g],\"rotation\":[%.9g,%.9g,%.9g,%.9g]", l.m[0][3], l.m[1][3], l.m[2][3],
            sx * cy * cz - cx * sy * sz, cx * sy * cz + sx * cy * sz, cx * cy * sz - sx * sy * cz, cx * cy * cz + sx * sy * sz);
        add(nodes, strf("{\"name\":\"%s\",%s%s}", s.bones[i].name.c_str(), m.c_str(), kids[i].empty() ? "" : (",\"children\":[" + kids[i] + "]").c_str()));
    }
    if (!s.bones.empty()) {
        size_t at = bin.pos();
        std::string js;
        for (size_t i = 0; i < s.bones.size(); i++) {
            Mat4 v = s.bones[i].world.inverse();
            for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++) bin.f32(v.m[r][c]);
            js += strf("%s%zu", i ? "," : "", i);
        }
        int ibm = acc(view(at, 0), 5126, s.bones.size(), "MAT4");
        skins = strf("{\"joints\":[%s],\"inverseBindMatrices\":%d,\"skeleton\":0}", js.c_str(), ibm);
    }
    int mi = 0;
    for (auto& e : s.meshes) {
        size_t n = e.pos.size(), at = bin.pos();
        V3 lo = e.pos[0], hi = lo;
        for (auto& p : e.pos) {
            bin.f32(p.x); bin.f32(p.y); bin.f32(p.z);
            lo = { std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z) };
            hi = { std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z) };
        }
        std::string at_ = strf("\"POSITION\":%d", acc(view(at, 34962), 5126, n, "VEC3",
            strf(",\"min\":[%.9g,%.9g,%.9g],\"max\":[%.9g,%.9g,%.9g]", lo.x, lo.y, lo.z, hi.x, hi.y, hi.z)));
        at = bin.pos();
        for (auto& p : e.nrm) { bin.f32(p.x); bin.f32(p.y); bin.f32(p.z); }
        at_ += strf(",\"NORMAL\":%d", acc(view(at, 34962), 5126, n, "VEC3"));
        if (!e.tan.empty()) {
            at = bin.pos();
            for (auto& p : e.tan) { bin.f32(p.x); bin.f32(p.y); bin.f32(p.z); bin.f32(p.w); }
            at_ += strf(",\"TANGENT\":%d", acc(view(at, 34962), 5126, n, "VEC4"));
        }
        int set = 0;
        for (auto* uv : { &e.uv0, &e.uv1 }) {
            if (uv->empty()) continue;
            at = bin.pos();
            for (auto& p : *uv) { bin.f32(p.x); bin.f32(1 - p.y); }
            at_ += strf(",\"TEXCOORD_%d\":%d", set++, acc(view(at, 34962), 5126, n, "VEC2"));
        }
        if (!e.col.empty()) {
            at = bin.pos();
            for (auto& p : e.col) { bin.f32(p.x); bin.f32(p.y); bin.f32(p.z); bin.f32(p.w); }
            at_ += strf(",\"COLOR_0\":%d", acc(view(at, 34962), 5126, n, "VEC4"));
        }
        if (!e.skin.empty()) {
            at = bin.pos();
            for (auto& k : e.skin) for (int i = 0; i < 4; i++) bin.i16(k.w[i] > 0 ? k.j[i] : 0);
            at_ += strf(",\"JOINTS_0\":%d", acc(view(at, 34962), 5123, n, "VEC4"));
            at = bin.pos();
            for (auto& k : e.skin) for (float w : k.w) bin.f32(w);
            at_ += strf(",\"WEIGHTS_0\":%d", acc(view(at, 34962), 5126, n, "VEC4"));
        }
        at = bin.pos();
        for (u32 i : e.tris) bin.i32(i);
        int ix = acc(view(at, 34963), 5125, e.tris.size(), "SCALAR");
        add(meshes, strf("{\"name\":\"%s\",\"primitives\":[{\"attributes\":{%s},\"indices\":%d,\"material\":%d}]}", e.name.c_str(), at_.c_str(), ix, e.mat));
        add(nodes, strf("{\"name\":\"%s\",\"mesh\":%d%s}", e.name.c_str(), mi++, e.skin.empty() ? "" : ",\"skin\":0"));
        sceneNodes += strf("%s%d", sceneNodes.empty() ? "" : ",", nn++);
    }
    std::string anim;
    for (auto& A : anims) {
        std::string samp, chan;
        int ns = 0, time[2] = { -1, -1 };                   // accessors: every frame, only the first
        auto times = [&](bool still) {
            int& t = time[still];
            if (t < 0) {
                const int n = still ? 1 : A.frames;
                size_t at = bin.pos();
                for (int f = 0; f < n; f++) bin.f32(f / A.fps);
                t = acc(view(at, 0), 5126, n, "SCALAR", strf(",\"min\":[0],\"max\":[%.9g]", (n - 1) / A.fps));
            }
            return t;
        };
        times(false);                                       // keeps the length even if nothing moves
        for (int b = 0; b < A.bones; b++) for (int k = 0; k < 3; k++) {
            const bool still = b || k ? A.still(b, k) : false;
            const AnimKey& f0 = A.at(0, b);
            if (k == 2 && still && fabs(f0.s[0] - 1) + fabs(f0.s[1] - 1) + fabs(f0.s[2] - 1) < 1e-6) continue;
            const int n = still ? 1 : A.frames;
            size_t at = bin.pos();
            for (int f = 0; f < n; f++) { const AnimKey& e = A.at(f, b); const double* v = k == 0 ? e.t : k == 1 ? e.q : e.s; for (int i = 0; i < (k == 1 ? 4 : 3); i++) bin.f32(v[i]); }
            const int in = times(still), out = acc(view(at, 0), 5126, n, k == 1 ? "VEC4" : "VEC3");
            add(samp, strf("{\"input\":%d,\"output\":%d,\"interpolation\":\"LINEAR\"}", in, out));
            add(chan, strf("{\"sampler\":%d,\"target\":{\"node\":%d,\"path\":\"%s\"}}", ns++, b, k == 0 ? "translation" : k == 1 ? "rotation" : "scale"));
        }
        add(anim, "{\"name\":\"" + A.name + "\",\"samplers\":[" + samp + "],\"channels\":[" + chan + "]}");
    }
    bool specular = false;
    for (auto& m : s.mats) {
        std::string p = "\"metallicFactor\":0,\"roughnessFactor\":0.7", x;
        if (m.diffuse >= 0) p += strf(",\"baseColorTexture\":{\"index\":%d}", m.diffuse);
        if (m.normal >= 0) x += strf(",\"normalTexture\":{\"index\":%d,\"scale\":%.4g}", m.normal, m.bump);
        if (m.alpha) x += m.alpha == 1 ? ",\"alphaMode\":\"MASK\",\"alphaCutoff\":0.5" : ",\"alphaMode\":\"BLEND\"";
        if (m.specular >= 0) { specular = true; x += strf(",\"extensions\":{\"KHR_materials_specular\":{\"specularFactor\":%.4g,\"specularColorTexture\":{\"index\":%d}}}", std::min(1.f, m.specStrength), m.specular); }
        if (m.light >= 0) x += strf(",\"extras\":{\"lightMap\":\"%s\"}", s.tex[m.light].file.c_str());
        add(mats, strf("{\"name\":\"%s\",\"doubleSided\":%s,\"pbrMetallicRoughness\":{%s}%s}", m.name.c_str(), m.alpha ? "true" : "false", p.c_str(), x.c_str()));
    }
    for (size_t i = 0; i < s.tex.size(); i++) {
        add(texs, strf("{\"sampler\":0,\"source\":%zu}", i));
        if (glb) {
            Bytes png = encodePNG(s.tex[i].im);
            bin.align(4);
            size_t at = bin.pos();
            bin.raw(png.data(), png.size());
            add(imgs, strf("{\"name\":\"%s\",\"mimeType\":\"image/png\",\"bufferView\":%d}", s.tex[i].file.c_str(), view(at, 0)));
        } else add(imgs, strf("{\"name\":\"%s\",\"uri\":\"textures/%s.png\"}", s.tex[i].file.c_str(), s.tex[i].file.c_str()));
    }
    bin.align(4);
    std::string base = baseName(path);
    std::string j = "{\"asset\":{\"version\":\"2.0\",\"generator\":\"Ratatouille Model Viewer\"},\"scene\":0,\"scenes\":[{\"name\":\"" + s.name + "\",\"nodes\":[" + sceneNodes +
        "]}],\n\"nodes\":[" + nodes + "],\n\"meshes\":[" + meshes + "],\n\"materials\":[" + mats + "],\n";
    if (specular) j += "\"extensionsUsed\":[\"KHR_materials_specular\"],\n";
    if (!s.tex.empty()) j += "\"textures\":[" + texs + "],\n\"images\":[" + imgs + "],\n\"samplers\":[{\"magFilter\":9729,\"minFilter\":9987,\"wrapS\":10497,\"wrapT\":10497}],\n";
    if (!skins.empty()) j += "\"skins\":[" + skins + "],\n";
    if (!anim.empty()) j += "\"animations\":[" + anim + "],\n";
    j += "\"accessors\":[" + accs + "],\n\"bufferViews\":[" + views + "],\n\"buffers\":[{\"byteLength\":" + std::to_string(bin.pos()) +
        (glb ? "" : ",\"uri\":\"" + base + ".bin\"") + "}]}";
    if (!glb) {
        writeFile(path, j.data(), j.size());
        writeFile(path.substr(0, path.find_last_of('.')) + ".bin", bin.b.data(), bin.b.size());
        return;
    }
    while (j.size() % 4) j += ' ';
    Out o;
    o.i32(0x46546C67); o.i32(2); o.i32(28 + j.size() + bin.pos());
    o.i32(j.size()); o.i32(0x4E4F534A); o.raw(j.data(), j.size());
    o.i32(bin.pos()); o.i32(0x004E4942); o.raw(bin.b.data(), bin.pos());
    writeFile(path, o.b.data(), o.b.size());
}
