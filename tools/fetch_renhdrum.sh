#!/bin/bash
# tools/fetch_renhdrum.sh <file>: RenHDrum's prebuilt library, from the pinned release v0.7.2 (github.com/trzz1214/RenHDrum,
# MIT OR Apache-2.0), its sha256 checked against the pin below. <file> is build/renhdrum/renhdrum.dll (Windows x64) or
# build/renhdrum/librenhdrum.so (Linux x86-64): the Makefile embeds it in the exe (runtime/hd_rumble_embed.c), so HD Rumble
# needs no separate download. The version is the one runtime/renhdrum/ (the bridge and header) is from.
set -euo pipefail
OUT=${1:?usage: tools/fetch_renhdrum.sh build/renhdrum/<renhdrum.dll|librenhdrum.so>}
NAME=$(basename "$OUT")
BASE=https://github.com/trzz1214/RenHDrum/releases/download/v0.7.2
case "$NAME" in
    renhdrum.dll)    SHA=07fc2ca91172016d467016a556bd40fe50c6a884dd3ac03801180534a037c63d ;;
    librenhdrum.so)  SHA=fd444f1ef824ecbecb783fbab7860fad629fdfc63249afd8bfca8edea70cc5d7 ;;
    *) echo "fetch_renhdrum: no pin for $NAME"; exit 2 ;;
esac
sum() { (sha256sum 2>/dev/null || shasum -a 256) < "$1" | cut -d' ' -f1; }
[ -f "$OUT" ] && [ "$(sum "$OUT")" = "$SHA" ] && exit 0
mkdir -p "$(dirname "$OUT")"
curl -fsSL --proto '=https' --retry 3 --max-time 120 -o "$OUT.part" "$BASE/$NAME"
mv "$OUT.part" "$OUT"
[ "$(sum "$OUT")" = "$SHA" ] || { echo "fetch_renhdrum: $NAME sha256 mismatch"; rm -f "$OUT"; exit 1; }
echo "renhdrum: $NAME"
