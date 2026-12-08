#!/usr/bin/env python3
"""The native FSR 4 for Linux: the app's constants (runtime/ui/fsr_install.h), the build script, the release workflow, the
loader in fsr.c and the CI all name the same files and the same release. Static checks (no network, no GPU, no game).

A mismatch here is how "Install FSR 4" would silently 404 for players: the app downloads FSR_NATIVE_ASSET from the release
FSR_NATIVE_TAG, the workflow publishes what the script wrote, and fsr.c dlopens FSR_NATIVE_FILE from FSR_NATIVE_DIR.
"""

import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
HEADER = ROOT / "runtime" / "ui" / "fsr_install.h"
SCRIPT = ROOT / "tools" / "build_fsr_native.sh"
WORKFLOW = ROOT / ".github" / "workflows" / "fsr-native.yml"
FSR_C = ROOT / "runtime" / "nvn" / "vulkan" / "fsr.c"
INSTALL_MM = ROOT / "runtime" / "ui" / "fsr_install.mm"
GITIGNORE = ROOT / ".gitignore"
CI = ROOT / ".github" / "workflows" / "ci.yml"
NOTICES = ROOT / "THIRD_PARTY_NOTICES.md"


def macros(text):
    return dict(re.findall(r'^#define (FSR_NATIVE_\w+) "(.*)"', text, re.M))


def check_header(m):
    for k in ("FSR_NATIVE_TAG", "FSR_NATIVE_ASSET", "FSR_NATIVE_SUMS", "FSR_NATIVE_FILE", "FSR_NATIVE_DIR"):
        assert m.get(k), "fsr_install.h lost %s" % k
    assert m["FSR_NATIVE_FILE"] == "amd_fidelityfx_upscaler_vk.so", "fsr.c loads amd_fidelityfx_upscaler_vk.so"
    assert m["FSR_NATIVE_ASSET"].endswith("linux-x86_64.so"), "the asset is the x86-64 library"
    assert m["FSR_NATIVE_SUMS"] == "SHA256SUMS", "the update path's checksum file is named SHA256SUMS"
    # the release tag must not look like an app release (update_tags.h ranks these; tools/test_fsr_install.cpp checks it)
    assert not re.match(r"^(v\d|beta_\d)", m["FSR_NATIVE_TAG"]), "the component tag %s looks like an app release" % m["FSR_NATIVE_TAG"]


def check_script(text):
    # names come from the header, never typed twice
    assert "FSR_NATIVE_ASSET" in text and "FSR_NATIVE_SUMS" in text and "runtime/ui/fsr_install.h" in text, (
        "build_fsr_native.sh does not read the asset and checksum names from fsr_install.h")
    for name in ("FSR4UP_COMMIT", "VULKAN_HEADERS_COMMIT"):
        m = re.search(r"^%s=([0-9a-f]+)" % name, text, re.M)
        assert m and len(m.group(1)) == 40, "%s is not a full 40-hex commit pin" % name
    fetches = re.findall(r"fetch -q --depth 1 origin \"\$(\w+)\"", text)
    assert sorted(fetches) == ["FSR4UP_COMMIT", "VULKAN_HEADERS_COMMIT"], "the sources are not fetched by their pinned commit: %r" % fetches
    assert text.count("rev-parse HEAD") >= 4, "the fetched commits are not verified"
    assert "tools/fetch_fsr.sh" in text, "AMD's DLL does not come from the sha256-pinned fetch_fsr.sh"
    assert "VULKAN_HEADERS_DIR" in text, "the script no longer proves the pinned Vulkan headers were used"
    for sym in ("ffxCreateContext", "ffxDestroyContext", "ffxQuery", "ffxDispatch"):
        assert sym in text, "the script does not check the library exports %s" % sym


def check_workflow(text, m):
    assert "workflow_dispatch" in text and "on:\n  workflow_dispatch" in text, "the workflow is no longer manual"
    assert "runtime/ui/fsr_install.h" in text and "FSR_NATIVE_TAG" in text, "the workflow does not read the tag from fsr_install.h"
    assert "tools/build_fsr_native.sh" in text, "the workflow does not run the build script"
    assert m["FSR_NATIVE_ASSET"] in text, "the glibc check names another file than FSR_NATIVE_ASSET"
    assert "--prerelease" in text and "--latest=false" in text, "the component release must not become the latest app release"
    assert "--clobber" not in text, "the workflow replaces a published release: the app trusts that release's SHA256SUMS"
    assert "gh release view" in text and "already exists" in text, "the workflow does not refuse an existing release"
    assert "ubuntu-22.04" in text.split("publish:")[0], "the library is not built on the oldest supported glibc"
    assert "2.35" in text, "the glibc floor check is gone"


def check_loader(fsr_c, install_mm, m):
    assert '"%s/fsr"' % "%s" in fsr_c and m["FSR_NATIVE_DIR"] == "fsr", "fsr.c does not probe <data folder>/fsr/"
    assert "amd_fidelityfx_upscaler_vk.so" in fsr_c, "fsr.c does not load the native library name"
    assert "FSR_NATIVE_DIR" in install_mm and "FSR_NATIVE_FILE" in install_mm, "the installer does not use the shared names"
    assert "update_asset_url_ok" in (ROOT / "runtime" / "ui" / "fsr_install.h").read_text(encoding="utf-8"), (
        "the download URL is no longer restricted to this project's releases")


def main():
    header = HEADER.read_text(encoding="utf-8")
    m = macros(header)
    check_header(m)
    check_script(SCRIPT.read_text(encoding="utf-8"))
    check_workflow(WORKFLOW.read_text(encoding="utf-8"), m)
    check_loader(FSR_C.read_text(encoding="utf-8"), INSTALL_MM.read_text(encoding="utf-8"), m)
    assert "/fsr/" in GITIGNORE.read_text(encoding="utf-8").splitlines(), ".gitignore lacks /fsr/ (a dev checkout's data folder)"
    assert "test_fsr_install.cpp" in CI.read_text(encoding="utf-8"), "ci.yml does not run tools/test_fsr_install.cpp"
    notices = NOTICES.read_text(encoding="utf-8")
    assert "fsr4up" in notices.lower(), "THIRD_PARTY_NOTICES.md does not credit fsr4up-vk"
    print("OK: native FSR 4: constants, script, workflow, loader, CI and notices agree (release %s)" % m["FSR_NATIVE_TAG"])


if __name__ == "__main__":
    main()
