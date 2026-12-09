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

// The small set the app ships (reshade-defaults/ next to the program, or third_party/reshade_defaults in a checkout:
// shaders/, presets/, textures/, NOTICES.md and version.txt). Copies the files the player doesn't have yet into
// <root>/reshade/, never over an existing one, then writes reshade/defaults.txt with the set's version: a file the player
// deletes stays deleted until the version changes. *added counts the files copied (may be NULL). A missing set or
// version.txt copies nothing and succeeds; false only when a copy fails (the marker is then not written, so the next
// start tries again).
bool reshade_import_seed(const char *root, const char *defaults, int *added);

// The player's ON/OFF choice for post-processing, kept beside selected.txt as reshade/enabled.txt ("1" on, "0" off).
// The runtime writes it when the Visuals page changes the switch and reads it once at startup, so the effect comes
// back on after a restart. Missing or any other content reads as off. False only when the file can't be written.
bool reshade_import_remember(const char *root, bool on);
bool reshade_import_wanted(const char *root);

#ifdef __cplusplus
}
#endif
