// Runner for tools/test_mods_json.py: parse a JSON file, print one flattened path (no network, no game files).
#include "mods/mods_json.h"

#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv) {
    if (argc != 3) return 2;
    FILE *f = fopen(argv[1], "rb");
    if (!f) return 2;
    static char text[1 << 20];
    size_t n = fread(text, 1, sizeof text, f);
    fclose(f);
    ModsJson j;
    char err[256];
    if (!mods_json_parse(text, n, &j, err, sizeof err)) { printf("ERR %s\n", err); return 1; }
    const char *v = mods_json_get(&j, argv[2]);
    printf("%s\n", v ? v : "MISSING");
    mods_json_free(&j);
    return 0;
}
