// Animation clips and cinematics.
#include "core.h"

static u16 r16(const u8* p) { return u16(p[0] << 8 | p[1]); }
static u32 r32(const u8* p) { return u32(p[0]) << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static u64 r64(const u8* p) { return u64(r32(p)) << 32 | r32(p + 4); }
static float rf(const u8* p) { u32 u = r32(p); float f; memcpy(&f, &u, 4); return std::isfinite(f) ? f : 0.f; }
static void need(bool ok, const char* what) { if (!ok) throw std::runtime_error(std::string("Corrupt or truncated data: ") + what); }

// f32 seconds, u32 track groups (3: position, rotation, scale), u32 offset of their 40-byte records.  Joints are listed in the order
// default, constant, keyed.  Keyed joints come in blocks that share key frames; a key is {u32 frame, floats}.
Clip parseClip(const u8* p, size_t n) {
    Clip c;
    need(n >= 12, "animation header");
    const float seconds = rf(p);
    const u32 parts = r32(p + 4), at = r32(p + 8);
    need(parts >= 3 && at + 40ull * 3 <= n, "animation tracks");
    u32 last = 0;
    for (int k = 0; k < 3; k++) {
        const u8* q = p + at + 40 * k;
        const u32 comps = q[4], stride = q[5], all = q[6], def = q[7], con = q[8], pDef = r32(q + 20), pCon = r32(q + 24), pList = r32(q + 28), blocks = r32(q + 32), pBlk = r32(q + 36);
        need(q[0] == k && comps == (k == 1 ? 4u : 3u) && stride == comps * 4 && def + con <= all, "animation track header");
        need(u64(pList) + all <= n && u64(pDef) + stride <= n && u64(pCon) + u64(con) * stride <= n && u64(pBlk) + 16ull * blocks <= n, "animation track data");
        if (!k) { c.tracks = int(all); c.fps = rf(q + 16); if (!(c.fps > 1 && c.fps < 1000)) c.fps = 30; }
        need(int(all) == c.tracks, "animation track count");
        Track& t = c.part[k];
        t.comps = int(comps);
        t.rest.assign(all * comps, 0.f);
        const u8* list = p + pList;
        for (u32 i = 0; i < all; i++) {
            need(list[i] < all, "animation joint list");
            const u8* v = i >= def && i < def + con ? p + pCon + (i - def) * stride : p + pDef;
            for (u32 j = 0; j < comps; j++) t.rest[list[i] * comps + j] = rf(v + 4 * j);
        }
        u32 next = def + con;
        for (u32 b = 0; b < blocks; b++) {
            const u8* h = p + pBlk + 16 * b;
            const u32 o = r32(h), keys = r32(h + 4), size = r16(h + 8), joints = r16(h + 10);
            need(keys > 0 && next + joints <= all && size >= 4 + joints * stride && u64(o) + u64(keys) * size <= n, "animation keys");
            Track::Block B;
            for (u32 i = 0; i < joints; i++) B.joint.push_back(list[next + i]);
            next += joints;
            for (u32 i = 0; i < keys; i++) {
                const u8* e = p + o + size_t(i) * size;
                B.key.push_back(r32(e));
                need(!i || B.key[i] > B.key[i - 1], "animation key order");
                for (u32 j = 0; j < joints * comps; j++) B.v.push_back(rf(e + 4 + 4 * j));
            }
            last = std::max(last, B.key.back());
            c.keys = std::max(c.keys, int(keys));
            t.blocks.push_back(std::move(B));
        }
    }
    c.length = std::max(0.f, std::max(seconds * c.fps, float(last)));
    return c;
}

static void sample(const Track& t, float frame, std::vector<float>& out) {
    out = t.rest;
    const int c = t.comps;
    for (auto& b : t.blocks) {
        size_t hi = std::upper_bound(b.key.begin(), b.key.end(), u32(std::max(0.f, frame))) - b.key.begin();
        const size_t i = hi ? hi - 1 : 0, j = std::min(i + 1, b.key.size() - 1);
        float f = j > i ? (frame - b.key[i]) / float(b.key[j] - b.key[i]) : 0;
        f = std::min(1.f, std::max(0.f, f));
        for (size_t k = 0; k < b.joint.size(); k++) {
            const float *x = &b.v[(i * b.joint.size() + k) * c], *y = &b.v[(j * b.joint.size() + k) * c];
            float* o = &out[b.joint[k] * c];
            float d = 1;
            if (c == 4) { float s = 0; for (int q = 0; q < 4; q++) s += x[q] * y[q]; if (s < 0) d = -1; }
            for (int q = 0; q < c; q++) o[q] = x[q] + (d * y[q] - x[q]) * f;
        }
    }
    if (c == 4) for (size_t k = 0; k + 3 < out.size(); k += 4) {
        float l = sqrtf(out[k] * out[k] + out[k + 1] * out[k + 1] + out[k + 2] * out[k + 2] + out[k + 3] * out[k + 3]);
        if (l > 1e-6f) for (int q = 0; q < 4; q++) out[k + q] /= l; else { out[k] = out[k + 1] = out[k + 2] = 0; out[k + 3] = 1; }
    }
}

// Scale works as in Maya: a joint's scale moves its children but is not passed on to them.
void poseClip(const Clip& c, const Model& m, float frame, bool rootMotion, Pose& out) {
    std::vector<float> P, R, S;
    sample(c.part[0], frame, P); sample(c.part[1], frame, R); sample(c.part[2], frame, S);
    auto rot = [&](int i) {
        const float x = R[4 * i], y = R[4 * i + 1], z = R[4 * i + 2], w = R[4 * i + 3];
        Mat4 r = Mat4::identity();
        r.m[0][0] = 1 - 2 * (y * y + z * z); r.m[0][1] = 2 * (x * y - z * w); r.m[0][2] = 2 * (x * z + y * w);
        r.m[1][0] = 2 * (x * y + z * w); r.m[1][1] = 1 - 2 * (x * x + z * z); r.m[1][2] = 2 * (y * z - x * w);
        r.m[2][0] = 2 * (x * z - y * w); r.m[2][1] = 2 * (y * z + x * w); r.m[2][2] = 1 - 2 * (x * x + y * y);
        return r;
    };
    auto stretched = [&](const Mat4& r, int i) { Mat4 q = r; for (int a = 0; a < 3; a++) for (int b = 0; b < 3; b++) q.m[a][b] *= S[3 * i + b]; return q; };
    const size_t n = m.bones.size();
    const int shift = m.nodeTree ? -1 : m.rootTrack ? 1 : 0;
    Mat4 root = Mat4::identity();
    if (rootMotion && c.tracks && (shift == 1 || !n)) { root = rot(0); for (int a = 0; a < 3; a++) root.m[a][3] = P[a]; root = stretched(root, 0); }
    if (!n) { out.world.assign(1, root); out.skin = out.world; return; }
    std::vector<Mat4> R0(n);                        // without scale
    out.world.resize(n); out.skin.resize(n);
    for (size_t i = 0; i < n; i++) {
        const int t = int(i) + shift, p = m.bones[i].parent, pt = p + shift;
        const bool top = p < 0 || size_t(p) >= i;
        if (t < 0 || t >= c.tracks) {               // no track: stay where the bind pose puts it
            Mat4 l = top ? m.bones[i].world : m.bones[p].world.inverse() * m.bones[i].world;
            R0[i] = (top ? root : R0[p]) * l;
            out.world[i] = R0[i];
        } else {
            Mat4 l = rot(t);
            for (int a = 0; a < 3; a++) l.m[a][3] = P[3 * t + a] * (!top && pt >= 0 && pt < c.tracks ? S[3 * pt + a] : 1.f);
            R0[i] = (top ? root : R0[p]) * l;
            out.world[i] = stretched(R0[i], t);
        }
        out.skin[i] = out.world[i] * m.bones[i].inv;
    }
}

Clip Archive::loadClip(u64 id) const {
    Span d = data(id);
    Clip c = parseClip(d.p, d.n);
    c.id = id; c.name = find(id)->name;
    return c;
}

// Character assets name a model and an animation set; sets list clips by a shortened id (8 bits of the file part, 24 of the number).
// Clips outside such a set are recognised by joint count and joint offsets, or by name for one- and two-joint props.
static u64 longId(u32 v) { return u64(v >> 24) << 32 | (v & 0xFFFFFF); }
static std::string plain(std::string s) {
    for (auto& ch : s) ch = char(tolower(u8(ch)));
    for (const char* e : { "_geo", "_rig", "_bound", "_bnd", "_rig" }) { size_t l = strlen(e); if (s.size() > l && !s.compare(s.size() - l, l, e)) s.resize(s.size() - l); }
    return s;
}
static std::vector<std::string> words(const std::string& s) {     // split at separators, digits and capitals
    std::vector<std::string> w(1);
    for (size_t i = 0; i < s.size(); i++) {
        const bool a = isalpha(u8(s[i])) != 0;
        if (!a || (isupper(u8(s[i])) && i && islower(u8(s[i - 1])))) w.emplace_back();
        if (a) w.back() += char(tolower(u8(s[i])));
    }
    return w;
}
std::vector<ClipRef> Archive::clipsFor(const Model& m) const {
    std::vector<ClipRef> out;
    if (m.nodeTree) return out;
    std::set<u64> linked;
    for (auto* a : byType(T_CHARACTER)) {
        Span d = data(a->id);
        if (d.n < 52 || r64(d.p) != m.id) continue;
        const Asset* s = find(longId(r32(d.p + 48)));
        if (!s || s->type != T_ANIMSET) continue;
        Span q = data(s->id);
        for (size_t o = 0; o + 4 <= q.n; o += 4) { u64 id = longId(r32(q.p + o)); const Asset* c = find(id); if (c && c->type == T_CLIP) linked.insert(id); }
    }
    const size_t n = m.bones.size();
    if (!n && linked.empty()) return out;
    const int want = int(n) + (m.rootTrack ? 1 : 0);
    const std::string own = plain(m.name), first = own.substr(0, own.find('_'));
    std::set<std::string> rigs;                     // names of all rigs with this many joints
    for (auto* a : byType(T_MODEL)) {
        Span d = data(a->id);
        const Asset* s = d.n >= 0x18 ? find(r64(d.p + 0x10)) : nullptr;
        if (s && s->type == T_SKELETON && r16(data(s->id).p + 4) == n) rigs.insert(plain(a->name));
    }
    for (auto* a : byType(T_CLIP)) {
        Span d = data(a->id);
        if (d.n < 132 || d.p[r32(d.p + 8) % d.n + 6] != want) continue;
        ClipRef r{ a->id, a->name, want, 0, linked.count(a->id) ? 2 : 0 };
        try {
            Clip c = parseClip(d.p, d.n);
            r.frames = c.length;
            if (!r.fit && n > 2) {                  // do the joints sit where this skeleton has them?
                std::vector<float> P;
                sample(c.part[0], 0, P);
                double size = 1e-3; int same = 0, count = 0;
                std::vector<V3> off(n);
                for (size_t i = 0; i < n; i++) {
                    const int p = m.bones[i].parent;
                    Mat4 l = p < 0 ? m.bones[i].world : m.bones[p].world.inverse() * m.bones[i].world;
                    off[i] = { float(l.m[0][3]), float(l.m[1][3]), float(l.m[2][3]) };
                    if (p >= 0) size = std::max({ size, fabs(l.m[0][3]), fabs(l.m[1][3]), fabs(l.m[2][3]) });
                }
                for (size_t i = 0; i < n; i++) if (m.bones[i].parent >= 0) {
                    const float* q = &P[3 * (i + (m.rootTrack ? 1 : 0))];
                    V3 e{ q[0] - off[i].x, q[1] - off[i].y, q[2] - off[i].z };
                    count++; same += sqrtf(dot(e, e)) < size * 0.02;
                }
                if (count && same * 100 >= count * 45) r.fit = 1;
            }
            if (!r.fit && n && n <= 12) {           // props: by name, in full or, if no rig is called that, by its first word
                const std::string cn = plain(a->name);
                bool taken = false;
                for (auto& q : rigs) taken |= cn.find(q) != std::string::npos;
                if (taken) r.fit = cn.find(own) != std::string::npos;
                else {
                    auto w = words(a->name);
                    for (size_t i = 0; i < w.size() && !r.fit; i++) r.fit = w[i].size() > 2 && (w[i] == first || (i + 1 < w.size() && w[i] + w[i + 1] == first));
                }
            }
        } catch (std::exception&) { continue; }
        out.push_back(r);
    }
    std::sort(out.begin(), out.end(), [](const ClipRef& x, const ClipRef& y) { return x.fit != y.fit ? x.fit > y.fit : x.name != y.name ? x.name < y.name : x.id < y.id; });
    return out;
}

// u32 actors, u32 shots, u32 header size, u32 shot table, then {size, offset} per actor (record: u64 model, ...).  Shots follow the header:
// u32 actors in the shot, u32 camera size, offset, f32 seconds, then {u32 actor, size, offset}.  An actor's data is an ordinary clip.
Cinematic Archive::loadCinematic(u64 id) const {
    Span d = data(id);
    Cinematic c;
    c.name = find(id)->name;
    need(d.n >= 16, "cinematic");
    const u32 na = r32(d.p), ns = r32(d.p + 4), head = r32(d.p + 8), tab = r32(d.p + 12);
    need(16 + 8ull * na <= d.n && u64(tab) + 8ull * ns <= d.n && head <= d.n, "cinematic tables");
    for (u32 i = 0; i < na; i++) { u32 o = r32(d.p + 20 + 8 * i); need(o + 8ull <= d.n, "cinematic actor"); c.actors.push_back(r64(d.p + o)); }
    for (u32 i = 0; i < ns; i++) {
        const u64 at = u64(head) + r32(d.p + tab + 8 * i), size = r32(d.p + tab + 8 * i + 4);
        need(at + size <= d.n && size >= 16, "cinematic shot");
        const u8* q = d.p + at;
        const u32 n = r32(q), co = r32(q + 8);
        need(16 + 12ull * n <= size && u64(co) + 16 <= size, "cinematic shot header");
        Cinematic::Shot s;
        s.start = c.length; s.length = rf(q + 12);
        if (!i) { c.fps = rf(q + co); if (!(c.fps > 1 && c.fps < 1000)) c.fps = 30; }
        const u32 frames = r32(q + co + 4);
        need(u64(co) + 16 + 32ull * frames <= size && frames > 0 && s.length > 0, "cinematic camera");
        for (u32 k = 0; k < frames * 8; k++) s.cam.push_back(rf(q + co + 16 + 4 * k));
        for (u32 k = 0; k < n; k++) {
            const u8* e = q + 16 + 12 * k;
            const u32 who = r32(e), sz = r32(e + 4), o = r32(e + 8);
            need(who < na && u64(o) + sz <= size, "cinematic actor data");
            s.actor.emplace_back(int(who), parseClip(q + o, sz));
        }
        c.length += s.length;
        c.shots.push_back(std::move(s));
    }
    return c;
}
