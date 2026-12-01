#!/usr/bin/env python3
"""The library ids hash only DISTINCT effective flags.

GENFLAGS_HOT is GENFLAGS with -O0 replaced by -O2. At BASE GENFLAGS is already -O2, so the two lists are
identical: hashing `$(GENFLAGS) $(GENFLAGS_HOT)` changes GAMELIB_BASE_ID for no code change, and
build_cache_open (runtime/build_cache.cpp) then drops every cached object -> a full rebuild. The ids must
hash `$(GENFLAGS_ID)` = GENFLAGS plus only the flags that actually differ, so an equal hot list keeps the
old id (and the cached objects) while a real difference still invalidates.

  python tools/test_build_id.py   (GNU make on PATH; evaluates variables only, builds nothing)
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
fails = []


def check(cond, msg):
    if not cond:
        fails.append(msg)
        print('FAIL', msg)


def ev(var, extra=()):
    expr = '__id_print:\n\t@echo $(%s)' % var
    out = subprocess.check_output(
        ['make', '-f', 'Makefile', '--eval', expr, '__id_print', *extra],
        cwd=ROOT, text=True, stderr=subprocess.STDOUT,
    ).strip()
    return out


# BASE: GENFLAGS is already -O2, so GENFLAGS_HOT == GENFLAGS and the identity must be unchanged.
base_flags = ev('GENFLAGS')
check(base_flags.split(), 'GENFLAGS is not empty')
check('-O0' not in base_flags.split(), 'BASE GENFLAGS should have no -O0')
check(ev('GENFLAGS_ID') == base_flags, 'GENFLAGS_ID duplicates flags at BASE (forces a rebuild for no change)')

# A real difference must still invalidate: simulate a -O0 base; hot flags become -O2.
extra = ('GENFLAGS=-O0 -fwrapv',)  # command line overrides the := in the Makefile
hot = ev('GENFLAGS_HOT', extra)
ident = ev('GENFLAGS_ID', extra)
check('-O2' in hot.split(), '-O0 base must give -O2 hot flags')
check('-O0' in ident.split() and '-O2' in ident.split(), 'a real flag difference must enter the id')
check(ident.split().count('-fwrapv') == 1, 'a common flag must be hashed only once')

# Guard the two hash inputs themselves.
mk = open(os.path.join(ROOT, 'Makefile')).read()
check(mk.count("echo '$(GENFLAGS_ID)'") >= 1, 'GAMELIB_ID must hash GENFLAGS_ID')
check("echo '$(GENFLAGS_ID) $(GAMELIB_SHARED)'" in mk, 'GAMELIB_BASE_ID must hash GENFLAGS_ID')

if fails:
    sys.exit(1)
print('all checks passed')
