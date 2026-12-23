#!/bin/bash
# build-clang.sh <instr|use> <build dir name> [profile.profdata]
# MSYS2 UCRT64 clang + lld build of the GUI with the VR presenter, as upstream's mingw-pgo job
# builds it. Run from an MSYS2 UCRT64 login shell (MSYSTEM=UCRT64); packages: upstream's list in
# .github/workflows/build-windows.yml plus compiler-rt and llvm-tools.
#   instr: counts what runs (-fprofile-generate). The counters go to
#          $EGLANTINE_BUILD_ROOT/profraw when the VR control command `profile_dump` is sent,
#          because test runs are stopped from outside and never reach the write at exit.
#   use:   optimises with the given profile (-fprofile-use).
# A profile of our own is merged with upstream's, ours weighted up to upstream's total count so
# stereo code is not ranked cold:
#   llvm-profdata merge -o own.profdata profraw/*.profraw
#   llvm-profdata merge -o merged.profdata -weighted-input=8,own.profdata \
#       -weighted-input=1,<source>/eglantine.profdata
# Environment (Windows paths with forward slashes, such as D:/build/eglantine):
#   EGLANTINE_BUILD_ROOT          where build folders, caches and profiles go
#   EGLANTINE_OPENXR_INCLUDE_DIR  the OpenXR SDK's include folder
#   EGLANTINE_CLANG_FLAGS         optional: more compiler flags, such as "-mavx2 -mbmi -mbmi2"
#   EGLANTINE_CLANG_CMAKE         optional: more CMake arguments, such as -DCMAKE_INTERPROCEDURAL_OPTIMIZATION=ON
set -uo pipefail
MODE=$1; NAME=$2
SRC=$(cd "$(dirname "$0")/../.." && pwd)
ROOT=${EGLANTINE_BUILD_ROOT:?set EGLANTINE_BUILD_ROOT}
OPENXR=${EGLANTINE_OPENXR_INCLUDE_DIR:?set EGLANTINE_OPENXR_INCLUDE_DIR}
BUILD=$(cygpath -u "$ROOT")/$NAME
export CPM_SOURCE_CACHE=$ROOT/cpm-clang
export CCACHE_DIR=$ROOT/ccache-clang
cd "$SRC"
if [ "$MODE" = instr ]; then
  flags="-fprofile-generate=$ROOT/profraw -DEGLANTINE_PROFILE_DUMP"
else
  flags="-fprofile-use=$(cygpath -m "$3") -Wno-backend-plugin -Wno-profile-instr-unprofiled -Wno-profile-instr-out-of-date"
fi
flags="$flags ${EGLANTINE_CLANG_FLAGS:-}"
echo "configure start $(date +%H:%M:%S) flags: $flags"
cmake -S . -B "$BUILD" -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_TESTING=OFF -DYUZU_TESTS=OFF \
  -DYUZU_CMD=OFF -DYUZU_ROOM=OFF -DYUZU_ROOM_STANDALONE=OFF \
  -DYUZU_USE_BUNDLED_QT=OFF -DYUZU_USE_BUNDLED_SDL3=ON -DYUZU_USE_BUNDLED_FFMPEG=ON \
  -DVulkanHeaders_FORCE_BUNDLED=ON -DVulkanUtilityLibraries_FORCE_BUNDLED=ON \
  -DENABLE_QT_TRANSLATION=ON -DENABLE_UPDATE_CHECKER=OFF -DUSE_DISCORD_PRESENCE=OFF \
  -DUSE_CCACHE=ON -DENABLE_WERROR=OFF -DCPMUTIL_ALLOW_UNVERIFIED=ON \
  "-DEGLANTINE_OPENXR_INCLUDE_DIR=$OPENXR" \
  -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
  -DCMAKE_EXE_LINKER_FLAGS=-fuse-ld=lld \
  "-DCMAKE_C_FLAGS=$flags" "-DCMAKE_CXX_FLAGS=$flags" ${EGLANTINE_CLANG_CMAKE:-} || { echo "CONFIGURE FAILED $(date +%H:%M:%S)"; exit 1; }
echo "configure done $(date +%H:%M:%S)"
cmake --build "$BUILD" --target yuzu --parallel 30 -- -k 0
status=$?
echo "build exit $status $(date +%H:%M:%S)"
[ $status -eq 0 ] || exit $status
# package: Qt and every non-system DLL beside the executable
export PATH="/ucrt64/bin:$PATH"
cd "$BUILD/bin"
windeployqt6 --no-translations --no-compiler-runtime --no-opengl-sw \
  --no-system-dxc-compiler --no-system-d3d-compiler --exclude-plugins qglib eglantine.exe 2>&1 | tail -1
deps() {
  objdump -p "$1" | awk '/DLL Name:/ {print $3}' | while read -r dll; do
    [ -z "$dll" ] && continue
    source=$(command -v "$dll" 2>/dev/null || true)
    [ -z "$source" ] && continue
    case "$source" in *System32* | *SysWOW64* | *system32*) continue ;; esac
    if [ ! -f "$dll" ]; then cp "$source" "$dll"; deps "$source"; fi
  done
}
deps eglantine.exe
find . -name '*.dll' | while read -r dll; do deps "$dll"; done
echo "packaged $(ls *.dll | wc -l) dlls $(date +%H:%M:%S)"
