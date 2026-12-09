"""Source rules that keep the right pattern the easy one for people and agents. No game files, GPU or compiler needed.

1. Module boundaries: which runtime/ folders may #include which (the table ALLOWED below). Edges that already broke a
   rule are listed in KNOWN with the reason; a new one fails, and so does a KNOWN entry that is gone (delete it).
2. Game addresses: every GA() / GA_FIELD() / GA_AT() / A.NAME use names an entry of the address tables, and no guest
   address literal (0x70xxxxxxxx ... 0x72xxxxxxxx) sits in code outside runtime/game_addresses/ (comments may quote
   them). Addresses belong in the SS address table; see runtime/game_addresses.h.
"""
import collections
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parent.parent
RUNTIME = ROOT / 'runtime'
SOURCE_SUFFIXES = {'.c', '.h', '.cpp', '.m', '.mm'}

# ---- 1. module boundaries
# A folder's key is its first path part under runtime/ ('' for runtime/*.c itself; nvn/maxwell and nvn/vulkan are
# their own modules). ALLOWED[module] = the modules it may include; itself and system headers are always fine.
ALLOWED = {
    '': {'', 'game_addresses', 'platform', 'services', 'mods', 'renhdrum'},  # the core: kernel, loader, settings, paths ...
    'renhdrum': {'renhdrum'},                                          # vendored HD rumble decoder
    'game_addresses': {'game_addresses'},                              # tables only
    'platform': {'platform', ''},                                      # OS shims: below everything but the core's types
    'services': {'services', '', 'game_addresses'},                    # Switch OS services the host provides
    'mods': {'mods', ''},                                              # mod browser / installer
    'nvn/maxwell': {'nvn/maxwell'},                                    # the shader translator stands alone (compiled by tests)
    'nvn/vulkan': {'nvn/vulkan', 'nvn/maxwell', 'nvn', ''},            # graphics: no UI, no HLE above them
    'nvn': {'nvn', 'nvn/maxwell', ''},
    'hle': {'hle', '', 'game_addresses'},                              # game hooks: no UI, no graphics backend
    'ui': {'ui', '', 'mods', 'game_addresses', 'hle', 'nvn', 'nvn/vulkan', 'nvn/maxwell'},  # the top: may use all of them
}
# (file, included header) -> why it breaks ALLOWED. Remove the entry when the include is gone.
KNOWN = {
    ('runtime/dsu.c', 'hle/dsu_client.h'): 'the DSU client protocol header is shared with the core',
    ('runtime/hd_rumble_setup.cpp', 'ui/update_install.h'): 'setup shares the updater installer types',
    ('runtime/settings.c', 'nvn/gpu_caps.h'): 'settings validate against the graphics capability table',
    ('runtime/settings.c', 'hle/mouse_sword.h'): 'settings hold the mouse-sword tuning',
    ('runtime/services/fs.c', '../mods/mods_install.h'): 'the file service resolves mod overlays',
    ('runtime/hle/input.c', '../nvn/nvn.h'): 'input reads the window / renderer state',
    ('runtime/hle/input.c', '../nvn/renderer.h'): 'input reads the window / renderer state',
    ('runtime/hle/input.c', '../ui/menu.h'): 'menu_input_captured()',
    ('runtime/mods/mods_install.c', '../nvn/texpack_packs.h'): 'texture-pack installer uses the pack scanner',
    ('runtime/nvn/gpu_caps.h', 'vulkan/dlss_why.h'): 'DLSS refusal reasons shown with the capability table',
    ('runtime/nvn/metal.m', 'ui/menu.h'): 'menu overlay draw hook',
    ('runtime/nvn/vulkan/device.c', '../../ui/menu.h'): 'menu overlay draw hook',
    ('runtime/nvn/vulkan/dlss.c', '../../hle/nv_core_find.h'): 'DLSS probe shares the NV core finder',
    ('runtime/nvn/vulkan/dlss.c', '../../hle/nv_driver_version.h'): 'DLSS probe shares the driver-version parser',
}


def module_of(path):
    parts = path.relative_to(RUNTIME).parts
    if len(parts) == 1:
        return ''
    if parts[0] == 'nvn' and len(parts) > 2 and parts[1] in ('maxwell', 'vulkan'):
        return 'nvn/' + parts[1]
    if parts[0] == 'nvn' and len(parts) > 2:
        return 'nvn'  # nvn/assets and the like
    return parts[0]


def runtime_files():
    return sorted(p for p in RUNTIME.rglob('*') if p.suffix in SOURCE_SUFFIXES and p.is_file())


def strip_comments(text):
    """The text with C / C++ comments blanked (line count kept) and string literals left as they are."""
    out, i, n = [], 0, len(text)
    while i < n:
        c = text[i]
        if c == '"' or c == "'":  # a literal: copy to its end
            j = i + 1
            while j < n and text[j] != c and text[j] != '\n':
                j += 2 if text[j] == '\\' else 1
            out.append(text[i:j + 1])
            i = j + 1
        elif text.startswith('//', i):
            j = text.find('\n', i)
            j = n if j < 0 else j
            while j < n and text[j - 1] == '\\':  # a continued line comment
                j = text.find('\n', j + 1)
                j = n if j < 0 else j
            i = j
        elif text.startswith('/*', i):
            j = text.find('*/', i + 2)
            j = n if j < 0 else j + 2
            out.append(re.sub(r'[^\n]', ' ', text[i:j]))
            i = j
        else:
            out.append(c)
            i += 1
    return ''.join(out)


def resolve(owner, include, by_name):
    for base in (owner.parent, RUNTIME):
        c = (base / include).resolve()
        if c.is_file() and RUNTIME in c.parents:
            return c
    same = by_name.get(Path(include).name, [])
    return same[0] if len(same) == 1 else None


def check_boundaries():
    files = runtime_files()
    by_name = collections.defaultdict(list)
    for p in files:
        by_name[p.name].append(p)
    seen_known, problems = set(), []
    for p in files:
        mine = module_of(p)
        assert mine in ALLOWED, f'{p.relative_to(ROOT)}: module {mine!r} has no rule in ALLOWED'
        for m in re.finditer(r'^[ \t]*#[ \t]*include[ \t]+"([^"]+)"', strip_comments(p.read_text(errors='replace')), re.M):
            target = resolve(p, m.group(1), by_name)
            if target is None:
                continue
            theirs = module_of(target)
            if theirs in ALLOWED[mine]:
                continue
            key = (p.relative_to(ROOT).as_posix(), m.group(1))
            if key in KNOWN:
                seen_known.add(key)
            else:
                problems.append(f'{key[0]} includes "{key[1]}": module {mine or "core"!r} may not use {theirs or "core"!r}')
    problems += [f'KNOWN entry no longer needed: {k[0]} "{k[1]}"' for k in sorted(set(KNOWN) - seen_known)]
    return problems


# ---- 2. game addresses
GA_USE = re.compile(r'\bGA(?:_FIELD|_AT)?\(\s*([A-Z][A-Z0-9_]*)\s*\)')
PY_USE = re.compile(r'\b(?:A|ADDRESS)\.([A-Z][A-Z0-9_]*)\b|\bADDRESS\[\s*[\'"]([A-Z][A-Z0-9_]*)[\'"]\s*\]')
PY_BINDS_ADDRESS = re.compile(r'^from game_addresses import .*\bADDRESS as A\b', re.M)  # (gen.py's A is unicorn's constants)
GUEST_LITERAL = re.compile(r'\b0[xX]7[0-2][0-9a-fA-F]{8}\b')  # main (0x70...), sdk (0x7040...) and heap-ish guest addresses
# code (not comments) that may hold such a literal: the memory map's bases, not a game address
LITERAL_OK = {('runtime/gamebuild.c', '0x7000000000'), ('runtime/gamebuild.c', '0x7040000000'),
              ('runtime/rt.h', '0x7040000000')}
TOOL_SOURCES = ('patches.py', 'gen.py', 'passes.py', 'lifter.py', 'genopt.py', 'transients.py', 'sym.py', 'analyze.py')


def table_names():
    names = set()
    for header in (RUNTIME / 'game_addresses').glob('*_v*.h'):
        names |= set(re.findall(r'^\s*GA_ADDR\(\s*([A-Z0-9_]+)\s*,', header.read_text(), re.M))
    assert names, 'no GA_ADDR names found in runtime/game_addresses'
    return names


def check_addresses():
    names, problems = table_names(), []
    for p in runtime_files():
        rel = p.relative_to(ROOT).as_posix()
        if p.relative_to(RUNTIME).parts[0] == 'game_addresses':
            continue
        code = strip_comments(p.read_text(errors='replace'))
        for name in GA_USE.findall(code):
            if name not in names:
                problems.append(f'{rel}: GA({name}) is not in the SS address table (add it with the feature that uses it)')
        for literal in GUEST_LITERAL.findall(code):
            if (rel, literal) not in LITERAL_OK:
                problems.append(f'{rel}: guest address literal {literal}: put it in runtime/game_addresses/ and use GA()')
    for name in TOOL_SOURCES:
        p = ROOT / 'tools' / name
        if not p.is_file():
            continue
        text = p.read_text()
        if not PY_BINDS_ADDRESS.search(text):
            continue
        for m in PY_USE.finditer(text):
            name_used = m.group(1) or m.group(2)
            if name_used not in names:
                problems.append(f'tools/{p.name}: address name {name_used} is not in the SS address table')
    return problems


def self_test():
    """The checks themselves: a seeded violation is caught, a quoted one in a comment is not."""
    assert strip_comments('a // 0x7000000000\nb /* 0x7000000001 */ c "0x7000000002"').count('0x70000000') == 1
    assert GUEST_LITERAL.search('x = 0x7000e2d0c8;') and not GUEST_LITERAL.search('x = 0x1000e2d0c8; y = 0x700;')
    assert GA_USE.findall('GA(FOO_1) + GA_FIELD(BAR) + GA_AT(baz) + MY_GA(QUX)') == ['FOO_1', 'BAR']
    assert PY_USE.search('A.SS_RAM_RUPEES').group(1) == 'SS_RAM_RUPEES'


self_test()
failures = check_boundaries() + check_addresses()
if failures:
    print('\n'.join(failures))
    sys.exit(f'{len(failures)} source rule violation(s)')
print('PASS: module boundaries and game-address rules')
