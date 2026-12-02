// Runner for tools/test_reshade_fx.py: scan and stage against a synthetic data root (no game or pack files).
#include "reshade_import.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
    char err[256] = {0};
    if (argc == 3 && !strcmp(argv[1], "scan")) {
        ReshadeImportScan s;
        if (!reshade_import_scan(argv[2], &s)) return 1;
        for (int i = 0; i < s.presets_n; i++) printf("preset|%s\n", s.presets[i]);
        printf("shaders|%d\ntextures|%d\n", s.shaders, s.textures);
        return 0;
    }
    if (argc == 4 && !strcmp(argv[1], "stage")) {
        int n = -1;
        bool ok = reshade_import_stage(argv[2], argv[3], &n, err, sizeof err);
        if (ok) printf("OK|%d", n);
        else printf("%s", err);
        return ok ? 0 : 1;
    }
    return 2;
}
