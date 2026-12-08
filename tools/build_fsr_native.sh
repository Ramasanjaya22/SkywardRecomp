#!/bin/bash
# tools/build_fsr_native.sh [outdir]: the native Linux x86-64 AMD FSR 4 library the start screen installs
# (runtime/ui/fsr_install.mm), made from AMD's own SDK DLL with the MIT-licensed fsr4up-vk
# (github.com/auz466/fsr4up-vk), at the commit pinned below. AMD ships FSR 4's Vulkan upscaler as a Windows DLL only.
#
# Writes into <outdir> (default build/fsr-native/): the release files .github/workflows/fsr-native.yml publishes on the
# release tagged FSR_NATIVE_TAG (runtime/ui/fsr_install.h) -
#   SkywardRecomp-fsr4-linux-x86_64.so   the library (embeds AMD's shaders and data from the DLL, ~70 MB)
#   SHA256SUMS                           its checksum: the app refuses the file unless it matches
#   FSR4-NOTICES.md                      fsr4up-vk's and AMD's notices (keep them with the library)
#
# Needs: git, cmake, ninja or make, python3, a C++20 compiler (clang++ or g++), the Vulkan headers, curl, sha256sum.
# Build on the oldest glibc you support (the release CI uses ubuntu-22.04): the library keeps that floor.
set -euo pipefail
cd "$(dirname "$0")/.."

# What it is built from. Bump FSR4UP_COMMIT (and FSR_NATIVE_TAG) together; AMD's DLL is pinned in tools/fetch_fsr.sh.
FSR4UP_REPO=https://github.com/auz466/fsr4up-vk
FSR4UP_COMMIT=bef010431d775de1d07e1145d387798ecf84c47b
# fsr4up-vk uses VK_EXT_shader_float8 and the other new extensions: newer headers than a CI image's package has.
VULKAN_HEADERS_REPO=https://github.com/KhronosGroup/Vulkan-Headers
VULKAN_HEADERS_COMMIT=6802bb4733b63ed5efd3adb308a6c885ef180ea1  # v1.4.363
HDR=build/vulkan-headers

OUT=${1:-build/fsr-native}
SRC=build/fsr4up-vk
ASSET=$(sed -n 's/^#define FSR_NATIVE_ASSET "\(.*\)"/\1/p' runtime/ui/fsr_install.h)
SUMS=$(sed -n 's/^#define FSR_NATIVE_SUMS "\(.*\)"/\1/p' runtime/ui/fsr_install.h)
[ -n "$ASSET" ] && [ -n "$SUMS" ] || { echo "no FSR_NATIVE_ASSET / FSR_NATIVE_SUMS in runtime/ui/fsr_install.h"; exit 1; }

# AMD's DLL, sha256-checked (the same file the Windows zip ships beside the exe)
bash tools/fetch_fsr.sh build
DLL=build/amd_fidelityfx_upscaler_vk.dll
[ -f "$DLL" ] || { echo "no $DLL"; exit 1; }

# fsr4up-vk at the pinned commit, by hash: a moved branch or a rewritten tag cannot change what is built
rm -rf "$SRC"
mkdir -p "$SRC"
git -C "$SRC" init -q
git -C "$SRC" remote add origin "$FSR4UP_REPO"
git -C "$SRC" fetch -q --depth 1 origin "$FSR4UP_COMMIT"
git -C "$SRC" checkout -q FETCH_HEAD
[ "$(git -C "$SRC" rev-parse HEAD)" = "$FSR4UP_COMMIT" ] || { echo "fsr4up-vk: fetched $(git -C "$SRC" rev-parse HEAD), wanted $FSR4UP_COMMIT"; exit 1; }

# the Vulkan headers at their pinned commit. fsr4up-vk's CMake finds them (CMAKE_PREFIX_PATH) but never hands them to the
# compiler, so a host's older /usr/include would win (the CI runner's did: no VK_EXT_shader_float8, 2026-12-08). They go on
# the compiler's own include path instead, ahead of the system directories for g++ and clang++, and a trial compile below
# shows which file it reads.
rm -rf "$HDR"
mkdir -p "$HDR"
git -C "$HDR" init -q
git -C "$HDR" remote add origin "$VULKAN_HEADERS_REPO"
git -C "$HDR" fetch -q --depth 1 origin "$VULKAN_HEADERS_COMMIT"
git -C "$HDR" checkout -q FETCH_HEAD
[ "$(git -C "$HDR" rev-parse HEAD)" = "$VULKAN_HEADERS_COMMIT" ] || { echo "Vulkan-Headers: fetched $(git -C "$HDR" rev-parse HEAD), wanted $VULKAN_HEADERS_COMMIT"; exit 1; }
export CPLUS_INCLUDE_PATH="$PWD/$HDR/include${CPLUS_INCLUDE_PATH:+:$CPLUS_INCLUDE_PATH}"
probe=$(printf '%s\n' '#include <vulkan/vulkan_core.h>' '#ifndef VK_EXT_SHADER_FLOAT8_EXTENSION_NAME' '#error old Vulkan headers' '#endif' |
        ${CXX:-c++} -std=c++20 -x c++ -fsyntax-only -H - 2>&1) ||
    { echo "the compiler does not see the pinned Vulkan headers (no VK_EXT_shader_float8): $probe"; exit 1; }
printf '%s\n' "$probe" | grep -q "^\.* $PWD/$HDR/include/vulkan/vulkan_core\.h\$" ||
    { echo "the compiler read other Vulkan headers than $HDR: $(printf '%s\n' "$probe" | grep -m1 'vulkan_core\.h')"; exit 1; }

# its own build: extracts AMD's shaders and data from the DLL (read as data, never run) and links the library
( cd "$SRC" && CMAKE_PREFIX_PATH="$OLDPWD/$HDR${CMAKE_PREFIX_PATH:+:$CMAKE_PREFIX_PATH}" tools/build/linux.sh "$OLDPWD/$DLL" )
LIB="$SRC/build/amd_fidelityfx_upscaler_vk.so"
[ -f "$LIB" ] || { echo "fsr4up-vk produced no $LIB"; exit 1; }
grep -q "^VULKAN_HEADERS_DIR:PATH=$PWD/$HDR/include\$" "$SRC/build/CMakeCache.txt" ||
    { echo "the build did not use the pinned Vulkan headers: $(grep '^VULKAN_HEADERS_DIR' "$SRC/build/CMakeCache.txt")"; exit 1; }

# it must be what the app accepts: an x86-64 ELF shared object that exports the FSR API fsr.c loads
[ "$(head -c 4 "$LIB" | od -An -c | tr -d ' ')" = '177ELF' ] || { echo "$LIB is not an ELF file"; exit 1; }
for sym in ffxCreateContext ffxDestroyContext ffxQuery ffxDispatch; do
    nm -D --defined-only "$LIB" | grep -q " T $sym\$" || { echo "$LIB does not export $sym"; exit 1; }
done

mkdir -p "$OUT"
cp "$LIB" "$OUT/$ASSET"
( cd "$OUT" && sha256sum "$ASSET" > "$SUMS" )
{
    echo "# Notices for the native FSR 4 library"
    echo
    echo "SkywardRecomp-fsr4-linux-x86_64.so is built by tools/build_fsr_native.sh from AMD's FidelityFX SDK DLL"
    echo "(amd_fidelityfx_upscaler_vk.dll, SDK v2.4.0, MIT) with fsr4up-vk ($FSR4UP_REPO, commit $FSR4UP_COMMIT, MIT)."
    echo "It embeds AMD's shaders and initializer data from that DLL. Not affiliated with or endorsed by AMD."
    echo
    echo "## fsr4up-vk"
    echo
    cat "$SRC/LICENSE"
    echo
    cat "$SRC/THIRD_PARTY_NOTICES.md"
    echo
    echo "## AMD FidelityFX SDK"
    echo
    cat build/AMD-FidelityFX-LICENSE.md
} > "$OUT/FSR4-NOTICES.md"

echo "fsr-native: $OUT/$ASSET ($(du -h "$OUT/$ASSET" | cut -f1)), $(cut -c1-16 "$OUT/$SUMS")... in $SUMS"
