#!/usr/bin/env python3
"""gen.split_hot: the profile-listed functions (Task 4's hot list: "0x<guest address> <samples>" lines,
highest first) that get their own -O2 files (Makefile GENFLAGS_HOT), and the ones that stay with the
normal files. No game files needed (unlike test_lift.py).

  python3 tools/test_gen_hot.py
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import gen  # noqa: E402

hot, cold, missing = gen.split_hot([0x10, 0x20, 0x30, 0x40], {0x20, 0x40, 0x99}, {0x10: 5, 0x20: 5, 0x30: 5, 0x40: 500}, 100)
assert (hot, cold, missing) == ([0x20], [0x10, 0x30, 0x40], 1)  # 0x40 too big, 0x99 not a function start
assert gen.split_hot([0x10], set(), {0x10: 5}, 100) == ([], [0x10], 0)
print('all checks passed')
