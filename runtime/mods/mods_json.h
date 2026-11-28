// Tiny JSON reader for GameBanana's responses. No dependency: it flattens scalars into (path, value) pairs, which is
// all the mod browser needs. It refuses oversized or malformed input with a plain reason.
#pragma once
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MODS_JSON_PATH 256
#define MODS_JSON_VALUE 2048

typedef struct {
    char path[MODS_JSON_PATH];
    char value[MODS_JSON_VALUE];
    bool is_string;
} ModsJsonItem;

typedef struct {
    ModsJsonItem *items;
    int n, cap;
} ModsJson;

// Parse a whole document. On failure out is empty and err gets a plain reason.
bool mods_json_parse(const char *text, size_t len, ModsJson *out, char *err, size_t err_size);
// Look up a flattened path: "" for a root scalar, "name", "[0][1]", "files/823988/_sFile".
const char *mods_json_get(const ModsJson *j, const char *path);
// True when a path exists (a value can be an empty string).
bool mods_json_has(const ModsJson *j, const char *path);
void mods_json_free(ModsJson *j);

#ifdef __cplusplus
}
#endif
