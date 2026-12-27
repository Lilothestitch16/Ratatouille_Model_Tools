// Bakes animation clips for the exporters: one local translation, rotation and scale per bone and frame.
#include "export.h"

static void polar(const double a[3][3], double r[3][3]) {       // nearest rotation, Higham's iteration
    memcpy(r, a, sizeof(double) * 9);
    for (int it = 0; it < 30; it++) {
        double c[3][3];                                         // cofactors = det * inverse transpose
        for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) {
            const int i1 = (i + 1) % 3, i2 = (i + 2) % 3, j1 = (j + 1) % 3, j2 = (j + 2) % 3;
            c[i][j] = r[i1][j1] * r[i2][j2] - r[i1][j2] * r[i2][j1];
        }
        const double det = r[0][0] * c[0][0] + r[0][1] * c[0][1] + r[0][2] * c[0][2];
        if (fabs(det) < 1e-12) return;
        double move = 0;
        for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) { double n = 0.5 * (r[i][j] + c[i][j] / det); move += fabs(n - r[i][j]); r[i][j] = n; }
        if (move < 1e-13) return;
    }
}
static void toQuat(const double m[3][3], double q[4]) {
    const double t = m[0][0] + m[1][1] + m[2][2];
    if (t > 0) { double s = sqrt(t + 1) * 2; q[3] = s / 4; q[0] = (m[2][1] - m[1][2]) / s; q[1] = (m[0][2] - m[2][0]) / s; q[2] = (m[1][0] - m[0][1]) / s; }
    else {
        const int i = m[0][0] > m[1][1] && m[0][0] > m[2][2] ? 0 : m[1][1] > m[2][2] ? 1 : 2, j = (i + 1) % 3, k = (i + 2) % 3;
        double s = sqrt(std::max(1e-12, 1 + m[i][i] - m[j][j] - m[k][k])) * 2;
        q[i] = s / 4; q[3] = (m[k][j] - m[j][k]) / s; q[j] = (m[j][i] + m[i][j]) / s; q[k] = (m[k][i] + m[i][k]) / s;
    }
}
Mat4 AnimKey::matrix() const {
    const double x = q[0], y = q[1], z = q[2], w = q[3];
    Mat4 r = Mat4::identity();
    const double R[3][3] = { { 1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w) }, { 2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w) }, { 2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y) } };
    for (int i = 0; i < 3; i++) { for (int j = 0; j < 3; j++) r.m[i][j] = R[i][j] * s[j]; r.m[i][3] = t[i]; }
    return r;
}

// In the files a joint hands its scale on to its children, in the game it does not.  Every key is therefore fitted against where the
// joint really is, given what its parents became: positions are exact, only the skew of an unevenly squashed parent is lost.
EAnim bakeClip(const Clip& c, const Model& m, const ExportOptions& o, bool noScale) {
    EAnim e;
    e.name = safeName(c.name); e.fps = c.fps; e.frames = int(ceilf(c.length - 1e-3f)) + 1; e.bones = int(m.bones.size());
    e.key.resize(size_t(e.frames) * e.bones);
    Pose p;
    std::vector<Mat4> W(e.bones);
    for (int f = 0; f < e.frames; f++) {
        poseClip(c, m, std::min(float(f), c.length), o.rootMotion, p);
        for (int b = 0; b < e.bones; b++) {
            Mat4 T = p.skin[b] * m.bones[b].world;              // where a joint of the exported (scale-free) bind pose goes
            for (int i = 0; i < 3; i++) T.m[i][3] *= o.scale;
            const int par = m.bones[b].parent;
            const bool top = par < 0 || par >= b;
            AnimKey& k = e.key[size_t(f) * e.bones + b];
            double a[3][3], r[3][3], n[3];
            if (noScale) {                                      // bare rotations in the hierarchy
                for (int j = 0; j < 3; j++) { n[j] = std::max(1e-9, sqrt(T.m[0][j] * T.m[0][j] + T.m[1][j] * T.m[1][j] + T.m[2][j] * T.m[2][j])); for (int i = 0; i < 3; i++) a[i][j] = T.m[i][j] / n[j]; }
                polar(a, r);
                for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) T.m[i][j] = r[i][j];
            }
            Mat4 L = top ? T : W[par].inverse() * T;
            const double sign = L.det3() < 0 ? -1 : 1;
            bool flat = false;
            for (int j = 0; j < 3; j++) {
                n[j] = sqrt(L.m[0][j] * L.m[0][j] + L.m[1][j] * L.m[1][j] + L.m[2][j] * L.m[2][j]) * (j ? 1 : sign);
                flat |= fabs(n[j]) < 1e-7;
                for (int i = 0; i < 3; i++) a[i][j] = flat ? 0 : L.m[i][j] / n[j];
            }
            if (flat) { if (f) memcpy(k.q, e.key[size_t(f - 1) * e.bones + b].q, sizeof k.q); }        // scaled away: keep the last rotation
            else { polar(a, r); toQuat(r, k.q); }
            for (int i = 0; i < 3; i++) {
                k.t[i] = L.m[i][3];
                double s = flat ? 0 : r[0][i] * L.m[0][i] + r[1][i] * L.m[1][i] + r[2][i] * L.m[2][i];
                k.s[i] = noScale ? 1 : fabs(s) < 1e-4 ? 1e-4 : s;
            }
            if (f) { const double* q = e.key[size_t(f - 1) * e.bones + b].q; if (q[0] * k.q[0] + q[1] * k.q[1] + q[2] * k.q[2] + q[3] * k.q[3] < 0) for (double& v : k.q) v = -v; }
            W[b] = top ? k.matrix() : W[par] * k.matrix();
        }
    }
    return e;
}
bool EAnim::still(int bone, int what) const {
    const AnimKey& a = key[bone];
    for (int f = 1; f < frames; f++) {
        const AnimKey& k = at(f, bone);
        for (int i = 0; i < (what == 1 ? 4 : 3); i++) if (fabs(what == 0 ? k.t[i] - a.t[i] : what == 1 ? k.q[i] - a.q[i] : k.s[i] - a.s[i]) > 1e-6) return false;
    }
    return true;
}

std::vector<EAnim> buildAnims(const Archive& a, const Model& m, const ExportOptions& o, bool noScale) {
    std::vector<EAnim> out;
    if (!o.clips || !o.skeleton || m.bones.empty()) return out;
    std::set<std::string> used;
    auto add = [&](u64 id) {
        out.push_back(bakeClip(a.loadClip(id), m, o, noScale));
        std::string n = out.back().name;
        for (int i = 2; !used.insert(out.back().name).second; i++) out.back().name = n + strf("_%d", i);
    };
    if (o.clips == 1 && o.clip) { add(o.clip); return out; }
    for (auto& c : a.clipsFor(m)) if (c.fit > 0 && (o.clips == 2 || c.name == o.clipName)) { add(c.id); if (o.clips == 1) break; }
    if (o.clips == 1 && out.empty()) throw std::runtime_error("The animation " + o.clipName + " was not found for this model");
    return out;
}
