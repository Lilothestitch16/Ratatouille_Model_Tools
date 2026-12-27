#include "export.h"

static std::string mtx(const Mat4& m) {
    std::string r;
    for (int i = 0; i < 16; i++) r += strf("%s%.9g", i ? " " : "", m.m[i / 4][i % 4]);
    return r;
}
void exportDAE(const Scene& s, const EAnim* A, const std::string& path, const std::string& texDir) {
    std::string x = "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<COLLADA xmlns=\"http://www.collada.org/2005/11/COLLADASchema\" version=\"1.4.1\">\n"
        "<asset><contributor><authoring_tool>Ratatouille Model Viewer</authoring_tool></contributor><created>2007-01-01T00:00:00Z</created>"
        "<modified>2007-01-01T00:00:00Z</modified><unit name=\"meter\" meter=\"1\"/><up_axis>Y_UP</up_axis></asset>\n";
    if (!s.tex.empty()) {
        x += "<library_images>\n";
        for (auto& t : s.tex) x += strf("<image id=\"img_%s\" name=\"%s\"><init_from>%s%s.png</init_from></image>\n", t.file.c_str(), t.file.c_str(), texDir.c_str(), t.file.c_str());
        x += "</library_images>\n";
    }
    std::string eff = "<library_effects>\n", mat = "<library_materials>\n";
    for (auto& m : s.mats) {
        const char* n = m.name.c_str();
        eff += strf("<effect id=\"fx_%s\"><profile_COMMON>\n", n);
        std::set<int> used;
        for (int t : { m.diffuse, m.specular, m.normal }) if (t >= 0 && used.insert(t).second)
            eff += strf("<newparam sid=\"surf_%d\"><surface type=\"2D\"><init_from>img_%s</init_from></surface></newparam>"
                        "<newparam sid=\"samp_%d\"><sampler2D><source>surf_%d</source></sampler2D></newparam>\n", t, s.tex[t].file.c_str(), t, t);
        auto tx = [](int t, const char* fallback) { return t >= 0 ? strf("<texture texture=\"samp_%d\" texcoord=\"UVMap\"/>", t) : std::string("<color>") + fallback + "</color>"; };
        eff += "<technique sid=\"common\"><phong><emission><color>0 0 0 1</color></emission><ambient><color>0 0 0 1</color></ambient><diffuse>" +
            tx(m.diffuse, "0.8 0.8 0.8 1") + "</diffuse><specular>" + tx(m.specular, "0 0 0 1") + strf("</specular><shininess><float>%g</float></shininess>", m.specPower);
        if (m.alpha) eff += "<transparent opaque=\"A_ONE\">" + tx(m.diffuse, "1 1 1 1") + "</transparent><transparency><float>1</float></transparency>";
        eff += "</phong>";
        if (m.normal >= 0) eff += "<extra><technique profile=\"FCOLLADA\"><bump>" + tx(m.normal, "") + "</bump></technique></extra>";
        eff += "</technique></profile_COMMON></effect>\n";
        mat += strf("<material id=\"mat_%s\" name=\"%s\"><instance_effect url=\"#fx_%s\"/></material>\n", n, n, n);
    }
    x += eff + "</library_effects>\n" + mat + "</library_materials>\n<library_geometries>\n";
    std::string ctl, vis;
    for (auto& e : s.meshes) {
        const char* n = e.name.c_str();
        size_t c = e.pos.size();
        auto src = [&](const char* id, int comps, const char* names, auto put) {
            x += strf("<source id=\"%s_%s\"><float_array id=\"%s_%s_a\" count=\"%zu\">", n, id, n, id, c * comps);
            for (size_t i = 0; i < c; i++) put(i);
            x += strf("</float_array><technique_common><accessor source=\"#%s_%s_a\" count=\"%zu\" stride=\"%d\">", n, id, c, comps);
            for (const char* p = names; *p; p++) x += strf("<param name=\"%c\" type=\"float\"/>", *p);
            x += "</accessor></technique_common></source>\n";
        };
        x += strf("<geometry id=\"%s\" name=\"%s\"><mesh>\n", n, n);
        src("pos", 3, "XYZ", [&](size_t i) { x += strf("%.7g %.7g %.7g ", e.pos[i].x, e.pos[i].y, e.pos[i].z); });
        src("nrm", 3, "XYZ", [&](size_t i) { x += strf("%.5g %.5g %.5g ", e.nrm[i].x, e.nrm[i].y, e.nrm[i].z); });
        src("uv0", 2, "ST", [&](size_t i) { x += strf("%.7g %.7g ", e.uv0[i].x, e.uv0[i].y); });
        std::string in = strf("<input semantic=\"VERTEX\" source=\"#%s_vtx\" offset=\"0\"/><input semantic=\"NORMAL\" source=\"#%s_nrm\" offset=\"0\"/>"
                              "<input semantic=\"TEXCOORD\" source=\"#%s_uv0\" offset=\"0\" set=\"0\"/>", n, n, n);
        if (!e.uv1.empty()) {
            src("uv1", 2, "ST", [&](size_t i) { x += strf("%.7g %.7g ", e.uv1[i].x, e.uv1[i].y); });
            in += strf("<input semantic=\"TEXCOORD\" source=\"#%s_uv1\" offset=\"0\" set=\"1\"/>", n);
        }
        if (!e.col.empty()) {
            src("col", 4, "RGBA", [&](size_t i) { x += strf("%.4g %.4g %.4g %.4g ", e.col[i].x, e.col[i].y, e.col[i].z, e.col[i].w); });
            in += strf("<input semantic=\"COLOR\" source=\"#%s_col\" offset=\"0\"/>", n);
        }
        x += strf("<vertices id=\"%s_vtx\"><input semantic=\"POSITION\" source=\"#%s_pos\"/></vertices>\n<triangles material=\"m\" count=\"%zu\">%s<p>", n, n, e.tris.size() / 3, in.c_str());
        for (u32 i : e.tris) { x += std::to_string(i); x += ' '; }
        x += "</p></triangles></mesh></geometry>\n";

        std::string bind = strf("<bind_material><technique_common><instance_material symbol=\"m\" target=\"#mat_%s\">"
                                "<bind_vertex_input semantic=\"UVMap\" input_semantic=\"TEXCOORD\" input_set=\"0\"/></instance_material></technique_common></bind_material>", s.mats[e.mat].name.c_str());
        if (e.skin.empty()) { vis += strf("<node id=\"n_%s\" name=\"%s\"><instance_geometry url=\"#%s\">%s</instance_geometry></node>\n", n, n, n, bind.c_str()); continue; }
        size_t nb = s.bones.size(), nw = 0;
        ctl += strf("<controller id=\"%s_skin\"><skin source=\"#%s\"><bind_shape_matrix>1 0 0 0 0 1 0 0 0 0 1 0 0 0 0 1</bind_shape_matrix>\n<source id=\"%s_j\"><Name_array id=\"%s_ja\" count=\"%zu\">", n, n, n, n, nb);
        for (auto& b : s.bones) ctl += b.name + " ";
        ctl += strf("</Name_array><technique_common><accessor source=\"#%s_ja\" count=\"%zu\" stride=\"1\"><param name=\"JOINT\" type=\"name\"/></accessor></technique_common></source>\n"
                    "<source id=\"%s_b\"><float_array id=\"%s_ba\" count=\"%zu\">", n, nb, n, n, nb * 16);
        for (auto& b : s.bones) ctl += mtx(b.world.inverse()) + " ";
        ctl += strf("</float_array><technique_common><accessor source=\"#%s_ba\" count=\"%zu\" stride=\"16\"><param name=\"TRANSFORM\" type=\"float4x4\"/></accessor></technique_common></source>\n", n, nb);
        std::string ws, vc, v;
        for (auto& k : e.skin) {
            int cnt = 0;
            for (int i = 0; i < 4; i++) if (k.w[i] > 0) { ws += strf("%.6g ", k.w[i]); v += strf("%d %zu ", k.j[i], nw++); cnt++; }
            vc += strf("%d ", cnt);
        }
        ctl += strf("<source id=\"%s_w\"><float_array id=\"%s_wa\" count=\"%zu\">", n, n, nw) + ws +
            strf("</float_array><technique_common><accessor source=\"#%s_wa\" count=\"%zu\" stride=\"1\"><param name=\"WEIGHT\" type=\"float\"/></accessor></technique_common></source>\n"
                 "<joints><input semantic=\"JOINT\" source=\"#%s_j\"/><input semantic=\"INV_BIND_MATRIX\" source=\"#%s_b\"/></joints>\n"
                 "<vertex_weights count=\"%zu\"><input semantic=\"JOINT\" source=\"#%s_j\" offset=\"0\"/><input semantic=\"WEIGHT\" source=\"#%s_w\" offset=\"1\"/><vcount>", n, nw, n, n, e.skin.size(), n, n) +
            vc + "</vcount><v>" + v + "</v></vertex_weights></skin></controller>\n";
        vis += strf("<node id=\"n_%s\" name=\"%s\"><instance_controller url=\"#%s_skin\"><skeleton>#%s</skeleton>%s</instance_controller></node>\n", n, n, n, s.bones[0].name.c_str(), bind.c_str());
    }
    x += "</library_geometries>\n";
    if (!ctl.empty()) x += "<library_controllers>\n" + ctl + "</library_controllers>\n";
    if (A) {
        x += "<library_animations>\n";
        for (int b = 0; b < A->bones; b++) {
            const char* n = s.bones[b].name.c_str();
            const bool still = A->still(b, 0) && A->still(b, 1) && A->still(b, 2);
            std::vector<int> fr;
            if (still) { fr.push_back(0); if (A->frames > 1) fr.push_back(A->frames - 1); } else for (int f = 0; f < A->frames; f++) fr.push_back(f);
            const size_t c = fr.size();
            x += strf("<animation id=\"anim_%s\" name=\"%s\"><source id=\"anim_%s_in\"><float_array id=\"anim_%s_ia\" count=\"%zu\">", n, n, n, n, c);
            for (int f : fr) x += strf("%.7g ", f / A->fps);
            x += strf("</float_array><technique_common><accessor source=\"#anim_%s_ia\" count=\"%zu\" stride=\"1\"><param name=\"TIME\" type=\"float\"/></accessor></technique_common></source>\n"
                      "<source id=\"anim_%s_out\"><float_array id=\"anim_%s_oa\" count=\"%zu\">", n, c, n, n, c * 16);
            for (int f : fr) x += mtx(A->at(f, b).matrix()) + " ";
            x += strf("</float_array><technique_common><accessor source=\"#anim_%s_oa\" count=\"%zu\" stride=\"16\"><param name=\"TRANSFORM\" type=\"float4x4\"/></accessor></technique_common></source>\n"
                      "<source id=\"anim_%s_mode\"><Name_array id=\"anim_%s_ma\" count=\"%zu\">", n, c, n, n, c);
            for (size_t i = 0; i < c; i++) x += "LINEAR ";
            x += strf("</Name_array><technique_common><accessor source=\"#anim_%s_ma\" count=\"%zu\" stride=\"1\"><param name=\"INTERPOLATION\" type=\"name\"/></accessor></technique_common></source>\n"
                      "<sampler id=\"anim_%s_s\"><input semantic=\"INPUT\" source=\"#anim_%s_in\"/><input semantic=\"OUTPUT\" source=\"#anim_%s_out\"/><input semantic=\"INTERPOLATION\" source=\"#anim_%s_mode\"/></sampler>"
                      "<channel source=\"#anim_%s_s\" target=\"%s/transform\"/></animation>\n", n, c, n, n, n, n, n, n);
        }
        x += "</library_animations>\n";
    }
    x += strf("<library_visual_scenes><visual_scene id=\"scene\" name=\"%s\">\n", s.name.c_str());
    std::function<void(int)> bone = [&](int i) {
        const char* n = s.bones[i].name.c_str();
        x += strf("<node id=\"%s\" sid=\"%s\" name=\"%s\" type=\"JOINT\"><matrix sid=\"transform\">", n, n, n) + mtx(s.local(i)) + "</matrix>\n";
        for (size_t k = i + 1; k < s.bones.size(); k++) if (s.bones[k].parent == i) bone(int(k));
        x += "</node>\n";
    };
    for (size_t i = 0; i < s.bones.size(); i++) if (s.bones[i].parent < 0) bone(int(i));
    x += vis + "</visual_scene></library_visual_scenes>\n<scene><instance_visual_scene url=\"#scene\"/></scene>\n</COLLADA>\n";
    writeFile(path, x.data(), x.size());
}
