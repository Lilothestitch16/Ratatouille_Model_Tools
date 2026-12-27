#include "export.h"

// Source is Z-up: (x, y, z) -> (x, -z, y)
static const Mat4 AX = { { { 1,0,0,0 }, { 0,0,-1,0 }, { 0,1,0,0 }, { 0,0,0,1 } } };
void exportSMD(const Scene& s, const std::vector<EAnim>& anims, const std::string& path) {
    std::string x = "version 1\nnodes\n", ref;
    std::vector<Bone> b = s.bones;
    if (b.empty()) b.push_back({ "root", -1, Mat4::identity() });
    for (auto& k : b) k.world = AX * k.world;
    for (size_t i = 0; i < b.size(); i++) x += strf("%zu \"%s\" %d\n", i, b[i].name.c_str(), b[i].parent);
    const std::string head = x + "end\nskeleton\n";
    x += "end\nskeleton\ntime 0\n";
    for (size_t i = 0; i < b.size(); i++) {
        Mat4 l = b[i].parent < 0 ? b[i].world : b[b[i].parent].world.inverse() * b[i].world;
        double r[3];
        toEuler(l, r);
        x += strf("%zu %.6f %.6f %.6f %.6f %.6f %.6f\n", i, l.m[0][3], l.m[1][3], l.m[2][3], r[0], r[1], r[2]);
    }
    x += "end\n";
    std::string anim = x;
    x += "triangles\n";
    for (auto& e : s.meshes) {
        const EMat& m = s.mats[e.mat];
        std::string mat = m.diffuse >= 0 ? s.tex[m.diffuse].file : m.name;
        for (size_t t = 0; t < e.tris.size(); t += 3) {
            x += mat + "\n";
            for (int k = 0; k < 3; k++) {
                u32 v = e.tris[t + k];
                V3 p = AX.point(e.pos[v]), n = AX.dir(e.nrm[v]);
                x += strf("%d %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f", e.skin.empty() ? 0 : e.skin[v].j[0], p.x, p.y, p.z, n.x, n.y, n.z, e.uv0[v].x, e.uv0[v].y);
                if (e.skin.empty()) x += " 1 0 1.000000\n";
                else {
                    int c = 0;
                    for (float w : e.skin[v].w) c += w > 0;
                    x += strf(" %d", c);
                    for (int i = 0; i < c; i++) x += strf(" %d %.6f", e.skin[v].j[i], e.skin[v].w[i]);
                    x += "\n";
                }
            }
        }
    }
    x += "end\n";
    writeFile(path, x.data(), x.size());
    std::string stem = path.substr(0, path.find_last_of('.')), base = baseName(path);
    writeFile(stem + "_idle.smd", anim.data(), anim.size());
    std::string qc = "// studiomdl script; convert textures/*.tga to VTF and add one VMT per texture\n$modelname \"ratatouille/" + base + ".mdl\"\n$cdmaterials \"models/ratatouille/" + base +
        "\"\n$body body \"" + base + ".smd\"\n$sequence idle \"" + base + "_idle.smd\" fps 1\n";
    if (!anims.empty()) makeDirs(stem + "_anims");
    for (auto& A : anims) {
        std::string y = head;
        for (int f = 0; f < A.frames; f++) {
            y += strf("time %d\n", f);
            for (int i = 0; i < A.bones; i++) {
                Mat4 l = A.at(f, i).matrix();
                if (s.bones[i].parent < 0) l = AX * l;
                double r[3];
                toEuler(l, r);
                y += strf("%d %.6f %.6f %.6f %.6f %.6f %.6f\n", i, l.m[0][3], l.m[1][3], l.m[2][3], r[0], r[1], r[2]);
            }
        }
        y += "end\n";
        writeFile(stem + "_anims/" + A.name + ".smd", y.data(), y.size());
        qc += "$sequence \"" + A.name + "\" \"" + base + "_anims/" + A.name + strf(".smd\" fps %g\n", A.fps);
    }
    writeFile(stem + ".qc", qc.data(), qc.size());
}
