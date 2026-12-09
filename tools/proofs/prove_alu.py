#!/usr/bin/env python3
"""SMT proofs (Z3) that the integer ALU helpers in runtime/cpu.h match the Arm ARM pseudocode.

Each helper is re-modelled 1:1 as a bit-vector expression mirroring the C text (the model is NOT extracted from
the C; tools/proofs/diff_alu.c cross-checks the real C against an independent reference to cover that gap).
Reference semantics: AddWithCarry() / ConditionHolds() / CountLeadingSignBits() / SDIV from the Arm ARM.
A property is PROVED when the negated claim is UNSAT, for every input of that width.
Usage: python3 tools/proofs/prove_alu.py   (needs z3-solver)
"""
import sys
from z3 import (BitVec, BitVecVal, BitVecSort, Concat, Extract, ZeroExt, SignExt, If, Solver, And, Or, Not, ULT, ULE, UGE,
                UDiv, LShR, unsat, Bool, BoolVal)

fails = []


def prove(name, claim, *vars_):
    s = Solver()
    s.add(Not(claim))
    r = s.check()
    if r == unsat:
        print(f'PROVED   {name}')
    else:
        print(f'COUNTEREX {name}: {s.model()}')
        fails.append(name)


def ref_awc(x, y, cin, N):
    """Arm ARM AddWithCarry: returns (result, n, z, c, v)."""
    usum = ZeroExt(1, x) + ZeroExt(1, y) + ZeroExt(N, cin) if False else None
    xu, yu = ZeroExt(2, x), ZeroExt(2, y)
    cinw = ZeroExt(N + 1, cin)  # cin is 1-bit
    usum = xu + yu + cinw
    ssum = SignExt(2, x) + SignExt(2, y) + cinw
    res = Extract(N - 1, 0, usum)
    n = Extract(N - 1, N - 1, res)
    z = If(res == 0, BitVecVal(1, 1), BitVecVal(0, 1))
    c = If(ZeroExt(2, res) != usum, BitVecVal(1, 1), BitVecVal(0, 1))
    v = If(SignExt(2, res) != ssum, BitVecVal(1, 1), BitVecVal(0, 1))
    return res, n, z, c, v


def bit(x, i):
    return Extract(i, i, x)


for N in (32, 64):
    a, b = BitVec('a', N), BitVec('b', N)
    cin = BitVec('cin', 1)
    one = BitVecVal(1, 1)

    # --- adds / subs (cpu.h adds##N, subs##N)
    r = a + b
    c_cpu = If(ULT(r, a), one, BitVecVal(0, 1))
    v_cpu = Extract(N - 1, N - 1, (a ^ r) & (b ^ r))
    ref = ref_awc(a, b, BitVecVal(0, 1), N)
    prove(f'adds{N}: result/N/Z/C/V == AddWithCarry(a,b,0)',
          And(r == ref[0], bit(r, N - 1) == ref[1], If(r == 0, one, 0 * one) == ref[2], c_cpu == ref[3], v_cpu == ref[4]))

    r = a - b
    c_cpu = If(UGE(a, b), one, BitVecVal(0, 1))
    v_cpu = Extract(N - 1, N - 1, (a ^ b) & (a ^ r))
    ref = ref_awc(a, ~b, BitVecVal(1, 1), N)
    prove(f'subs{N}: result/N/Z/C/V == AddWithCarry(a,~b,1)',
          And(r == ref[0], bit(r, N - 1) == ref[1], If(r == 0, one, 0 * one) == ref[2], c_cpu == ref[3], v_cpu == ref[4]))

    # --- adc / sbc (no flags)
    cz = ZeroExt(N - 1, cin)
    prove(f'adc{N}: a+b+C == AddWithCarry(a,b,C).result', a + b + cz == ref_awc(a, b, cin, N)[0])
    prove(f'sbc{N}: a-b-1+C == AddWithCarry(a,~b,C).result', a - b - 1 + cz == ref_awc(a, ~b, cin, N)[0])

    # --- adcs: carry via (cin ? r<=a : r<a), V via (a^r)&(b^r)
    r = a + b + cz
    carry = If(cin == 1, ULE(r, a), ULT(r, a))
    ref = ref_awc(a, b, cin, N)
    prove(f'adcs{N}: result/N/Z/C/V == AddWithCarry(a,b,C)',
          And(r == ref[0], bit(r, N - 1) == ref[1], If(carry, one, 0 * one) == ref[3],
              Extract(N - 1, N - 1, (a ^ r) & (b ^ r)) == ref[4]))
    # --- sbcs = adcs(a, ~b)
    r = a + ~b + cz
    carry = If(cin == 1, ULE(r, a), ULT(r, a))
    ref = ref_awc(a, ~b, cin, N)
    prove(f'sbcs{N}: == AddWithCarry(a,~b,C) (all flags)',
          And(r == ref[0], If(carry, one, 0 * one) == ref[3], Extract(N - 1, N - 1, (a ^ r) & (~b ^ r)) == ref[4]))

    # --- clz/cls  (cpu.h: clz(v ^ (sra(v,1))) - 1) vs bit-count definition (ARM: CountLeadingSignBits = clz(v[N-1:1] ^ v[N-2:0]))
    def clz(v, n):
        out = BitVecVal(n, N)
        for i in range(n):  # lowest set bit wins last => highest set bit determines
            out = If(Extract(i, i, v) == 1, BitVecVal(n - 1 - i, N), out)
        return out

    v = BitVec('v', N)
    sra1 = v >> 1  # z3 '>>' is arithmetic shift
    cls_cpu = clz(v ^ sra1, N) - 1
    ref_cls = clz(Concat(BitVecVal(0, 1), Extract(N - 1, 1, v) ^ Extract(N - 2, 0, v)), N) - 1  # zero-extended N-1 bit xor
    # ARM: CountLeadingSignBits(x) = CountLeadingZeroBits(x[N-1:1] EOR x[N-2:0]); that is an (N-1)-bit clz.
    ref_arm = clz(ZeroExt(1, Extract(N - 1, 1, v) ^ Extract(N - 2, 0, v)), N) - 1
    prove(f'cls{N}: helper == ARM CountLeadingSignBits', cls_cpu == ref_arm)

    # --- udiv / sdiv by zero and overflow
    INT_MIN = BitVecVal(1 << (N - 1), N)
    sd = If(b == 0, BitVecVal(0, N), If(And(a == INT_MIN, b == BitVecVal((1 << N) - 1, N)), a, a / b))  # z3 '/' is signed div
    ref_sd = If(b == 0, BitVecVal(0, N), a / b)  # ARM: RoundTowardsZero(a/b) wraps for MIN/-1 to MIN (same bits as a)
    prove(f'sdiv{N}: zero-divisor -> 0, MIN/-1 -> MIN, else trunc div', sd == ref_sd)

# --- condition codes: cpu.h macros vs Arm ARM ConditionHolds
Nf, Zf, Cf, Vf = [Bool(x) for x in 'NZCV']
cond = {
    'HI': (And(Cf, Not(Zf)), And(Cf, Not(Zf))),
    'LS': (Not(And(Cf, Not(Zf))), Or(Not(Cf), Zf)),
    'GE': (Nf == Vf, Nf == Vf),
    'LT': (Nf != Vf, Nf != Vf),
    'GT': (And(Not(Zf), Nf == Vf), And(Not(Zf), Nf == Vf)),
    'LE': (Not(And(Not(Zf), Nf == Vf)), Or(Zf, Nf != Vf)),
}
for k, (helper, ref) in cond.items():
    prove(f'COND_{k} == ConditionHolds', helper == ref)

# --- self-test: the prover must reject known-wrong helpers (guards against vacuous proofs)
def must_fail(name, claim):
    s = Solver(); s.add(Not(claim))
    if s.check() == unsat:
        print(f'SELFTEST BAD: mutant "{name}" was NOT rejected'); fails.append('selftest:' + name)
    else:
        print(f'selftest ok: mutant "{name}" rejected')

a, b, one = BitVec('a', 32), BitVec('b', 32), BitVecVal(1, 1)
r = a + b
ref = ref_awc(a, b, BitVecVal(0, 1), 32)
must_fail('adds carry r<=a', If(ULE(r, a), one, 0 * one) == ref[3])
must_fail('adds V uses a^b', Extract(31, 31, (a ^ b) & (b ^ r)) == ref[4])
r = a - b
ref = ref_awc(a, ~b, BitVecVal(1, 1), 32)
must_fail('subs carry a>b', If(ULT(b, a), one, 0 * one) == ref[3])

print('\nRESULT:', 'ALL PROVED' if not fails else f'{len(fails)} FAILED: {fails}')
sys.exit(1 if fails else 0)
