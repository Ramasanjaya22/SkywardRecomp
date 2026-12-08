// Native AMD FSR 4 for Linux x86-64, installed from the start screen / menu (runtime/ui/fsr_install.mm): which file
// it is, where it is downloaded from, the checks it must pass and where it lands. AMD ships FSR 4's Vulkan upscaler as a
// Windows DLL only; the release CI (.github/workflows/fsr-native.yml, tools/build_fsr_native.sh) builds the native
// amd_fidelityfx_upscaler_vk.so from AMD's own SDK DLL with the MIT-licensed fsr4up-vk and publishes it with its
// SHA256SUMS on a release of its own, so the app stays free of it until the player asks. Pure string / byte logic (no
// OS calls, platform passed in): test tools/test_fsr_install.cpp.
#pragma once
#include <cstddef>
#include <string>

#include "update_install.h"  // UP_*, update_asset_url_ok

// The release that holds the files below. Bump it when the build changes (a new fsr4up-vk commit or AMD SDK): the
// workflow, the script and the app all read this line (tools/test_fsr_native_packaging.py keeps them equal).
#define FSR_NATIVE_TAG "fsr4-native-1"
// The release file and its checksum list, and the name fsr.c loads from the data folder's fsr/ (probe in fsr.c).
#define FSR_NATIVE_ASSET "SkywardRecomp-fsr4-linux-x86_64.so"
#define FSR_NATIVE_SUMS "SHA256SUMS"
#define FSR_NATIVE_FILE "amd_fidelityfx_upscaler_vk.so"
#define FSR_NATIVE_DIR "fsr"

// Only this platform has the file: AMD's DLL is x86-64 (no ARM64), the loader path is Linux's dlopen.
static inline bool fsr_install_platform_ok(int platform) { return platform == UP_LINUX_X64; }

// A file of that release; "" for a name that could leave it (a path, empty).
static inline std::string fsr_native_url(const std::string &file) {
    if (file.empty() || file.find_first_of("/\\") != std::string::npos) return "";
    const std::string url =
        std::string("https://github.com/Ramasanjaya22/SkywardRecomp/releases/download/") + FSR_NATIVE_TAG "/" + file;
    return update_asset_url_ok(url) ? url : "";
}

// Whether the first bytes are an x86-64 ELF shared object (what dlopen takes): magic, 64-bit, little endian, ET_DYN,
// EM_X86_64. A cheap guard that a wrong file is never put where the renderer loads it from; the checksum is the proof.
static inline bool fsr_looks_like_x64_so(const unsigned char *h, size_t n) {
    if (n < 20) return false;
    if (h[0] != 0x7f || h[1] != 'E' || h[2] != 'L' || h[3] != 'F') return false;
    if (h[4] != 2 || h[5] != 1) return false;                       // ELFCLASS64, little endian
    if (h[16] != 3 || h[17] != 0) return false;                     // ET_DYN
    return h[18] == 0x3e && h[19] == 0;                             // EM_X86_64
}
