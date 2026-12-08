#!/usr/bin/env python3
"""Packaging audit for skywardextract.exe (issue #40): no UPX, onedir, no post-build PE patch, SHA256SUMS written.

Static checks only (no PyInstaller run, no game files). Antivirus flagged the helper as a generic heuristic hit;
these checks keep the packaging path from adding the usual triggers back.
"""

import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SPEC = ROOT / "tools" / "skywardextract.spec"
EXTRACT = ROOT / "tools" / "extract.py"
MAKEFILE = ROOT / "Makefile"
RELEASE = ROOT / ".github" / "workflows" / "release.yml"
RELEASE_AUTO = ROOT / ".github" / "workflows" / "release-auto.yml"
BUNDLE_MACOS = ROOT / "tools" / "bundle_macos.sh"


def extract_helper_recipe(make_text):
    start = make_text.index("\nextract-helper:")
    end = make_text.index("\nbuild/rando-venv/.extract-ok:", start)
    return make_text[start:end]


def check_spec(text):
    assert "exclude_binaries=True" in text, "skywardextract is not a onedir build (exclude_binaries missing)"
    assert "COLLECT(" in text, "skywardextract has no COLLECT step (onedir)"
    upx_flags = re.findall(r"upx\s*=\s*(\w+)", text)
    assert upx_flags and all(v == "False" for v in upx_flags), "UPX enabled in skywardextract.spec: %r" % upx_flags


def check_extractor_imports(text):
    # The CFG-off patch exists for unicorn only (tools/pe_no_cfg.py). Its absence here is only safe while this holds.
    for banned in ("unicorn", "capstone", "keystone"):
        assert not re.search(r"^\s*(import|from)\s+%s\b" % banned, text, re.M), (
            "extract.py imports %s: the extractor may need pe_no_cfg.py again" % banned)


def check_makefile(text):
    recipe = extract_helper_recipe(text)
    assert "pe_no_cfg" not in recipe, "extract-helper patches the exe header again (#40)"
    assert "PyInstaller" in recipe and "tools/skywardextract.spec" in recipe, "extract-helper recipe changed shape"


def check_release_sums(text):
    draft = text[text.index("- name: Draft release"):]
    assert re.search(r"sha256sum \* > SHA256SUMS", draft), "release.yml does not write SHA256SUMS before publishing"
    assert draft.index("sha256sum * > SHA256SUMS") < draft.index("gh release create"), (
        "SHA256SUMS is written after the release is created")


def check_release_auto(text):
    assert "> SHA256SUMS" in text, "release-auto.yml no longer writes SHA256SUMS"


def check_macos_bundle(text):
    # The start screen (runtime/ui/launcher.mm, extract_nsp) runs Resources/skywardextract/skywardextract on a picked
    # .nsp/.xci; the .app has no tools/extract.py to fall back on, so without the helper "Set up Game" stops at
    # "The extractor is missing" (v0.8.8 on macOS).
    assert "build/helper/skywardextract" in text and 'Resources/skywardextract' in text, (
        "bundle_macos.sh does not put skywardextract/ into the .app's Resources")
    assert re.search(r'\[ -x "\$EXTRACT_HELPER/skywardextract" \] \|\|', text), (
        "bundle_macos.sh does not refuse to build an .app without the extractor helper")


def check_macos_job_builds_extractor(text, name):
    dmg = re.search(r'run: make -j"\$\(sysctl -n hw\.ncpu\)" dmg', text)
    assert dmg, "%s: macOS dmg step not found" % name
    before = text[:dmg.start()]
    helpers = before[before.rindex("- name: Generator helpers"):]
    assert "extract-helper" in helpers, "%s: the macOS job builds no extract-helper before the dmg" % name


def check_macos_helper_in_workflows():
    check_macos_job_builds_extractor(RELEASE.read_text(encoding="utf-8"), "release.yml")
    check_macos_job_builds_extractor(RELEASE_AUTO.read_text(encoding="utf-8"), "release-auto.yml")


def main():
    check_spec(SPEC.read_text(encoding="utf-8"))
    check_extractor_imports(EXTRACT.read_text(encoding="utf-8"))
    check_makefile(MAKEFILE.read_text(encoding="utf-8"))
    check_release_sums(RELEASE.read_text(encoding="utf-8"))
    check_release_auto(RELEASE_AUTO.read_text(encoding="utf-8"))
    check_macos_bundle(BUNDLE_MACOS.read_text(encoding="utf-8"))
    check_macos_helper_in_workflows()
    print("OK: skywardextract packaging: onedir, UPX off, no CFG patch, SHA256SUMS written, shipped in the macOS .app")


if __name__ == "__main__":
    main()
