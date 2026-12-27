// Archive, model and texture decoding.  Layout notes: docs/FORMAT.md
#include "core.h"

Mat4 Mat4::inverse() const {
    Mat4 r = identity();
    double d = det3();
    if (fabs(d) < 1e-30) return r;
    d = 1 / d;
    r.m[0][0] = (m[1][1]*m[2][2]-m[1][2]*m[2][1])*d; r.m[0][1] = (m[0][2]*m[2][1]-m[0][1]*m[2][2])*d; r.m[0][2] = (m[0][1]*m[1][2]-m[0][2]*m[1][1])*d;
    r.m[1][0] = (m[1][2]*m[2][0]-m[1][0]*m[2][2])*d; r.m[1][1] = (m[0][0]*m[2][2]-m[0][2]*m[2][0])*d; r.m[1][2] = (m[0][2]*m[1][0]-m[0][0]*m[1][2])*d;
    r.m[2][0] = (m[1][0]*m[2][1]-m[1][1]*m[2][0])*d; r.m[2][1] = (m[0][1]*m[2][0]-m[0][0]*m[2][1])*d; r.m[2][2] = (m[0][0]*m[1][1]-m[0][1]*m[1][0])*d;
    for (int i = 0; i < 3; i++) r.m[i][3] = -(r.m[i][0]*m[0][3] + r.m[i][1]*m[1][3] + r.m[i][2]*m[2][3]);
    return r;
}
Mat4 Mat4::normalMatrix() const {
    Mat4 i = inverse(), r = identity();
    for (int a = 0; a < 3; a++) for (int b = 0; b < 3; b++) r.m[a][b] = i.m[b][a];
    return r;
}
V3 normalize(V3 v) {
    float l = sqrtf(dot(v, v));
    return l > 1e-8f ? v * (1 / l) : V3{ 0, 1, 0 };
}
V3 cross(V3 a, V3 b) { return { a.y*b.z - a.z*b.y, a.z*b.x - a.x*b.z, a.x*b.y - a.y*b.x }; }

static inline u16 r16(const u8* p) { return u16(p[0] << 8 | p[1]); }
static inline u32 r32(const u8* p) { return u32(p[0]) << 24 | u32(p[1]) << 16 | u32(p[2]) << 8 | p[3]; }
static inline u64 r64(const u8* p) { return u64(r32(p)) << 32 | r32(p + 4); }
static inline float rf(const u8* p) { u32 v = r32(p); float f; memcpy(&f, &v, 4); return std::isfinite(f) ? f : 0; }
static float half(u16 h) {
    int e = (h >> 10) & 31, m = h & 1023;
    float v = e == 0 ? ldexpf(float(m), -24) : e == 31 ? 0.f : ldexpf(float(m | 1024), e - 25);
    return h & 0x8000 ? -v : v;
}
static V3 packedN(u32 u, int bx, int by, int bz) {
    auto f = [&](int s, int b) { s32 v = s32(u << (32 - s - b)) >> (32 - b); return std::max(-1.f, float(v) / float((1 << (b - 1)) - 1)); };
    return normalize({ f(0, bx), f(bx, by), f(bx + by, bz) });
}
[[noreturn]] static void fail(const std::string& s) { throw std::runtime_error(s); }
static void need(bool ok, const char* what) { if (!ok) fail(std::string("Corrupt or truncated data: ") + what); }

u64 Material::diffuse() const {
    for (const char* r : { "diffuseMap", "FurColor", "sampDiffuse" }) if (u64 t = role(r)) return t;
    for (auto& t : tex) if (t.first != "cubeMap") return t.second;
    return 0;
}

// ---- archive -------------------------------------------------------------
Archive::Archive(const std::string& p) : path(p) {
    FILE* f = openFile(p, "rb");
    if (!f) fail("Cannot open " + p);
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    file.resize(n > 0 ? n : 0);
    size_t got = file.empty() ? 0 : fread(file.data(), 1, file.size(), f);
    fclose(f);
    if (got != file.size() || file.size() < 0x860 || memcmp(file.data(), "HEB\x1a", 4)) fail("Not a big-endian (Xbox 360) .ho archive");
    const u8* b = file.data();
    size_t N = file.size();
    if (memcmp(b + 0x800, "MAST", 4) || memcmp(b + 0x820, "SECT", 4)) fail("MAST / SECT header not found");
    u64 base = u64(r32(b + 0x83C)) << 11;
    need(base + 0x20 <= N && !memcmp(b + base, "SECT", 4), "section directory");
    u32 layers = r32(b + base + 4);
    need(base + 0x20 + 64ull * layers <= N, "layer table");
    std::unordered_map<u64, std::string> names;
    std::vector<Asset> raw;
    for (u32 i = 0; i < layers; i++) {
        const u8* L = b + base + 0x20 + 64 * i;
        u64 off = u64(r32(L + 28)) << 11, sub = base + r32(L + 56);
        need(sub + 16 <= N, "layer header");
        const u8* s = b + sub;
        u32 cnt = r32(s + 8), extra = r32(s + 12);
        if (!memcmp(s, "PSL\0", 4)) {
            need(sub + 16 + 16ull * cnt <= N, "layer sections");
            for (u32 k = 0; k < cnt; k++) {
                const u8* e = s + 16 + 16 * k;
                if (r32(e) != 0) continue;
                u64 t = off + r32(e + 4);
                need(t + 0x20 <= N, "asset table");
                u32 num = r32(b + t);
                need(t + 0x20 + 32ull * num <= N, "asset table entries");
                for (u32 j = 0; j < num; j++) {
                    const u8* q = b + t + 0x20 + 32 * j;
                    Asset a{ r64(q + 16), r32(q + 24), r32(q + 8), off + r32(q + 4), "" };
                    if (a.off + a.size <= N) raw.push_back(a);
                }
            }
        } else if (!memcmp(s, "PSLD", 4)) {
            u64 q = off + extra;
            for (u32 j = 0; j < cnt && off + 4ull * j + 4 <= N; j++) {
                u32 z = r32(b + off + 4 * j);
                if (q + z > N || z < 33) break;
                const char* str = (const char*)b + q + 32;
                names[r64(b + q)] = std::string(str, strnlen(str, z - 32));
                q += z;
            }
        }
    }
    for (auto& a : raw) {           // localised layers repeat ids; the first copy wins
        if (!index.emplace(a.id, assets.size()).second) continue;
        auto it = names.find(a.id);
        a.name = it != names.end() ? it->second : strf("%08X%08X", u32(a.id >> 32), u32(a.id));
        assets.push_back(a);
    }
}
Archive::Span Archive::data(u64 id) const {
    const Asset* a = find(id);
    if (!a) fail(strf("Asset %08X%08X is not in this archive", u32(id >> 32), u32(id)));
    return { file.data() + a->off, a->size };
}
std::vector<const Asset*> Archive::byType(u32 t) const {
    std::vector<const Asset*> r;
    for (auto& a : assets) if (a.type == t) r.push_back(&a);
    return r;
}

// ---- geometry --------------------------------------------------------------
GeometryP Archive::loadGeometry(u64 id) {
    auto c = geoCache.find(id);
    if (c != geoCache.end()) return c->second;
    auto g = std::make_shared<Geometry>();
    Span d = data(id);
    need(d.n >= 0x58, "geometry header");
    g->id = id;
    g->material = r64(d.p);
    u32 ni = r16(d.p + 0x3C), nv = r16(d.p + 0x3E), ns = d.p[0x45], ps = r32(d.p + 0x50), pm = r32(d.p + 0x54);
    need(ps + 16ull * ns <= d.n, "stream table");

    // index buffer: one triangle strip with 0xFFFF restarts
    Span ib = data(r64(d.p + 8));
    need(ib.n >= 2ull * ni, "index buffer");
    u32 start = 0;
    for (u32 i = 0; i + 2 < ni; i++) {
        u32 a = r16(ib.p + 2 * i), b = r16(ib.p + 2 * i + 2), e = r16(ib.p + 2 * i + 4);
        if (a == 0xFFFF) { start = i + 1; continue; }
        if (b == 0xFFFF || e == 0xFFFF || a == b || b == e || a == e || a >= nv || b >= nv || e >= nv) continue;
        if ((i - start) & 1) std::swap(a, b);
        g->tris.insert(g->tris.end(), { a, b, e });
    }

    // vertex elements: union over all shader passes, mapped to this geometry's streams
    struct El { int off, type, usage; };
    std::map<std::pair<int, int>, u8> role;             // (stream, offset) -> what the element became
    struct Decl { int stream, off; u8 sem; };
    std::vector<std::vector<Decl>> decls;
    std::map<int, std::map<int, El>> els;
    Span eff = data(r64(data(g->material).p));
    need(eff.n >= 0x28, "effect");
    u32 nsh = r16(eff.p + 0x1E), m = pm;
    need(0x28 + 32ull * nsh <= eff.n, "shader table");
    for (u32 i = 0; i < nsh; i++) {
        Span vd = data(r64(data(r64(eff.p + 0x28 + 32 * i)).p + 0x10));
        int ne = vd.p[0], nst = vd.p[1];
        need(vd.n >= size_t(2 + 5 * ne) && m + nst <= d.n, "vertex declaration");
        for (int k = 0; k < ne; k++) {
            const u8* e = vd.p + 2 + 5 * k;
            els[d.p[m + e[0]]].insert({ e[1], El{ e[1], e[4], e[2] } });
            if (decls.size() <= i) decls.resize(i + 1);
            decls[i].push_back({ d.p[m + e[0]], e[1], u8(e[2] << 4 | (e[3] & 15)) });
        }
        m += nst;
    }
    bool skinned = find(id)->type == T_SKIN, cpu = false, cpuTan = false;
    for (u32 i = 0; i < ns; i++) if (skinned && r64(d.p + ps + 16 * i) == 0) { cpu = true; cpuTan |= d.p[ps + 16 * i + 8] >= 8; }

    if (cpu) {                                          // streams without a buffer are filled by the game's CPU skinning
        int n = 0;
        for (u32 si = 0; si < ns; si++) if (si == 0 || !r64(d.p + ps + 16 * si)) for (auto& kv : els[si])
            role[{ int(si), kv.first }] = kv.second.type == 2 ? VR_POS : kv.second.type == 43 || kv.second.type == 44 ? (n++ == 0 ? VR_NRM : VR_TAN) : VR_NONE;
    }
    std::vector<std::pair<int, int>> byteAt;
    std::vector<std::pair<const u8*, int>> bytes4;      // weight / index elements (pointer, stride)
    int nPacked = 0, nHalf = 0;
    for (u32 si = 0; si < ns; si++) {
        u64 sid = r64(d.p + ps + 16 * si);
        int stride = d.p[ps + 16 * si + 8];
        if (!sid || (cpu && si == 0)) continue;
        Span v = data(sid);
        need(v.n >= u64(nv) * stride, "vertex buffer");
        for (auto& kv : els[si]) {
            const El& e = kv.second;
            static const std::map<int, int> SIZE = { {1,8},{2,12},{3,16},{4,4},{8,4},{15,4},{43,4},{44,4} };
            auto sz = SIZE.find(e.type);
            if (sz == SIZE.end() || e.off + sz->second > stride) continue;
            const u8* p = v.p + e.off;
            auto each = [&](auto fn) { for (u32 i = 0; i < nv; i++) fn(p + size_t(i) * stride); };
            if (e.usage == 0 && e.type == 2) { role[{ int(si), e.off }] = VR_POS; g->pos.clear(); each([&](const u8* q) { g->pos.push_back({ rf(q), rf(q + 4), rf(q + 8) }); }); }
            else if (e.type == 43 || e.type == 44) {
                auto& dst = nPacked++ == 0 ? g->nrm : g->tan;
                if (nPacked > 2) continue;
                role[{ int(si), e.off }] = nPacked == 1 ? VR_NRM : VR_TAN;
                bool n11 = e.type == 43;
                if (nPacked == 2) each([&](const u8* q) { g->tanW.push_back(n11 || s32(r32(q)) >> 30 >= 0 ? 1.f : -1.f); });
                each([&](const u8* q) { dst.push_back(n11 ? packedN(r32(q), 11, 11, 10) : packedN(r32(q), 10, 10, 10)); });
            } else if (e.type == 15) {
                if (nHalf >= 2) continue;
                role[{ int(si), e.off }] = nHalf == 0 ? VR_UV0 : VR_UV1;
                auto& dst = nHalf++ == 0 ? g->uv0 : g->uv1;
                each([&](const u8* q) { dst.push_back({ half(r16(q)), half(r16(q + 2)) }); });
            } else if (e.type == 4 && g->col.empty()) role[{ int(si), e.off }] = VR_COL, each([&](const u8* q) { g->col.push_back({ q[1] / 255.f, q[2] / 255.f, q[3] / 255.f, q[0] / 255.f }); });
            else if (e.type == 3 && g->col.empty()) role[{ int(si), e.off }] = VR_COL, each([&](const u8* q) { g->col.push_back({ rf(q), rf(q + 4), rf(q + 8), rf(q + 12) }); });
            else if (e.type == 8) { bytes4.push_back({ p, stride }); byteAt.push_back({ int(si), e.off }); }
        }
    }
    for (size_t i = 0; i < byteAt.size() && i < 2; i++) role[byteAt[i]] = byteAt.size() == 1 || i == 1 ? VR_JOINTS : VR_WEIGHTS;
    g->inputs.resize(decls.size());
    for (size_t i = 0; i < decls.size(); i++) for (auto& q : decls[i]) { auto r = role.find({ q.stream, q.off }); g->inputs[i].push_back({ q.sem, r == role.end() ? u8(VR_NONE) : r->second }); }
    auto oneBone = [](int j) { return Geometry::Skin{ { u16(j), 0, 0, 0 }, { 1, 0, 0, 0 } }; };
    if (cpu) {
        // fur characters keep a pre-skinning buffer: blocks of 4 vertices, sections sorted by influence count
        need(d.n >= 0x78, "skin header");
        Span b = data(r64(d.p + ps));
        u32 nsec = d.p[0x72], psec = r32(d.p + 0x74);
        need(psec + 4ull * nsec <= d.n, "influence sections");
        g->pos.clear(); g->nrm.clear(); g->tan.clear();
        size_t o = 0;
        int tw = cpuTan ? 20 : 16;
        for (u32 s = 0; s < nsec; s++) {
            u32 blocks = r16(d.p + psec + 4 * s) / 4;
            bool one = d.p[psec + 4 * s + 2] == 1;
            size_t words = tw + (one ? 4 : 8);
            need(o + blocks * words * 4 <= b.n, "skin vertex data");
            for (u32 k = 0; k < blocks; k++, o += words * 4) for (int i = 0; i < 4; i++) {
                const u8* q = b.p + o;
                auto W = [&](int w) { return r32(q + 4 * (w + i)); };
                g->pos.push_back({ rf(q + 16 * i), rf(q + 16 * i + 4), rf(q + 16 * i + 8) });
                u32 last = r32(q + 16 * i + 12);
                if (one) {
                    g->nrm.push_back(packedN(last, 10, 10, 10));
                    if (cpuTan) g->tan.push_back(packedN(W(16), 10, 10, 10)), g->tanW.push_back(s32(W(16)) >> 30 >= 0 ? 1.f : -1.f);
                    g->skin.push_back(oneBone(W(tw) / 48));
                } else {
                    g->nrm.push_back(packedN(W(16), 10, 10, 10));
                    if (cpuTan) g->tan.push_back(packedN(W(20), 10, 10, 10)), g->tanW.push_back(s32(W(20)) >> 30 >= 0 ? 1.f : -1.f);
                    u32 ji = W(tw + 4);
                    Geometry::Skin sk{};
                    for (int c2 = 0; c2 < 4; c2++) { sk.w[c2] = ((last >> (8 * c2)) & 255) / 255.f; sk.j[c2] = sk.w[c2] > 0 ? (ji >> (8 * c2)) & 255 : 0; }
                    g->skin.push_back(sk);
                }
            }
        }
        need(g->pos.size() >= nv, "skin vertex count");
        g->pos.resize(nv); g->nrm.resize(nv); g->skin.resize(nv);
        if (cpuTan) { g->tan.resize(nv); g->tanW.resize(nv); }
    } else if (skinned && !bytes4.empty()) {
        for (u32 i = 0; i < nv; i++) {
            const u8* a = bytes4[0].first + size_t(i) * bytes4[0].second;
            if (bytes4.size() == 1) { g->skin.push_back(oneBone(a[3])); continue; }
            const u8* j = bytes4[1].first + size_t(i) * bytes4[1].second;
            Geometry::Skin sk{};
            for (int k = 0; k < 4; k++) { sk.w[k] = a[3 - k] / 255.f; sk.j[k] = a[3 - k] ? j[3 - k] : 0; }
            g->skin.push_back(sk);
        }
    }
    need(g->pos.size() == nv && nv > 0, "vertex positions");
    if (g->nrm.empty()) {           // never happens in the shipped files, but keep exporters simple
        g->nrm.assign(nv, V3{ 0, 0, 0 });
        for (size_t i = 0; i < g->tris.size(); i += 3) {
            V3 n = cross(g->pos[g->tris[i+1]] - g->pos[g->tris[i]], g->pos[g->tris[i+2]] - g->pos[g->tris[i]]);
            for (int k = 0; k < 3; k++) g->nrm[g->tris[i+k]] = g->nrm[g->tris[i+k]] + n;
        }
        for (auto& n : g->nrm) n = normalize(n);
    }
    if (g->uv0.empty()) g->uv0.assign(nv, V2{ 0, 0 });
    return geoCache[id] = g;
}

static Mat4 mat34(const u8* p) {
    Mat4 r = Mat4::identity();
    for (int i = 0; i < 12; i++) r.m[i / 4][i % 4] = rf(p + 4 * i);
    return r;
}

#include "bonenames.inc"

static Mat4 rigid(Mat4 m) {                         // drop scale and mirroring, keep the position
    V3 x = normalize(V3{ float(m.m[0][0]), float(m.m[1][0]), float(m.m[2][0]) }), y{ float(m.m[0][1]), float(m.m[1][1]), float(m.m[2][1]) };
    y = normalize(y - x * dot(x, y));
    V3 z = cross(x, y);
    const V3 c[3] = { x, y, z };
    for (int i = 0; i < 3; i++) { m.m[0][i] = c[i].x; m.m[1][i] = c[i].y; m.m[2][i] = c[i].z; }
    return m;
}

std::vector<Bone> Archive::loadSkeleton(u64 id) {
    Span d = data(id);
    need(d.n >= 0x30, "skeleton");
    // byte 1 is 0 in a shorter header without the root-motion channel; its parent table is named one field earlier
    u32 n = r16(d.p + 4), par = r32(d.p + (d.p[1] ? 0x10 : 0x0C)), mats = r32(d.p + 0x18);
    need(par + n <= d.n && mats + 48ull * n <= d.n, "skeleton tables");
    std::vector<std::string> names;
    for (auto& t : BONE_NAMES) if (t.id == id) {
        for (const char* q = t.names; *q;) { const char* e = strchr(q, ' '); size_t l = e ? size_t(e - q) : strlen(q); names.emplace_back(q, l); q += l + (e != nullptr); }
        break;
    }
    if (names.size() != n) names.clear();
    std::vector<Bone> b;
    std::vector<u32> broken;
    for (u32 i = 0; i < n; i++) {
        int p = d.p[par + i];
        Mat4 inv = mat34(d.p + mats + 48 * i);
        double big = 0, len = 0;
        for (int k = 0; k < 12; k++) { double v = fabs(inv.m[k / 4][k % 4]); big = std::max(big, std::isfinite(v) ? v : 1e30); if (k % 4 == 0) len += v * v; }
        bool bad = big > 1e6 || !(len > 1e-6);
        if (bad) broken.push_back(i);
        b.push_back({ names.empty() ? strf("Bone_%03d", i) : names[i], p < int(i) ? p : -1, bad ? Mat4::identity() : rigid(inv.inverse()), bad, inv });
    }
    for (u32 i : broken) {                          // one joint in the game was saved from uninitialised memory: put it between its children
        double c[3] = {}; int k = 0;
        for (auto& q : b) if (q.parent == int(i)) { k++; for (int j = 0; j < 3; j++) c[j] += q.world.m[j][3]; }
        if (!k && b[i].parent >= 0) { b[i].world = b[b[i].parent].world; continue; }
        for (int j = 0; j < 3 && k; j++) b[i].world.m[j][3] = c[j] / k;
    }
    for (u32 i : broken) b[i].inv = b[i].world.inverse();
    return b;
}

// The technique table: 12 bytes each {name, first four "phase" slots, flags}; slots {first feature, count}; features {first pass, pass count, light variant};
// a pass list gives shader records of 32 bytes {shader pair, render state, ...}.  Phase 3 is the lit draw; its first feature is the one without extra point lights.
Effect Archive::loadEffect(u64 material) {
    Effect E;
    Span md = data(material), e = data(r64(md.p));
    need(e.n >= 0x28, "effect");
    const u32 nt = e.p[0x18], ns = e.p[0x19], nf = r16(e.p + 0x1A), np = r16(e.p + 0x1C), nr = r16(e.p + 0x1E);
    const size_t t = 0x28 + 32ull * nr, f = t + 12 * nt, s = f + 8 * nf, l = s + 4 * ns;
    need(l + 2 * np <= e.n && nt > 0, "effect tables");
    u32 no = r32(e.p + t);
    if (no < e.n) E.technique.assign((const char*)e.p + no, strnlen((const char*)e.p + no, e.n - no));
    u32 slot = e.p[t + 7];
    need(slot < ns, "effect phase");
    u32 first = r16(e.p + s + 4 * slot), count = r16(e.p + s + 4 * slot + 2);
    if (!count || first >= nf) return E;
    u32 p0 = r16(e.p + f + 8 * first), pc = e.p[f + 8 * first + 2];
    need(p0 + pc <= np, "effect passes");
    for (u32 i = 0; i < pc; i++) {
        FxPass P;
        P.record = r16(e.p + l + 2 * (p0 + i));
        need(u32(P.record) < nr, "effect pass");
        const u8* r = e.p + 0x28 + 32 * P.record;
        P.pair = r64(r);
        Span q = data(P.pair);
        need(q.n >= 0x48, "shader pair");
        P.vs = r64(q.p); P.ps = r64(q.p + 8);
        const u32 names = r32(q.p + 0x38), vals = q.p[0x3C];
        for (u32 k = 0; k < vals && 0x48 + 8 * k + 8 <= q.n && names + 12 * k + 4 <= q.n; k++) {
            u32 nm = r32(q.p + names + 12 * k), off = r32(q.p + 0x4C + 8 * k), cnt = r16(q.p + 0x4A + 8 * k);
            if (nm >= q.n) continue;
            std::string n((const char*)q.p + nm, strnlen((const char*)q.p + nm, q.n - nm));
            if (q.p[0x48 + 8 * k] == 3) { if (off + 16 <= q.n) P.tex[n] = r64(q.p + off + 8); }
            else for (u32 j = 0; j < cnt && off + 4 * j + 4 <= q.n; j++) P.params[n].push_back(rf(q.p + off + 4 * j));
        }
        std::map<int, int> rank;
        for (u64 sid : { r64(r + 8), md.n >= 0x10 ? r64(md.p + 8) : 0 }) {      // the material may replace the pass's states
            const Asset* a = sid ? find(sid) : nullptr;
            if (!a || a->type != T_RENDERSTATE) continue;
            Span d = data(sid);
            for (u32 k = 0; k < d.p[2] && 4 + 8 * k + 8 <= d.n; k++) {
                int key = r16(d.p + 4 + 8 * k), pr = d.p[7 + 8 * k];
                if (rank.count(key) && rank[key] > pr) continue;
                rank[key] = pr; P.state[key] = r32(d.p + 8 + 8 * k);
            }
        }
        E.passes.push_back(P);
    }
    return E;
}

std::vector<LightKit> Archive::lightKits() const {
    std::vector<LightKit> v;
    for (auto* a : byType(T_LIGHTKIT)) {
        Span d = data(a->id);
        if (d.n < 132) continue;
        LightKit k;
        k.name = a->name;
        for (int i = 0; i < 3; i++) k.ambient[i] = rf(d.p + 4 * i);
        for (int l = 0; l < 5; l++) for (int i = 0; i < 3; i++) { k.light[l].color[i] = rf(d.p + 12 + 24 * l + 4 * i); k.light[l].angle[i] = rf(d.p + 24 + 24 * l + 4 * i); }
        v.push_back(k);
    }
    return v;
}

Material Archive::loadMaterial(u64 id) {
    static const char* ROLE[] = { "cubeMap", "diffuseMap", "specularMap", "normalMap", "parallaxMap", "lightMap", "brightMap" };
    Span d = data(id), e = data(r64(d.p));
    need(d.n >= 0x18 && e.n >= 0x28, "material");
    Material m;
    m.id = id;
    m.renderState = r64(d.p + 8);
    u32 ptab = r32(e.p), pcount = e.p[4], n = d.p[0x14];
    need(0x18 + 8ull * n <= d.n, "material parameters");
    for (u32 i = 0; i < n; i++) {
        const u8* q = d.p + 0x18 + 8 * i;
        int type = q[0], sem = q[1], cnt = r16(q + 2);
        u32 off = r32(q + 4);
        std::string name = type == 3 && sem < 7 ? ROLE[sem] : strf("param%d", sem);
        if (i < pcount && ptab + 12 * i + 4 <= e.n) {
            u32 no = r32(e.p + ptab + 12 * i);
            if (no < e.n) name = std::string((const char*)e.p + no, strnlen((const char*)e.p + no, e.n - no));
        }
        if (type == 3) {
            if (off + 16 > d.n) continue;
            u64 t = r64(d.p + off + 8);
            const Asset* a = find(t);
            if (a && a->type == T_TEXTURE) m.tex[name] = t;
        } else if (off + 4ull * cnt <= d.n) {
            for (int k = 0; k < cnt; k++) m.params[name].push_back(rf(d.p + off + 4 * k));
        }
    }
    u64 t = m.diffuse();
    m.name = t ? find(t)->name : strf("Material_%08X", u32(id));
    for (const char* s : { "_COMN_CO", "_CO" }) {
        size_t l = strlen(s);
        if (m.name.size() > l && !m.name.compare(m.name.size() - l, l, s)) { m.name.resize(m.name.size() - l); break; }
    }
    return m;
}

Model Archive::loadModel(u64 id, int depth) {
    const Asset* as = find(id);
    if (!as || as->type != T_MODEL) fail("Not a model asset");
    Span d = data(id);
    need(d.n >= 0x20, "model header");
    Model M;
    M.id = id;
    M.name = as->name;
    u32 geoms = r16(d.p), rends = r16(d.p + 2), nodes = r16(d.p + 4), refs = r16(d.p + 6);
    u64 skel = r64(d.p + 0x10);
    // header, node matrices, sector light tables, ids, then u16 tables
    size_t o = 0x20 + 48ull * nodes + 16ull * d.p[0x0A] + 32ull * d.p[0x0B];
    size_t t = o + 8ull * (geoms + refs);
    need(t + 2ull * (2 * rends + nodes + refs) <= d.n, "model tables");
    std::vector<Mat4> world(1, Mat4::identity());
    for (u32 i = 0; i < nodes; i++) {
        u32 p = r16(d.p + t + 2 * (rends + i));
        Mat4 l = mat34(d.p + 0x20 + 48 * i);
        world.push_back(p <= i ? world[p] * l : l);
    }
    if (const Asset* s = find(skel)) if (s->type == T_SKELETON) { M.bones = loadSkeleton(skel); M.skeleton = skel; M.rootTrack = data(skel).p[1] != 0; }
    const bool tree = depth == 0 && M.bones.empty() && nodes > 0;
    if (tree) {                                     // level scenery: its node tree stands in for a skeleton
        std::set<std::string> used{ "Root" };
        M.nodeTree = true;
        M.bones.push_back({ "Root", -1, Mat4::identity() });
        for (u32 i = 0; i < nodes; i++) {
            std::string n;
            for (u32 k = 0; k < refs && n.empty(); k++) if (r16(d.p + t + 2 * (2 * rends + nodes + k)) == i + 1) if (const Asset* ra = find(r64(d.p + o + 8 * (geoms + k)))) n = safeName(ra->name);
            const std::string base = n.empty() ? strf("Node_%03d", int(i + 1)) : n.substr(0, 56);     // Blender allows 63 characters
            n = base;
            for (int k = 2; !used.insert(n).second; k++) n = base + strf("_%d", k);
            u32 p = r16(d.p + t + 2 * (rends + i));
            M.bones.push_back({ n, p <= i ? int(p) : 0, rigid(world[i + 1]), false, world[i + 1].inverse() });
        }
    }
    std::map<u64, int> mats;
    auto addMat = [&](const Material& m) {
        auto it = mats.find(m.id);
        if (it != mats.end()) return it->second;
        M.materials.push_back(m);
        return mats[m.id] = int(M.materials.size()) - 1;
    };
    for (u32 r = 0; r < rends; r++) {
        u32 gi = r16(d.p + t + 2 * r), node = r16(d.p + t + 2 * (rends + nodes + r));
        u64 gid = gi < geoms ? r64(d.p + o + 8 * gi) : 0;
        const Asset* ga = find(gid);
        if (!ga || (ga->type != T_STATIC && ga->type != T_SKIN)) { M.missing++; continue; }
        GeometryP g = loadGeometry(gid);
        if (!tree) for (auto& s : g->skin) for (int k = 0; k < 4; k++) if (s.j[k] >= M.bones.size()) s = Geometry::Skin{ { 0, 0, 0, 0 }, { 1, 0, 0, 0 } };
        auto known = mats.find(g->material);
        int mi = known != mats.end() ? known->second : addMat(loadMaterial(g->material));
        M.meshes.push_back({ strf("%s_%03d", M.name.c_str(), int(M.meshes.size())), g, mi, world[node < world.size() ? node : 0], tree && node < M.bones.size() ? int(node) : -1 });
    }
    for (u32 i = 0; i < refs && depth < 4; i++) {
        u64 rid = r64(d.p + o + 8 * (geoms + i));
        const Asset* ra = find(rid);
        if (!ra || ra->type != T_MODEL) { M.missing++; continue; }
        u32 node = r16(d.p + t + 2 * (2 * rends + nodes + i));
        Model sub = loadModel(rid, depth + 1);
        for (auto& me : sub.meshes)
            M.meshes.push_back({ strf("%s_%03d", M.name.c_str(), int(M.meshes.size())), me.geo, addMat(sub.materials[me.material]),
                                 world[node < world.size() ? node : 0] * me.matrix, tree && node < M.bones.size() ? int(node) : -1 });
        M.missing += sub.missing;
    }
    return M;
}

static bool placeable(u32 t) { return t == T_BSP || t == T_SIMPLEOBJECT || t == T_PLATFORM; }
size_t Archive::placementCount() const {
    size_t n = 0;
    for (auto& a : assets) if (placeable(a.type) && a.size >= 0x58) { const Asset* m = find(r64(file.data() + a.off + 0x50)); n += m && m->type == T_MODEL; }
    return n;
}
Model Archive::loadLevel() {
    Model L;
    L.name = baseName(path) + "_Level";
    std::map<u64, Model> cache;
    std::map<u64, int> mats;
    for (auto& a : assets) {
        if (!placeable(a.type) || a.size < 0x58) continue;
        const u8* d = file.data() + a.off;
        u64 mid = r64(d + 0x50);
        const Asset* ma = find(mid);
        if (!ma || ma->type != T_MODEL) continue;
        if (!cache.count(mid)) {
            try { cache[mid] = loadModel(mid); } catch (std::exception&) { cache[mid] = Model(); L.missing++; }
        }
        const Model& m = cache[mid];
        double yaw = rf(d + 0x10), pit = rf(d + 0x14), rol = rf(d + 0x18), s[3] = { rf(d + 0x28), rf(d + 0x2C), rf(d + 0x30) };
        double cy = cos(yaw), sy = sin(yaw), cx = cos(pit), sx = sin(pit), cz = cos(rol), sz = sin(rol);
        Mat4 Y{ { { cy,0,sy,0 },{ 0,1,0,0 },{ -sy,0,cy,0 },{ 0,0,0,1 } } }, X{ { { 1,0,0,0 },{ 0,cx,-sx,0 },{ 0,sx,cx,0 },{ 0,0,0,1 } } },
             Z{ { { cz,-sz,0,0 },{ sz,cz,0,0 },{ 0,0,1,0 },{ 0,0,0,1 } } };
        Mat4 T = Y * X * Z;
        for (int i = 0; i < 3; i++) { for (int j = 0; j < 3; j++) T.m[i][j] *= s[j]; T.m[i][3] = rf(d + 0x1C + 4 * i); }
        L.missing += m.missing;
        for (auto& me : m.meshes) {
            const Material& mt = m.materials[me.material];
            auto it = mats.find(mt.id);
            if (it == mats.end()) { it = mats.emplace(mt.id, int(L.materials.size())).first; L.materials.push_back(mt); }
            L.meshes.push_back({ a.name + "_" + me.name, me.geo, it->second, T * me.matrix });
        }
    }
    return L;
}

// ---- textures ----------------------------------------------------------------
TexInfo Archive::texInfo(u64 id) const {
    Span d = data(id);
    need(d.n >= 0x3C, "texture header");
    u32 w[6];
    for (int i = 0; i < 6; i++) w[i] = r32(d.p + 0x24 + 4 * i);
    return { r64(d.p), int(w[2] & 0x1FFF) + 1, int((w[2] >> 13) & 0x1FFF) + 1, int(w[1] & 63), int((w[1] >> 6) & 3), int((w[5] >> 9) & 3),
             int((w[0] >> 22) & 0x1FF) * 32, bool(w[0] >> 31), bool((w[5] >> 11) & 1) };
}
static u32 tiledOffset(u32 x, u32 y, u32 width, int lb) {   // lb = log2(bytes per block)
    u32 aw = (width + 31) & ~31u;
    u32 macro = ((x >> 5) + (y >> 5) * (aw >> 5)) << (lb + 7);
    u32 micro = ((x & 7) + ((y & 6) << 2)) << lb;
    u32 off = macro + ((micro & ~15u) << 1) + (micro & 15) + ((y & 8) << (3 + lb)) + ((y & 1) << 4);
    return (((off & ~511u) << 3) + ((off & 448) << 2) + (off & 63) + ((y & 16) << 7) + (((((y & 8) >> 2) + (x >> 3)) & 3) << 6)) >> lb;
}
Bytes Archive::blocks(const TexInfo& i, int block, int bpb, int face, int& bw, int& bh) const {
    bw = (i.width + block - 1) / block; bh = (i.height + block - 1) / block;
    int pw = std::max(i.pitch / block, (bw + 31) & ~31), ph = (bh + 31) & ~31, lb = bpb == 16 ? 4 : bpb == 8 ? 3 : 2;
    size_t faceSize = (size_t(pw) * ph * bpb + 4095) & ~size_t(4095);
    Span s = data(i.image);
    int ox = 0, oy = 0;
    if (i.packed && std::min(i.width, i.height) <= 16) (i.width > i.height ? oy : ox) = 16 / block;
    Bytes out(size_t(bw) * bh * bpb);
    for (int y = 0; y < bh; y++) for (int x = 0; x < bw; x++) {
        size_t idx = i.tiled ? tiledOffset(x + ox, y + oy, pw, lb) : size_t(y + oy) * pw + x + ox;
        size_t src = face * faceSize + idx * bpb;
        if (src + bpb > s.n) continue;
        u8* dst = &out[(size_t(y) * bw + x) * bpb];
        int sw = i.endian == 1 ? 1 : i.endian == 2 ? 3 : 0;
        for (int k = 0; k < bpb; k++) dst[k] = s.p[src + (k ^ sw)];
    }
    return out;
}
Bytes Archive::rawBC1(u64 id, int& bw, int& bh) const {
    TexInfo i = texInfo(id);
    if (i.format != 18) return {};
    return blocks(i, 4, 8, 0, bw, bh);
}
static void bc1(const u8* b, u8 out[16][4], bool force4) {
    int c0 = b[0] | b[1] << 8, c1 = b[2] | b[3] << 8, p[4][4];
    auto ex = [](int c, int* o) { int r = c >> 11, g = (c >> 5) & 63, b2 = c & 31; o[0] = r << 3 | r >> 2; o[1] = g << 2 | g >> 4; o[2] = b2 << 3 | b2 >> 2; o[3] = 255; };
    ex(c0, p[0]); ex(c1, p[1]);
    bool four = c0 > c1 || force4;
    for (int k = 0; k < 3; k++) {
        p[2][k] = four ? (2 * p[0][k] + p[1][k]) / 3 : (p[0][k] + p[1][k]) / 2;
        p[3][k] = four ? (p[0][k] + 2 * p[1][k]) / 3 : 0;
    }
    p[2][3] = 255; p[3][3] = four ? 255 : 0;
    for (int i = 0; i < 16; i++) { int s = (b[4 + i / 4] >> (2 * (i & 3))) & 3; for (int k = 0; k < 4; k++) out[i][k] = u8(p[s][k]); }
}
static void bc3a(const u8* b, u8 out[16][4]) {
    int a[8] = { b[0], b[1] };
    for (int k = 1; k < 7; k++) a[k + 1] = a[0] > a[1] ? ((7 - k) * a[0] + k * a[1]) / 7 : k < 5 ? ((5 - k) * a[0] + k * a[1]) / 5 : k == 5 ? 0 : 255;
    u64 v = 0;
    for (int k = 0; k < 6; k++) v |= u64(b[2 + k]) << (8 * k);
    for (int i = 0; i < 16; i++) out[i][3] = u8(a[(v >> (3 * i)) & 7]);
}
Image Archive::loadTexture(u64 id, int face) const {
    TexInfo i = texInfo(id);
    int block = i.format == 6 ? 1 : 4, bpb = i.format == 6 ? 4 : i.format == 20 ? 16 : 8, bw, bh;
    if (i.format != 18 && i.format != 20 && i.format != 6) fail(strf("Unsupported Xenos texture format %d", i.format));
    Bytes b = blocks(i, block, bpb, face, bw, bh);
    Image im;
    im.w = i.width; im.h = i.height;
    im.rgba.resize(size_t(im.w) * im.h * 4);
    auto put = [&](int x, int y, const u8* c) {     // stored bottom row first: flip upright
        if (x < im.w && y < im.h) memcpy(&im.rgba[(size_t(im.h - 1 - y) * im.w + x) * 4], c, 4);
    };
    for (int y = 0; y < bh; y++) for (int x = 0; x < bw; x++) {
        const u8* s = &b[(size_t(y) * bw + x) * bpb];
        if (block == 1) { u8 c[4] = { s[2], s[1], s[0], s[3] }; put(x, y, c); continue; }
        u8 px[16][4];
        bc1(bpb == 16 ? s + 8 : s, px, bpb == 16);
        if (bpb == 16) bc3a(s, px);
        for (int k = 0; k < 16; k++) put(x * 4 + (k & 3), y * 4 + k / 4, px[k]);
    }
    size_t mid = 0, low = 0, full = 0, n = im.rgba.size() / 4;
    for (size_t k = 0; k < n; k++) { u8 a = im.rgba[k * 4 + 3]; low += a < 16; full += a >= 200; mid += a >= 16 && a < 240; }
    im.clear = full <= n / 500;
    im.alpha = low + mid < n / 500 + 1 ? 0 : mid > n / 8 ? 2 : 1;
    return im;
}
