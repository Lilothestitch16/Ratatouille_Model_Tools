// Minimal FBX 7.4 binary writer.
#include "export.h"

extern "C" unsigned char* stbi_zlib_compress(unsigned char* data, int size, int* outSize, int quality);     // stb_image_write

namespace {
struct Node {
    std::string name;
    Out props;
    int count = 0;
    std::vector<Node> kids;
    explicit Node(const std::string& n) : name(n) {}
    Node& I(int v) { props.i8('I'); props.i32(v); count++; return *this; }
    Node& L(long long v) { props.i8('L'); props.i32(u32(v)); props.i32(u32(u64(v) >> 32)); count++; return *this; }
    Node& D(double v) { props.i8('D'); props.raw(&v, 8); count++; return *this; }
    Node& B(bool v) { props.i8('C'); props.i8(v); count++; return *this; }
    Node& S(const std::string& v) { props.i8('S'); props.i32(v.size()); props.raw(v.data(), v.size()); count++; return *this; }
    Node& R(const void* p, size_t n) { props.i8('R'); props.i32(n); props.raw(p, n); count++; return *this; }
    Node& array(char t, const void* p, size_t n, size_t size) {
        props.i8(t); props.i32(n);
        int packed = 0;
        u8* z = n * size > 128 ? stbi_zlib_compress((u8*)p, int(n * size), &packed, 5) : nullptr;
        if (z && size_t(packed) < n * size) { props.i32(1); props.i32(packed); props.raw(z, packed); }
        else { props.i32(0); props.i32(n * size); props.raw(p, n * size); }
        free(z);
        count++;
        return *this;
    }
    Node& Dv(const std::vector<double>& v) { return array('d', v.data(), v.size(), 8); }
    Node& Iv(const std::vector<s32>& v) { return array('i', v.data(), v.size(), 4); }
    Node& Lv(const std::vector<long long>& v) { return array('l', v.data(), v.size(), 8); }
    Node& Fv(const std::vector<float>& v) { return array('f', v.data(), v.size(), 4); }
    Node& add(Node n) { kids.push_back(std::move(n)); return *this; }
    void write(Out& o) const {
        size_t at = o.pos();
        o.zero(12);
        o.i8(int(name.size())); o.raw(name.data(), name.size());
        o.raw(props.b.data(), props.b.size());
        for (auto& k : kids) k.write(o);
        if (!kids.empty() || !count || name == "AnimationStack" || name == "AnimationLayer") o.zero(13);      // readers insist on the terminator in these two
        o.set32(at, u32(o.pos())); o.set32(at + 4, count); o.set32(at + 8, u32(props.b.size()));
    }
};
Node P(const char* n, const char* t, const char* l, const char* f) { return Node("P").S(n).S(t).S(l).S(f); }
Node pv(const char* n, const char* t, const char* f, double x, double y, double z) { return P(n, t, "", f).D(x).D(y).D(z); }
Node pi(const char* n, int v) { return P(n, "int", "Integer", "").I(v); }
Node pd(const char* n, double v) { return P(n, "double", "Number", "").D(v); }
std::string cls(const std::string& n, const char* c) { return n + std::string("\0\1", 2) + c; }
const long long KTIME = 46186158000LL;                       // ticks per second
std::vector<double> colMajor(const Mat4& m) { std::vector<double> v; for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++) v.push_back(m.m[r][c]); return v; }
}

void exportFBX(const Scene& s, const std::vector<EAnim>& anims, const std::string& path) {
    static const u8 FILE_ID[16] = { 0x28,0xb3,0x2a,0xeb,0xb6,0x24,0xcc,0xc2,0xbf,0xc8,0xb0,0x2a,0xa9,0x2b,0xfc,0xf1 };
    static const u8 FOOT_ID[16] = { 0xfa,0xbc,0xab,0x09,0xd0,0xc8,0xd4,0x66,0xb1,0x76,0xfb,0x83,0x1c,0xf7,0x26,0x7e };
    static const u8 END_ID[16] = { 0xf8,0x5a,0x8c,0x6a,0xde,0xf5,0xd9,0x7e,0xec,0xe9,0x0c,0xe3,0x75,0x8f,0x29,0x0b };
    std::vector<Node> top;
    {
        Node h("FBXHeaderExtension");
        h.add(Node("FBXHeaderVersion").I(1003)).add(Node("FBXVersion").I(7400)).add(Node("EncryptionType").I(0));
        Node t("CreationTimeStamp");
        t.add(Node("Version").I(1000));
        for (auto& k : std::vector<std::pair<const char*, int>>{ {"Year",1970},{"Month",1},{"Day",1},{"Hour",10},{"Minute",0},{"Second",0},{"Millisecond",0} }) t.add(Node(k.first).I(k.second));
        h.add(t).add(Node("Creator").S("Ratatouille Model Viewer"));
        top.push_back(h);
        top.push_back(Node("FileId").R(FILE_ID, 16));
        top.push_back(Node("CreationTime").S("1970-01-01 10:00:00:000"));
        top.push_back(Node("Creator").S("Ratatouille Model Viewer"));
        Node g("GlobalSettings"), p("Properties70");
        p.add(pi("UpAxis", 1)).add(pi("UpAxisSign", 1)).add(pi("FrontAxis", 2)).add(pi("FrontAxisSign", 1)).add(pi("CoordAxis", 0)).add(pi("CoordAxisSign", 1))
         .add(pi("OriginalUpAxis", 1)).add(pi("OriginalUpAxisSign", 1)).add(pd("UnitScaleFactor", 100)).add(pd("OriginalUnitScaleFactor", 100));
        if (!anims.empty()) {
            int longest = 0;
            for (auto& e : anims) longest = std::max(longest, e.frames - 1);
            p.add(P("TimeMode", "enum", "", "").I(6)).add(P("TimeSpanStart", "KTime", "Time", "").L(0)).add(P("TimeSpanStop", "KTime", "Time", "").L(KTIME * longest / 30)).add(pd("CustomFrameRate", 30));
        }
        g.add(Node("Version").I(1000)).add(p);
        top.push_back(g);
        Node d("Documents"), doc("Document");
        doc.L(1000000).S("Scene").S("Scene").add(Node("Properties70").add(P("SourceObject", "object", "", "")).add(P("ActiveAnimStackName", "KString", "", "").S(anims.empty() ? "" : anims[0].name))).add(Node("RootNode").L(0));
        d.add(Node("Count").I(1)).add(doc);
        top.push_back(d);
        top.push_back(Node("References"));
    }
    Node obj("Objects"), con("Connections");
    long long next = 2000000;
    auto OO = [&](long long c, long long p) { con.add(Node("C").S("OO").L(c).L(p)); };
    auto OP = [&](long long c, long long p, const char* n) { con.add(Node("C").S("OP").L(c).L(p).S(n)); };
    int nGeo = 0, nModel = 0, nMat = 0, nTex = 0, nVid = 0, nAttr = 0, nDef = 0, nPose = 0;

    // skeleton
    std::vector<long long> boneId;
    Node pose("Pose");
    int poseNodes = 0;
    auto poseNode = [&](long long id, const Mat4& m) { pose.add(Node("PoseNode").add(Node("Node").L(id)).add(Node("Matrix").Dv(colMajor(m)))); poseNodes++; };
    for (size_t i = 0; i < s.bones.size(); i++) {
        long long id = next++, at = next++;
        boneId.push_back(id);
        double len = 0.1;
        for (auto& c : s.bones) if (c.parent == int(i)) { Mat4 l = s.bones[i].world.inverse() * c.world; len = std::max(1e-3, sqrt(l.m[0][3]*l.m[0][3] + l.m[1][3]*l.m[1][3] + l.m[2][3]*l.m[2][3])); break; }
        obj.add(Node("NodeAttribute").L(at).S(cls(s.bones[i].name, "NodeAttribute")).S("LimbNode")
            .add(Node("TypeFlags").S("Skeleton")).add(Node("Properties70").add(P("Size", "double", "Number", "").D(len))));
        nAttr++;
        Mat4 l = s.local(int(i));
        double r[3];
        toEuler(l, r);
        Node p("Properties70");
        p.add(pi("InheritType", 1)).add(pv("Lcl Translation", "Lcl Translation", "A", l.m[0][3], l.m[1][3], l.m[2][3]))
         .add(pv("Lcl Rotation", "Lcl Rotation", "A", r[0] * 180 / M_PI, r[1] * 180 / M_PI, r[2] * 180 / M_PI)).add(pv("Lcl Scaling", "Lcl Scaling", "A", 1, 1, 1));
        obj.add(Node("Model").L(id).S(cls(s.bones[i].name, "Model")).S("LimbNode").add(Node("Version").I(232)).add(p).add(Node("Shading").B(true)).add(Node("Culling").S("CullingOff")));
        nModel++;
        OO(id, s.bones[i].parent < 0 ? 0 : boneId[s.bones[i].parent]);
        OO(at, id);
    }
    // textures and materials
    std::vector<long long> texId;
    for (auto& t : s.tex) {
        long long v = next++, id = next++;
        std::string rel = "textures\\" + t.file + ".png";
        obj.add(Node("Video").L(v).S(cls(t.file, "Video")).S("Clip").add(Node("Type").S("Clip")).add(Node("Properties70").add(P("Path", "KString", "XRefUrl", "").S(rel)))
            .add(Node("UseMipMap").I(0)).add(Node("Filename").S(rel)).add(Node("RelativeFilename").S(rel)));
        obj.add(Node("Texture").L(id).S(cls(t.file, "Texture")).S("").add(Node("Type").S("TextureVideoClip")).add(Node("Version").I(202)).add(Node("TextureName").S(cls(t.file, "Texture")))
            .add(Node("Properties70").add(P("UVSet", "KString", "", "").S("UVMap")).add(P("UseMaterial", "bool", "", "").I(1)))
            .add(Node("Media").S(cls(t.file, "Video"))).add(Node("FileName").S(rel)).add(Node("RelativeFilename").S(rel))
            .add(Node("ModelUVTranslation").D(0).D(0)).add(Node("ModelUVScaling").D(1).D(1)).add(Node("Texture_Alpha_Source").S("None")).add(Node("Cropping").I(0).I(0).I(0).I(0)));
        OO(v, id);
        texId.push_back(id);
        nVid++; nTex++;
    }
    std::vector<long long> matId;
    for (auto& m : s.mats) {
        long long id = next++;
        matId.push_back(id);
        Node p("Properties70");
        p.add(P("DiffuseColor", "Color", "", "A").D(1).D(1).D(1)).add(P("SpecularColor", "Color", "", "A").D(.2).D(.2).D(.2)).add(P("ShininessExponent", "Number", "", "A").D(m.specPower))
         .add(P("AmbientColor", "Color", "", "A").D(0).D(0).D(0)).add(P("Opacity", "double", "Number", "").D(1)).add(P("BumpFactor", "double", "Number", "").D(m.bump)).add(P("SpecularFactor", "Number", "", "A").D(m.specStrength));
        obj.add(Node("Material").L(id).S(cls(m.name, "Material")).S("").add(Node("Version").I(102)).add(Node("ShadingModel").S("phong")).add(Node("MultiLayer").I(0)).add(p));
        nMat++;
        if (m.diffuse >= 0) OP(texId[m.diffuse], id, "DiffuseColor");
        if (m.diffuse >= 0 && m.alpha) OP(texId[m.diffuse], id, "TransparentColor");
        if (m.normal >= 0) OP(texId[m.normal], id, "NormalMap");
        if (m.specular >= 0) OP(texId[m.specular], id, "SpecularColor");
    }
    // meshes
    for (auto& e : s.meshes) {
        long long gid = next++, mid = next++;
        size_t n = e.pos.size();
        std::vector<double> v, nr, tn, bn;
        std::vector<s32> idx, ui(e.tris.begin(), e.tris.end());
        for (auto& p : e.pos) v.insert(v.end(), { p.x, p.y, p.z });
        for (size_t i = 0; i < e.tris.size(); i++) idx.push_back(i % 3 == 2 ? ~s32(e.tris[i]) : s32(e.tris[i]));
        for (u32 i : e.tris) nr.insert(nr.end(), { e.nrm[i].x, e.nrm[i].y, e.nrm[i].z });
        Node g("Geometry");
        g.L(gid).S(cls(e.name, "Geometry")).S("Mesh").add(Node("Properties70")).add(Node("GeometryVersion").I(124)).add(Node("Vertices").Dv(v)).add(Node("PolygonVertexIndex").Iv(idx));
        Node l0("Layer"), l1("Layer");
        l0.I(0).add(Node("Version").I(100));
        auto le = [](Node& l, const char* t, int i) { l.add(Node("LayerElement").add(Node("Type").S(t)).add(Node("TypedIndex").I(i))); };
        g.add(Node("LayerElementNormal").I(0).add(Node("Version").I(101)).add(Node("Name").S("Normals")).add(Node("MappingInformationType").S("ByPolygonVertex"))
            .add(Node("ReferenceInformationType").S("Direct")).add(Node("Normals").Dv(nr)));
        le(l0, "LayerElementNormal", 0);
        if (!e.tan.empty()) {
            for (u32 i : e.tris) {
                V3 t{ e.tan[i].x, e.tan[i].y, e.tan[i].z }, b = cross(e.nrm[i], t) * e.tan[i].w;
                tn.insert(tn.end(), { t.x, t.y, t.z }); bn.insert(bn.end(), { b.x, b.y, b.z });
            }
            g.add(Node("LayerElementBinormal").I(0).add(Node("Version").I(101)).add(Node("Name").S("UVMap")).add(Node("MappingInformationType").S("ByPolygonVertex"))
                .add(Node("ReferenceInformationType").S("Direct")).add(Node("Binormals").Dv(bn)));
            g.add(Node("LayerElementTangent").I(0).add(Node("Version").I(101)).add(Node("Name").S("UVMap")).add(Node("MappingInformationType").S("ByPolygonVertex"))
                .add(Node("ReferenceInformationType").S("Direct")).add(Node("Tangents").Dv(tn)));
            le(l0, "LayerElementBinormal", 0); le(l0, "LayerElementTangent", 0);
        }
        int set = 0;
        for (auto* uv : { &e.uv0, &e.uv1 }) {
            if (uv->empty()) continue;
            std::vector<double> u;
            for (auto& p : *uv) u.insert(u.end(), { p.x, p.y });
            g.add(Node("LayerElementUV").I(set).add(Node("Version").I(101)).add(Node("Name").S(set ? "Lightmap" : "UVMap")).add(Node("MappingInformationType").S("ByPolygonVertex"))
                .add(Node("ReferenceInformationType").S("IndexToDirect")).add(Node("UV").Dv(u)).add(Node("UVIndex").Iv(ui)));
            if (set) { l1.I(1).add(Node("Version").I(100)); le(l1, "LayerElementUV", 1); } else le(l0, "LayerElementUV", 0);
            set++;
        }
        if (!e.col.empty()) {
            std::vector<double> c;
            for (auto& p : e.col) c.insert(c.end(), { p.x, p.y, p.z, p.w });
            g.add(Node("LayerElementColor").I(0).add(Node("Version").I(101)).add(Node("Name").S("Col")).add(Node("MappingInformationType").S("ByPolygonVertex"))
                .add(Node("ReferenceInformationType").S("IndexToDirect")).add(Node("Colors").Dv(c)).add(Node("ColorIndex").Iv(ui)));
            le(l0, "LayerElementColor", 0);
        }
        g.add(Node("LayerElementMaterial").I(0).add(Node("Version").I(101)).add(Node("Name").S("")).add(Node("MappingInformationType").S("AllSame"))
            .add(Node("ReferenceInformationType").S("IndexToDirect")).add(Node("Materials").Iv({ 0 })));
        le(l0, "LayerElementMaterial", 0);
        g.add(l0);
        if (set > 1) g.add(l1);
        obj.add(g);
        nGeo++;
        obj.add(Node("Model").L(mid).S(cls(e.name, "Model")).S("Mesh").add(Node("Version").I(232)).add(Node("Properties70").add(pi("InheritType", 1)).add(pi("DefaultAttributeIndex", 0))
            .add(pv("Lcl Translation", "Lcl Translation", "A", 0, 0, 0)).add(pv("Lcl Rotation", "Lcl Rotation", "A", 0, 0, 0)).add(pv("Lcl Scaling", "Lcl Scaling", "A", 1, 1, 1)))
            .add(Node("Shading").B(true)).add(Node("Culling").S("CullingOff")));
        nModel++;
        OO(mid, 0); OO(gid, mid); OO(matId[e.mat], mid);
        if (e.skin.empty()) continue;
        poseNode(mid, Mat4::identity());
        long long sk = next++;
        obj.add(Node("Deformer").L(sk).S(cls(e.name, "Deformer")).S("Skin").add(Node("Version").I(101)).add(Node("Link_DeformAcuracy").D(50)));
        OO(sk, gid);
        nDef++;
        std::vector<std::vector<s32>> bi(s.bones.size());
        std::vector<std::vector<double>> bw(s.bones.size());
        for (size_t i = 0; i < n; i++) for (int k = 0; k < 4; k++) if (e.skin[i].w[k] > 0) { bi[e.skin[i].j[k]].push_back(s32(i)); bw[e.skin[i].j[k]].push_back(e.skin[i].w[k]); }
        for (size_t b = 0; b < bi.size(); b++) {
            if (bi[b].empty()) continue;
            long long c = next++;
            obj.add(Node("Deformer").L(c).S(cls(s.bones[b].name, "SubDeformer")).S("Cluster").add(Node("Version").I(100)).add(Node("UserData").S("").S(""))
                .add(Node("Indexes").Iv(bi[b])).add(Node("Weights").Dv(bw[b])).add(Node("Transform").Dv(colMajor(s.bones[b].world.inverse())))
                .add(Node("TransformLink").Dv(colMajor(s.bones[b].world))));
            OO(c, sk); OO(boneId[b], c);
            nDef++;
        }
    }
    if (!s.bones.empty()) {
        for (size_t i = 0; i < s.bones.size(); i++) poseNode(boneId[i], s.bones[i].world);
        std::vector<Node> k = std::move(pose.kids);
        pose.kids.clear();
        pose.L(next++).S(cls("BindPose", "Pose")).S("BindPose").add(Node("Type").S("BindPose")).add(Node("Version").I(100)).add(Node("NbPoseNodes").I(poseNodes));
        for (auto& p : k) pose.add(std::move(p));
        obj.add(pose);
        nPose = 1;
    }
    // animations: one stack (take) each
    int nStack = 0, nCNode = 0, nCurve = 0;
    Node takes("Takes");
    takes.add(Node("Current").S(anims.empty() ? "" : anims[0].name));
    for (auto& A : anims) {
        const long long st = next++, la = next++, stop = llround(double(KTIME) * (A.frames - 1) / A.fps);
        obj.add(Node("AnimationStack").L(st).S(cls(A.name, "AnimStack")).S("").add(Node("Properties70").add(P("LocalStart", "KTime", "Time", "").L(0)).add(P("LocalStop", "KTime", "Time", "").L(stop))
            .add(P("ReferenceStart", "KTime", "Time", "").L(0)).add(P("ReferenceStop", "KTime", "Time", "").L(stop))));
        obj.add(Node("AnimationLayer").L(la).S(cls("BaseLayer", "AnimLayer")).S(""));
        OO(la, st);
        nStack++;
        takes.add(Node("Take").S(A.name).add(Node("FileName").S(A.name + ".tak")).add(Node("LocalTime").L(0).L(stop)).add(Node("ReferenceTime").L(0).L(stop)));
        std::vector<double> v(A.frames * 3);
        for (int b = 0; b < A.bones; b++) for (int k = 0; k < 3; k++) {
            for (int f = 0; f < A.frames; f++) {
                const AnimKey& e = A.at(f, b);
                if (k == 1) {
                    AnimKey bare = e;
                    for (double& q : bare.s) q = 1;
                    double r[3], *o = &v[f * 3];
                    toEuler(bare.matrix(), r);
                    for (double& q : r) q *= 180 / M_PI;
                    if (f) {                                // stay close to the last frame: whole turns, or the other way to write the same rotation
                        const double* l = o - 3;
                        double alt[3] = { r[0] + 180, 180 - r[1], r[2] + 180 }, d[2] = { 0, 0 };
                        for (int i = 0; i < 3; i++) { r[i] -= 360 * round((r[i] - l[i]) / 360); alt[i] -= 360 * round((alt[i] - l[i]) / 360); d[0] += fabs(r[i] - l[i]); d[1] += fabs(alt[i] - l[i]); }
                        if (d[1] < d[0]) memcpy(r, alt, sizeof r);
                    }
                    memcpy(o, r, sizeof r);
                } else for (int i = 0; i < 3; i++) v[f * 3 + i] = k ? e.s[i] : e.t[i];
            }
            const char* what = k == 0 ? "Lcl Translation" : k == 1 ? "Lcl Rotation" : "Lcl Scaling";
            const long long cn = next++;
            obj.add(Node("AnimationCurveNode").L(cn).S(cls(k == 0 ? "T" : k == 1 ? "R" : "S", "AnimCurveNode")).S("")
                .add(Node("Properties70").add(P("d|X", "Number", "", "A").D(v[0])).add(P("d|Y", "Number", "", "A").D(v[1])).add(P("d|Z", "Number", "", "A").D(v[2]))));
            OO(cn, la); OP(cn, boneId[b], what);
            nCNode++;
            for (int i = 0; i < 3; i++) {
                bool still = true;
                for (int f = 1; f < A.frames; f++) still &= fabs(v[f * 3 + i] - v[i]) < 1e-5;
                std::vector<long long> t;
                std::vector<float> y;
                for (int f = 0; f < A.frames; f++) if (!still || !f || (b == 0 && f == A.frames - 1)) { t.push_back(llround(double(KTIME) * f / A.fps)); y.push_back(float(v[f * 3 + i])); }
                const long long cu = next++;
                obj.add(Node("AnimationCurve").L(cu).S(cls("", "AnimCurve")).S("").add(Node("Default").D(v[i])).add(Node("KeyVer").I(4009)).add(Node("KeyTime").Lv(t)).add(Node("KeyValueFloat").Fv(y))
                    .add(Node("KeyAttrFlags").Iv({ 24836 })).add(Node("KeyAttrDataFloat").Fv({ 0, 0, 9.419963346924634e-30f, 0 })).add(Node("KeyAttrRefCount").Iv({ s32(t.size()) })));      // linear
                OP(cu, cn, i == 0 ? "d|X" : i == 1 ? "d|Y" : "d|Z");
                nCurve++;
            }
        }
    }
    Node def("Definitions");
    def.add(Node("Version").I(100)).add(Node("Count").I(1 + nGeo + nModel + nMat + nTex + nVid + nAttr + nDef + nPose + 2 * nStack + nCNode + nCurve));
    for (auto& t : std::vector<std::pair<const char*, int>>{ {"GlobalSettings",1},{"NodeAttribute",nAttr},{"Geometry",nGeo},{"Model",nModel},{"Material",nMat},{"Texture",nTex},{"Video",nVid},{"Deformer",nDef},{"Pose",nPose},{"AnimationStack",nStack},{"AnimationLayer",nStack},{"AnimationCurveNode",nCNode},{"AnimationCurve",nCurve} })
        if (t.second) def.add(Node("ObjectType").S(t.first).add(Node("Count").I(t.second)));
    top.push_back(def);
    top.push_back(std::move(obj));
    top.push_back(std::move(con));
    top.push_back(std::move(takes));

    Out o;
    o.raw("Kaydara FBX Binary  \0\x1a\0", 23);
    o.i32(7400);
    for (auto& n : top) n.write(o);
    o.zero(13);
    o.raw(FOOT_ID, 16);
    o.zero(4);
    size_t pad = ((o.pos() + 15) & ~size_t(15)) - o.pos();
    o.zero(pad ? pad : 16);
    o.i32(7400);
    o.zero(120);
    o.raw(END_ID, 16);
    writeFile(path, o.b.data(), o.b.size());
}
