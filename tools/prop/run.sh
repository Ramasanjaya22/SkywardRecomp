#!/bin/sh
# Property tests mined from `fix:` commits. Each prints PASS on current code; with -DPREFIX_* it reproduces the
# pre-fix behaviour and must FAIL (proof the property catches the bug). No game, no GPU. Needs clang/gcc + ASan.
here=$(cd "$(dirname "$0")" && pwd); root=$here/../..; cc=${CC:-clang}; t=${TMPDIR:-/tmp}/prop.$$; mkdir -p "$t"; rc=0
b() { $cc -O1 -g -std=gnu11 -fsanitize=address,undefined -fno-sanitize-recover=undefined -I"$root/runtime" "$@"; }
run() { name=$1; shift; "$@" >"$t/out" 2>&1; r=$?; tail -2 "$t/out" | tr '\n' ' '; echo "[$name exit=$r]"; return $r; }

b "$here/test_prop_hud_census.c" "$root/runtime/nvn/vulkan/hud_census.c" -o "$t/hud" || exit 2
b "$here/test_prop_nv_driver.c" -o "$t/nv" || exit 2
echo "--- current code (expect PASS)"
run hud_census "$t/hud" || rc=1
run nv_driver "$t/nv" || rc=1
echo "--- pre-fix reproduction (expect FAIL)"
git -C "$root" show 4a5dee99^:runtime/nvn/vulkan/hud_census.c > "$t/hud_census_old.c"
git -C "$root" show 4a5dee99^:runtime/nvn/vulkan/hud_census.h > "$t/hud_census.h"
mkdir -p "$t/inc/nvn/vulkan"; cp "$t/hud_census.h" "$t/inc/nvn/vulkan/hud_census.h"; cp "$t/hud_census_old.c" "$t/inc/nvn/vulkan/hud_census.c"
$cc -O1 -g -std=gnu11 -fsanitize=address,undefined -DPREFIX_API -I"$t/inc" -I"$root/runtime" "$here/test_prop_hud_census.c" "$t/inc/nvn/vulkan/hud_census.c" -o "$t/hud_old" || exit 2
b -DPREFIX_VK_DECODE "$here/test_prop_nv_driver.c" -o "$t/nv_old" || exit 2
run hud_census_prefix "$t/hud_old" && { echo "UNEXPECTED PASS on pre-fix hud_census"; rc=1; }
run nv_driver_prefix "$t/nv_old" && { echo "UNEXPECTED PASS on pre-fix nv decode"; rc=1; }
rm -rf "$t"; exit $rc
