"""Menu row labels stay short, readable and unique (runtime/ui/menu.mm, controls_ui.mm, difficulty.mm). No game files."""
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parent.parent
FILES = ['runtime/ui/menu.mm', 'runtime/ui/controls_ui.mm', 'runtime/ui/difficulty.mm', 'runtime/ui/cheats.mm',
         'runtime/ui/support.mm', 'runtime/ui/textures.mm', 'runtime/ui/visuals.mm']
CALL = re.compile(r'\bopt_(?:toggle|choice|slider|int|action|link|button|radio|text)\(\s*"((?:[^"\\]|\\.)*)"')
MAX_LEN = 28
BRANDS = ('AMD ', 'NVIDIA ')  # (vendor names are written in capitals)

problems = []
count = 0
for name in FILES:
    text = (ROOT / name).read_text(encoding='utf-8')
    seen = {}
    pages = [m.start() for m in re.finditer(r'opt_begin\(', text)]
    page = -1
    for m in CALL.finditer(text):
        here = sum(1 for q in pages if q < m.start())
        if here != page:  # (a new page: its labels only have to differ from that page's)
            page, seen = here, {}
        label = m.group(1)
        line = text.count('\n', 0, m.start()) + 1
        where = f'{name}:{line}: "{label}"'
        count += 1
        if len(label) > MAX_LEN:
            problems.append(f'{where}: {len(label)} characters, the limit is {MAX_LEN}')
        if len(label) > 4 and label.isupper() and not label.startswith(BRANDS):
            problems.append(f'{where}: all capitals (only section titles are)')
        if '\u2014' in label or '\u2013' in label:
            problems.append(f'{where}: dash character')
        if label in seen:
            problems.append(f'{where}: also on line {seen[label]}')
        seen.setdefault(label, line)

if problems:
    print('\n'.join(problems))
    sys.exit(1)
print(f'OK: {count} row labels checked')
