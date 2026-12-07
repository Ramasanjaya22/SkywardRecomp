#!/usr/bin/env python3
"""The engineering constitution's mechanically checkable core: no unapproved stack creep.

The constitution (no React/Python production services, one package manager) is prose a human re-reads;
what can be checked by machine is checked here instead: a JS or Python service manifest appearing in the
tree (outside vendored third_party/ and build output) fails CI, as do two JS lockfiles of different
managers at once. Everything else in the constitution is judgment and stays prose.
"""
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
SKIP = {".git", "build", "third_party", "node_modules"}
MANIFESTS = ("package.json", "pyproject.toml", "requirements.txt", "Pipfile", "setup.py")
LOCKFILES = ("package-lock.json", "pnpm-lock.yaml", "yarn.lock", "bun.lockb")


def main():
    failed = 0
    locks = []
    for p in ROOT.rglob("*"):
        if any(part in SKIP for part in p.relative_to(ROOT).parts):
            continue
        if p.name in MANIFESTS:
            print(f"FAIL: {p.relative_to(ROOT)}: service manifest needs explicit approval (engineering constitution)")
            failed += 1
        if p.name in LOCKFILES:
            locks.append(p.relative_to(ROOT))
    if len({str(p.name) for p in locks}) > 1:
        print(f"FAIL: more than one JS lockfile kind: {[str(p) for p in locks]} (one package manager)")
        failed += 1
    print(f"test_stack: {failed} failed" if failed else "test_stack: no unapproved service manifests or lockfile mixes")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
