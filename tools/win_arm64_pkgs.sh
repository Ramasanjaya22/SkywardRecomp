#!/bin/bash
# tools/win_arm64_pkgs.sh <venv python>: capstone and unicorn for the helper's venv on Windows ARM64.
# Neither publishes a win_arm64 wheel, and both bindings are a plain ctypes wrapper around one DLL - so take the
# x64 wheel's Python code and swap in MSYS2 clangarm64's ARM64 DLLs (mingw-w64-clang-aarch64-{capstone,unicorn}).
# The bindings load the DLL from their own package folder, so PyInstaller picks it up with the rest.
set -euo pipefail
PY=${1:?usage: tools/win_arm64_pkgs.sh <venv python>}
[ -d /clangarm64/bin ] || { echo "win_arm64_pkgs: /clangarm64/bin not found (MSYS2 CLANGARM64 with mingw-w64-clang-aarch64-capstone and -unicorn: their DLLs are libcapstone.dll / libunicorn.dll there)"; exit 1; }
S=$(mktemp -d)
trap 'rm -rf "$S"' EXIT
"$PY" -m pip download -q --no-deps --platform win_amd64 --only-binary :all: -d "$S" capstone==5.0.9 unicorn==2.1.4
"$PY" -m pip install -q lz4==4.4.5  # (an arm64 wheel exists for this one)
SP=$("$PY" -c 'import sysconfig; print(sysconfig.get_paths()["purelib"])')
unzip -q -o "$S"/capstone-*win_amd64*.whl -d "$SP"
unzip -q -o "$S"/unicorn-*win_amd64*.whl -d "$SP"
rm -f "$SP/capstone/lib/capstone.dll" "$SP/unicorn/lib/unicorn.dll"  # (the x64 ones the wheels carry)
cp /clangarm64/bin/libcapstone.dll "$SP/capstone/lib/capstone.dll"  # (MSYS2 names it libcapstone; the binding loads capstone.dll)
cp /clangarm64/bin/libunicorn.dll "$SP/unicorn/lib/unicorn.dll"
cp /clangarm64/bin/libwinpthread-1.dll "$SP/unicorn/lib/"  # (libunicorn.dll needs it; the spec ships it beside the exe)
"$PY" -c 'import capstone, unicorn, lz4; print("win_arm64_pkgs: capstone", capstone.__version__, "unicorn", unicorn.__version__)'
