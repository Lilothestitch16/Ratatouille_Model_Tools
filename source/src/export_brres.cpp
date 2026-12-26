// Wii BRRES writer: MDL0 version 9 + TEX0 version 1 (the versions used by Super Smash Bros. Brawl).
#include "export.h"

namespace {
struct Strings {                                            // resource strings: u32 length, chars, NUL, 4-byte padding
    std::vector<std::pair<size_t, std::pair<size_t, std::string>>> refs;    // field, base it is relative to, text
    void ref(Out&, size_t field, size_t base, const std::string& s) { refs.push_back({ field, { base, s } }); }
    void write(Out& o) {
        std::map<std::string, size_t> at;
        o.align(32);
        for (auto& r : refs) at[r.second.second] = 0;
        for (auto& s : at) { o.i32(s.first.size()); s.second = o.pos(); o.raw(s.first.data(), s.first.size()); o.i8(0); o.align(4); }
        for (auto& r : refs) o.set32(r.first, u32(at[r.second.second] - r.second.first));
    }
};

// Name dictionary: a Patricia tree over bit positions counted from the start of the string.
struct Dict {
    size_t base = 0;
    std::vector<std::string> names;
    static size_t size(size_t n) { return 8 + 16 * (n + 1); }
    void reserve(Out& o, const std::vector<std::string>& n) { base = o.pos(); names = n; o.zero(size(n.size())); }
    void data(Out& o, size_t i, size_t at) { o.set32(base + 8 + 16 * (i + 1) + 12, u32(at - base)); }
    static bool bit(const std::string& s, int b) { size_t i = size_t(b) >> 3; return i < s.size() && ((u8(s[i]) >> (b & 7)) & 1); }
    void finish(Out& o, Strings& st) {
        struct N { int id; int l, r; };
        std::vector<N> t{ { 0xFFFF, 0, 0 } };
        auto name = [&](int i) { return i ? names[i - 1] : std::string(); };
        for (int k = 1; k <= int(names.size()); k++) {
            const std::string& s = names[k - 1];
            int p = 0, x = t[0].l;
            while (t[p].id > t[x].id) { p = x; x = bit(s, t[x].id) ? t[x].r : t[x].l; }
            const std::string c = name(x);
            int b = int(std::max(s.size(), c.size())) * 8 - 1;
            while (b > 0 && bit(s, b) == bit(c, b)) b--;
            p = 0; x = t[0].l;
            bool right = false;
            while (t[p].id > t[x].id && t[x].id > b) { p = x; right = bit(s, t[x].id); x = right ? t[x].r : t[x].l; }
            t.push_back(bit(s, b) ? N{ b, x, k } : N{ b, k, x });
            (right ? t[p].r : t[p].l) = k;
        }
        o.set32(base, u32(size(names.size())));
        o.set32(base + 4, u32(names.size()));
        for (size_t i = 0; i < t.size(); i++) {
            size_t e = base + 8 + 16 * i;
            o.set16(e, t[i].id); o.set16(e + 4, t[i].l); o.set16(e + 6, t[i].r);
            if (i) st.ref(o, e + 8, base, names[i - 1]);
        }
    }
};

void bp(Out& o, u32 v) { o.i8(0x61); o.i32(v); }

// ---- TEX0 ----
void writeTex(Archive& a, const ETex& t, Out& o, size_t bresBase, Strings& st) {
    const Image& im = t.im;
    size_t at = o.pos();
    Bytes d;
    int fmt = 5, bw, bh;
    if (im.w % 4 == 0 && im.h % 4 == 0) {
        Bytes bc = a.rawBC1(t.id, bw, bh);
        if (!bc.empty()) {                                  // lossless: BC1 blocks rearranged as CMPR
            fmt = 14;
            int W = (im.w + 7) / 8 * 2, H = (im.h + 7) / 8 * 2;
            for (int y = 0; y < H; y += 2) for (int x = 0; x < W; x += 2) for (int k = 0; k < 4; k++) {
                int X = std::min(x + (k & 1), bw - 1), Y = bh - 1 - std::min(y + k / 2, bh - 1);
                const u8* s = &bc[(size_t(Y) * bw + X) * 8];
                d.insert(d.end(), { s[1], s[0], s[3], s[2] });
                for (int r = 3; r >= 0; r--) { u8 v = s[4 + r]; d.push_back(u8((v & 3) << 6 | (v & 12) << 2 | (v & 48) >> 2 | v >> 6)); }
            }
        }
    }
    if (fmt == 5) {
        for (int y = 0; y < im.h; y += 4) for (int x = 0; x < im.w; x += 4) for (int k = 0; k < 16; k++) {
            int X = std::min(x + (k & 3), im.w - 1), Y = std::min(y + k / 4, im.h - 1);
            const u8* p = &im.rgba[(size_t(Y) * im.w + X) * 4];
            auto q = [&](int c, int bits) { return (p[c] * ((1 << bits) - 1) + 127) / 255; };
            int v = p[3] >= 0xE0 ? 0x8000 | q(0, 5) << 10 | q(1, 5) << 5 | q(2, 5) : q(3, 3) << 12 | q(0, 4) << 8 | q(1, 4) << 4 | q(2, 4);
            d.push_back(u8(v >> 8)); d.push_back(u8(v));
        }
    }
    o.raw("TEX0", 4); o.i32(0x40 + d.size()); o.i32(1); o.i32(u32(bresBase - at));
    o.i32(0x40); st.ref(o, o.pos(), at, t.file); o.i32(0); o.i32(0);
    o.i16(im.w); o.i16(im.h); o.i32(fmt); o.i32(1); o.f32(0); o.f32(0); o.i32(0); o.zero(12);
    o.raw(d.data(), d.size());
    o.align(32);
}

// Texture layers of a material: diffuse, light map, bright map.
std::vector<int> layers(const EMat& m) {
    std::vector<int> v;
    if (m.diffuse >= 0) v.push_back(m.diffuse);
    if (m.game && m.diffuse >= 0) { if (m.light >= 0) v.push_back(m.light); if (m.bright >= 0) v.push_back(m.bright); }
    return v;
}

// ---- MDL0 ----
void writeModel(const Scene& s, const std::string& modelName, Out& o, size_t bresBase, Strings& st) {
    const size_t mdl = o.pos();
    std::vector<Bone> bones = s.bones;
    bool rigged = !bones.empty();
    if (!rigged) bones.push_back({ modelName, -1, Mat4::identity() });
    size_t nb = bones.size();

    // nodes 0..nb-1 are the bones; blended influences follow
    typedef std::vector<std::pair<int, int>> Inf;           // (bone, weight * 10000)
    std::map<Inf, int> infIdx;
    std::vector<Inf> infs;
    std::vector<std::vector<u16>> nodeOf(s.meshes.size());
    std::vector<bool> used(nb), blended(nb);
    for (size_t m = 0; m < s.meshes.size(); m++) for (auto& k : s.meshes[m].skin) {
        Inf f;
        for (int i = 0; i < 4; i++) { int w = int(k.w[i] * 10000 + 0.5f); if (w > 0) f.push_back({ k.j[i], w }); }
        if (f.size() <= 1) { int b = f.empty() ? 0 : f[0].first; used[b] = true; nodeOf[m].push_back(u16(b)); continue; }
        std::sort(f.begin(), f.end());
        for (auto& x : f) blended[x.first] = true;
        auto r = infIdx.emplace(f, int(nb + infs.size()));
        if (r.second) infs.push_back(f);
        nodeOf[m].push_back(u16(r.first->second));
    }
    size_t nodes = nb + infs.size();
    if (nodes > 0xFFFF || s.meshes.size() > 0xFFFF) throw std::runtime_error("Model is too complex for MDL0");
    V3 lo = s.meshes[0].pos[0], hi = lo;
    size_t tris = 0;
    for (auto& e : s.meshes) {
        tris += e.tris.size() / 3;
        for (auto& p : e.pos) { lo = { std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z) }; hi = { std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z) }; }
    }
    auto box = [&](V3 a, V3 b) { for (float f : { a.x, a.y, a.z, b.x, b.y, b.z }) o.f32(f); };

    // header (0x40) and properties (0x40)
    o.raw("MDL0", 4); o.i32(0); o.i32(9); o.i32(u32(bresBase - mdl));
    o.zero(44);                                             // 11 section offsets
    st.ref(o, o.pos(), mdl, modelName); o.i32(0);
    o.i32(0x40); o.i32(-0x40); o.i32(0); o.i32(0); o.i32(tris * 3); o.i32(tris); o.i32(0); o.i32(nodes);
    o.i8(rigged); o.i8(0); o.i8(0); o.i8(0); o.i32(0x40); box(lo, hi);
    o.i32(nodes);
    for (size_t i = 0; i < nodes; i++) o.i32(i < nb ? (long long)i : -1);

    enum { DEFS, BONES, VTX, NRM, CLR, UV, MAT, SHD, OBJ, TEX };
    Dict dict[10];
    auto open = [&](int k, const std::vector<std::string>& n) { if (n.empty()) return; o.set32(mdl + 0x10 + 4 * k, u32(o.pos() - mdl)); dict[k].reserve(o, n); };
    std::vector<int> opa, xlu;
    for (size_t i = 0; i < s.meshes.size(); i++) (s.mats[s.meshes[i].mat].alpha == 2 ? xlu : opa).push_back(int(i));
    std::vector<std::string> defs{ "NodeTree" }, bn, gn, cn, un, mn, tn;
    if (!infs.empty()) defs.push_back("NodeMix");
    if (!opa.empty()) defs.push_back("DrawOpa");
    if (!xlu.empty()) defs.push_back("DrawXlu");
    for (auto& b : bones) bn.push_back(b.name);
    std::vector<int> colId(s.meshes.size(), -1);
    for (size_t i = 0; i < s.meshes.size(); i++) {
        gn.push_back(s.meshes[i].name);
        un.push_back(strf("#%d", int(i)));
        if (!s.meshes[i].col.empty()) { colId[i] = int(cn.size()); cn.push_back(s.meshes[i].name + "_col"); }
    }
    std::vector<int> uv1Id(s.meshes.size(), -1);
    for (size_t i = 0; i < s.meshes.size(); i++) if (layers(s.mats[s.meshes[i].mat]).size() > 1) { uv1Id[i] = int(un.size()); un.push_back(strf("#%d", uv1Id[i])); }
    // a material that is used with vertex colours needs its own channel setup
    std::vector<bool> matCol(s.mats.size());
    for (auto& e : s.meshes) if (!e.col.empty()) matCol[e.mat] = true;
    std::map<int, std::vector<std::pair<int, int>>> texUse; // texture -> (material, layer)
    for (size_t i = 0; i < s.mats.size(); i++) { mn.push_back(s.mats[i].name); auto l = layers(s.mats[i]); for (size_t k = 0; k < l.size(); k++) texUse[l[k]].push_back({ int(i), int(k) }); }
    for (auto& t : texUse) tn.push_back(s.tex[t.first].file);
    open(DEFS, defs); open(BONES, bn); open(VTX, gn); open(NRM, gn); open(CLR, cn); open(UV, un); open(MAT, mn); open(SHD, mn); open(OBJ, gn); open(TEX, tn);

    // texture -> material links (offsets filled in once materials exist)
    std::vector<std::pair<size_t, std::pair<size_t, std::pair<int, int>>>> texLinks;
    { size_t i = 0;
      for (auto& t : texUse) {
        size_t at = o.pos();
        dict[TEX].data(o, i++, at);
        o.i32(t.second.size());
        for (auto m : t.second) { texLinks.push_back({ o.pos(), { at, m } }); o.i32(0); o.i32(0); }
      } }

    // definitions
    size_t di = 0;
    dict[DEFS].data(o, di++, o.pos());
    for (size_t i = 0; i < nb; i++) { o.i8(2); o.i16(int(i)); o.i16(std::max(0, bones[i].parent)); }
    o.i8(1);
    if (!infs.empty()) {
        dict[DEFS].data(o, di++, o.pos());
        for (size_t i = 0; i < nb; i++) if (blended[i]) { o.i8(5); o.i16(int(i)); o.i16(int(i)); }
        for (size_t i = 0; i < infs.size(); i++) {
            o.i8(3); o.i16(int(nb + i)); o.i8(int(infs[i].size()));
            int total = 0;
            for (auto& w : infs[i]) total += w.second;
            for (auto& w : infs[i]) { o.i16(w.first); o.f32(double(w.second) / total); }
        }
        o.i8(1);
    }
    for (auto* list : { &opa, &xlu }) {
        if (list->empty()) continue;
        dict[DEFS].data(o, di++, o.pos());
        for (int i : *list) { o.i8(4); o.i16(s.meshes[i].mat); o.i16(i); o.i16(0); o.i8(0); }
        o.i8(1);
    }
    o.align(4);

    // bones
    std::vector<size_t> boneAt(nb);
    size_t firstBone = o.pos();
    for (size_t i = 0; i < nb; i++) boneAt[i] = firstBone + 0xD0 * i;
    for (size_t i = 0; i < nb; i++) {
        size_t at = o.pos();
        dict[BONES].data(o, i, at);
        Mat4 l = bones[i].parent < 0 ? bones[i].world : bones[bones[i].parent].world.inverse() * bones[i].world, inv = bones[i].world.inverse();
        double r[3];
        toEuler(l, r);
        int child = -1, next = -1, prev = -1;
        for (size_t k = 0; k < nb; k++) {
            if (bones[k].parent == int(i) && child < 0 && k != i) child = int(k);
            if (k != i && bones[k].parent == bones[i].parent) { if (k < i) prev = int(k); else if (next < 0) next = int(k); }
        }
        auto rel = [&](int k) { o.i32(k < 0 ? 0 : (long long)boneAt[k] - (long long)at); };
        o.i32(0xD0); o.i32(-(long long)(at - mdl)); st.ref(o, o.pos(), at, bones[i].name); o.i32(0); o.i32(i); o.i32(i);
        o.i32(rigged ? 0x118 | (used[i] || i == 0 ? 0x200 : 0) : 0x31F); o.i32(0); o.i32(0);
        for (int k = 0; k < 3; k++) o.f32(1);
        for (int k = 0; k < 3; k++) o.f32(r[k] * 180 / M_PI);
        for (int k = 0; k < 3; k++) o.f32(l.m[k][3]);
        if (i == 0) box(lo, hi); else o.zero(24);
        rel(bones[i].parent); rel(child); rel(next); rel(prev); o.i32(0);
        for (int k = 0; k < 12; k++) o.f32(bones[i].world.m[k / 4][k % 4]);
        for (int k = 0; k < 12; k++) o.f32(inv.m[k / 4][k % 4]);
    }

    // materials: texture * raster colour, then light map and bright map stages when built from the game's shaders; unlit
    std::vector<size_t> matAt, refAt, shdField;
    for (size_t i = 0; i < s.mats.size(); i++) {
        const EMat& m = s.mats[i];
        const std::vector<int> lay = layers(m);
        const int tx = int(lay.size());
        o.align(4);
        size_t at = o.pos(), refs = at + 0x414, dl = (refs + 0x34 * tx + 31) & ~size_t(31);
        matAt.push_back(at); refAt.push_back(refs);
        dict[MAT].data(o, i, at);
        o.i32(dl + 0x180 - at); o.i32(-(long long)(at - mdl)); st.ref(o, o.pos(), at, m.name); o.i32(0); o.i32(i);
        o.i32(m.alpha == 2 ? 0x80000000u : 0);
        o.i8(tx); o.i8(1); o.i8(std::max(1, tx)); o.i8(0);                // texgens, light channels, TEV stages, indirect stages
        o.i32(!m.game ? (m.alpha ? 0 : 2) : m.cull == 0 ? 0 : m.cull == 2 ? 1 : 2);                             // cull none / back faces
        o.i8(m.alpha != 1); o.i8(0xFF); o.i8(0xFF); o.i8(0); // depth test before texture, no light set, no fog set
        o.i32(0); o.i32(-1);
        shdField.push_back(o.pos()); o.i32(0);
        o.i32(tx); o.i32(tx ? 0x414 : 0); o.i32(0); o.i32(dl - at);
        while (o.pos() < at + 0x1A4) o.i8(0);
        o.i32((1 << 4 * tx) - 1); o.i32(0);
        for (int k = 0; k < 8; k++) { o.f32(1); o.f32(1); o.f32(0); o.f32(0); o.f32(0); }
        for (int k = 0; k < 8; k++) {
            o.i8(0xFF); o.i8(0xFF); o.i8(0); o.i8(1);
            for (int c = 0; c < 12; c++) o.f32(c % 5 == 0 ? 1 : 0);
        }
        u32 ctl = matCol[i] ? 0x701 : 0x700;                // colour from vertices or from the material register, lighting off
        o.i32(0x3F); o.i32(0xFFFFFFFF); o.i32(0xFFFFFFFF); o.i32(ctl); o.i32(ctl);
        o.i32(0xF); o.i32(0xFF); o.i32(0); o.i32(0); o.i32(0);
        for (int k = 0; k < tx; k++) {
            size_t ref = o.pos();
            st.ref(o, ref, ref, s.tex[lay[k]].file);
            for (u32 v : { 0u, 0u, 0u, 0u, u32(k), u32(k), 1u, 1u, 1u, 1u, 0u, 0u, 0u }) o.i32(v);  // wrap repeat, linear filters
        }
        while (o.pos() < dl) o.i8(0);
        const bool xl = m.alpha == 2, test = m.game ? m.alpha && m.alphaRef > 0 : m.alpha == 1;
        bp(o, test ? 0xF33E0000 | (m.game ? m.alphaRef : 0x80) : 0xF33F0000);   // alpha test
        bp(o, (m.game ? m.depthWrite : !xl) ? 0x40000017 : 0x40000007);         // depth mode
        bp(o, 0xFE00FFE3); bp(o, 0x41003000 | (m.game && xl ? m.src << 8 | m.dst << 5 : 0x4A0) | (xl ? 1 : 0)); bp(o, 0x42000000); o.zero(7);
        for (int r = 0; r < 3; r++) { bp(o, (0xE2 + 2 * r) << 24); for (int k = 0; k < 3; k++) bp(o, (0xE3 + 2 * r) << 24); }
        o.zero(4);
        for (int r = 0; r < 8; r++) bp(o, u32(0xE0 + r) << 24 | 0x800000);
        o.zero(24);
        bp(o, 0x25000000); bp(o, 0x26000000); o.zero(54);
        for (int k = 0; k < tx; k++) {                      // layer 0 uses the first UV set, the others the second
            o.i8(0x10); o.i32(0x1040 + k); o.i32(k ? 0x5300 : 0x5280); o.i8(0x10); o.i32(0x1050 + k); o.i32(3 * k);
        }
        while (o.pos() < dl + 0x180) o.i8(0);
    }
    // Shaders are shared: every material has a dictionary entry, but only one shader exists per combination of layers.
    // BrawlCrate can hold no more than 128 distinct shaders per model.
    std::map<std::string, size_t> shader;
    for (size_t i = 0; i < s.mats.size(); i++) {
        const EMat& m = s.mats[i];
        const int tx = int(layers(m).size()), stages = std::max(1, tx);
        std::string key = strf("%d", tx) + (tx > 1 && m.light >= 0 ? "L" : "") + (tx > 1 && m.bright >= 0 ? "B" : "");
        if (!shader.count(key)) {
            o.align(32);
            size_t at = o.pos();
            const int index = int(shader.size());
            shader[key] = at;
            o.i32(0x200); o.i32(-(long long)(at - mdl)); o.i32(index); o.i8(stages); o.zero(3);
            for (int k = 0; k < 8; k++) o.i8(k < tx ? k : 0xFF);
            o.zero(8);
            static const u32 KSEL[8] = { 0xF6000004, 0xF700000E, 0xF8000000, 0xF900000C, 0xFA000005, 0xFB00000D, 0xFC00000A, 0xFD00000E };
            for (u32 k : KSEL) { bp(o, 0xFE00000F); bp(o, k); }
            bp(o, 0x27FFFFFF); o.zero(11);
            u32 order[4] = { 0x3BF, 0x3BF, 0x3BF, 0x3BF }, color[4] = {}, alpha[4] = {};
            order[0] = tx ? 0x040 : 0x03F;                  // texture * raster, or raster only
            color[0] = tx ? 0x08F8AF : 0x08FFFA; alpha[0] = tx ? 0x08F2F0 : 0x08FFD0;
            for (int k = 1; k < stages; k++) {
                bool bright = m.light < 0 || k == 2;
                order[k] = 0x3C0 | k << 3 | k;
                color[k] = bright ? 0x08F080 : 0x08F08F;    // previous + previous * map, or previous * map
                alpha[k] = 0x08FF80;
            }
            for (int q = 0; 2 * q < stages; q++) {          // stages are stored in pairs
                const size_t pair = o.pos();
                const bool two = 2 * q + 1 < stages;
                bp(o, 0xFEFFFFF0); bp(o, u32(0xF6 + q) << 24 | 0x38C0); bp(o, u32(0x28 + q) << 24 | order[2 * q + 1] << 12 | order[2 * q]);
                for (auto* e : { color, alpha }) for (int j = 0; j < 2; j++) if (j == 0 || two) bp(o, u32(0xC0 + 4 * q + 2 * j + (e == alpha)) << 24 | e[2 * q + j]); else o.zero(5);
                bp(o, u32(0x10 + 2 * q) << 24); if (two) bp(o, u32(0x11 + 2 * q) << 24); else o.zero(5);
                while (o.pos() < pair + 0x30) o.i8(0);
            }
            while (o.pos() < at + 0x200) o.i8(0);
        }
        dict[SHD].data(o, i, shader[key]);
        o.set32(shdField[i], u32((long long)shader[key] - (long long)matAt[i]));
    }

    // objects
    for (size_t i = 0; i < s.meshes.size(); i++) {
        const EMesh& e = s.meshes[i];
        const bool sk = rigged, col = colId[i] >= 0, two = uv1Id[i] >= 0;
        o.align(32);
        size_t at = o.pos();
        dict[OBJ].data(o, i, at);
        // display list first: triangles in batches of at most ten matrices
        Out p; p.be = true;
        std::vector<u16> cur;
        std::vector<u32> batch;
        std::set<u16> table;
        auto flush = [&] {
            if (batch.empty()) return;
            if (sk) {
                for (size_t k = 0; k < cur.size(); k++) { p.i8(0x20); p.i16(cur[k]); p.i16(0xB000 | int(12 * k)); }
                for (size_t k = 0; k < cur.size(); k++) { p.i8(0x28); p.i16(cur[k]); p.i16(0x8400 | int(9 * k)); }
            }
            p.i8(0x90); p.i16(int(batch.size()));
            for (size_t t = 0; t < batch.size(); t += 3) for (int c : { 0, 2, 1 }) {    // GX front faces are clockwise
                u32 v = batch[t + c];
                if (sk) p.i8(3 * int(std::find(cur.begin(), cur.end(), nodeOf[i][v]) - cur.begin()));
                p.i16(v); p.i16(v);
                if (col) p.i16(v);
                p.i16(v);
                if (two) p.i16(v);
            }
            cur.clear(); batch.clear();
        };
        for (size_t t = 0; t < e.tris.size(); t += 3) {
            if (sk) {
                std::vector<u16> add;
                for (int c = 0; c < 3; c++) {
                    u16 n = nodeOf[i][e.tris[t + c]];
                    table.insert(n);
                    if (std::find(cur.begin(), cur.end(), n) == cur.end() && std::find(add.begin(), add.end(), n) == add.end()) add.push_back(n);
                }
                if (cur.size() + add.size() > 10) {
                    flush();
                    add.clear();
                    for (int c = 0; c < 3; c++) { u16 n = nodeOf[i][e.tris[t + c]]; if (std::find(add.begin(), add.end(), n) == add.end()) add.push_back(n); }
                }
                cur.insert(cur.end(), add.begin(), add.end());
            }
            if (batch.size() + 3 > 65532) { auto keep = cur; flush(); cur = keep; }
            batch.insert(batch.end(), e.tris.begin() + t, e.tris.begin() + t + 3);
        }
        flush();
        p.align(32);
        size_t defAt = (0x68 + (sk ? 2 * table.size() : 0) + 31) & ~size_t(31), primAt = defAt + 0xE0;
        u32 vcdLo = 0x1E00 | (sk ? 1 : 0) | (col ? 0x6000 : 0), xf = (two ? 0x24 : 0x14) | (col ? 1 : 0), vcdHi = two ? 0xF : 3;
        o.i32(primAt + p.pos()); o.i32(-(long long)(at - mdl)); o.i32(sk ? -1 : 0); o.i32(vcdLo); o.i32(vcdHi); o.i32(xf);
        o.i32(0xE0); o.i32(0x80); o.i32(defAt - 0x18);
        o.i32(p.pos()); o.i32(p.pos()); o.i32(primAt - 0x24);
        o.i32(0x2600 | (sk ? 1 : 0) | (col ? 0x800 : 0) | (two ? 0x4000 : 0)); o.i32(0);
        st.ref(o, o.pos(), at, e.name); o.i32(0); o.i32(i); o.i32(e.tris.size()); o.i32(e.tris.size() / 3);
        o.i16(int(i)); o.i16(int(i)); o.i16(colId[i]); o.i16(-1); o.i16(int(i)); o.i16(uv1Id[i]); for (int k = 0; k < 6; k++) o.i16(-1);
        o.i32(0x64);
        o.i32(table.size()); for (u16 n : table) o.i16(n);
        while (o.pos() < at + defAt) o.i8(0);
        o.zero(10);
        o.i16(0x0850); o.i32(vcdLo); o.i16(0x0860); o.i32(vcdHi); o.i8(0x10); o.i32(0x1008); o.i32(xf); o.i8(0);
        o.i16(0x0870); o.i32(0x41377009); o.i16(0x0880); o.i32(0xC8241209); o.i16(0x0890); o.i32(0x04824120);
        while (o.pos() < at + primAt) o.i8(0);
        o.raw(p.b.data(), p.pos());
    }

    // vertex arrays.  Vertices bound to one bone are stored in that bone's space, blended ones in model space.
    std::vector<Mat4> inv, nin;
    for (auto& b : bones) { inv.push_back(b.world.inverse()); nin.push_back(inv.back().normalMatrix()); }
    auto array = [&](int k, size_t i, size_t head, int isFull, int type, int stride, size_t n, const std::string& name, auto body, auto minmax) {
        o.align(32);
        size_t at = o.pos(), end = (head + n * stride + 31) & ~size_t(31);
        dict[k].data(o, i, at);
        o.i32(end); o.i32(-(long long)(at - mdl)); o.i32(head); st.ref(o, o.pos(), at, name); o.i32(0); o.i32(i); o.i32(isFull); o.i32(type);
        if (k == CLR) { o.i8(stride); o.i8(0); } else { o.i8(0); o.i8(stride); }
        o.i16(int(n));
        minmax();
        while (o.pos() < at + head) o.i8(0);
        for (size_t v = 0; v < n; v++) body(v);
        while (o.pos() < at + end) o.i8(0);
    };
    for (size_t i = 0; i < s.meshes.size(); i++) {
        const EMesh& e = s.meshes[i];
        std::vector<V3> p = e.pos;
        if (rigged) for (size_t v = 0; v < p.size(); v++) if (nodeOf[i][v] < nb) p[v] = inv[nodeOf[i][v]].point(p[v]);
        V3 a = p[0], b = a;
        for (auto& q : p) { a = { std::min(a.x, q.x), std::min(a.y, q.y), std::min(a.z, q.z) }; b = { std::max(b.x, q.x), std::max(b.y, q.y), std::max(b.z, q.z) }; }
        array(VTX, i, 0x40, 1, 4, 12, p.size(), e.name, [&](size_t v) { o.f32(p[v].x); o.f32(p[v].y); o.f32(p[v].z); }, [&] { box(a, b); });
    }
    for (size_t i = 0; i < s.meshes.size(); i++) {
        const EMesh& e = s.meshes[i];
        array(NRM, i, 0x20, 0, 4, 12, e.nrm.size(), e.name, [&](size_t v) {
            V3 n = rigged && nodeOf[i][v] < nb ? normalize(nin[nodeOf[i][v]].dir(e.nrm[v])) : e.nrm[v];
            o.f32(n.x); o.f32(n.y); o.f32(n.z); }, [] {});
    }
    for (size_t i = 0; i < s.meshes.size(); i++) if (colId[i] >= 0) {
        const EMesh& e = s.meshes[i];
        array(CLR, colId[i], 0x20, 1, 5, 4, e.col.size(), e.name + "_col",
              [&](size_t v) { for (float f : { e.col[v].x, e.col[v].y, e.col[v].z, e.col[v].w }) o.i8(int(f * 255 + 0.5f)); }, [] {});
    }
    for (int set = 0; set < 2; set++) for (size_t i = 0; i < s.meshes.size(); i++) {
        if (set && uv1Id[i] < 0) continue;
        const EMesh& e = s.meshes[i];
        std::vector<V2> uv = set ? e.uv1 : e.uv0;
        uv.resize(e.pos.size(), V2{ 0, 0 });                // what the game feeds its shader when a mesh has no second set
        V2 a{ uv[0].x, 1 - uv[0].y }, b = a;
        for (auto& q : uv) { a = { std::min(a.x, q.x), std::min(a.y, 1 - q.y) }; b = { std::max(b.x, q.x), std::max(b.y, 1 - q.y) }; }
        const size_t id = set ? uv1Id[i] : i;
        array(UV, id, 0x40, 1, 4, 8, uv.size(), un[id], [&](size_t v) { o.f32(uv[v].x); o.f32(1 - uv[v].y); }, [&] { o.f32(a.x); o.f32(a.y); o.f32(b.x); o.f32(b.y); });
    }
    for (auto& t : texLinks) { o.set32(t.first, u32(matAt[t.second.second.first] - t.second.first)); o.set32(t.first + 4, u32(refAt[t.second.second.first] + 0x34 * t.second.second.second - t.second.first)); }
    for (auto& d : dict) if (!d.names.empty()) d.finish(o, st);
    o.align(32);
    o.set32(mdl + 4, u32(o.pos() - mdl));
}
}

void exportBRRES(Archive& a, const Scene& s, const std::string& path) {
    Out o;
    o.be = true;
    Strings st;
    std::string model = safeName(baseName(path));
    std::set<int> used;
    for (auto& m : s.mats) for (int t : layers(m)) used.insert(t);
    std::vector<std::string> names;
    for (int t : used) names.push_back(s.tex[t].file);
    o.raw("bres", 4); o.i16(0xFEFF); o.i16(0); o.i32(0); o.i16(0x10); o.i16(int(2 + used.size()));
    o.raw("root", 4); o.i32(0);
    Dict root, models, textures;
    std::vector<std::string> folders{ "3DModels(NW4R)" };
    if (!names.empty()) folders.push_back("Textures(NW4R)");
    root.reserve(o, folders);
    root.data(o, 0, o.pos());
    models.reserve(o, { model });
    if (!names.empty()) { root.data(o, 1, o.pos()); textures.reserve(o, names); }
    o.set32(0x14, u32(o.pos() - 0x10));
    o.align(32);
    models.data(o, 0, o.pos());
    writeModel(s, model, o, 0, st);
    size_t i = 0;
    for (int t : used) { textures.data(o, i++, o.pos()); writeTex(a, s.tex[t], o, 0, st); }
    root.finish(o, st); models.finish(o, st);
    if (!names.empty()) textures.finish(o, st);
    st.write(o);
    o.align(32);
    o.set32(8, u32(o.pos()));
    writeFile(path, o.b.data(), o.b.size());
}
