#!/usr/bin/env python3
"""Differential test of the REAL tools/lifter.py + runtime/cpu.h against the independent oracle in armref.py.

For random A64 words of every integer data-processing class (ADR/ADRP, ADD/SUB imm/shifted/extended, logical imm/
shifted, MOVN/Z/K, SBFM/BFM/UBFM, EXTR, ADC/SBC, CCMP/CCMN, CSEL/CSINC/CSINV/CSNEG, RBIT/REV*/CLZ/CLS,
UDIV/SDIV/shifts, MADD/MSUB/*MADDL/*MSUBL/*MULH): lift the word, compile the generated C against runtime/cpu.h,
run it on edge+random register states through ctypes, and compare ALL registers/SP/NZCV with the oracle.
A word the oracle accepts but the lifter rejects is reported as a coverage gap (not a failure).
Usage: python3 tools/proofs/diff_lift.py [words_per_class] [states_per_word]
"""
import atexit, ctypes, os, random, shutil, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, '..', '..')
sys.path.insert(0, os.path.join(ROOT, 'tools'))
sys.path.insert(0, HERE)
import lifter
from armref import ref_exec, M64

PER_CLASS = int(sys.argv[1]) if len(sys.argv) > 1 else 400
STATES = int(sys.argv[2]) if len(sys.argv) > 2 else 12
PC = 0x7100123450
rng = random.Random(0xA64)

# (name, fixed-bit mask, value) -- free bits are randomized. Values per the Arm ARM top-level encodings.
CLASSES = [
    ('adr/adrp',       0x1F000000, 0x10000000),
    ('addsub_imm',     0x1F800000, 0x11000000),
    ('logical_imm',    0x1F800000, 0x12000000),
    ('movewide',       0x1F800000, 0x12800000),
    ('bitfield',       0x1F800000, 0x13000000),
    ('extr',           0x1F800000, 0x13800000),
    ('logical_shift',  0x1F000000, 0x0A000000),
    ('addsub_shift',   0x1F200000, 0x0B000000),
    ('addsub_ext',     0x1FE00000, 0x0B200000),
    ('adc/sbc',        0x1FE0FC00, 0x1A000000),
    ('ccmp_reg',       0x1FE00800, 0x1A400000),
    ('ccmp_imm',       0x1FE00800, 0x1A400800),
    ('csel',           0x1FE00000, 0x1A800000),
    ('dp1',            0x5FE00000, 0x5AC00000),
    ('dp2',            0x5FE00000, 0x1AC00000),
    ('dp3',            0x1F000000, 0x1B000000),
]
EDGE = [0, 1, 2, 0x7F, 0x80, 0xFF, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF, 0x100000000, 0xFFFFFFFF00000000,
        0x7FFFFFFFFFFFFFFF, 0x8000000000000000, M64, M64 - 1, 0x00000000FFFF0000, 0x5555555555555555, 0xAAAAAAAAAAAAAAAA]


def rv():
    r = rng.random()
    if r < .5:
        return rng.choice(EDGE)
    if r < .6:
        return rng.choice(EDGE) ^ (1 << rng.randrange(64))
    return rng.getrandbits(64)


def rand_state():
    return {'x': [rv() for _ in range(31)], 'sp': rv() & ~0xF if rng.random() < .5 else rv(), 'nzcv': rng.getrandbits(4) << 28}


# ---- pick words: oracle must accept (so we only compare meaningful encodings)
probe = {'x': [0] * 31, 'sp': 0, 'nzcv': 0}
words, per = [], {}
for name, m, v in CLASSES:
    got, tries = 0, 0
    while got < PER_CLASS and tries < PER_CLASS * 400:
        tries += 1
        w = (rng.getrandbits(32) & ~m) | v
        if ref_exec(w, PC, probe) is None:
            continue
        words.append((name, w))
        got += 1
    per[name] = got

# ---- lift
funcs, gaps, lifted = [], {}, []
lf = lifter.Lifter(0, simd='c')
# DIFF_LIFT_MUTANT='old=>new': textually corrupt every lifted statement (self-test: the run MUST then fail)
_mut = os.environ.get('DIFF_LIFT_MUTANT')
if _mut:
    _old, _new = _mut.split('=>')
    _lift = lf.lift

    def _mlift(w, pc):
        i = _lift(w, pc)
        if i.kind == 'op':
            i.code = i.code.replace(_old, _new)
        return i
    lf.lift = _mlift
for name, w in words:
    try:
        ins = lf.lift(w, PC)
    except lifter.Unsupported as e:
        gaps.setdefault(name, []).append((w, str(e)))
        continue
    if ins.kind != 'op':
        gaps.setdefault(name, []).append((w, 'kind=' + ins.kind))
        continue
    lifted.append((name, w, len(funcs)))
    funcs.append(ins.code)

# ---- compile
src = ['#include <stdint.h>', '#include <string.h>', '#include "cpu.h"']
for i, code in enumerate(funcs):
    src.append(f'static void f{i}(Cpu *c) {{ {code} }}')
src.append('static void (*const tab[])(Cpu *) = {' + ','.join(f'f{i}' for i in range(len(funcs))) + '};')
src.append('''void run(int i, uint64_t *st) { Cpu c; memset(&c, 0, sizeof c);
  memcpy(c.x, st, 31 * 8); c.sp = st[31]; c.nzcv = st[32]; tab[i](&c);
  memcpy(st, c.x, 31 * 8); st[31] = c.sp; st[32] = c.nzcv; }''')
tmp = tempfile.mkdtemp(prefix='difflift_')
atexit.register(shutil.rmtree, tmp, ignore_errors=True)
cfile, so = os.path.join(tmp, 'lift.c'), os.path.join(tmp, 'lift.so')
open(cfile, 'w').write('\n'.join(src))
cc = os.environ.get('CC', 'clang')
r = subprocess.run([cc, '-O0', '-std=gnu11', '-shared', '-fPIC', '-w', '-I', os.path.join(ROOT, 'runtime'), cfile, '-o', so],
                   capture_output=True, text=True)
if r.returncode:
    print(r.stderr[:3000])
    sys.exit(2)
lib = ctypes.CDLL(so)
lib.run.argtypes = [ctypes.c_int, ctypes.POINTER(ctypes.c_uint64)]

# ---- run + compare
bad = checks = 0
byclass = {}
for name, w, idx in lifted:
    for _ in range(STATES):
        st = rand_state()
        want = ref_exec(w, PC, st)
        buf = (ctypes.c_uint64 * 33)(*(st['x'] + [st['sp'], st['nzcv']]))
        lib.run(idx, buf)
        got = {'x': list(buf[:31]), 'sp': buf[31], 'nzcv': buf[32]}
        checks += 1
        byclass.setdefault(name, [0, 0])[0] += 1
        if got != want:
            bad += 1
            byclass[name][1] += 1
            if bad <= 12:
                diff = [f'x{i}: lifted={got["x"][i]:#x} oracle={want["x"][i]:#x}' for i in range(31) if got['x'][i] != want['x'][i]]
                if got['sp'] != want['sp']:
                    diff.append(f'sp: lifted={got["sp"]:#x} oracle={want["sp"]:#x}')
                if got['nzcv'] != want['nzcv']:
                    diff.append(f'nzcv: lifted={got["nzcv"]:#x} oracle={want["nzcv"]:#x}')
                print(f'MISMATCH [{name}] word={w:#010x} code={funcs[idx]!r}\n   in x={[hex(v) for v in st["x"][:5]]}.. sp={st["sp"]:#x} nzcv={st["nzcv"]:#x}\n   ' + '; '.join(diff[:4]))

print(f'words: {len(lifted)} lifted / {len(words)} oracle-valid; state checks: {checks}; mismatches: {bad}')
for name, _, _ in CLASSES:
    c = byclass.get(name, [0, 0])
    g = len(gaps.get(name, []))
    print(f'  {name:14s} checks={c[0]:6d} mismatches={c[1]:3d} lifter-gaps={g}')
for name, gl in gaps.items():
    for w, why in gl[:2]:
        print(f'  GAP [{name}] {w:#010x}: {why}')
print('RESULT:', 'TESTED OK (not a proof): lifter+cpu.h == oracle on all sampled encodings' if not bad else 'FAILED')
sys.exit(1 if bad else 0)
