"""Independent transcription of Arm ARM DecodeBitMasks() (shared by check_bitmask.py and diff_lift.py)."""


def arm_decode(immN, imms, immr, immediate, M):
    """Direct transcription (bit lists, no shortcuts shared with lifter.py). Returns (wmask, tmask) or None if reserved."""
    notimms = [1 - ((imms >> i) & 1) for i in range(6)]            # NOT(imms), index = bit position
    top = ([immN] + [notimms[i] for i in (5, 4, 3, 2, 1, 0)])       # immN:NOT(imms) MSB first
    length = None
    for i, bt in enumerate(top):                                     # HighestSetBit
        if bt:
            length = 6 - i
            break
    if length is None or length < 1:
        return None
    levels = (1 << length) - 1
    if immediate and (imms & levels) == levels:
        return None
    S, R = imms & levels, immr & levels
    diff = (S - R) % 64
    esize = 1 << length
    d = diff & levels
    welem = (1 << (S + 1)) - 1
    telem = (1 << (d + 1)) - 1
    rot = [((welem >> ((i + R) % esize)) & 1) for i in range(esize)]  # ROR(welem, R) bitwise
    wmask = tmask = 0
    for i in range(M):
        wmask |= rot[i % esize] << i
        tmask |= ((telem >> (i % esize)) & 1) << i
    return wmask, tmask
