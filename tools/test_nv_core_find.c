// Issue #34: nv_core_in_dir / nv_core_in_store find _nvngx.dll in a driver folder and a DriverStore-style tree.
#include <direct.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hle/nv_core_find.h"

static int failed;
#define CHECK(c, msg) do { if (!(c)) { printf("FAIL: %s\n", msg); failed++; } } while (0)

static void touch(const wchar_t *dir, const wchar_t *name) {
    wchar_t p[MAX_PATH];
    swprintf(p, MAX_PATH, L"%ls\\%ls", dir, name);
    FILE *f = _wfopen(p, L"wb");
    if (f) fclose(f);
}

int main(int argc, char **argv) {
    if (argc < 2) return 2;
    wchar_t root[MAX_PATH], repo[MAX_PATH], a[MAX_PATH], b[MAX_PATH], c[MAX_PATH], slash[MAX_PATH];
    MultiByteToWideChar(CP_UTF8, 0, argv[1], -1, root, MAX_PATH);
    swprintf(repo, MAX_PATH, L"%ls\\FileRepository", root);
    swprintf(a, MAX_PATH, L"%ls\\nv_dispi.inf_amd64_aaa", repo);
    swprintf(b, MAX_PATH, L"%ls\\nv_dispig.inf_amd64_bbb", repo);
    swprintf(c, MAX_PATH, L"%ls\\amd_other", repo);
    swprintf(slash, MAX_PATH, L"%ls\\", b);
    _wmkdir(root), _wmkdir(repo), _wmkdir(a), _wmkdir(b), _wmkdir(c);
    CHECK(!nv_core_in_dir(a), "empty package has no core");
    CHECK(!nv_core_in_store(repo, NULL, 0), "no core anywhere in the store");
    touch(c, L"_nvngx.dll");  // not an nv_ package: ignored
    CHECK(!nv_core_in_store(repo, NULL, 0), "a non-nv_ folder's core is not NVIDIA's");
    touch(b, L"_nvngx.dll");
    CHECK(nv_core_in_dir(b), "core found in its folder");
    CHECK(nv_core_in_dir(slash), "a trailing slash is fine (the registry's FullPath has one)");
    CHECK(nv_core_in_store(repo, NULL, 0), "core found in the second nv_ package");
    wchar_t found[MAX_PATH];
    CHECK(nv_core_in_store(repo, found, MAX_PATH) && nv_core_in_dir(found), "the store names the package holding the core");
    CHECK(!nv_core_in_dir(L""), "empty path");
    printf(failed ? "test_nv_core_find: %d failed\n" : "test_nv_core_find: all cases passed\n", failed);
    return failed ? 1 : 0;
}
