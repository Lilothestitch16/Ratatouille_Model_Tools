#!/bin/bash
# Cross-compiles RatatouilleViewer.exe with MinGW-w64 (also works in an MSYS2 MinGW64 shell on Windows).
set -e
cd "$(dirname "$0")"
CXX=${CXX:-x86_64-w64-mingw32-g++}
RES=${RES:-x86_64-w64-mingw32-windres}
command -v $RES >/dev/null || RES=windres
mkdir -p build
F="-std=gnu++17 -O2 -DUNICODE -D_UNICODE -DWINVER=0x0A00 -D_WIN32_WINNT=0x0A00 -Isrc -Igui -Ithird_party -Ithird_party/imgui"
for f in src/*.cpp gui/*.cpp third_party/imgui/*.cpp; do
  o=build/$(basename "$f" .cpp).o
  [ "$o" -nt "$f" ] && [ "$o" -nt src/core.h ] && [ "$o" -nt src/export.h ] && [ "$o" -nt gui/render.h ] && [ "$o" -nt src/xenos.h ] || { echo "$f"; $CXX $F -c "$f" -o "$o"; }
done
$RES gui/app.rc -O coff -o build/app.res
$CXX build/*.o build/app.res -o RatatouilleViewer.exe -mwindows -static -s -lopengl32 -lgdi32 -ldwmapi -lcomdlg32 -lole32 -lshell32 -luuid -limm32
ls -la RatatouilleViewer.exe
