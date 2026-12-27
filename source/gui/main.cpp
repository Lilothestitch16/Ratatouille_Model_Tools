// Ratatouille Model Viewer - Win32 / OpenGL / Dear ImGui front end
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <commdlg.h>
#include <GL/gl.h>
#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_opengl3.h"
#include "render.h"

int runCli(const std::vector<std::string>& a);
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

static HWND g_hwnd;
static HDC g_dc;
static int g_w = 1440, g_h = 860;
static std::vector<std::string> g_dropped;

static std::string narrow(const wchar_t* w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w, -1, &s[0], n, nullptr, nullptr);
    s.resize(n ? n - 1 : 0);
    return s;
}
static std::wstring widen(const std::string& s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n);
    w.resize(n ? n - 1 : 0);
    return w;
}
static std::string askOpen() {
    wchar_t buf[4096] = L"";
    OPENFILENAMEW o{};
    o.lStructSize = sizeof o; o.hwndOwner = g_hwnd; o.lpstrFile = buf; o.nMaxFile = 4096;
    o.lpstrFilter = L"Ratatouille archives (*.ho)\0*.ho\0All files\0*.*\0";
    o.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
    return GetOpenFileNameW(&o) ? narrow(buf) : "";
}
static std::string askSave(const wchar_t* filter, const wchar_t* ext, const std::string& name) {
    wchar_t buf[4096];
    wcsncpy(buf, widen(name).c_str(), 4095); buf[4095] = 0;
    OPENFILENAMEW o{};
    o.lStructSize = sizeof o; o.hwndOwner = g_hwnd; o.lpstrFile = buf; o.nMaxFile = 4096; o.lpstrFilter = filter; o.lpstrDefExt = ext;
    o.Flags = OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR | OFN_EXPLORER;
    return GetSaveFileNameW(&o) ? narrow(buf) : "";
}
static std::string askFolder(const wchar_t* title) {
    std::string r;
    IFileOpenDialog* d = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_IFileOpenDialog, (void**)&d))) {
        DWORD f = 0;
        d->GetOptions(&f); d->SetOptions(f | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM); d->SetTitle(title);
        IShellItem* it = nullptr;
        if (d->Show(g_hwnd) == S_OK && d->GetResult(&it) == S_OK) {
            wchar_t* p = nullptr;
            if (it->GetDisplayName(SIGDN_FILESYSPATH, &p) == S_OK) { r = narrow(p); CoTaskMemFree(p); }
            it->Release();
        }
        d->Release();
    }
    return r;
}
static void scan(const std::string& dir, std::vector<std::string>& out, int depth = 0) {
    WIN32_FIND_DATAW f;
    HANDLE h = FindFirstFileW(widen(dir + "\\*").c_str(), &f);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        std::string n = narrow(f.cFileName);
        if (n == "." || n == "..") continue;
        if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { if (depth < 8) scan(dir + "\\" + n, out, depth + 1); }
        else if (n.size() > 3 && !_stricmp(n.c_str() + n.size() - 3, ".ho")) out.push_back(dir + "\\" + n);
    } while (FindNextFileW(h, &f));
    FindClose(h);
}

// ---- application state ---------------------------------------------------------
struct ModelRow { u64 id; std::string name; bool ticked = false; };
struct App {
    std::unique_ptr<Archive> arc;
    std::vector<std::string> files;
    std::string folder, status = "Open a .ho archive or drop one (or a whole folder) onto this window.";
    bool error = false;
    std::vector<ModelRow> models;
    std::vector<const Asset*> textures;
    Model model;
    bool hasModel = false, isLevel = false;
    u64 current = 0;
    size_t placed = 0;
    std::vector<char> hidden;
    Camera cam;
    RenderOptions opt;
    ImGuiTextFilter fileFilter, modelFilter, texFilter;
    int selMesh = -1, tab = 0, uvMesh = -1;
    bool uvSolid = true;
    u64 texSel = 0;
    float texZoom = 1;
    V2 texPan{ 0, 0 };
    bool texAlpha = true;
    int fmt = 1;
    ExportOptions ex;
    std::string outDir;
    int scope = 0;
    bool openExport = false, focusTab = false;
    // game shaders
    std::vector<LightKit> kits;
    int kit = -1;                                   // -1: the built-in copy
    bool showCode = false;
    int codeMat = 0, codeFile = 0;
    u64 codeFor = 0;
    std::vector<ShaderFile> code;
    // skeleton
    std::vector<SkeletonIssue> issues;
    std::vector<int> boneVerts;
    std::vector<V3> boneRot;                        // test pose, degrees
    bool boneNames = false, swing = false, showSkeleton = false;
    float pressX = 0, pressY = 0;
    // animation
    std::vector<ClipRef> clips;                     // for the current model
    Clip clip;
    bool hasClip = false, playing = true, loop = true, rootMotion = false, anyClip = false, showClips = false;
    float frame = 0, speed = 1;
    std::vector<const Asset*> cines;
    struct Cine {                                   // an opened cinematic
        Cinematic c;
        std::vector<Model> models;                  // one per different model id
        std::vector<int> modelOf;                   // actor -> model, -1 = missing
        std::vector<char> hide;
        std::vector<Pose> poses;
        std::vector<SceneItem> items;
        u64 id = 0;
        int shot = 0;
    } cine;
    bool isCine = false, filmCam = true, withLevel = true;
    std::unique_ptr<Model> level;                   // surroundings of cinematics
};
static App A;
static void say(const std::string& s, bool err = false) { A.status = s; A.error = err; }

static V3 boneAt(int i) {
    const Mat4& w = size_t(i) < A.opt.pose.size() ? A.opt.pose[i] : A.model.bones[i].world;
    return { float(w.m[0][3]), float(w.m[1][3]), float(w.m[2][3]) };
}
static void updatePose() {
    auto& b = A.model.bones;
    bool any = A.swing;
    for (auto& r : A.boneRot) any |= r.x != 0 || r.y != 0 || r.z != 0;
    A.opt.pose.clear(); A.opt.skin.clear();
    if (A.hasClip && !A.isCine) {
        Pose p;
        poseClip(A.clip, A.model, A.frame, A.rootMotion, p);
        A.opt.skin = p.skin;
        if (!b.empty()) A.opt.pose = p.world;
        return;
    }
    if (!any || b.empty()) return;
    for (size_t i = 0; i < b.size(); i++) {
        V3 r = i < A.boneRot.size() ? A.boneRot[i] : V3{ 0, 0, 0 };
        if (A.swing && int(i) == A.opt.bone) { float t = float(ImGui::GetTime()) * 2.2f; r = r + V3{ sinf(t) * 28, sinf(t * .7f) * 16, cosf(t * .9f) * 16 }; }
        Mat4 R = Mat4::identity();
        for (int k = 0; k < 3; k++) {
            float g = (&r.x)[k] * 3.14159265f / 180;
            if (g == 0) continue;
            Mat4 q = Mat4::identity();
            int u = (k + 1) % 3, v = (k + 2) % 3;
            q.m[u][u] = q.m[v][v] = cosf(g); q.m[v][u] = sinf(g); q.m[u][v] = -sinf(g);
            R = q * R;
        }
        int p = b[i].parent;
        A.opt.pose.push_back((p >= 0 && size_t(p) < i ? A.opt.pose[p] * (b[p].world.inverse() * b[i].world) : b[i].world) * R);
        A.opt.skin.push_back(A.opt.pose[i] * b[i].world.inverse());
    }
}
static void resetPose() { A.boneRot.assign(A.model.bones.size(), V3{ 0, 0, 0 }); A.swing = false; }

// ---- animation -----------------------------------------------------------------
static float clipFrames() { return A.isCine ? A.cine.c.length * A.cine.c.fps : A.clip.length; }
static void advance(float dt) {
    if (!A.isCine && !A.hasClip) return;
    const float len = clipFrames(), fps = A.isCine ? A.cine.c.fps : A.clip.fps;
    if (A.playing && len > 0) {
        A.frame += std::min(dt, 0.25f) * fps * A.speed;
        if (A.frame > len || A.frame < 0) { if (A.loop) { A.frame = fmodf(A.frame, len); if (A.frame < 0) A.frame += len; } else { A.frame = std::min(len, std::max(0.f, A.frame)); A.playing = false; } }
    }
    A.frame = std::min(len, std::max(0.f, A.frame));
}
static void frameClip(bool always) {                // fit the whole movement in the view, if it leaves it
    V3 lo{ 1e30f, 1e30f, 1e30f }, hi{ -1e30f, -1e30f, -1e30f };
    Pose p;
    size_t all = 1;
    for (auto& m : A.model.meshes) all += m.geo->pos.size();
    const size_t step = std::max<size_t>(1, all / 1500);
    for (int k = 0; k <= 8; k++) {
        poseClip(A.clip, A.model, A.clip.length * k / 8, A.rootMotion, p);
        for (auto& m : A.model.meshes) for (size_t v = 0; v < m.geo->pos.size(); v += step) {
            V3 q = m.geo->pos[v];
            if (!m.geo->skin.empty() && !A.model.bones.empty()) {
                V3 r{ 0, 0, 0 };
                for (int j = 0; j < 4; j++) if (m.geo->skin[v].w[j] > 0 && m.geo->skin[v].j[j] < p.skin.size()) r = r + p.skin[m.geo->skin[v].j[j]].point(q) * m.geo->skin[v].w[j];
                q = r;
            } else { q = m.matrix.point(q); if (m.bone >= 0 && size_t(m.bone) < p.skin.size()) q = p.skin[m.bone].point(q); }
            for (int j = 0; j < 3; j++) { (&lo.x)[j] = std::min((&lo.x)[j], (&q.x)[j]); (&hi.x)[j] = std::max((&hi.x)[j], (&q.x)[j]); }
        }
    }
    if (lo.x > hi.x) return;
    const V3 c = (lo + hi) * 0.5f, d = hi - lo, off = c - A.cam.target;
    const float r = std::max(1e-4f, sqrtf(dot(d, d)) / 2);
    if (!always && sqrtf(dot(off, off)) + r < A.cam.dist * 0.5f && r > A.cam.dist * 0.12f) return;
    A.cam.target = c; A.cam.radius = r; A.cam.dist = r * 2.75f;
}
static void playClip(u64 id) {
    try { A.clip = A.arc->loadClip(id); A.hasClip = true; A.playing = true; A.frame = 0; frameClip(false); say(strf("%s: %g frames, %.2f seconds", A.clip.name.c_str(), A.clip.length, A.clip.length / A.clip.fps)); }
    catch (std::exception& e) { A.hasClip = false; say(e.what(), true); }
}
static V3 turn(const float* q, V3 v) {
    V3 u{ q[0], q[1], q[2] }, t = cross(u, v) * 2.f;
    return v + t * q[3] + cross(u, t);
}
static void updateCine() {                          // poses of everyone in the current shot, and the camera
    auto& C = A.cine;
    C.items.clear();
    A.cam.film = false;
    if (C.c.shots.empty()) return;
    const float t = A.frame / C.c.fps;
    int s = 0;
    while (s + 1 < int(C.c.shots.size()) && t >= C.c.shots[s + 1].start - 1e-4f) s++;
    C.shot = s;
    auto& S = C.c.shots[s];
    const float f = std::max(0.f, (t - S.start) * C.c.fps);
    if (A.withLevel && A.level) C.items.push_back({ A.level.get(), nullptr, true });
    C.poses.resize(S.actor.size());
    for (size_t i = 0; i < S.actor.size(); i++) {
        const int who = S.actor[i].first, m = C.modelOf[who];
        if (m < 0 || C.hide[who]) continue;
        poseClip(S.actor[i].second, C.models[m], f, true, C.poses[i]);
        C.items.push_back({ &C.models[m], &C.poses[i], false });
    }
    const size_t n = S.cam.size() / 8;
    if (!n) return;
    const size_t a = std::min(size_t(f), n - 1), b = std::min(a + 1, n - 1);
    const float k = std::min(1.f, f - float(a)), *x = &S.cam[8 * a], *y = &S.cam[8 * b];
    float q[4], p[4], d = 0, l = 0;
    for (int j = 0; j < 4; j++) d += x[j] * y[j];
    for (int j = 0; j < 4; j++) { q[j] = x[j] + ((d < 0 ? -y[j] : y[j]) - x[j]) * k; l += q[j] * q[j]; p[j] = x[4 + j] + (y[4 + j] - x[4 + j]) * k; }
    if (l < 1e-9f) return;
    for (float& j : q) j /= sqrtf(l);
    A.cam.filmEye = { p[0], p[1], p[2] }; A.cam.filmDir = turn(q, V3{ 0, 0, 1 }); A.cam.filmUp = turn(q, V3{ 0, 1, 0 });
    A.cam.filmFov = p[3] > 0.02f && p[3] < 3.f ? p[3] : 0.66f;
    A.cam.film = A.filmCam;
}
static void freeCamera() {                          // go on from where the film camera is
    if (!A.cam.film) return;
    V3 d = A.cam.filmDir;
    A.cam.film = A.filmCam = false;
    A.cam.pitch = asinf(std::min(1.f, std::max(-1.f, -d.y))); A.cam.yaw = atan2f(-d.x, -d.z);
    A.cam.dist = 12; A.cam.radius = 8;
    A.cam.target = A.cam.filmEye + d * A.cam.dist;
}
static void showModel(Model&& m, u64 id, bool level);
static void needLevel() {
    if (A.level || !A.placed) return;
    SetCursor(LoadCursor(nullptr, IDC_WAIT));
    try { A.level.reset(new Model(A.arc->loadLevel())); } catch (std::exception& e) { A.level.reset(new Model()); say(e.what(), true); }
}
static void openCinematic(u64 id) {
    try {
        SetCursor(LoadCursor(nullptr, IDC_WAIT));
        App::Cine c;
        c.id = id; c.c = A.arc->loadCinematic(id);
        std::map<u64, int> known;
        int missing = 0;
        for (u64 a : c.c.actors) {
            if (!known.count(a)) {
                known[a] = -1;
                try { c.models.push_back(A.arc->loadModel(a)); known[a] = int(c.models.size()) - 1; } catch (std::exception&) {}
            }
            c.modelOf.push_back(known[a]); missing += known[a] < 0;
        }
        c.hide.assign(c.c.actors.size(), 0);
        Model empty;
        empty.name = c.c.name;
        showModel(std::move(empty), 0, false);
        A.cine = std::move(c);
        A.isCine = true; A.current = 0; A.playing = true; A.frame = 0; A.filmCam = true; A.opt.grid = false; A.tab = 0; A.focusTab = true;
        A.cam.radius = 8; A.cam.dist = 20;
        if (A.withLevel) needLevel();
        say(strf("%s: %.1f seconds, %d shots, %d actors", A.cine.c.name.c_str(), A.cine.c.length, int(A.cine.c.shots.size()), int(A.cine.c.actors.size())) + (missing ? strf(", %d missing", missing) : ""), missing > 0);
    } catch (std::exception& e) { say(e.what(), true); }
}

static void frameModel() {
    if (A.isCine) { A.filmCam = true; return; }
    if (A.hasClip) { frameClip(true); return; }
    std::vector<float> c[3];
    for (size_t i = 0; i < A.model.meshes.size(); i++) {
        if (i < A.hidden.size() && A.hidden[i]) continue;
        auto& m = A.model.meshes[i];
        size_t step = std::max<size_t>(1, m.geo->pos.size() * A.model.meshes.size() / 200000);
        for (size_t k = 0; k < m.geo->pos.size(); k += step) { V3 p = m.matrix.point(m.geo->pos[k]); c[0].push_back(p.x); c[1].push_back(p.y); c[2].push_back(p.z); }
    }
    if (c[0].empty()) return;
    float lo[3], hi[3];
    size_t n = c[0].size(), cut = A.isLevel ? n / 20 : 0;   // ignore the sky dome and other outliers in levels
    for (int k = 0; k < 3; k++) { std::sort(c[k].begin(), c[k].end()); lo[k] = c[k][cut]; hi[k] = c[k][n - 1 - cut]; }
    A.cam.target = { (lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, (lo[2] + hi[2]) / 2 };
    V3 d{ hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2] };
    A.cam.radius = std::max(1e-4f, sqrtf(dot(d, d)) / 2);
    A.cam.dist = A.cam.radius * 2.75f;
}
static void pickKit(bool level) {                   // the kit for characters, or the one for the surroundings; never those of the menus
    A.kit = -1;
    for (int pass = 0; pass < 2 && A.kit < 0; pass++) for (size_t i = 0; i < A.kits.size() && A.kit < 0; i++) {
        const std::string& n = A.kits[i].name;
        if (n.find("ui_") != std::string::npos || n.find("UI_") != std::string::npos) continue;
        bool chr = n.find("layer") != std::string::npos || n.find("Chr") != std::string::npos;
        if (pass || chr != level) A.kit = int(i);
    }
}
static void showModel(Model&& m, u64 id, bool level) {
    if (A.kits.size() && (A.kit < 0 || level != A.isLevel || !A.hasModel)) pickKit(level);
    A.model = std::move(m);
    if (A.isCine) A.opt.grid = true;
    A.hasModel = true; A.isLevel = level; A.current = id;
    A.isCine = false; A.cam.film = false; A.cine = App::Cine();
    A.hasClip = false; A.frame = 0; A.clips.clear(); A.anyClip = false;
    if (!level && id) A.clips = A.arc->clipsFor(A.model);
    A.hidden.assign(A.model.meshes.size(), 0);
    A.opt.baked = level;
    A.code.clear(); A.codeFor = 0; A.codeMat = 0;
    A.issues = checkSkeleton(A.model, &A.boneVerts);
    resetPose();
    A.boneNames = false; A.selMesh = -1; A.uvMesh = -1; A.opt.bone = A.model.bones.empty() ? -1 : 0; A.opt.highlight = -1;
    A.cam.yaw = 0.5f; A.cam.pitch = level ? 0.5f : 0.15f;
    frameModel();
    say(strf("%s: %d meshes, %d triangles, %d vertices", A.model.name.c_str(), int(A.model.meshes.size()), int(A.model.triCount()), int(A.model.vertCount())) +
        (A.model.missing ? strf("  (%d parts could not be loaded)", A.model.missing) : ""), A.model.missing > 0);
}
static void selectModel(u64 id) {
    try { showModel(A.arc->loadModel(id), id, false); } catch (std::exception& e) { say(e.what(), true); }
}
static void selectLevel() {
    try { SetCursor(LoadCursor(nullptr, IDC_WAIT)); showModel(A.arc->loadLevel(), 0, true); } catch (std::exception& e) { say(e.what(), true); }
}
static void openArchive(const std::string& p) {
    try {
        SetCursor(LoadCursor(nullptr, IDC_WAIT));
        std::unique_ptr<Archive> a(new Archive(p));
        renderClear();
        A.arc = std::move(a);
        A.isCine = false; A.hasClip = false; A.clips.clear(); A.cine = App::Cine(); A.level.reset(); A.cam.film = false; A.opt.pose.clear(); A.opt.skin.clear();
        A.cines = A.arc->byType(T_CINEMATIC);
        std::sort(A.cines.begin(), A.cines.end(), [](const Asset* x, const Asset* y) { return _stricmp(x->name.c_str(), y->name.c_str()) < 0; });
        A.model = Model(); A.hasModel = false; A.texSel = 0; A.hidden.clear(); A.models.clear(); A.current = 0; A.isLevel = false;
        for (auto* m : A.arc->byType(T_MODEL)) A.models.push_back({ m->id, m->name });
        std::sort(A.models.begin(), A.models.end(), [](const ModelRow& x, const ModelRow& y) { return _stricmp(x.name.c_str(), y.name.c_str()) < 0; });
        A.textures = A.arc->byType(T_TEXTURE);
        std::sort(A.textures.begin(), A.textures.end(), [](const Asset* x, const Asset* y) { return _stricmp(x->name.c_str(), y->name.c_str()) < 0; });
        A.placed = A.arc->placementCount();
        A.kits = A.arc->lightKits();
        if (std::find(A.files.begin(), A.files.end(), p) == A.files.end()) A.files.push_back(p);
        SetWindowTextW(g_hwnd, widen(baseName(p) + " - Ratatouille Model Viewer").c_str());
        say(strf("%s: %d models, %d textures", baseName(p).c_str(), int(A.models.size()), int(A.textures.size())));
        // start with the first rigged model, or simply the first one
        u64 first = A.models.empty() ? 0 : A.models[0].id;
        for (auto& m : A.models) if (m.name.find("_Bound") != std::string::npos) { first = m.id; break; }
        if (first) { std::string s = A.status; selectModel(first); if (!A.error) say(s); }
    } catch (std::exception& e) { say(std::string(e.what()) + ": " + p, true); }
}
static void openPath(const std::string& p) {
    DWORD at = GetFileAttributesW(widen(p).c_str());
    if (at != INVALID_FILE_ATTRIBUTES && (at & FILE_ATTRIBUTE_DIRECTORY)) {
        std::vector<std::string> f;
        scan(p, f);
        std::sort(f.begin(), f.end());
        if (f.empty()) { say("No .ho files in " + p, true); return; }
        A.folder = p; A.files = f;
        openArchive(f[0]);
    } else openArchive(p);
}

// ---- background export -------------------------------------------------------------
struct Job {
    std::string arc, fmt, dir;
    ExportOptions o;
    std::vector<std::pair<u64, std::string>> items;     // id 0 = level
    bool images = false;
    volatile LONG done = 0, failed = 0, running = 0, cancel = 0;
    CRITICAL_SECTION cs;
    std::string note, firstError;
};
static Job J;
static DWORD WINAPI jobMain(void*) {
    std::set<std::string> used;
    try {
        Archive ar(J.arc);
        for (auto& it : J.items) {
            if (J.cancel) break;
            EnterCriticalSection(&J.cs); J.note = it.second; LeaveCriticalSection(&J.cs);
            std::string n = safeName(it.second);
            while (!used.insert(n).second) n += "_";
            try {
                if (J.images) { Bytes b = encodePNG(ar.loadTexture(it.first)); writeFile(J.dir + "/" + n + ".png", b.data(), b.size()); }
                else { Model m = it.first ? ar.loadModel(it.first) : ar.loadLevel(); if (!m.meshes.empty()) exportModel(ar, m, J.fmt, J.dir + "/" + n, n, J.o); }
            } catch (std::exception& e) {
                InterlockedIncrement(&J.failed);
                EnterCriticalSection(&J.cs); if (J.firstError.empty()) J.firstError = it.second + ": " + e.what(); LeaveCriticalSection(&J.cs);
            }
            InterlockedIncrement(&J.done);
        }
    } catch (std::exception& e) { EnterCriticalSection(&J.cs); J.firstError = e.what(); LeaveCriticalSection(&J.cs); InterlockedIncrement(&J.failed); }
    InterlockedExchange(&J.running, 2);
    return 0;
}
static void startJob(const std::string& dir, bool images) {
    J.arc = A.arc->path; J.fmt = EXPORT_FORMATS[A.fmt].key; J.dir = dir; J.o = A.ex; J.o.clip = A.hasClip ? A.clip.id : 0; J.images = images;
    J.done = J.failed = J.cancel = 0; J.note.clear(); J.firstError.clear();
    makeDirs(dir);
    J.running = 1;
    HANDLE h = CreateThread(nullptr, 16 << 20, jobMain, nullptr, 0, nullptr);
    if (h) CloseHandle(h); else { J.running = 0; say("Could not start the export", true); }
}

// ---- UI -------------------------------------------------------------------------------
static void helpTip(const char* s) { if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", s); }

static void leftPanel() {
    if (A.files.size() > 1 && ImGui::CollapsingHeader(strf("Archives (%d)###arch", int(A.files.size())).c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::BeginChild("files", ImVec2(0, ImGui::GetTextLineHeightWithSpacing() * 8), ImGuiChildFlags_Borders);
        std::string want;
        for (auto& f : A.files) {
            ImGui::PushID(f.c_str());
            if (ImGui::Selectable(baseName(f).c_str(), A.arc && A.arc->path == f)) want = f;
            helpTip(f.c_str());
            ImGui::PopID();
        }
        ImGui::EndChild();
        if (!want.empty()) openArchive(want);
    }
    if (!A.arc) { ImGui::TextWrapped("No archive open."); if (ImGui::Button("Open .ho file...", ImVec2(-1, 0))) { auto p = askOpen(); if (!p.empty()) openPath(p); }
        if (ImGui::Button("Open folder...", ImVec2(-1, 0))) { auto p = askFolder(L"Folder with .ho files"); if (!p.empty()) openPath(p); } return; }
    if (ImGui::BeginTabBar("left")) {
        if (ImGui::BeginTabItem(strf("Models (%d)###m", int(A.models.size())).c_str())) {
            A.modelFilter.Draw("##f", -1);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Filter by name. Use commas for several words and -word to exclude.");
            if (A.placed) {
                if (ImGui::Selectable(strf("Whole level (%d placed objects)", int(A.placed)).c_str(), A.isLevel)) selectLevel();
                ImGui::Separator();
            }
            std::vector<int> rows;
            for (int i = 0; i < int(A.models.size()); i++) if (A.modelFilter.PassFilter(A.models[i].name.c_str())) rows.push_back(i);
            float foot = ImGui::GetFrameHeightWithSpacing();
            ImGui::BeginChild("list", ImVec2(0, -foot), ImGuiChildFlags_Borders);
            if (rows.empty()) ImGui::TextDisabled("No model matches the filter.");
            // arrow keys step through the list
            if (ImGui::IsWindowFocused() && !rows.empty()) {
                int d = ImGui::IsKeyPressed(ImGuiKey_DownArrow) - ImGui::IsKeyPressed(ImGuiKey_UpArrow);
                if (d) for (size_t k = 0; k < rows.size(); k++) if (A.models[rows[k]].id == A.current) {
                    int n = int(k) + d;
                    if (n >= 0 && n < int(rows.size())) { selectModel(A.models[rows[n]].id); ImGui::SetScrollY((n + 0.5f) * ImGui::GetFrameHeightWithSpacing() - ImGui::GetWindowHeight() / 2); }
                    break;
                }
            }
            ImGuiListClipper cl;
            cl.Begin(int(rows.size()), ImGui::GetFrameHeightWithSpacing());
            while (cl.Step()) for (int k = cl.DisplayStart; k < cl.DisplayEnd; k++) {
                ModelRow& r = A.models[rows[k]];
                ImGui::PushID(rows[k]);
                ImGui::Checkbox("##t", &r.ticked);
                ImGui::SameLine();
                ImGui::AlignTextToFramePadding();
                if (ImGui::Selectable(r.name.c_str(), A.current == r.id && !A.isLevel)) selectModel(r.id);
                helpTip(r.name.c_str());
                ImGui::PopID();
            }
            ImGui::EndChild();
            int t = 0;
            for (auto& r : A.models) t += r.ticked;
            if (ImGui::Button("Tick shown")) for (int i : rows) A.models[i].ticked = true;
            ImGui::SameLine();
            if (ImGui::Button("Clear")) for (auto& r : A.models) r.ticked = false;
            ImGui::SameLine();
            ImGui::Text("%d ticked", t);
            ImGui::EndTabItem();
        }
        if (!A.cines.empty() && ImGui::BeginTabItem(strf("Scenes (%d)###c", int(A.cines.size())).c_str())) {
            ImGui::TextWrapped("The cinematics of this archive, with their own camera.");
            ImGui::BeginChild("cl", ImVec2(0, 0), ImGuiChildFlags_Borders);
            u64 want = 0;
            for (auto* c : A.cines) { ImGui::PushID(c); if (ImGui::Selectable(c->name.c_str(), A.isCine && A.cine.id == c->id)) want = c->id; helpTip(c->name.c_str()); ImGui::PopID(); }
            ImGui::EndChild();
            if (want) openCinematic(want);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem(strf("Textures (%d)###t", int(A.textures.size())).c_str())) {
            A.texFilter.Draw("##tf", -1);
            std::vector<const Asset*> rows;
            for (auto* t : A.textures) if (A.texFilter.PassFilter(t->name.c_str())) rows.push_back(t);
            ImGui::BeginChild("tl", ImVec2(0, -ImGui::GetFrameHeightWithSpacing()), ImGuiChildFlags_Borders);
            float th = ImGui::GetTextLineHeight() * 2.6f;
            ImGuiListClipper cl;
            cl.Begin(int(rows.size()), th + ImGui::GetStyle().ItemSpacing.y);
            while (cl.Step()) for (int k = cl.DisplayStart; k < cl.DisplayEnd; k++) {
                const Asset* t = rows[k];
                ImGui::PushID(k);
                GpuTexture* g = gpuTexture(*A.arc, t->id);
                if (g) ImGui::Image((ImTextureID)(intptr_t)g->id, ImVec2(th, th), ImVec2(0, 1), ImVec2(1, 0)); else ImGui::Dummy(ImVec2(th, th));
                ImGui::SameLine();
                std::string label = t->name + (g ? strf("\n%d x %d%s", g->w, g->h, g->alpha ? "  alpha" : "") : "\nunsupported");
                if (ImGui::Selectable(label.c_str(), A.texSel == t->id, 0, ImVec2(0, th))) { A.texSel = t->id; A.tab = 2; A.focusTab = true; A.texZoom = 1; A.texPan = { 0, 0 }; }
                ImGui::PopID();
            }
            ImGui::EndChild();
            ImGui::BeginDisabled(J.running != 0);
            if (ImGui::Button("Save shown textures as PNG...", ImVec2(-1, 0))) {
                std::string d = askFolder(L"Save textures to");
                if (!d.empty()) { J.items.clear(); for (auto* t : rows) J.items.push_back({ t->id, t->name }); startJob(d, true); }
            }
            ImGui::EndDisabled();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
}

static std::string clockText(float frames, float fps) { float s = frames / std::max(1.f, fps); return strf("%d:%05.2f", int(s) / 60, fmodf(s, 60)); }
static void transport() {                           // play bar under the 3D view
    const float fs = ImGui::GetFontSize(), len = clipFrames(), fps = A.isCine ? A.cine.c.fps : A.clip.fps;
    if (ImGui::Button(A.playing ? "Pause" : "Play", ImVec2(fs * 4, 0))) { A.playing = !A.playing; if (A.playing && !A.loop && A.frame >= len) A.frame = 0; }
    helpTip("Play or pause (space). The , and . keys step one frame.");
    ImGui::SameLine();
    const std::string label = strf("%.0f / %.0f   ", A.frame, len) + clockText(A.frame, fps);
    ImGui::SetNextItemWidth(std::max(fs * 6, ImGui::GetContentRegionAvail().x - fs * (A.isCine ? 24.f : 26.f)));
    ImGui::BeginDisabled(len <= 0);
    if (ImGui::SliderFloat("##time", &A.frame, 0, std::max(len, 0.001f), label.c_str(), ImGuiSliderFlags_AlwaysClamp)) A.playing = false;
    ImGui::EndDisabled();
    helpTip("Frame. Drag to scrub.");
    ImGui::SameLine(); ImGui::SetNextItemWidth(fs * 5);
    ImGui::SliderFloat("##speed", &A.speed, 0.1f, 3, "%.2fx", ImGuiSliderFlags_Logarithmic); helpTip("Speed");
    ImGui::SameLine(); ImGui::Checkbox("Loop", &A.loop);
    if (A.isCine) {
        ImGui::SameLine(); if (ImGui::Checkbox("Film camera", &A.filmCam) && !A.filmCam) { A.filmCam = true; A.cam.film = true; freeCamera(); } helpTip("Use the scene's own camera. Dragging in the view switches to a free one.");
        ImGui::SameLine(); if (ImGui::Checkbox("Level", &A.withLevel) && A.withLevel) needLevel(); helpTip("Show the level around the scene");
    } else {
        ImGui::SameLine(); if (ImGui::Checkbox("Root motion", &A.rootMotion)) frameClip(false); helpTip("Move the model through space where the clip does. Off: play in place.");
        ImGui::SameLine(); if (ImGui::Button("Stop")) { A.hasClip = false; resetPose(); frameModel(); } helpTip("Back to the bind pose");
    }
}

static void viewport() {
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9);
    ImGui::Combo("##mode", &A.opt.mode, VIEW_MODE_NAMES, VM_COUNT);
    helpTip("Shading. Keys 1-9 and 0 switch between the modes.");
    bool game = A.opt.mode == VM_GAME;
    ImGui::SameLine();
    if (ImGui::Checkbox("Game shaders", &game)) A.opt.mode = game ? VM_GAME : VM_MATERIAL;
    helpTip("Run the game's own Xbox 360 shaders, translated for this graphics card (0)");
    ImGui::SameLine(); ImGui::Checkbox("Wireframe", &A.opt.wire);
    ImGui::SameLine(); ImGui::Checkbox("Normals", &A.opt.normals); helpTip("Draw the game's own vertex normals as lines");
    ImGui::SameLine(); ImGui::BeginDisabled(A.model.bones.empty()); ImGui::Checkbox("Skeleton", &A.opt.bones); ImGui::EndDisabled(); helpTip("Show the bones and the skeleton checker. Click a joint to select it.");
    ImGui::SameLine(); ImGui::Checkbox("Grid", &A.opt.grid);
    ImGui::SameLine();
    if (ImGui::Button("Options")) ImGui::OpenPopup("vo");
    if (ImGui::BeginPopup("vo")) {
        ImGui::Checkbox("Backface culling", &A.opt.cull);
        ImGui::Checkbox("Tangents", &A.opt.tangents);
        ImGui::Checkbox("Normal maps", &A.opt.normalMap);
        ImGui::Checkbox("Specular maps", &A.opt.specular);
        ImGui::Checkbox("Baked light (vertex colours, lightmaps)", &A.opt.baked);
        ImGui::SliderFloat("Normal length", &A.opt.lineLen, 0.002f, 0.2f, "%.3f", ImGuiSliderFlags_Logarithmic);
        ImGui::SliderAngle("Light direction", &A.opt.lightYaw, -180, 180);
        ImGui::SliderAngle("Light height", &A.opt.lightPitch, -89, 89);
        ImGui::RadioButton("Checker: UV 1", &A.opt.uvSet, 0); ImGui::SameLine(); ImGui::RadioButton("UV 2 (lightmap)", &A.opt.uvSet, 1);
        ImGui::ColorEdit3("Background", A.opt.bg);
        ImGui::EndPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Frame")) frameModel();
    helpTip("Fit the model in the view (F)");

    if (A.opt.mode == VM_GAME) {
        float fs = ImGui::GetFontSize();
        ImGui::SetNextItemWidth(fs * 15);
        if (ImGui::BeginCombo("Light kit", A.kit < 0 ? defaultLightKit().name.c_str() : A.kits[A.kit].name.c_str())) {
            for (int i = 0; i < int(A.kits.size()); i++) { ImGui::PushID(i); if (ImGui::Selectable(A.kits[i].name.c_str(), i == A.kit)) A.kit = i; ImGui::PopID(); }
            if (ImGui::Selectable(defaultLightKit().name.c_str(), A.kit < 0)) A.kit = -1;
            ImGui::EndCombo();
        }
        helpTip("The lights the game's artists set up for this level: ambient, four fill lights and a key light");
        ImGui::SameLine(); ImGui::SetNextItemWidth(fs * 6); ImGui::SliderAngle("Turn", &A.opt.kitYaw, -180, 180); helpTip("Turn all lights around the model");
        ImGui::SameLine(); ImGui::SetNextItemWidth(fs * 6); ImGui::SliderFloat("Exposure", &A.opt.exposure, 0.25f, 4, "%.2f", ImGuiSliderFlags_Logarithmic);
        ImGui::SameLine(); if (ImGui::Button("Shader code...")) A.showCode = true;
        helpTip("Read the decompiled shaders of the selected material");
    }
    A.opt.kit = A.kit >= 0 && A.kit < int(A.kits.size()) ? &A.kits[A.kit] : nullptr;
    A.opt.time = float(ImGui::GetTime());
    advance(ImGui::GetIO().DeltaTime);
    updatePose();
    if (A.isCine) updateCine();
    const bool bar = A.isCine || A.hasClip;
    ImVec2 sz = ImGui::GetContentRegionAvail(), p0 = ImGui::GetCursorScreenPos();
    int w = std::max(16, int(sz.x)), h = std::max(16, int(sz.y - (bar ? ImGui::GetFrameHeightWithSpacing() : 0)));
    if (!A.hasModel) { ImGui::TextDisabled("Pick a model on the left."); return; }
    unsigned t = renderScene(*A.arc, A.model, A.hidden, A.cam, A.opt, w, h, A.isCine ? A.cine.items : std::vector<SceneItem>());
    ImGui::Image((ImTextureID)(intptr_t)t, ImVec2(float(w), float(h)), ImVec2(0, 1), ImVec2(1, 0));
    ImGui::SetCursorScreenPos(p0);
    ImGui::InvisibleButton("view", ImVec2(float(w), float(h)), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
    bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
    ImGuiIO& io = ImGui::GetIO();
    if (A.cam.film && ((act && (io.MouseDelta.x != 0 || io.MouseDelta.y != 0)) || (hov && io.MouseWheel != 0))) freeCamera();
    if (act && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0) && !io.KeyShift) {
        A.cam.yaw -= io.MouseDelta.x * 0.008f;
        A.cam.pitch = std::min(1.55f, std::max(-1.55f, A.cam.pitch + io.MouseDelta.y * 0.008f));
    }
    V3 f = A.cam.forward(), r = normalize(cross(f, V3{ 0, 1, 0 })), u = cross(r, f);
    if (act && (ImGui::IsMouseDragging(ImGuiMouseButton_Right, 0) || ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0) || (io.KeyShift && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0)))) {
        float k = A.cam.dist * 0.845f / h;
        A.cam.target = A.cam.target - r * (io.MouseDelta.x * k) + u * (io.MouseDelta.y * k);
    }
    if (hov && io.MouseWheel != 0) A.cam.dist = std::min(A.cam.radius * 60, std::max(A.cam.radius * 0.01f, A.cam.dist * powf(0.87f, io.MouseWheel)));
    if (hov && !io.WantTextInput) {
        float s = A.cam.dist * io.DeltaTime * (io.KeyShift ? 2.5f : 0.8f);
        auto mv = [&](ImGuiKey k, V3 d) { if (ImGui::IsKeyDown(k)) freeCamera(), A.cam.target = A.cam.target + d * s; };
        mv(ImGuiKey_W, f); mv(ImGuiKey_S, f * -1.f); mv(ImGuiKey_D, r); mv(ImGuiKey_A, r * -1.f); mv(ImGuiKey_E, u); mv(ImGuiKey_Q, u * -1.f);
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (A.opt.bones) {
        const int n = int(A.model.bones.size());
        std::vector<ImVec2> at(n, ImVec2(-1e6f, -1e6f));
        for (int i = 0; i < n; i++) { float x, y, z; project(A.cam, boneAt(i), float(w), float(h), x, y, z); if (z > 0) at[i] = ImVec2(p0.x + x, p0.y + y); }
        int hover = -1; float best = 14;
        if (hov && !ImGui::IsMouseDragging(ImGuiMouseButton_Left)) for (int i = 0; i < n; i++) { float d = hypotf(at[i].x - io.MousePos.x, at[i].y - io.MousePos.y); if (d < best) { best = d; hover = i; } }
        if (ImGui::IsItemClicked()) { A.pressX = io.MousePos.x; A.pressY = io.MousePos.y; }
        if (hover >= 0 && ImGui::IsMouseReleased(ImGuiMouseButton_Left) && hypotf(io.MousePos.x - A.pressX, io.MousePos.y - A.pressY) < 4) A.opt.bone = hover;
        dl->PushClipRect(p0, ImVec2(p0.x + w, p0.y + h), true);
        for (int i = 0; i < n; i++) {
            bool sel = i == A.opt.bone, idle = size_t(i) < A.boneVerts.size() && !A.boneVerts[i];
            dl->AddCircleFilled(at[i], sel ? 6.f : 3.f, sel ? IM_COL32(255, 90, 60, 255) : idle ? IM_COL32(150, 150, 160, 255) : IM_COL32(255, 215, 90, 255));
            if (sel || i == hover || A.boneNames) {
                const std::string& t = A.model.bones[i].name;
                ImVec2 q(at[i].x + 9, at[i].y - ImGui::GetTextLineHeight() / 2), ts = ImGui::CalcTextSize(t.c_str());
                dl->AddRectFilled(ImVec2(q.x - 3, q.y - 1), ImVec2(q.x + ts.x + 3, q.y + ts.y + 1), IM_COL32(20, 20, 24, sel || i == hover ? 220 : 130), 3);
                dl->AddText(q, sel ? IM_COL32(255, 170, 140, 255) : IM_COL32(240, 235, 220, 255), t.c_str());
            }
        }
        dl->PopClipRect();
    }
    if (A.opt.mode == VM_GAME && renderStats.fallback) {
        std::string t = strf("%d of %d meshes use the viewer's own shading: ", renderStats.fallback, renderStats.fallback + renderStats.gameMeshes) + renderStats.note.substr(0, 120);
        dl->AddText(ImVec2(p0.x + 10, p0.y + 8), IM_COL32(255, 190, 120, 255), t.c_str());
    }
    std::string hint = "Drag: orbit   Right-drag: pan   Wheel: zoom   WASD QE: move   F: frame";
    if (A.isCine) hint = strf("Shot %d of %d", A.cine.shot + 1, int(A.cine.c.shots.size())) + (A.cam.film ? "   Drag for a free camera" : "   F: back to the film camera");
    dl->AddText(ImVec2(p0.x + 10, p0.y + h - ImGui::GetTextLineHeight() - 8), IM_COL32(255, 255, 255, 110), hint.c_str());
    if (bar) {
        ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + h + ImGui::GetStyle().ItemSpacing.y));
        transport();
    }
}

static void uvView() {
    if (!A.hasModel || A.model.meshes.empty()) { ImGui::TextDisabled("Pick a model on the left."); return; }
    if (A.uvMesh >= int(A.model.meshes.size())) A.uvMesh = -1;
    if (A.uvMesh < 0) A.uvMesh = A.selMesh >= 0 ? A.selMesh : 0;
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 20);
    if (ImGui::BeginCombo("Mesh", A.model.meshes[A.uvMesh].name.c_str())) {
        ImGuiListClipper cl;
        cl.Begin(int(A.model.meshes.size()));
        while (cl.Step()) for (int i = cl.DisplayStart; i < cl.DisplayEnd; i++) { ImGui::PushID(i); if (ImGui::Selectable(A.model.meshes[i].name.c_str(), i == A.uvMesh)) A.uvMesh = i; ImGui::PopID(); }
        ImGui::EndCombo();
    }
    const Geometry& g = *A.model.meshes[A.uvMesh].geo;
    const Material& mt = A.model.materials[A.model.meshes[A.uvMesh].material];
    ImGui::SameLine(); ImGui::RadioButton("UV 1", &A.opt.uvSet, 0);
    ImGui::SameLine(); ImGui::BeginDisabled(g.uv1.empty()); ImGui::RadioButton("UV 2 (lightmap)", &A.opt.uvSet, 1); ImGui::EndDisabled();
    ImGui::SameLine(); ImGui::Checkbox("Texture", &A.uvSolid);
    ImGui::SameLine(); if (ImGui::Button("Reset view")) { A.texZoom = 1; A.texPan = { 0, 0 }; }
    bool second = A.opt.uvSet == 1 && !g.uv1.empty();
    const std::vector<V2>& uv = second ? g.uv1 : g.uv0;
    u64 tid = second ? mt.role("lightMap") : mt.diffuse();
    ImVec2 sz = ImGui::GetContentRegionAvail(), p0 = ImGui::GetCursorScreenPos();
    if (sz.x < 32 || sz.y < 32) return;
    ImGui::InvisibleButton("uv", sz, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    ImGuiIO& io = ImGui::GetIO();
    if (ImGui::IsItemActive()) { A.texPan.x += io.MouseDelta.x; A.texPan.y += io.MouseDelta.y; }
    if (ImGui::IsItemHovered() && io.MouseWheel != 0) A.texZoom = std::min(40.f, std::max(0.05f, A.texZoom * powf(1.15f, io.MouseWheel)));
    float s = std::min(sz.x, sz.y) * 0.92f * A.texZoom;
    ImVec2 o(p0.x + sz.x / 2 - s / 2 + A.texPan.x, p0.y + sz.y / 2 + s / 2 + A.texPan.y);  // position of uv (0,0)
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(p0, ImVec2(p0.x + sz.x, p0.y + sz.y), true);
    dl->AddRectFilled(p0, ImVec2(p0.x + sz.x, p0.y + sz.y), IM_COL32(24, 25, 28, 255));
    GpuTexture* t = A.uvSolid && A.arc ? gpuTexture(*A.arc, tid) : nullptr;
    if (t) dl->AddImage((ImTextureID)(intptr_t)t->id, ImVec2(o.x, o.y - s), ImVec2(o.x + s, o.y), ImVec2(0, 1), ImVec2(1, 0), IM_COL32(190, 190, 190, 255));
    dl->AddRect(ImVec2(o.x, o.y - s), ImVec2(o.x + s, o.y), IM_COL32(255, 255, 255, 120));
    size_t tris = std::min<size_t>(g.tris.size(), 3 * 40000);
    for (size_t i = 0; i < tris; i += 3) {
        ImVec2 q[3];
        for (int k = 0; k < 3; k++) q[k] = ImVec2(o.x + uv[g.tris[i + k]].x * s, o.y - uv[g.tris[i + k]].y * s);
        dl->AddTriangle(q[0], q[1], q[2], IM_COL32(255, 170, 60, 150), 1.0f);
    }
    dl->PopClipRect();
}

static void textureView() {
    const Asset* as = A.arc ? A.arc->find(A.texSel) : nullptr;
    if (!as) { ImGui::TextDisabled("Pick a texture in the Textures list or in the material panel."); return; }
    GpuTexture* t = gpuTexture(*A.arc, A.texSel);
    TexInfo ti = A.arc->texInfo(A.texSel);
    ImGui::Text("%s   %d x %d   %s%s%s", as->name.c_str(), ti.width, ti.height, ti.format == 18 ? "DXT1" : ti.format == 20 ? "DXT5" : ti.format == 6 ? "ARGB8" : "?", ti.tiled ? ", tiled" : "",
                ti.dim == 3 ? ", cube map (first face)" : "");
    ImGui::SameLine(); ImGui::Checkbox("Alpha", &A.texAlpha);
    ImGui::SameLine(); if (ImGui::Button("Reset view")) { A.texZoom = 1; A.texPan = { 0, 0 }; }
    ImGui::SameLine();
    if (ImGui::Button("Save as...")) {
        std::string p = askSave(L"PNG image\0*.png\0TGA image\0*.tga\0", L"png", safeName(as->name) + ".png");
        if (!p.empty()) try {
            Image im = A.arc->loadTexture(A.texSel);
            Bytes b = p.size() > 4 && !_stricmp(p.c_str() + p.size() - 4, ".tga") ? encodeTGA(im) : encodePNG(im);
            writeFile(p, b.data(), b.size());
            say("Saved " + p);
        } catch (std::exception& e) { say(e.what(), true); }
    }
    ImVec2 sz = ImGui::GetContentRegionAvail(), p0 = ImGui::GetCursorScreenPos();
    if (!t || sz.x < 32 || sz.y < 32) return;
    ImGui::InvisibleButton("tex", sz, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    ImGuiIO& io = ImGui::GetIO();
    if (ImGui::IsItemActive()) { A.texPan.x += io.MouseDelta.x; A.texPan.y += io.MouseDelta.y; }
    if (ImGui::IsItemHovered() && io.MouseWheel != 0) A.texZoom = std::min(60.f, std::max(0.05f, A.texZoom * powf(1.15f, io.MouseWheel)));
    float k = std::min(sz.x / t->w, sz.y / t->h) * 0.95f * A.texZoom, w = t->w * k, h = t->h * k;
    ImVec2 a(p0.x + sz.x / 2 - w / 2 + A.texPan.x, p0.y + sz.y / 2 - h / 2 + A.texPan.y), b(a.x + w, a.y + h);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(p0, ImVec2(p0.x + sz.x, p0.y + sz.y), true);
    float c = 12;
    if (A.texAlpha) for (float y = std::max(a.y, p0.y); y < std::min(b.y, p0.y + sz.y); y += c) for (float x = std::max(a.x, p0.x); x < std::min(b.x, p0.x + sz.x); x += c)
        dl->AddRectFilled(ImVec2(x, y), ImVec2(std::min(x + c, b.x), std::min(y + c, b.y)), (int((x - p0.x) / c) + int((y - p0.y) / c)) & 1 ? IM_COL32(95, 95, 95, 255) : IM_COL32(135, 135, 135, 255));
    if (!A.texAlpha) dl->AddCallback([](const ImDrawList*, const ImDrawCmd*) { glDisable(GL_BLEND); }, nullptr);
    dl->AddImage((ImTextureID)(intptr_t)t->id, a, b, ImVec2(0, 1), ImVec2(1, 0));
    if (!A.texAlpha) dl->AddCallback([](const ImDrawList*, const ImDrawCmd*) { glEnable(GL_BLEND); }, nullptr);
    dl->PopClipRect();
}

static void skeletonPanel() {
    Model& m = A.model;
    int worst = 0;
    for (auto& i : A.issues) worst = std::max(worst, i.level);
    if (A.showSkeleton) { ImGui::SetNextItemOpen(true); A.showSkeleton = false; }
    if (!ImGui::CollapsingHeader(strf("%s (%d)###sk", m.nodeTree ? "Node tree" : "Skeleton", int(m.bones.size())).c_str())) return;
    if (worst == 0) ImGui::TextColored(ImVec4(.55f, .85f, .55f, 1), "Check passed: no problems found");
    else ImGui::TextColored(worst == 2 ? ImVec4(1, .45f, .4f, 1) : ImVec4(1, .8f, .4f, 1), worst == 2 ? "The check found errors" : "The check found something to look at");
    if (!A.issues.empty() && ImGui::TreeNodeEx(strf("Details (%d)###iss", int(A.issues.size())).c_str(), worst ? ImGuiTreeNodeFlags_DefaultOpen : 0)) {
        int shown = 0;
        for (auto& i : A.issues) {
            if (++shown > 60) { ImGui::TextDisabled("and %d more", int(A.issues.size()) - 60); break; }
            ImGui::PushID(&i);
            ImGui::PushStyleColor(ImGuiCol_Text, i.level == 2 ? ImVec4(1, .5f, .45f, 1) : i.level == 1 ? ImVec4(1, .85f, .5f, 1) : ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            if (i.bone >= 0) { if (ImGui::Selectable(i.text.c_str(), i.bone == A.opt.bone)) { A.opt.bone = i.bone; A.opt.bones = true; } } else ImGui::TextWrapped("%s", i.text.c_str());
            ImGui::PopStyleColor();
            ImGui::PopID();
        }
        ImGui::TreePop();
    }
    ImGui::SetNextItemWidth(-1);
    static ImGuiTextFilter find;
    if (ImGui::InputTextWithHint("##bf", "Find a bone", find.InputBuf, IM_ARRAYSIZE(find.InputBuf))) find.Build();
    ImGui::Checkbox("Show", &A.opt.bones); ImGui::SameLine();
    ImGui::Checkbox("Names", &A.boneNames); ImGui::SameLine();
    ImGui::Checkbox("Axes", &A.opt.boneAxes); ImGui::SameLine();
    bool wv = A.opt.mode == VM_WEIGHTS;
    if (ImGui::Checkbox("Weights", &wv)) { A.opt.mode = wv ? VM_WEIGHTS : VM_MATERIAL; if (wv) A.opt.bones = true; }
    helpTip("Colour the model by the selected bone's influence");
    int b = A.opt.bone;
    if (b >= 0 && b < int(m.bones.size())) {
        const Bone& k = m.bones[b];
        int kids = 0;
        for (auto& q : m.bones) kids += q.parent == b;
        ImGui::SeparatorText(k.name.c_str());
        ImGui::TextDisabled("Parent: %s   Children: %d", k.parent < 0 ? "none" : m.bones[k.parent].name.c_str(), kids);
        ImGui::TextDisabled("Position: %.3f  %.3f  %.3f", k.world.m[0][3], k.world.m[1][3], k.world.m[2][3]);
        ImGui::TextDisabled("Moves %d vertices directly", size_t(b) < A.boneVerts.size() ? A.boneVerts[b] : 0);
        if (size_t(b) < A.boneRot.size()) {
            ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 4);
            if (ImGui::SliderFloat3("Rotate", &A.boneRot[b].x, -180, 180, "%.0f")) A.opt.bones = true;
            helpTip("Bend the selected bone to see whether the right parts follow. Exports always use the original pose.");
        }
        if (ImGui::Checkbox("Swing", &A.swing) && A.swing) A.opt.bones = true;
        helpTip("Keep swinging the selected bone");
        ImGui::SameLine();
        if (ImGui::Button("Reset pose")) resetPose();
    }
    ImGui::BeginChild("bones", ImVec2(0, ImGui::GetFrameHeightWithSpacing() * 12), ImGuiChildFlags_Borders);
    std::function<void(int)> node = [&](int i) {
        bool leaf = true;
        for (auto& q : m.bones) if (q.parent == i) { leaf = false; break; }
        bool idle = size_t(i) < A.boneVerts.size() && !A.boneVerts[i];
        if (idle) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        bool open = ImGui::TreeNodeEx((void*)(intptr_t)i, ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_OpenOnArrow | (leaf ? ImGuiTreeNodeFlags_Leaf : 0) | (i == A.opt.bone ? ImGuiTreeNodeFlags_Selected : 0), "%s", m.bones[i].name.c_str());
        if (idle) ImGui::PopStyleColor();
        if (ImGui::IsItemClicked()) { A.opt.bone = i; A.opt.bones = true; }
        if (open) { for (int k = i + 1; k < int(m.bones.size()); k++) if (m.bones[k].parent == i) node(k); ImGui::TreePop(); }
    };
    if (find.IsActive()) {
        for (int i = 0; i < int(m.bones.size()); i++) if (find.PassFilter(m.bones[i].name.c_str())) { ImGui::PushID(i); if (ImGui::Selectable(m.bones[i].name.c_str(), i == A.opt.bone)) { A.opt.bone = i; A.opt.bones = true; } ImGui::PopID(); }
    } else for (int i = 0; i < int(m.bones.size()); i++) if (m.bones[i].parent < 0) node(i);
    ImGui::EndChild();
}

static void clipPanel() {
    int good = 0;
    for (auto& c : A.clips) good += c.fit > 0;
    if (A.clips.empty()) return;
    if (A.showClips) { ImGui::SetNextItemOpen(true); A.showClips = false; }
    if (!ImGui::CollapsingHeader(strf("Animations (%d)###an", good).c_str(), good ? ImGuiTreeNodeFlags_DefaultOpen : 0)) return;
    static ImGuiTextFilter find;
    ImGui::SetNextItemWidth(-1);
    if (ImGui::InputTextWithHint("##af", "Find an animation", find.InputBuf, IM_ARRAYSIZE(find.InputBuf))) find.Build();
    std::vector<const ClipRef*> rows;
    for (auto& c : A.clips) if ((c.fit > 0 || A.anyClip) && find.PassFilter(c.name.c_str())) rows.push_back(&c);
    ImGui::BeginChild("clips", ImVec2(0, ImGui::GetTextLineHeightWithSpacing() * std::min<size_t>(12, rows.size() + 1)), ImGuiChildFlags_Borders);
    u64 want = 0;
    if (rows.empty()) ImGui::TextDisabled("No animation matches.");
    if (ImGui::IsWindowFocused() && A.hasClip) {
        int d = ImGui::IsKeyPressed(ImGuiKey_DownArrow) - ImGui::IsKeyPressed(ImGuiKey_UpArrow);
        if (d) for (int k = 0; k < int(rows.size()); k++) if (rows[k]->id == A.clip.id) { if (k + d >= 0 && k + d < int(rows.size())) { want = rows[k + d]->id; ImGui::SetScrollY((k + d + 0.5f) * ImGui::GetTextLineHeightWithSpacing() - ImGui::GetWindowHeight() / 2); } break; }
    }
    ImGuiListClipper cl;
    cl.Begin(int(rows.size()), ImGui::GetTextLineHeightWithSpacing());
    while (cl.Step()) for (int k = cl.DisplayStart; k < cl.DisplayEnd; k++) {
        const ClipRef& c = *rows[k];
        ImGui::PushID(k);
        if (!c.fit) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        if (ImGui::Selectable(c.name.c_str(), A.hasClip && A.clip.id == c.id)) want = c.id;
        if (!c.fit) ImGui::PopStyleColor();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s\n%g frames, %.2f seconds\n%s", c.name.c_str(), c.frames, c.frames / 30, c.fit == 2 ? "The game uses it for this character" : c.fit ? "Made for this skeleton" : "Same number of bones, but probably made for something else");
        ImGui::PopID();
    }
    ImGui::EndChild();
    if (good < int(A.clips.size())) { ImGui::Checkbox("Others with this many bones", &A.anyClip); }
    if (want) playClip(want);
}
static void actorPanel() {
    auto& C = A.cine;
    ImGui::TextWrapped("%s", C.c.name.c_str());
    ImGui::TextDisabled("%.1f seconds, %d shots, %d actors", C.c.length, int(C.c.shots.size()), int(C.c.actors.size()));
    ImGui::SeparatorText(strf("In shot %d", C.shot + 1).c_str());
    ImGui::BeginChild("act", ImVec2(0, -ImGui::GetFrameHeightWithSpacing() * 2.4f), ImGuiChildFlags_Borders);
    u64 open = 0;
    if (!C.c.shots.empty()) for (auto& a : C.c.shots[C.shot].actor) {
        const int m = C.modelOf[a.first];
        ImGui::PushID(a.first);
        bool v = !C.hide[a.first];
        if (ImGui::Checkbox("##v", &v)) C.hide[a.first] = !v;
        ImGui::SameLine();
        if (ImGui::Selectable(m < 0 ? "(missing model)" : C.models[m].name.c_str()) && m >= 0) open = C.c.actors[a.first];
        helpTip("Click to open this model on its own");
        ImGui::PopID();
    }
    ImGui::EndChild();
    ImGui::TextWrapped("The game's scenes have no sound here. Export works on models, not on scenes.");
    if (open) selectModel(open);
}
static void rightPanel() {
    if (!A.hasModel) return;
    if (A.isCine) { actorPanel(); return; }
    Model& m = A.model;
    ImGui::TextWrapped("%s", m.name.c_str());
    ImGui::TextDisabled("%d meshes, %d materials, %d bones", int(m.meshes.size()), int(m.materials.size()), int(m.bones.size()));
    ImGui::TextDisabled("%d triangles, %d vertices", int(m.triCount()), int(m.vertCount()));
    if (ImGui::Button("Export...", ImVec2(-1, ImGui::GetFrameHeight() * 1.3f))) A.openExport = true;
    if (ImGui::CollapsingHeader("Meshes", ImGuiTreeNodeFlags_DefaultOpen)) {
        if (ImGui::SmallButton("Show all")) std::fill(A.hidden.begin(), A.hidden.end(), 0);
        ImGui::SameLine();
        if (ImGui::SmallButton("Hide all")) std::fill(A.hidden.begin(), A.hidden.end(), 1);
        ImGui::BeginChild("meshes", ImVec2(0, ImGui::GetFrameHeightWithSpacing() * std::min<size_t>(9, m.meshes.size() + 1)), ImGuiChildFlags_Borders);
        A.opt.highlight = -1;
        ImGuiListClipper cl;
        cl.Begin(int(m.meshes.size()), ImGui::GetFrameHeightWithSpacing());
        while (cl.Step()) for (int i = cl.DisplayStart; i < cl.DisplayEnd; i++) {
            ImGui::PushID(i);
            bool v = !A.hidden[i];
            if (ImGui::Checkbox("##v", &v)) A.hidden[i] = !v;
            ImGui::SameLine();
            if (ImGui::Selectable(m.meshes[i].name.c_str(), i == A.selMesh)) A.selMesh = A.uvMesh = i;
            if (ImGui::IsItemHovered()) {
                A.opt.highlight = i;
                const Geometry& g = *m.meshes[i].geo;
                ImGui::SetTooltip("%s\n%d triangles, %d vertices\n%s%s%s%s%s", m.meshes[i].name.c_str(), int(g.tris.size() / 3), int(g.pos.size()), "normals", g.tan.empty() ? "" : ", tangents",
                                  g.uv1.empty() ? ", 1 UV set" : ", 2 UV sets", g.col.empty() ? "" : ", vertex colours", g.skin.empty() ? "" : ", skinned");
            }
            ImGui::PopID();
        }
        ImGui::EndChild();
    }
    if (ImGui::CollapsingHeader("Materials", ImGuiTreeNodeFlags_DefaultOpen)) {
        int only = A.selMesh >= 0 ? m.meshes[A.selMesh].material : -1;
        if (only >= 0) { ImGui::TextDisabled("Of the selected mesh"); ImGui::SameLine(); if (ImGui::SmallButton("Show all##mat")) A.selMesh = -1; }
        float th = ImGui::GetFontSize() * 4;
        for (int i = 0; i < int(m.materials.size()); i++) {
            if (only >= 0 && i != only) continue;
            const Material& mt = m.materials[i];
            ImGui::PushID(i);
            if (ImGui::TreeNodeEx(mt.name.c_str(), m.materials.size() == 1 || only >= 0 ? ImGuiTreeNodeFlags_DefaultOpen : 0)) {
                for (auto& t : mt.tex) {
                    GpuTexture* g = gpuTexture(*A.arc, t.second);
                    ImGui::PushID(t.first.c_str());
                    if (g && ImGui::ImageButton("##i", (ImTextureID)(intptr_t)g->id, ImVec2(th, th), ImVec2(0, 1), ImVec2(1, 0))) { A.texSel = t.second; A.tab = 2; A.focusTab = true; A.texZoom = 1; A.texPan = { 0, 0 }; }
                    ImGui::SameLine();
                    ImGui::BeginGroup();
                    ImGui::Text("%s", t.first.c_str());
                    ImGui::TextDisabled("%s", A.arc->find(t.second)->name.c_str());
                    if (g) ImGui::TextDisabled("%d x %d", g->w, g->h);
                    ImGui::EndGroup();
                    ImGui::PopID();
                }
                for (auto& p : mt.params) {
                    std::string v;
                    for (float f : p.second) v += strf("%g  ", f);
                    ImGui::TextDisabled("%s: %s", p.first.c_str(), v.c_str());
                }
                ImGui::TreePop();
            }
            ImGui::PopID();
        }
    }
    clipPanel();
    if (!m.bones.empty()) skeletonPanel();
}

static void codeWindow() {
    if (!A.showCode || !A.hasModel || A.model.materials.empty()) return;
    float fs = ImGui::GetFontSize();
    ImGui::SetNextWindowSize(ImVec2(fs * 56, fs * 38), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
    if (ImGui::Begin("Shader code", &A.showCode)) {
        auto& mats = A.model.materials;
        A.codeMat = std::min(std::max(A.codeMat, 0), int(mats.size()) - 1);
        ImGui::SetNextItemWidth(fs * 20);
        if (ImGui::BeginCombo("Material", mats[A.codeMat].name.c_str())) {
            for (int i = 0; i < int(mats.size()); i++) { ImGui::PushID(i); if (ImGui::Selectable(mats[i].name.c_str(), i == A.codeMat)) A.codeMat = i; ImGui::PopID(); }
            ImGui::EndCombo();
        }
        const Material& mt = mats[A.codeMat];
        if (A.codeFor != mt.id) {
            A.codeFor = mt.id; A.codeFile = 1;
            try { A.code = decompileMaterial(*A.arc, mt); } catch (std::exception& e) { A.code = { { ".txt", e.what(), false } }; }
        }
        A.codeFile = std::min(A.codeFile, int(A.code.size()) - 1);
        for (int i = 0; i < int(A.code.size()); i++) {
            const std::string& x = A.code[i].suffix;
            std::string label = x == ".txt" ? "Summary" : x == ".vert" ? "Vertex shader" : x == ".frag" ? "Pixel shader" : (A.code[i].pixel ? "Pixel" : "Vertex") + std::string(" shader,") + x.substr(5, x.find('.') - 5).insert(0, " pass ");
            if (i) ImGui::SameLine();
            if (ImGui::RadioButton(label.c_str(), A.codeFile == i)) A.codeFile = i;
        }
        ShaderFile& f = A.code[A.codeFile];
        if (ImGui::Button("Copy")) ImGui::SetClipboardText(f.text.c_str());
        ImGui::SameLine();
        if (ImGui::Button("Save all of this model's shaders...")) {
            std::string d = askFolder(L"Save shaders to");
            if (!d.empty()) try {
                std::set<std::string> used;
                for (auto& q : mats) { std::string n = safeName(q.name); while (!used.insert(n).second) n += "_"; for (auto& c : decompileMaterial(*A.arc, q)) writeFile(d + "/" + n + c.suffix, c.text.data(), c.text.size()); }
                say(strf("Shaders of %d materials saved to ", int(mats.size())) + d);
            } catch (std::exception& e) { say(e.what(), true); }
        }
        ImGui::InputTextMultiline("##code", &f.text[0], f.text.size() + 1, ImVec2(-1, -1), ImGuiInputTextFlags_ReadOnly);
    }
    ImGui::End();
}

static void exportDialog() {
    if (A.openExport) { ImGui::OpenPopup("Export"); A.openExport = false; }
    ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 32, 0));
    ImVec2 c = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(c, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal("Export", nullptr, ImGuiWindowFlags_NoResize)) return;
    int ticked = 0;
    for (auto& r : A.models) ticked += r.ticked;
    ImGui::SeparatorText("Format");
    for (int i = 0; i < EXPORT_FORMAT_COUNT; i++) ImGui::RadioButton(EXPORT_FORMATS[i].label, &A.fmt, i);
    ImGui::SeparatorText("What");
    if (A.isCine && A.scope == 0) A.scope = 2;
    ImGui::BeginDisabled(!A.hasModel || A.isCine); ImGui::RadioButton(A.isLevel ? "The whole level" : ("Current model: " + A.model.name).c_str(), &A.scope, 0); ImGui::EndDisabled();
    ImGui::BeginDisabled(!ticked); ImGui::RadioButton(strf("Ticked models (%d)", ticked).c_str(), &A.scope, 1); ImGui::EndDisabled();
    ImGui::RadioButton(strf("All models in this archive (%d)", int(A.models.size())).c_str(), &A.scope, 2);
    if (A.scope == 1 && !ticked) A.scope = A.isCine ? 2 : 0;
    ImGui::SeparatorText("Options");
    ImGui::Checkbox("Textures", &A.ex.textures); ImGui::SameLine();
    ImGui::Checkbox("Skeleton and weights", &A.ex.skeleton); ImGui::SameLine();
    ImGui::Checkbox("Vertex colours", &A.ex.vertexColors); helpTip("Vertex colours hold the level's baked lighting. Not stored in SMD or PMX.");
    ImGui::BeginDisabled(strcmp(EXPORT_FORMATS[A.fmt].key, "brres") != 0);
    ImGui::Checkbox("Decompiled shaders (BRRES)", &A.ex.shaders);
    ImGui::EndDisabled();
    helpTip("Builds the Wii materials from the game's shaders (light map, bright map, vertex colours, blending) and saves the decompiled shader code in a \"shaders\" folder next to the .brres.");
    {
        int good = 0;
        for (auto& c : A.clips) good += c.fit > 0;
        const bool one = A.scope == 0 && A.hasClip, can = formatHasAnimation(EXPORT_FORMATS[A.fmt].key) && A.ex.skeleton && !(A.scope == 0 && (A.isLevel || A.clips.empty()));
        if (A.ex.clips == 1 && !one) A.ex.clips = 0;
        ImGui::SeparatorText("Animations");
        ImGui::BeginDisabled(!can);
        ImGui::RadioButton("None", &A.ex.clips, 0); ImGui::SameLine();
        ImGui::RadioButton(A.scope == 0 && good ? strf("All (%d)", good).c_str() : "All", &A.ex.clips, 2); helpTip("FBX and glTF keep all of them in one file. DAE and SMD get one file per animation."); ImGui::SameLine();
        ImGui::Checkbox("Root motion", &A.ex.rootMotion); helpTip("Keep the movement through space. Off: every animation plays in place.");
        ImGui::BeginDisabled(!one); ImGui::RadioButton(one ? strf("Playing now: %s", A.clip.name.c_str()).c_str() : "The one playing now", &A.ex.clips, 1); ImGui::EndDisabled();
        ImGui::EndDisabled();
        if (!formatHasAnimation(EXPORT_FORMATS[A.fmt].key)) ImGui::TextDisabled("BRRES and PMX files hold no animations.");
    }
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8);
    ImGui::InputFloat("Scale", &A.ex.scale, 0, 0, "%.4f");
    if (!(A.ex.scale > 1e-6f)) A.ex.scale = 1;
    if (A.scope == 0 && A.isLevel) ImGui::TextWrapped("A whole level can be several hundred megabytes in text formats such as DAE and SMD.");
    ImGui::Separator();
    ImGui::BeginDisabled(!A.arc || J.running != 0);
    if (ImGui::Button("Choose folder and export", ImVec2(ImGui::GetFontSize() * 16, 0))) {
        std::string d = askFolder(L"Export to");
        if (!d.empty()) {
            J.items.clear();
            if (A.scope == 0 && A.hasModel) J.items.push_back({ A.isLevel ? 0 : A.current, A.model.name });
            else for (auto& r : A.models) if (A.scope == 2 || r.ticked) J.items.push_back({ r.id, r.name });
            startJob(d, false);
            ImGui::CloseCurrentPopup();
        }
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(ImGui::GetFontSize() * 7, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

static void statusBar() {
    if (J.running == 2) {
        J.running = 0;
        int n = int(J.done), f = int(J.failed);
        say(J.cancel ? strf("Export stopped after %d of %d.", n, int(J.items.size())) : f ? strf("%d saved, %d failed. First problem: ", n - f, f) + J.firstError : strf("%d saved to ", n) + J.dir, f > 0);
    }
    if (J.running) {
        EnterCriticalSection(&J.cs);
        std::string note = J.note;
        LeaveCriticalSection(&J.cs);
        ImGui::ProgressBar(J.items.empty() ? 0 : float(J.done) / J.items.size(), ImVec2(ImGui::GetFontSize() * 16, 0), strf("%d / %d", int(J.done), int(J.items.size())).c_str());
        ImGui::SameLine();
        if (ImGui::Button("Stop")) J.cancel = 1;
        ImGui::SameLine();
        ImGui::TextUnformatted(note.c_str());
    } else {
        ImGui::AlignTextToFramePadding();
        if (A.error) ImGui::TextColored(ImVec4(1, .5f, .4f, 1), "%s", A.status.c_str()); else ImGui::TextUnformatted(A.status.c_str());
    }
}

static void ui() {
    ImGuiIO& io = ImGui::GetIO();
    bool about = false;
    if (ImGui::BeginMainMenuBar()) {
        if (ImGui::BeginMenu("File")) {
            if (ImGui::MenuItem("Open .ho file...", "Ctrl+O")) { auto p = askOpen(); if (!p.empty()) openPath(p); }
            if (ImGui::MenuItem("Open folder...", "Ctrl+Shift+O")) { auto p = askFolder(L"Folder with .ho files"); if (!p.empty()) openPath(p); }
            ImGui::Separator();
            if (ImGui::MenuItem("Export...", "Ctrl+E", false, A.arc != nullptr)) A.openExport = true;
            if (ImGui::MenuItem("Save view as PNG...", nullptr, false, A.hasModel)) {
                auto p = askSave(L"PNG image\0*.png\0", L"png", safeName(A.model.name) + "_view.png");
                if (!p.empty()) try { saveView(p); say("Saved " + p); } catch (std::exception& e) { say(e.what(), true); }
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Exit")) PostQuitMessage(0);
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("View")) {
            for (int i = 0; i < VM_COUNT; i++) if (ImGui::MenuItem(VIEW_MODE_NAMES[i], strf("%d", (i + 1) % 10).c_str(), A.opt.mode == i)) A.opt.mode = i;
            ImGui::Separator();
            if (ImGui::MenuItem("Frame model", "F")) frameModel();
            if (ImGui::MenuItem("Check skeleton", nullptr, false, !A.model.bones.empty())) { A.opt.bones = true; A.showSkeleton = true; A.tab = 0; A.focusTab = true; }
            if (ImGui::MenuItem("Shader code...", nullptr, false, A.hasModel)) A.showCode = true;
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Help")) { if (ImGui::MenuItem("About")) about = true; ImGui::EndMenu(); }
        ImGui::EndMainMenuBar();
    }
    if (about) ImGui::OpenPopup("About");
    if (ImGui::BeginPopup("About")) {
        ImGui::Text("Ratatouille Model Viewer 1.4");
        ImGui::Text("Reads the Xbox 360 version's .ho archives (Heavy Iron Studios, 2007).");
        ImGui::TextDisabled("Uses Dear ImGui and stb_image_write.");
        ImGui::EndPopup();
    }
    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_O, false)) { auto p = io.KeyShift ? askFolder(L"Folder with .ho files") : askOpen(); if (!p.empty()) openPath(p); }
    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_E, false) && A.arc) A.openExport = true;
    if (!io.WantTextInput && !io.KeyCtrl) {
        if (ImGui::IsKeyPressed(ImGuiKey_F, false)) frameModel();
        if ((A.hasClip || A.isCine) && !ImGui::IsAnyItemActive()) {
            if (ImGui::IsKeyPressed(ImGuiKey_Space, false)) A.playing = !A.playing;
            int d = ImGui::IsKeyPressed(ImGuiKey_Period) - ImGui::IsKeyPressed(ImGuiKey_Comma);
            if (d) { A.playing = false; A.frame = roundf(A.frame) + d; }
        }
        for (int i = 0; i < VM_COUNT; i++) if (ImGui::IsKeyPressed(i == 9 ? ImGuiKey_0 : ImGuiKey(ImGuiKey_1 + i), false)) A.opt.mode = i;
    }
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos); ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::Begin("root", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
    float foot = ImGui::GetFrameHeightWithSpacing(), fs = ImGui::GetFontSize();
    ImGui::BeginChild("L", ImVec2(fs * 20, -foot), ImGuiChildFlags_ResizeX); leftPanel(); ImGui::EndChild();
    ImGui::SameLine();
    float rw = std::min(fs * 21, ImGui::GetContentRegionAvail().x * 0.4f);
    ImGui::BeginChild("C", ImVec2(-rw - ImGui::GetStyle().ItemSpacing.x, -foot), 0, ImGuiWindowFlags_NoScrollWithMouse);
    if (ImGui::BeginTabBar("tabs")) {
        const char* names[3] = { "3D view", "UV map", "Texture" };
        for (int i = 0; i < 3; i++) if (ImGui::BeginTabItem(names[i], nullptr, A.focusTab && A.tab == i ? ImGuiTabItemFlags_SetSelected : 0)) {
            if (!A.focusTab) A.tab = i;
            i == 0 ? viewport() : i == 1 ? uvView() : textureView();
            ImGui::EndTabItem();
        }
        A.focusTab = false;
        ImGui::EndTabBar();
    }
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("R", ImVec2(0, -foot)); rightPanel(); ImGui::EndChild();
    statusBar();
    ImGui::End();
    exportDialog();
    codeWindow();
}

static void style(float dpi) {
    ImGui::StyleColorsDark();
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding = 0; s.ChildRounding = 3; s.FrameRounding = 3; s.PopupRounding = 4; s.GrabRounding = 3; s.TabRounding = 3; s.ScrollbarSize = 13;
    s.WindowBorderSize = 0; s.FramePadding = ImVec2(8, 4); s.ItemSpacing = ImVec2(8, 5);
    auto c = [&](int i, int r, int g, int b, float a = 1) { s.Colors[i] = ImVec4(r / 255.f, g / 255.f, b / 255.f, a); };
    c(ImGuiCol_WindowBg, 33, 34, 38); c(ImGuiCol_ChildBg, 33, 34, 38); c(ImGuiCol_PopupBg, 41, 42, 47); c(ImGuiCol_MenuBarBg, 27, 28, 31); c(ImGuiCol_Border, 62, 64, 71);
    c(ImGuiCol_FrameBg, 50, 52, 58); c(ImGuiCol_FrameBgHovered, 64, 66, 74); c(ImGuiCol_FrameBgActive, 74, 76, 85);
    c(ImGuiCol_Button, 62, 65, 73); c(ImGuiCol_ButtonHovered, 84, 88, 99); c(ImGuiCol_ButtonActive, 196, 104, 44);
    c(ImGuiCol_Header, 146, 80, 38, .75f); c(ImGuiCol_HeaderHovered, 168, 94, 46, .75f); c(ImGuiCol_HeaderActive, 196, 104, 44);
    c(ImGuiCol_CheckMark, 240, 146, 70); c(ImGuiCol_SliderGrab, 220, 124, 56); c(ImGuiCol_SliderGrabActive, 240, 146, 70); c(ImGuiCol_PlotHistogram, 214, 118, 52);
    c(ImGuiCol_Tab, 44, 46, 51); c(ImGuiCol_TabHovered, 168, 94, 46); c(ImGuiCol_TabSelected, 128, 72, 38); c(ImGuiCol_TabSelectedOverline, 240, 146, 70);
    c(ImGuiCol_TitleBgActive, 60, 42, 30); c(ImGuiCol_Text, 232, 232, 235); c(ImGuiCol_TextDisabled, 158, 160, 168);
    s.ScaleAllSizes(dpi);
}

static LRESULT WINAPI wndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (ImGui_ImplWin32_WndProcHandler(h, m, w, l)) return 1;
    switch (m) {
    case WM_SIZE: if (w != SIZE_MINIMIZED) { g_w = LOWORD(l); g_h = HIWORD(l); } return 0;
    case WM_SYSCOMMAND: if ((w & 0xFFF0) == SC_KEYMENU) return 0; break;
    case WM_DROPFILES: {
        HDROP d = (HDROP)w;
        wchar_t b[4096];
        for (UINT i = 0, n = DragQueryFileW(d, 0xFFFFFFFF, nullptr, 0); i < n; i++) if (DragQueryFileW(d, i, b, 4096)) g_dropped.push_back(narrow(b));
        DragFinish(d);
        return 0;
    }
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
static bool createGL(std::string& err) {
    PIXELFORMATDESCRIPTOR p{};
    p.nSize = sizeof p; p.nVersion = 1; p.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER; p.iPixelType = PFD_TYPE_RGBA; p.cColorBits = 32;
    g_dc = GetDC(g_hwnd);
    int f = ChoosePixelFormat(g_dc, &p);
    if (!f || !SetPixelFormat(g_dc, f, &p)) { err = "No suitable pixel format"; return false; }
    HGLRC t = wglCreateContext(g_dc);
    if (!t || !wglMakeCurrent(g_dc, t)) { err = "OpenGL could not be started. Please update the graphics driver."; return false; }
    typedef HGLRC(WINAPI * CCA)(HDC, HGLRC, const int*);
    CCA cca = (CCA)(void*)wglGetProcAddress("wglCreateContextAttribsARB");
    if (cca) {
        const int at[] = { 0x2091, 3, 0x2092, 3, 0x9126, 1, 0 };
        if (HGLRC c = cca(g_dc, nullptr, at)) { wglMakeCurrent(g_dc, c); wglDeleteContext(t); }
    }
    typedef BOOL(WINAPI * SI)(int);
    if (SI si = (SI)(void*)wglGetProcAddress("wglSwapIntervalEXT")) si(1);
    return renderInit(err);
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE, LPSTR, int show) {
    int argc = 0;
    LPWSTR* av = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::string> args;
    for (int i = 1; i < argc; i++) args.push_back(narrow(av[i]));
    LocalFree(av);
    std::string selName;
    int shotFrames = 0;
    std::string shot;
    if (!args.empty() && !args[0].compare(0, 2, "--") && args[0] != "--view") {
        HANDLE so = GetStdHandle(STD_OUTPUT_HANDLE);
        if ((!so || so == INVALID_HANDLE_VALUE || GetFileType(so) == FILE_TYPE_UNKNOWN) && AttachConsole(ATTACH_PARENT_PROCESS)) freopen("CONOUT$", "w", stdout);
        int r = runCli(args);
        fflush(stdout);
        return r;
    }
    InitializeCriticalSection(&J.cs);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ImGui_ImplWin32_EnableDpiAwareness();
    WNDCLASSEXW wc{ sizeof wc, CS_OWNDC, wndProc, 0, 0, inst, LoadIconW(inst, MAKEINTRESOURCEW(1)), LoadCursor(nullptr, IDC_ARROW), nullptr, nullptr, L"RatatouilleViewer", nullptr };
    RegisterClassExW(&wc);
    RECT wa;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    float dpi = ImGui_ImplWin32_GetDpiScaleForMonitor(MonitorFromPoint(POINT{ 0, 0 }, MONITOR_DEFAULTTOPRIMARY));
    int W = std::min<int>(int(1440 * dpi), wa.right - wa.left), H = std::min<int>(int(860 * dpi), wa.bottom - wa.top);
    g_hwnd = CreateWindowExW(WS_EX_ACCEPTFILES, wc.lpszClassName, L"Ratatouille Model Viewer", WS_OVERLAPPEDWINDOW, (wa.right + wa.left - W) / 2, (wa.top + wa.bottom - H) / 2, W, H, nullptr, nullptr, inst, nullptr);
    std::string err;
    if (!createGL(err)) { MessageBoxW(g_hwnd, widen(err).c_str(), L"Ratatouille Model Viewer", MB_ICONERROR); return 1; }
    ShowWindow(g_hwnd, show);
    UpdateWindow(g_hwnd);
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    style(dpi);
    wchar_t win[MAX_PATH] = L"";
    GetWindowsDirectoryW(win, MAX_PATH);
    std::string font = narrow(win) + "\\Fonts\\segoeui.ttf";
    if (!fileExists(font) || !io.Fonts->AddFontFromFileTTF(font.c_str(), 17 * dpi)) { ImFontConfig fc; fc.SizePixels = 14 * dpi; io.Fonts->AddFontDefault(&fc); }
    ImGui_ImplWin32_InitForOpenGL(g_hwnd);
    ImGui_ImplOpenGL3_Init("#version 330 core");

    // RatatouilleViewer [--view] file.ho [model name] [mode 1-9] [tab 0-2] [flags: w n t b] [screenshot.png]
    size_t k = !args.empty() && args[0] == "--view" ? 1 : 0;
    if (args.size() > k) openPath(args[k]);
    if (k && args.size() > k + 1 && A.arc) {
        if (args[k + 1] == "@sweep") {              // test: draw every model with the game shaders and report problems
            std::string log;
            A.opt.mode = VM_GAME;
            for (auto& m : A.models) {
                selectModel(m.id);
                renderScene(*A.arc, A.model, A.hidden, A.cam, A.opt, 64, 64);
                log += strf("%d %d %s %s", renderStats.gameMeshes, renderStats.fallback, m.name.c_str(), renderStats.fallback || !renderStats.note.empty() ? renderStats.note.c_str() : "");
                if (GLenum e = glGetError()) log += strf(" GL error %x", e);
                log += "\n";
            }
            writeFile(args.size() > k + 2 ? args[k + 2] : "sweep.txt", log.data(), log.size());
            return 0;
        }
        // name@clip@frame opens a model with a paused clip, @cine@name@frame a scene
        std::string an, fr;
        { std::string& q = args[k + 1]; size_t i = q.find('@', 1); if (i != std::string::npos) { an = q.substr(i + 1); q.resize(i); size_t j = an.find('@'); if (j != std::string::npos) { fr = an.substr(j + 1); an.resize(j); } } }
        if (args[k + 1] == "@cine") { for (auto* c : A.cines) if (c->name == an) { openCinematic(c->id); break; } A.playing = false; A.frame = float(atof(fr.c_str())); }
        else if (args[k + 1] == "@level") selectLevel(); else for (auto& m : A.models) if (m.name == args[k + 1]) { selectModel(m.id); break; }
        if (!A.isCine && !an.empty()) { for (auto& c : A.clips) if (c.name == an) { playClip(c.id); break; } A.playing = false; A.frame = float(atof(fr.c_str())); }
        if (args.size() > k + 2) A.opt.mode = std::min(VM_COUNT - 1, std::max(0, atoi(args[k + 2].c_str()) - 1));
        if (args.size() > k + 3) { A.tab = atoi(args[k + 3].c_str()); A.focusTab = true; if (A.tab == 2 && A.hasModel && !A.model.materials.empty()) A.texSel = A.model.materials[0].diffuse(); }
        if (args.size() > k + 4) for (char c : args[k + 4]) { if (c == 'w') A.opt.wire = true; if (c == 'n') A.opt.normals = true; if (c == 't') A.opt.tangents = true; if (c == 'b') A.opt.bones = true; if (c == 'l') A.opt.baked = true; if (c == 'x') A.openExport = true; if (c == 's') { A.showSkeleton = true; A.boneNames = true; } if (c == 'c') A.showCode = true; if (c == '>') A.playing = true; if (c == 'r') A.rootMotion = true; if (c == 'p' && A.model.bones.size() > 8) { for (size_t q = 0; q < A.boneRot.size(); q += 7) A.boneRot[q].z = 25; } }
        if (args.size() > k + 5) { shot = args[k + 5]; shotFrames = 8; }
        if (args.size() > k + 6) A.cam.yaw = float(atof(args[k + 6].c_str()));
    }
    bool run = true;
    while (run) {
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); if (m.message == WM_QUIT) run = false; }
        if (!run) break;
        if (IsIconic(g_hwnd)) { Sleep(30); continue; }
        for (auto& p : g_dropped) { openPath(p); break; }
        g_dropped.clear();
        ImGui_ImplOpenGL3_NewFrame(); ImGui_ImplWin32_NewFrame(); ImGui::NewFrame();
        ui();
        ImGui::Render();
        glViewport(0, 0, g_w, g_h);
        glClearColor(0.1f, 0.1f, 0.11f, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        if (shotFrames && !--shotFrames) {
            Image im;
            im.w = g_w; im.h = g_h; im.rgba.resize(size_t(g_w) * g_h * 4);
            Bytes t(im.rgba.size());
            glReadBuffer(GL_BACK); glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glReadPixels(0, 0, g_w, g_h, GL_RGBA, GL_UNSIGNED_BYTE, t.data());
            for (int y = 0; y < g_h; y++) memcpy(&im.rgba[size_t(y) * g_w * 4], &t[size_t(g_h - 1 - y) * g_w * 4], g_w * 4);
            Bytes b = encodePNG(im);
            try { writeFile(shot, b.data(), b.size()); } catch (std::exception&) {}
            break;
        }
        SwapBuffers(g_dc);
        // no need to burn a CPU core when nobody is touching the window
        if (!J.running && !io.WantTextInput && GetForegroundWindow() != g_hwnd) Sleep(40);
    }
    J.cancel = 1;
    for (int i = 0; i < 200 && J.running == 1; i++) Sleep(25);
    ImGui_ImplOpenGL3_Shutdown(); ImGui_ImplWin32_Shutdown(); ImGui::DestroyContext();
    CoUninitialize();
    return 0;
}
