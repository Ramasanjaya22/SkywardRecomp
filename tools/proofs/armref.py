"""Independent Python model of the AArch64 integer data-processing instructions, written from the Arm ARM
encodings + pseudocode (NOT from tools/lifter.py). Used by diff_lift.py as the oracle.

ref_exec(word, pc, st) -> new state or None if the word is unallocated/out of scope.
State: dict(x=[31 ints], sp=int, nzcv=int in bits 31..28).
"""
from armref_bitmask import arm_decode

M64 = (1 << 64) - 1


def mask(n):
    return (1 << n) - 1


def sx(v, n):
    v &= mask(n)
    return v - (1 << n) if v >> (n - 1) else v


def bf(w, hi, lo):
    return (w >> lo) & mask(hi - lo + 1)


def awc(x, y, cin, N):
    usum = x + y + cin
    ssum = sx(x, N) + sx(y, N) + cin
    res = usum & mask(N)
    n, z, c, v = res >> (N - 1), int(res == 0), int(res != usum), int(sx(res, N) != ssum)
    return res, (n << 3 | z << 2 | c << 1 | v) << 28


def cond_holds(cond, nzcv):
    N, Z, C, V = (nzcv >> 31) & 1, (nzcv >> 30) & 1, (nzcv >> 29) & 1, (nzcv >> 28) & 1
    t = cond >> 1
    r = [Z == 1, C == 1, N == 1, V == 1, C == 1 and Z == 0, N == V, N == V and Z == 0, True][t]
    return (not r) if (cond & 1 and cond != 15) else r


def shift_val(v, typ, amt, N):
    v &= mask(N)
    if typ == 0:
        return (v << amt) & mask(N)
    if typ == 1:
        return v >> amt
    if typ == 2:
        return (sx(v, N) >> amt) & mask(N)
    amt %= N
    return ((v >> amt) | (v << (N - amt))) & mask(N) if amt else v


def ror(v, r, N):
    return shift_val(v, 3, r, N)


def rev_bytes(v, nbytes):
    return int.from_bytes(v.to_bytes(nbytes, 'little'), 'big')


def ref_exec(w, pc, st):
    x, sp, nzcv = list(st['x']), st['sp'], st['nzcv']
    sf = w >> 31
    N = 64 if sf else 32
    rd, rn, rm = w & 31, (w >> 5) & 31, (w >> 16) & 31

    def R(n):                       # Xn/Wn, 31 = zero
        return 0 if n == 31 else x[n] & mask(N)

    def RS(n):                      # Xn|SP
        return (sp if n == 31 else x[n]) & mask(N)

    def Wr(n, v, use_sp=False):
        nonlocal sp
        v &= mask(N)
        if n == 31:
            if use_sp:
                sp = v
        else:
            x[n] = v

    op = None
    # ---- data processing (immediate)
    if bf(w, 28, 24) == 0b10000:                       # ADR / ADRP
        imm = sx(bf(w, 23, 5) << 2 | bf(w, 30, 29), 21)
        x_ = (pc & ~0xFFF) + (imm << 12) if sf else pc + imm
        N = 64
        Wr(rd, x_ & M64)
    elif bf(w, 28, 23) == 0b100010:                    # ADD/SUB imm
        subop, S, sh = bf(w, 30, 30), bf(w, 29, 29), bf(w, 22, 22)
        imm = bf(w, 21, 10) << (12 if sh else 0)
        a = RS(rn)
        b = imm if not subop else (~imm) & mask(N)
        res, fl = awc(a, b, subop, N)
        if S:
            nzcv = fl
            Wr(rd, res)
        else:
            Wr(rd, res, True)
    elif bf(w, 28, 23) == 0b100100:                    # logical imm
        opc, Nb = bf(w, 30, 29), bf(w, 22, 22)
        if not sf and Nb:
            return None
        d = arm_decode(Nb, bf(w, 15, 10), bf(w, 21, 16), True, N)
        if d is None:
            return None
        imm = d[0]
        a = R(rn)
        res = [a & imm, a | imm, a ^ imm, a & imm][opc]
        if opc == 3:
            nzcv = ((res >> (N - 1)) << 3 | int(res == 0) << 2) << 28
            Wr(rd, res)
        else:
            Wr(rd, res, True)
    elif bf(w, 28, 23) == 0b100101:                    # move wide
        opc, hw, imm16 = bf(w, 30, 29), bf(w, 22, 21), bf(w, 20, 5)
        if opc == 1 or (not sf and hw > 1):
            return None
        pos = hw * 16
        if opc == 0:
            Wr(rd, ~(imm16 << pos))
        elif opc == 2:
            Wr(rd, imm16 << pos)
        else:
            cur = R(rd)
            Wr(rd, (cur & ~(0xFFFF << pos)) | (imm16 << pos))
    elif bf(w, 28, 23) == 0b100110:                    # bitfield
        opc, Nb, immr, imms = bf(w, 30, 29), bf(w, 22, 22), bf(w, 21, 16), bf(w, 15, 10)
        if opc == 3 or Nb != sf or (not sf and (immr >= 32 or imms >= 32)):
            return None
        d = arm_decode(Nb, imms, immr, False, N)
        if d is None:
            return None
        wmask, tmask = d
        dst = R(rd) if opc == 1 else 0
        src = R(rn)
        bot = (dst & ~wmask | ror(src, immr, N) & wmask) & mask(N)
        top = mask(N) if (opc == 0 and (src >> imms) & 1) else (dst if opc == 1 else 0)
        Wr(rd, (top & ~tmask) | (bot & tmask))
    elif bf(w, 28, 23) == 0b100111:                    # EXTR
        if bf(w, 30, 29) or bf(w, 22, 22) != sf or bf(w, 21, 21) or (not sf and bf(w, 15, 10) >= 32):
            return None
        lsb = bf(w, 15, 10)
        cat = (R(rn) << N) | R(rm)
        Wr(rd, cat >> lsb)
    # ---- data processing (register)
    elif bf(w, 28, 24) == 0b01010:                     # logical shifted
        opc, sh, inv, amt = bf(w, 30, 29), bf(w, 23, 22), bf(w, 21, 21), bf(w, 15, 10)
        if not sf and amt >= 32:
            return None
        b = shift_val(R(rm), sh, amt, N)
        if inv:
            b = ~b & mask(N)
        a = R(rn)
        res = [a & b, a | b, a ^ b, a & b][opc]
        if opc == 3:
            nzcv = ((res >> (N - 1)) << 3 | int(res == 0) << 2) << 28
        Wr(rd, res)
    elif bf(w, 28, 24) == 0b01011:                     # add/sub shifted / extended
        subop, S = bf(w, 30, 30), bf(w, 29, 29)
        if bf(w, 21, 21) == 0:
            sh, amt = bf(w, 23, 22), bf(w, 15, 10)
            if sh == 3 or (not sf and amt >= 32):
                return None
            a, b = R(rn), shift_val(R(rm), sh, amt, N)
            use_sp = False
        else:
            if bf(w, 23, 22) or bf(w, 12, 10) > 4:
                return None
            ext, amt = bf(w, 15, 13), bf(w, 12, 10)
            src = x[rm] & M64 if rm != 31 else 0
            v = {0: src & 0xFF, 1: src & 0xFFFF, 2: src & 0xFFFFFFFF, 3: src,
                 4: sx(src, 8), 5: sx(src, 16), 6: sx(src, 32), 7: src}[ext]
            a, b = RS(rn), (v << amt) & mask(N)
            use_sp = not S
        if subop:
            b = ~b & mask(N)
        res, fl = awc(a, b, subop, N)
        if S:
            nzcv = fl
        Wr(rd, res, use_sp)
    elif bf(w, 28, 21) == 0b11010000:                  # ADC/SBC
        subop, S = bf(w, 30, 30), bf(w, 29, 29)
        if bf(w, 15, 10):
            return None
        b = R(rm)
        if subop:
            b = ~b & mask(N)
        res, fl = awc(R(rn), b, (nzcv >> 29) & 1, N)
        if S:
            nzcv = fl
        Wr(rd, res)
    elif bf(w, 28, 21) == 0b11010010:                  # CCMP/CCMN
        subop, S, cond, imm_form = bf(w, 30, 30), bf(w, 29, 29), bf(w, 15, 12), bf(w, 11, 11)
        if not S or bf(w, 10, 10) or bf(w, 4, 4):
            return None
        if cond_holds(cond, nzcv):
            b = rm if imm_form else R(rm)
            if subop:
                b = ~b & mask(N)
            _, nzcv = awc(R(rn), b, subop, N)
        else:
            nzcv = (w & 15) << 28
    elif bf(w, 28, 21) == 0b11010100:                  # CSEL family
        subop, S, cond, o2 = bf(w, 30, 30), bf(w, 29, 29), bf(w, 15, 12), bf(w, 11, 10)
        if S or o2 > 1:
            return None
        if cond_holds(cond, nzcv):
            res = R(rn)
        else:
            b = R(rm)
            res = [b, b + 1, ~b, -b][subop * 2 + o2]
        Wr(rd, res)
    elif bf(w, 28, 21) == 0b11010110:                  # 1-source / 2-source
        if bf(w, 29, 29):
            return None
        if bf(w, 30, 30):
            opcode = bf(w, 15, 10)
            if bf(w, 20, 16):
                return None
            a = R(rn)
            if opcode == 0:
                res = int(format(a, f'0{N}b')[::-1], 2)
            elif opcode == 1:
                res = int.from_bytes(b''.join(a.to_bytes(N // 8, 'little')[i:i + 2][::-1] for i in range(0, N // 8, 2)), 'little')
            elif opcode == 2:
                if sf:
                    bs = a.to_bytes(8, 'little')
                    res = int.from_bytes(bs[0:4][::-1] + bs[4:8][::-1], 'little')
                else:
                    res = rev_bytes(a, 4)
            elif opcode == 3 and sf:
                res = rev_bytes(a, 8)
            elif opcode == 4:
                res = N - a.bit_length()
            elif opcode == 5:
                s = sx(a, N)
                top = (s < 0)
                # count of consecutive bits after the sign bit equal to it
                n = 0
                for i in range(N - 2, -1, -1):
                    if ((a >> i) & 1) == int(top):
                        n += 1
                    else:
                        break
                res = n
            else:
                return None
            Wr(rd, res)
        else:
            opcode = bf(w, 15, 10)
            a, b = R(rn), R(rm)
            if opcode == 2:
                res = a // b if b else 0
            elif opcode == 3:
                sa, sb = sx(a, N), sx(b, N)
                if sb == 0:
                    res = 0
                else:
                    q = abs(sa) // abs(sb)
                    res = q if (sa < 0) == (sb < 0) else -q
            elif opcode in (8, 9, 10, 11):
                res = shift_val(a, opcode - 8, b % N, N)
            else:
                return None
            Wr(rd, res)
    elif bf(w, 28, 24) == 0b11011:                     # 3-source
        op54, op31, o0, ra = bf(w, 30, 29), bf(w, 23, 21), bf(w, 15, 15), bf(w, 14, 10)
        if op54:
            return None
        a = R(ra)
        if op31 == 0:
            p = R(rn) * R(rm)
            res = a - p if o0 else a + p
            Wr(rd, res)
        elif sf and op31 in (1, 5):
            p = (sx(R(rn), 32) * sx(R(rm), 32)) if op31 == 1 else ((R(rn) & mask(32)) * (R(rm) & mask(32)))
            Wr(rd, a - p if o0 else a + p)
        elif sf and op31 == 2 and not o0 and ra == 31:
            Wr(rd, (sx(R(rn), 64) * sx(R(rm), 64)) >> 64)
        elif sf and op31 == 6 and not o0 and ra == 31:
            Wr(rd, (R(rn) * R(rm)) >> 64)
        else:
            return None
    else:
        return None
    return {'x': x, 'sp': sp, 'nzcv': nzcv}
