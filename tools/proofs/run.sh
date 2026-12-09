#!/bin/sh
# One command: all lifter/ALU checks. Needs python3 + z3-solver (pip install z3-solver) and clang or gcc.
set -e
here=$(cd "$(dirname "$0")" && pwd); root=$here/../..
python3 "$here/prove_alu.py"
python3 "$here/check_bitmask.py"
cc=${CC:-clang}; out=${TMPDIR:-/tmp}/diff_alu.$$
$cc -O2 -std=gnu11 -I"$root/runtime" "$here/diff_alu.c" -o "$out" && "$out"; rc=$?; rm -f "$out"; exit $rc
