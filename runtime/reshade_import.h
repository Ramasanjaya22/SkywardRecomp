// The player's ReShade files: <data root>/reshade/{presets,shaders,textures}. This file finds and lists them and
// stages a dropped bundle (its reshade-shaders/ folder and root *.ini presets) into that layout. Nothing is shipped
// or downloaded; plain C so the texture-pack install job and a game-free test can both link it.
#pragma once
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RESHADE_IMPORT_MAX_PRESETS 64
#define RESHADE_IMPORT_MAX_FILES 4096
#define RESHADE_IMPORT_MAX_BYTES (1ull << 30)

typedef struct {
    char presets[RESHADE_IMPORT_MAX_PRESETS][96];  // file stems, sorted
    int presets_n;
    int shaders;   // .fx / .fxh files under shaders/
    int textures;  // .png files under textures/
} ReshadeImportScan;

// Creates the three folders when missing, then lists what is in them. False only when a folder can't be made.
bool reshade_import_scan(const char *root, ReshadeImportScan *out);

// Copy a bundle's reshade-shaders/{Shaders,Textures} and every root *.ini whose first line has "Techniques=" into the
// layout. src_root is the bundle's folder (or a wrapper folder holding it). A drop with no reshade files stages
// nothing and succeeds (*presets_staged = 0). More than 4096 files or 1 GiB is refused with a plain reason in err
// and nothing is copied. presets_staged may be NULL.
bool reshade_import_stage(const char *root, const char *src_root, int *presets_staged, char *err, size_t err_size);

#ifdef __cplusplus
}
#endif
