#!/usr/bin/env python3
"""Compile and run the pure-C capability table test (no GPU, no game files, no Vulkan), and check that no other
renderer file re-derives engine availability from the stored UPSCALE_* value.

Two builds: this host's, and one with __APPLE__ defined, which exercises the macOS gate (Vulkan-only engine ids clamp
to MetalFX) on a machine whose compiler is not macOS."""
import re
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
build = ROOT / "build"
build.mkdir(exist_ok=True)

SRC = ["-std=gnu11", "-O1", "-Wall", "-Wextra", "-Iruntime",
       "runtime/nvn/gpu_caps.c", "runtime/nvn/vulkan/dlss_why.c", "tools/test_gpu_caps.c"]

# A stored engine compared against an UPSCALE_* value re-derives engine identity outside the table, and the site drifts
# the moment a row changes. The table (the selector) and the settings serializer are the named places allowed to name
# the ids; every other file asks gpu_caps_selected*(). A plain assignment (the menu writing the user's choice) is not a
# comparison and stays.
ENGINES = r"UPSCALE_(?:BILINEAR|METALFX|FSR1|FSR_AA|FSR|DLSS|DLAA)"
COMPARED = re.compile(rf"(?:==|!=)\s*\b{ENGINES}\b|\b{ENGINES}\b\s*(?:==|!=)")
# Every source suffix a renderer decision can live in: the Objective-C backends (.m / .mm) are Metal, not a blind spot.
SCANNED = (".c", ".h", ".m", ".mm", ".cpp")
ALLOWED = {
    "runtime/nvn/gpu_caps.c",  # the table and the one selector
    "runtime/nvn/gpu_caps.h",  # the row ids (each stored value is a row id)
    "runtime/settings.c",      # a stored id <-> its ini key: the settings adapter
}


def engine_comparisons(text):
    return [(n, line) for n, line in enumerate(text.splitlines(), 1) if COMPARED.search(line)]


def scan_tree(runtime):
    """(bad, allowed) over every scanned source under `runtime`; accepted paths print as runtime/<rel>."""
    bad, allowed = [], 0
    for path in sorted(runtime.rglob("*")):
        if path.suffix not in SCANNED:
            continue
        rel = "runtime/" + path.relative_to(runtime).as_posix()
        hits = engine_comparisons(path.read_text(encoding="utf-8"))
        if rel in ALLOWED:
            allowed += len(hits)
        else:
            bad += [f"{rel}:{n}: {line.strip()}" for n, line in hits]
    return bad, allowed


def check_enumeration():
    # The scanner itself must flag a comparison and leave an assignment alone (a check that never fails is no check).
    assert engine_comparisons("if (g_settings.upscaler == UPSCALE_DLSS) x;")
    assert engine_comparisons("if (UPSCALE_FSR_AA != g_settings.upscaler) x;")
    assert not engine_comparisons("g_settings.upscaler = ui == 0 ? UPSCALE_BILINEAR : UPSCALE_SHARP;")
    # The walker must scan .m as well as .c/.h/.mm/.cpp: metal.m is exactly where a raw comparison survived the first
    # pass, so an injected .m comparison must be reported (and a non-source suffix must not be). Real files, so this
    # proves the suffix list, not just engine_comparisons().
    with tempfile.TemporaryDirectory() as td:
        tree = Path(td) / "runtime"
        (tree / "nvn").mkdir(parents=True)
        (tree / "nvn" / "metal.m").write_text("if (g_settings.upscaler == UPSCALE_FSR) return nil;\n", encoding="utf-8")
        bad, _ = scan_tree(tree)
        assert bad, "an injected .m comparison was not caught"
        (tree / "nvn" / "metal.txt").write_text("if (g_settings.upscaler == UPSCALE_FSR) return nil;\n", encoding="utf-8")
        bad, _ = scan_tree(tree)
        assert len(bad) == 1, bad  # (.txt is not source)
    bad, allowed = scan_tree(ROOT / "runtime")
    if bad:
        print("engine availability compared outside gpu_caps (use gpu_caps_selected*()):")
        print("\n".join(bad))
        return 1
    if not allowed:  # nothing found even in the named files: the scan is broken, not the tree
        print("FAIL: no engine comparison found in the named adapter files")
        return 1
    print(f"OK: {allowed} engine comparison lines, all in gpu_caps / settings.c")
    return 0


def run(args):
    r = subprocess.run(args, cwd=ROOT, capture_output=True, text=True)
    if r.stdout:
        sys.stdout.write(r.stdout)
    if r.stderr:
        sys.stderr.write(r.stderr)
    return r.returncode


def build_and_run(name, extra):
    binary = build / name
    rc = run(["cc", *SRC, *extra, "-o", str(binary)])
    if rc:
        return rc
    return run([str(binary)])


def main():
    rc = check_enumeration()
    if rc:
        return rc
    rc = build_and_run("test_gpu_caps", [])
    if rc:
        return rc
    if sys.platform != "darwin":  # the host build already has the gate on macOS
        rc = build_and_run("test_gpu_caps_macos", ["-D__APPLE__"])
    return rc


if __name__ == "__main__":
    sys.exit(main())
