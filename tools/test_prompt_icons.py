"""Prompt icon masks (runtime/nvn/assets/prompt_icons_data.h, made by tools/gen_prompt_icons.sh with FFmpeg):
size, coverage, outline keycaps, equal mouse heights; byte-identical regeneration when ffmpeg is on PATH."""
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent
HEADER = ROOT / 'runtime/nvn/assets/prompt_icons_data.h'
NAMES = ['kPromptIconLmb', 'kPromptIconRmb', 'kPromptIconMmb', 'kPromptIconM4', 'kPromptKeySquare', 'kPromptKeyWide']
N = 256


def arrays(text):
    out = {}
    for m in re.finditer(r'(\w+)\[\]\s*=\s*\{([^}]*)\}', text):
        out[m.group(1)] = bytes(int(v, 16) for v in re.findall(r'0x[0-9a-fA-F]{2}', m.group(2)))
    return out


def rows(mask):
    covered = [y for y in range(N) if any(b > 127 for b in mask[y * N:(y + 1) * N])]
    return covered[0], covered[-1]


text = HEADER.read_text()
a = arrays(text)
for name in NAMES:
    m = a[name]
    assert len(m) == N * N, (name, len(m))
    assert m[0] == m[N - 1] == m[N * (N - 1)] == m[N * N - 1] == 0, f'{name}: corners not transparent'
    share = sum(b > 127 for b in m) / (N * N)
    assert 0.03 <= share <= 0.60, (name, share)
for name in ['kPromptKeySquare', 'kPromptKeyWide']:  # outlines: room inside for the key's name
    m = a[name]
    centre = sum(m[y * N + x] > 127 for y in range(96, 160) for x in range(96, 160)) / 64 / 64
    assert centre < 0.05, (name, centre)
mice = ['kPromptIconLmb', 'kPromptIconRmb', 'kPromptIconMmb', 'kPromptIconM4']
heights = [b - t for t, b in (rows(a[n]) for n in mice)]
assert max(heights) - min(heights) <= 4, heights  # the mouse body is the same size in every icon
for i in range(len(mice)):
    for j in range(i + 1, len(mice)):
        assert a[mice[i]] != a[mice[j]], (mice[i], mice[j])

bash = shutil.which('bash')  # the PATH one: Windows CreateProcess would pick System32's WSL bash first
if shutil.which('ffmpeg') and bash:
    with tempfile.TemporaryDirectory() as d:
        out = Path(d) / 'out.h'
        subprocess.run([bash, 'tools/gen_prompt_icons.sh', out.as_posix()], cwd=ROOT, check=True)
        assert out.read_bytes() == HEADER.read_bytes(), 'regenerated header differs from the committed one'
else:
    print('ffmpeg not found: regeneration check skipped')
print('prompt icons ok')
