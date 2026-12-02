#!/usr/bin/env bash
# Prompt icon masks for runtime/nvn/texpatch.c: Kenney's Input Prompts (CC0, Double style) through FFmpeg into
# 256x256 8-bit coverage masks, written as one C header. Needs ffmpeg and coreutils (MSYS2 UCRT64).
# Usage: tools/gen_prompt_icons.sh [out.h]   (default: the committed runtime/nvn/assets/prompt_icons_data.h)
set -euo pipefail
cd "$(dirname "$0")/.."
src=runtime/nvn/assets/prompt_icons
out=${1:-runtime/nvn/assets/prompt_icons_data.h}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

# One chain for every icon, so all share one scale; the 1.15 margin keeps the outline off the canvas edge.
chain="pad='max(iw,ih)*1.15':'max(iw,ih)*1.15':(ow-iw)/2:(oh-ih)/2:color=black@0,scale=256:256:flags=lanczos,format=rgba,alphaextract,format=gray"

mask() {  # name, source png, optional filter run first (on rgba)
    local pre=${3:+$3,}
    ffmpeg -v error -y -i "$src/$2" -vf "format=rgba,$pre$chain" -f rawvideo "$tmp/$1.raw"
}
mask kPromptIconLmb mouse_left.png
mask kPromptIconRmb mouse_right.png
mask kPromptIconMmb mouse_middle.png
mask kPromptIconM4 mouse_m4.png
# The pack has no blank keycap: clear the letter out of a lettered one (transparent fill replaces the pixels).
mask kPromptKeySquare key_square.png "drawbox=x=26:y=30:w=76:h=70:color=black@0:t=fill:replace=1"
mask kPromptKeyWide key_wide.png "drawbox=x=26:y=44:w=76:h=40:color=black@0:t=fill:replace=1"

{
    echo '#pragma once'
    echo "// Kenney's Input Prompts (CC0), runtime/nvn/assets/prompt_icons/: 256x256 coverage masks, 0 = clear."
    echo '// Regenerate with: tools/gen_prompt_icons.sh'
    for n in kPromptIconLmb kPromptIconRmb kPromptIconMmb kPromptIconM4 kPromptKeySquare kPromptKeyWide; do
        echo "static const unsigned char $n[] = {"
        od -An -v -tx1 -w16 "$tmp/$n.raw" | awk '{ l = " "; for (i = 1; i <= NF; i++) l = l " 0x" $i ","; print l }'
        echo '};'
    done
} > "$out"
