#!/bin/bash
# One-time, local ARM64 dependency prefix for cross-building Windows ARM64 from an x64 MSYS2 UCRT64 shell.
# Downloads pinned mingw-w64-clang-aarch64 packages from the MSYS2 clangarm64 repo into build/win-arm64-sysroot/
# and copies clang's builtin headers. No pacman config changes and no system installs: the x86-64 build is untouched.
# Usage: tools/setup_windows_arm64.sh   (then: make ARCH=aarch64 SYSROOT=$PWD/build/win-arm64-sysroot/clangarm64)
set -euo pipefail
cd "$(dirname "$0")/.."

PREFIX=build/win-arm64-sysroot
DL=$PREFIX/dl
SYS=$PREFIX/clangarm64
BASE=https://repo.msys2.org/mingw/clangarm64
V=$(clang -dumpversion 2>/dev/null | cut -d. -f1)

# Pinned versions are the ones the ARM64 build was probed with (27 Nov 2026). Bump them together.
PKGS='
mingw-w64-clang-aarch64-headers-14.0.0.r598.ge3d18511f-1
mingw-w64-clang-aarch64-crt-14.0.0.r598.ge3d18511f-1
mingw-w64-clang-aarch64-winpthreads-14.0.0.r598.ge3d18511f-1
mingw-w64-clang-aarch64-compiler-rt-23.1.5-1
mingw-w64-clang-aarch64-libc++-23.1.5-1
mingw-w64-clang-aarch64-gcc-compat-23.1.5-1
mingw-w64-clang-aarch64-lld-23.1.5-1
mingw-w64-clang-aarch64-sdl3-3.4.20-1
mingw-w64-clang-aarch64-ffmpeg-9.1-1
mingw-w64-clang-aarch64-vulkan-headers-1~1.4.363.0-1
mingw-w64-clang-aarch64-vulkan-loader-1~1.4.363.0-1
mingw-w64-clang-aarch64-vulkan-memory-allocator-3.5.0-1
mingw-w64-clang-aarch64-vulkan-validation-layers-1.4.363.0-1
mingw-w64-clang-aarch64-shaderc-2026.4-1
mingw-w64-clang-aarch64-spirv-headers-2~1.4.363.0-1
mingw-w64-clang-aarch64-spirv-tools-3~1.4.363.0-1
mingw-w64-clang-aarch64-zlib-1.4-2
'

mkdir -p "$DL" "$SYS"
for p in $PKGS; do
    f=$p-any.pkg.tar.zst
    [ -f "$DL/$f" ] || { echo "fetch $f"; curl -fL --retry 3 --proto '=https' -o "$DL/$f" "$BASE/$f"; }
    /c/Windows/System32/tar.exe -xf "$(cygpath -w "$DL/$f")" -C "$(cygpath -w "$PREFIX")"
done

# MinGW-w64 packages carry no clang builtin headers (stdbool.h, stdarg.h); SDL3 includes them. The host's are
# architecture-independent headers and match the -target compiler used below.
[ -n "$V" ] || { echo "setup_windows_arm64.sh: clang not on PATH (use an MSYS2 UCRT64 shell)"; exit 1; }
mkdir -p "$SYS/lib/clang/$V/include"
cp -R "/c/msys64/ucrt64/lib/clang/$V/include/." "$SYS/lib/clang/$V/include/"
echo "ARM64 sysroot: $SYS"
