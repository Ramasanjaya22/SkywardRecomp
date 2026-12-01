#!/usr/bin/env python3
"""gen.py resolves a bounds-checked `br xN` jump table with either SIMD lowering. Synthetic code, no game files
needed; every case is a shape of #19's main-menu switch that used to be left unresolved ("no function at <case
address>"):

  - an FP load in the guard window lifts as 'asm' on AArch64 hosts (--simd asm), which the guard scan must accept;
  - that window may load through registers holding scratch garbage, so the read is unmapped and only the zero-page
    hook in Module.emu() keeps the emulation alive;
  - the ADR that materializes the table base can itself be a case target, so the base must not become a boundary;
  - `sub w8, w1, #9` right before the cmp: w1 is the case index, so the source register must be set, not w8.

  python3 tools/test_jump_table.py   (needs unicorn)
"""
import os
import struct
import sys
from types import SimpleNamespace

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gen import Module  # noqa: E402
from lifter import Lifter  # noqa: E402

B = 0x100000

# FP load in the guard window, lifted as 'asm' with --simd asm; the b.hi guard is at 0x08 for the br at 0x14.
GUARD = [
    0x71000AFF,  # 00 cmp w23, #2
    0xBD400121,  # 04 ldr s1, [x9]      (FP load inside the guard window)
    0x54000148,  # 08 b.hi 0x30
    0x10000069,  # 0c adr x9, 0x18      (the table base is also case 0's target)
    0x8B170929,  # 10 add x9, x9, x23, lsl #2
    0xD61F0120,  # 14 br x9
    0x14000006,  # 18 b 0x30            (case 0)
    0x14000005,  # 1c b 0x30            (case 1)
    0x14000004,  # 20 b 0x30            (case 2)
    0xD503201F,  # 24 nop
    0xD503201F,  # 28 nop
    0xD503201F,  # 2c nop
    0xD65F03C0,  # 30 ret
]

# Same window, but x8 holds the emulation's scratch value (0x7300080000), so x10 = 9 * x8 is unmapped: only the
# zero-page hook lets the emulation reach the table (main+7c6400: ldr s0,[x10], x10 = madd of scratch values).
UNMAPPED = [
    0x8B080D0A,  # 00 add x10, x8, x8, lsl #3   (9 * 0x7300080000, unmapped)
    0xBD400140,  # 04 ldr s0, [x10]
    0x71000AFF,  # 08 cmp w23, #2
    0x54000148,  # 0c b.hi 0x34
    0x10000089,  # 10 adr x9, 0x20
    0x8B170929,  # 14 add x9, x9, x23, lsl #2
    0xD61F0120,  # 18 br x9
    0xD503201F,  # 1c nop
    0x14000005,  # 20 b 0x34            (case 0)
    0x14000004,  # 24 b 0x34            (case 1)
    0x14000003,  # 28 b 0x34            (case 2)
    0xD503201F,  # 2c nop
    0xD503201F,  # 30 nop
    0xD65F03C0,  # 34 ret
]

# `sub w8, w1, #9` right before the cmp: the check is on w8 but the table is indexed by w1 (the case index), so
# setting w8 would be overwritten by the sub and the table base must sit 9 entries before case 0.
SUB_INDEX = [
    0xD503201F,  # 00 nop
    0xD503201F,  # 04 nop
    0xD503201F,  # 08 nop
    0xD503201F,  # 0c nop
    0x51002428,  # 10 sub w8, w1, #9
    0x7100091F,  # 14 cmp w8, #2
    0x54000148,  # 18 b.hi 0x40
    0x10000089,  # 1c adr x9, 0x2c        (case 0 - 9*4)
    0x8B010929,  # 20 add x9, x9, x1, lsl #2
    0xD61F0120,  # 24 br x9
    0xD503201F,  # 28 nop
    0xD503201F,  # 2c nop                (table base for w1 = 9..11)
    0xD503201F,  # 30 nop
    0xD503201F,  # 34 nop
    0xD503201F,  # 38 nop
    0xD503201F,  # 3c nop
    0xD65F03C0,  # 40 ret
    0xD503201F,  # 44 nop
    0xD503201F,  # 48 nop
    0xD503201F,  # 4c nop
    0x14FFFFFC,  # 50 b 0x40            (case 0)
    0x14FFFFFB,  # 54 b 0x40            (case 1)
    0x14FFFFFA,  # 58 b 0x40            (case 2)
]


def module(code, simd):
    m = Module.__new__(Module)
    image = bytearray(0x1000)
    image[:4 * len(code)] = struct.pack(f'<{len(code)}I', *code)
    m.name, m.base, m.nso = 'test', B, SimpleNamespace(image=image)
    m.lo, m.hi, m.words = B, B + 4 * len(code), code
    m.lifter, m.cache, m.mu = Lifter(B, simd), {}, None
    m.stats = {}
    return m


bad = 0


def check(label, ok, detail=''):
    global bad
    bad += not ok
    print(f'{"ok  " if ok else "FAIL"} {label}: {detail}')


for simd in ('c', 'asm'):
    got = module(GUARD, simd).jump_table(B + 0x14, B, B + 4 * len(GUARD))
    check(f'guard-asm simd={simd}', got == [B + 0x18, B + 0x1c, B + 0x20], got and [hex(t) for t in got])

for simd in ('c', 'asm'):
    got = module(UNMAPPED, simd).jump_table(B + 0x18, B, B + 4 * len(UNMAPPED))
    check(f'zero-page  simd={simd}', got == [B + 0x20, B + 0x24, B + 0x28], got and [hex(t) for t in got])

# table_base_ahead: the ADR target is one of this table's own case targets; main()'s ADR rule adds in-text targets
# as boundaries, which used to cut the switch from its guard. The same rule must skip a table base.
m = module(GUARD, 'c')
w = GUARD[3]
imm = ((w >> 5) & 0x7FFFF) << 2 | ((w >> 29) & 3)
if imm & (1 << 20):
    imm -= 1 << 21
base = B + 0x0C + imm
got = m.jump_table(B + 0x14, B, B + 4 * len(GUARD))
would_boundary = m.in_text(base) and not m.table_base_ahead(3, w & 31)
check('base-ahead', got == [B + 0x18, B + 0x1c, B + 0x20] and base in got and not would_boundary,
      f'base={hex(base)} cases={got and [hex(t) for t in got]} boundary={would_boundary}')

for simd in ('c', 'asm'):
    got = module(SUB_INDEX, simd).jump_table(B + 0x24, B + 0x10, B + 4 * len(SUB_INDEX))
    check(f'sub-index  simd={simd}', got == [B + 0x50, B + 0x54, B + 0x58], got and [hex(t) for t in got])

sys.exit(1 if bad else 0)
