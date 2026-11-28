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

// Resolve one mod's newest downloadable file (the install step only). Fills file_id and url; reuses the same parser
// as the list. On failure err is a plain reason.
bool mods_catalog_resolve(int id, int *file_id, char *url, size_t url_size, uint64_t *size, char *err,
                          size_t err_size);

#ifdef __cplusplus
}
#endif
