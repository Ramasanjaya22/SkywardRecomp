"""ReShade grade helpers (exec.c): the color/depth sample rects. No GPU is needed.

Extracts reshade_grade_regions from runtime/nvn/vulkan/exec.c by its marker comments, compiles it with the CC env
(default clang) into a temp harness, and checks the rects each case must produce (tolerance 1e-2 on floats).
(The depth-capture latency window it once also covered is gone from exec.c: the preset takes the last depth copy.)

Run: C:/msys64/usr/bin/bash.exe -lc 'export PATH=/c/Users/ramas/.local/ccache-bin:/c/msys64/ucrt64/bin:/c/msys64/usr/bin:$PATH; cd /i/Games/_skyrecomp-work/skyrecomp && CC=clang python tools/test_reshade_grade.py'
"""
import os
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'runtime/nvn/vulkan/exec.c').read_text()

REGIONS_BEGIN, REGIONS_END = '// reshade grade regions: begin', '// reshade grade regions: end'


def cut(begin, end):
    for marker in (begin, end):
        if marker not in source:
            raise SystemExit(f'marker not found: {marker}')
    i = source.index(begin)
    j = source.index(end, i) + len(end)
    return source[i:j]


regions = cut(REGIONS_BEGIN, REGIONS_END)

harness = r'''
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
''' + regions + r'''
int main(void) {
    float color[4], depth[4];
    // 1. upscaled, full crop: the color rect is the whole picture, the depth rect the whole content extent
    const float full[4] = {0.0f, 0.0f, 1.0f, 1.0f};
    reshade_grade_regions(full, 1.0f, 1.0f, true, 3440, 1440, 5160, 2160, color, depth);
    printf("regions1 %g %g %g %g %g %g %g %g\n", color[0], color[1], color[2], color[3], depth[0], depth[1], depth[2], depth[3]);
    // 2. raw path (view is the whole allocation): the uv crop scales by fx/fy for color, plain crop for depth
    const float raw[4] = {0.25f, 0.25f, 0.5f, 0.5f};
    reshade_grade_regions(raw, 0.5f, 0.5f, false, 3840, 2160, 1920, 1080, color, depth);
    printf("regions2 %g %g %g %g %g %g %g %g\n", color[0], color[1], color[2], color[3], depth[0], depth[1], depth[2], depth[3]);
    // 3. upscaled, interior crop: color in picture pixels, depth in content pixels
    const float inner[4] = {0.1f, 0.1f, 0.8f, 0.8f};
    reshade_grade_regions(inner, 1.0f, 1.0f, true, 3440, 1440, 5160, 2160, color, depth);
    printf("regions3 %g %g %g %g %g %g %g %g\n", color[0], color[1], color[2], color[3], depth[0], depth[1], depth[2], depth[3]);
    return 0;
}
'''

# case name -> (color x y w h, depth x y w h)
expected = {
    'regions1': ((0, 0, 3440, 1440), (0, 0, 5160, 2160)),
    'regions2': ((480, 270, 960, 540), (480, 270, 960, 540)),
    'regions3': ((344, 144, 2752, 1152), (516, 216, 4128, 1728)),
}

with tempfile.TemporaryDirectory(prefix='reshade-grade-') as directory:
    directory = Path(directory)
    cfile = directory / 'grade.c'
    cfile.write_text(harness)
    exe = directory / ('grade.exe' if os.name == 'nt' else 'grade')
    subprocess.run(shlex.split(os.environ.get('CC', 'clang')) +
                   ['-std=gnu11', '-O1', '-Wall', '-Wno-unused-function', str(cfile), '-o', str(exe)], check=True)
    out = subprocess.run([str(exe)], check=True, capture_output=True, text=True, timeout=30).stdout

TOL = 1e-2
failed = 0
for line in out.splitlines():
    fields = line.split()
    name, values = fields[0], [float(v) for v in fields[1:]]
    if name in expected:
        want = expected[name][0] + expected[name][1]
        if len(values) != 8 or any(abs(g - w) > TOL for g, w in zip(values, want)):
            print(f'FAIL: {name}: got {values}, want {list(want)}')
            failed += 1
        else:
            print(f'ok: {name}: color {values[0:4]} depth {values[4:8]}')
    else:
        print(f'FAIL: unexpected output line: {line!r}')
        failed += 1

print(f'{len(expected) - failed} of {len(expected)} reshade grade cases passed')
sys.exit(1 if failed else 0)
