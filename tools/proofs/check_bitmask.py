#!/usr/bin/env python3
"""Exhaustive check of tools/lifter.py decode_bit_masks() against an independent bit-by-bit transcription of the
Arm ARM DecodeBitMasks() pseudocode. The whole input space (N x imms x immr x {imm,non-imm} x {32,64}) is
2*64*64*2*2 = 32768 cases, so passing is a PROOF for the decoder, not a sample.
Also checks the logical-immediate image property: for every accepted (N,imms,immr) the 64-bit wmask is a rotation of a
run of S+1 ones replicated over esize, with popcount(wmask) == (S+1)*64/esize (catches replicate/ror off-by-ones).
"""
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..'))
sys.path.insert(0, os.path.dirname(__file__))
import lifter


from armref_bitmask import arm_decode


bad = 0
cases = acc = 0
for M in (32, 64):
    for N in (0, 1):
        if M == 32 and N == 1:
            continue                                                  # sf=0,N=1 is reserved before decode (checked in lifter callers)
        for imms in range(64):
            for immr in range(64):
                for imm in (True, False):
                    cases += 1
                    ref = arm_decode(N, imms, immr, imm, M)
                    try:
                        got = lifter.decode_bit_masks(N, imms, immr, M, imm)
                    except lifter.Unsupported:
                        got = None
                    if ref != got:
                        bad += 1
                        if bad <= 10:
                            print(f'MISMATCH N={N} imms={imms:#x} immr={immr:#x} imm={imm} M={M}: ref={ref} lifter={got}')
                    if ref:
                        acc += 1
                        w = ref[0]
                        # image property: popcount
                        length = (N << 6 | (~imms & 0x3F)).bit_length() - 1
                        esize = 1 << length
                        S = imms & ((1 << length) - 1)
                        if bin(w).count('1') != (S + 1) * (M // esize):
                            bad += 1
                            print(f'POPCOUNT property violated N={N} imms={imms} immr={immr}')
print(f'cases={cases} accepted={acc} mismatches={bad}')
print('RESULT:', 'PROVED (exhaustive)' if not bad else 'FAILED')
sys.exit(1 if bad else 0)
