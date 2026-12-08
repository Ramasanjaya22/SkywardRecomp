#ifndef SKYWARD_NV_CORE_FIND_H
#define SKYWARD_NV_CORE_FIND_H

// Windows: whether NVIDIA's NGX core (_nvngx.dll) is installed (issue #34). Recent drivers keep it in their DriverStore
// folder and publish that folder in HKLM\SOFTWARE\NVIDIA Corporation\Global\NGXCore (FullPath), not only in System32,
// which is where NGX's own loader looks too. Header-only and free of game types (tools/test_nv_core_find.c).

#ifdef _WIN32
#include <stdbool.h>
#include <stddef.h>
#include <wchar.h>
#include <windows.h>

// <dir>\_nvngx.dll exists (a trailing slash on dir is fine)
static inline bool nv_core_in_dir(const wchar_t *dir) {
    wchar_t path[MAX_PATH + 16];
    size_t n = wcslen(dir);
    if (!n || n >= MAX_PATH) return false;
    swprintf(path, MAX_PATH + 16, L"%ls%ls_nvngx.dll", dir, dir[n - 1] == L'\\' || dir[n - 1] == L'/' ? L"" : L"\\");
    return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
}

// One of NVIDIA's display-driver packages (nv_*) under a DriverStore\FileRepository folder holds the core:
// copies that package folder to out (when non-NULL) and returns true
static inline bool nv_core_in_store(const wchar_t *repo, wchar_t *out, size_t cap) {
    wchar_t pat[MAX_PATH + 16], dir[MAX_PATH + 16];
    if (wcslen(repo) >= MAX_PATH - 8) return false;
    swprintf(pat, MAX_PATH + 16, L"%ls\\nv_*", repo);
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return false;
    bool found = false;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || wcslen(repo) + wcslen(fd.cFileName) + 2 >= MAX_PATH) continue;
        swprintf(dir, MAX_PATH + 16, L"%ls\\%ls", repo, fd.cFileName);
        found = nv_core_in_dir(dir);
    } while (!found && FindNextFileW(h, &fd));
    FindClose(h);
    if (found && out && wcslen(dir) < cap) wcscpy(out, dir);
    return found;
}

// The folder holding the core, in order: System32, the folder the driver registered, its DriverStore package
static inline bool nv_core_dir(wchar_t *out, size_t cap) {
    wchar_t sys[MAX_PATH], buf[MAX_PATH + 64];
    UINT n = GetSystemDirectoryW(sys, MAX_PATH);
    if (!n || n >= MAX_PATH) return false;
    if (nv_core_in_dir(sys)) {
        if (out && wcslen(sys) < cap) wcscpy(out, sys);
        return true;
    }
    DWORD size = sizeof buf - 2 * sizeof(wchar_t);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\NVIDIA Corporation\\Global\\NGXCore", L"FullPath", RRF_RT_REG_SZ,
                     NULL, buf, &size) == ERROR_SUCCESS && nv_core_in_dir(buf)) {
        if (out && wcslen(buf) < cap) wcscpy(out, buf);
        return true;
    }
    swprintf(buf, MAX_PATH + 64, L"%ls\\DriverStore\\FileRepository", sys);
    return nv_core_in_store(buf, out, cap);
}

// The core is installed (anywhere above)
static inline bool nv_core_present(void) {
    wchar_t buf[MAX_PATH + 16];
    return nv_core_dir(buf, MAX_PATH + 16);
}
#endif

#endif
