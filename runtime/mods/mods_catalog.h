// GameBanana catalog for the Skyward Sword HD mod browser. Uses only the public Core API; no credentials, no game
// files. The whole list (name, author, category, thumbnail) comes from one Index request; the download file is only
// looked up when the player installs, so browsing costs one request plus the visible page's thumbnails.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int id;            // GameBanana mod id
    int file_id;       // resolved on install; 0 until then
    uint64_t size;     // resolved on install
    char name[160];
    char author[64];   // submitter, may be empty
    char category[48]; // e.g. "Textures", may be empty
    char image[512];   // preview thumbnail URL, may be empty
    char file[256];    // resolved on install
    char url[512];     // resolved on install
} ModsCatalogItem;

typedef struct {
    ModsCatalogItem *items;
    int n, cap;
} ModsCatalog;

void mods_catalog_free(ModsCatalog *c);

// Fill c with the mod list. A cache under <root>/cache/mods makes a repeat load instant and offline; root may be NULL
// for no cache. On failure c stays empty and err holds a plain reason.
bool mods_catalog_fetch(ModsCatalog *c, const char *root, char *err, size_t err_size);

// One downloadable file of a mod. A multi-part rar arrives as one entry per part, in part order.
enum { MODS_MAX_PARTS = 32 };
typedef struct {
    int file_id;
    char name[256];  // the server's file name: a multi-part rar's sibling names must be kept for libarchive
    char url[512];
    uint64_t size;
} ModsPart;
typedef struct {
    ModsPart parts[MODS_MAX_PARTS];
    int n;
    uint64_t size;  // sum of the parts
} ModsParts;

// Resolve one mod's downloadable file set. `want_file_id` pins one file (a mod with several, like a model with
// variants); 0 keeps the old rule, the newest complete set wins. `first_name` receives the first part's file name
// (what the unpacker opens). Reuses the same parser as the list. On failure err is a plain reason.
bool mods_catalog_resolve_parts(int id, int want_file_id, ModsParts *out, char *first_name, size_t first_size, char *err,
                                size_t err_size);

// Linkle: the mods that make the hero a girl (model, dialogue, voice), offered as one section of the browser. Their
// files are pinned, so they install with no lookup and whether or not the list's first page carries them.
enum { MODS_LINKLE_N = 3, MODS_LINKLE_MAX_FILES = 5 };
typedef struct {
    const char *label;  // the variant, for a mod with several (the model)
    int file_id;
} ModsLinkleFile;
typedef struct {
    int id;
    const char *title, *author, *what;
    ModsLinkleFile files[MODS_LINKLE_MAX_FILES];
    int files_n;
    // A file hosted outside GameBanana (the voice: too big for it), saved as-is at raw_path inside the mod. Its
    // exact size is checked, so an error page served in its place is never installed as game data.
    const char *raw_url, *raw_path;
    uint64_t raw_size;
} ModsLinkleMod;
extern const ModsLinkleMod mods_linkle[MODS_LINKLE_N];

#ifdef __cplusplus
}
#endif
