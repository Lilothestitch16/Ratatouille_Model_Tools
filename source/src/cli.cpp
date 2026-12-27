// Command-line mode, also used for automated testing.
#include "core.h"
#include <cstdlib>

int runCli(const std::vector<std::string>& a) {
    auto usage = [] {
        printf("Usage:\n  RatatouilleViewer --list <file.ho>\n  RatatouilleViewer --export <format> <file.ho> <out folder> [--model <name>] [--level]\n"
               "                    [--scale n] [--no-textures] [--no-skeleton] [--vertex-colors] [--no-shaders]\n                    [--clip <animation name>|all] [--root-motion]   (fbx, gltf, glb, dae, smd)\n  RatatouilleViewer --textures <file.ho> <out folder>\n"
               "  RatatouilleViewer --shaders <file.ho> <out folder> [--model <name>]\n  RatatouilleViewer --check-skeleton <file.ho>\n  RatatouilleViewer --bones <file.ho> [--model <name>]\n  RatatouilleViewer --animations <file.ho> [--model <name>]\nFormats:");
        for (int i = 0; i < EXPORT_FORMAT_COUNT; i++) printf(" %s", EXPORT_FORMATS[i].key);
        printf("\nWithout --model every model is exported.  --model matches the exact name, or part of it with a trailing *.\n");
        return 2;
    };
    try {
        if (a.size() >= 2 && a[0] == "--list") {
            Archive ar(a[1]);
            for (auto* m : ar.byType(T_MODEL)) {
                Model x = ar.loadModel(m->id);
                printf("%-56s meshes %4d  tris %7d  verts %7d  bones %3d  materials %3d%s\n", m->name.c_str(), int(x.meshes.size()), int(x.triCount()),
                       int(x.vertCount()), int(x.bones.size()), int(x.materials.size()), x.missing ? "  INCOMPLETE" : "");
            }
            return 0;
        }
        if (a.size() >= 3 && a[0] == "--textures") {
            Archive ar(a[1]);
            makeDirs(a[2]);
            std::set<std::string> used;
            int n = 0;
            for (auto* t : ar.byType(T_TEXTURE)) {
                std::string s = safeName(t->name);
                while (!used.insert(s).second) s += "_";
                Bytes b = encodePNG(ar.loadTexture(t->id));
                writeFile(a[2] + "/" + s + ".png", b.data(), b.size());
                n++;
            }
            printf("%d textures\n", n);
            return 0;
        }
        if (a.size() >= 3 && a[0] == "--shaders") {
            Archive ar(a[1]);
            std::string want = a.size() >= 5 && a[3] == "--model" ? a[4] : "";
            std::set<u64> seen;
            std::set<std::string> used;
            int ok = 0, bad = 0;
            makeDirs(a[2]);
            for (auto* m : ar.byType(T_MODEL)) {
                if (!want.empty() && m->name != want) continue;
                for (auto& mt : ar.loadModel(m->id).materials) if (seen.insert(mt.id).second) try {
                    std::string n = safeName(mt.name);
                    while (!used.insert(n).second) n += "_";
                    for (auto& f : decompileMaterial(ar, mt)) writeFile(a[2] + "/" + n + f.suffix, f.text.data(), f.text.size());
                    ok++;
                } catch (std::exception& e) { printf("FAILED %s: %s\n", mt.name.c_str(), e.what()); bad++; }
            }
            printf("%d materials, %d failed\n", ok, bad);
            return bad ? 1 : 0;
        }
        if (a.size() >= 2 && a[0] == "--bones") {   // tab-separated list
            Archive ar(a[1]);
            std::string want = a.size() >= 4 && a[2] == "--model" ? a[3] : "";
            printf("model\tindex\tbone\tparent\tx\ty\tz\tvertices\n");
            for (auto* m : ar.byType(T_MODEL)) {
                if (!want.empty() && m->name != want) continue;
                Model x = ar.loadModel(m->id);
                std::vector<int> use;
                checkSkeleton(x, &use);
                for (size_t i = 0; i < x.bones.size(); i++) { auto& b = x.bones[i];
                    printf("%s\t%d\t%s\t%s\t%.4f\t%.4f\t%.4f\t%d\n", m->name.c_str(), int(i), b.name.c_str(), b.parent < 0 ? "" : x.bones[b.parent].name.c_str(), b.world.m[0][3], b.world.m[1][3], b.world.m[2][3], use[i]); }
            }
            return 0;
        }
        if (a.size() >= 2 && a[0] == "--animations") {      // tab-separated list
            Archive ar(a[1]);
            std::string want = a.size() >= 4 && a[2] == "--model" ? a[3] : "";
            printf("model\tclip\tframes\ttracks\tfit\n");
            for (auto* m : ar.byType(T_MODEL)) {
                if (!want.empty() && m->name != want) continue;
                Model x = ar.loadModel(m->id);
                for (auto& c : ar.clipsFor(x)) if (c.fit) printf("%s\t%s\t%g\t%d\t%s\n", m->name.c_str(), c.name.c_str(), c.frames, c.tracks, c.fit == 2 ? "linked" : "matched");
            }
            if (want.empty()) for (auto* q : ar.byType(T_CINEMATIC)) { Cinematic c = ar.loadCinematic(q->id); printf("(cinematic)\t%s\t%g\t%d\t%d shots\n", c.name.c_str(), c.length * c.fps, int(c.actors.size()), int(c.shots.size())); }
            return 0;
        }
        if (a.size() >= 2 && a[0] == "--check-skeleton") {
            Archive ar(a[1]);
            int errors = 0;
            for (auto* m : ar.byType(T_MODEL)) {
                Model x = ar.loadModel(m->id);
                if (x.bones.empty()) continue;
                auto r = checkSkeleton(x);
                int worst = 0;
                for (auto& i : r) worst = std::max(worst, i.level);
                printf("%-50s %3d bones  %s\n", m->name.c_str(), int(x.bones.size()), worst == 0 ? "OK" : worst == 1 ? "warnings" : "ERRORS");
                for (auto& i : r) if (i.level) printf("    %s\n", i.text.c_str());
                errors += worst == 2;
            }
            return errors ? 1 : 0;
        }
        if (a.size() >= 4 && a[0] == "--export") {
            ExportOptions o;
            std::string want;
            bool level = false;
            for (size_t i = 4; i < a.size(); i++) {
                if (a[i] == "--model" && i + 1 < a.size()) want = a[++i];
                else if (a[i] == "--scale" && i + 1 < a.size()) o.scale = float(atof(a[++i].c_str()));
                else if (a[i] == "--clip" && i + 1 < a.size()) { o.clipName = a[++i]; o.clips = o.clipName == "all" ? 2 : 1; }
                else if (a[i] == "--root-motion") o.rootMotion = true;
                else if (a[i] == "--level") level = true;
                else if (a[i] == "--no-textures") o.textures = false;
                else if (a[i] == "--no-skeleton") o.skeleton = false;
                else if (a[i] == "--vertex-colors") o.vertexColors = true;
                else if (a[i] == "--no-shaders") o.shaders = false;
                else return usage();
            }
            if (!(o.scale > 0)) return usage();
            Archive ar(a[2]);
            int ok = 0, bad = 0;
            if (level) { Model m = ar.loadLevel(); printf("%s\n", exportModel(ar, m, a[1], a[3], safeName(m.name), o).c_str()); return 0; }
            std::set<std::string> used;
            for (auto* m : ar.byType(T_MODEL)) {
                bool part = !want.empty() && want.back() == '*';
                if (part ? m->name.find(want.substr(0, want.size() - 1)) == std::string::npos : !want.empty() && m->name != want) continue;
                try {
                    Model x = ar.loadModel(m->id);
                    if (x.meshes.empty()) continue;
                    std::string n = safeName(x.name);
                    while (!used.insert(n).second) n += "_";
                    exportModel(ar, x, a[1], a[3] + "/" + n, n, o);
                    ok++;
                } catch (std::exception& e) { printf("FAILED %s: %s\n", m->name.c_str(), e.what()); bad++; }
            }
            printf("%d exported, %d failed\n", ok, bad);
            return bad || !ok ? 1 : 0;
        }
    } catch (std::exception& e) { printf("Error: %s\n", e.what()); return 1; }
    return usage();
}
