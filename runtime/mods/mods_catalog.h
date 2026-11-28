// GameBanana catalog for the Skyward Sword HD mod browser. Uses only the public Core API; no credentials, no game
// files. A mod is shown only when it has a downloadable .zip: other formats are out of scope for the safe unpacker.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int id;         // GameBanana mod id
    int file_id;    // the newest .zip file of that mod
    uint64_t size;
    char name[160];
    char file[256];
    char url[512];
} ModsCatalogItem;

typedef struct {
    ModsCatalogItem *items;
    int n, cap;
} ModsCatalog;

void mods_catalog_free(ModsCatalog *c);
// Fill c with the newest mods. On failure c stays empty and err holds a plain reason.
bool mods_catalog_fetch(ModsCatalog *c, char *err, size_t err_size);

#ifdef __cplusplus
}
#endif
