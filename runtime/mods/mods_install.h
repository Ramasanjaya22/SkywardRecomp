// Installed mod manifests and the staging-to-game-folders mapper. Nothing executes downloaded code: only romfs file
// replacements and Vulkan texture-pack files are placed, into the folders the runtime already reads.
#pragma once
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { MODS_TYPE_ROMFS = 1, MODS_TYPE_TEXTURES = 2 };

// A disabled mod is renamed to mods/off_<name>. The runtime's RomFS scanner skips those folders, so this predicate is
// the one place that decides what "turned off" means; keep the mapper and the scanner on it.
bool mods_name_disabled(const char *name);

typedef struct {
    char name[128];    // folder-safe unique key (source id + title)
    char title[160];
    int source_id, file_id;
    int type;          // MODS_TYPE_*
    bool enabled;
    char files[16384];  // texture packs only: basenames separated by ';'
} ModsInstalled;

typedef struct {
    ModsInstalled *items;
    int n, cap;
} ModsInstalledList;

void mods_installed_free(ModsInstalledList *list);
// Read <root>/mods/manifests/*.txt. A missing folder is an empty list, not an error.
bool mods_installed_load(const char *root, ModsInstalledList *out);

// Install a staged archive's contents. On any refusal nothing is left behind and err says why in plain words.
bool mods_install_from_staging(const char *root, const char *staging, const char *title, int source_id, int file_id,
                               char *err, size_t err_size);
// Toggle or remove an installed mod. Both take effect after a game restart (RomFS and texture packs are indexed once).
bool mods_install_set_enabled(const char *root, const char *name, bool enabled, char *err, size_t err_size);
bool mods_install_remove(const char *root, const char *name, char *err, size_t err_size);

#ifdef __cplusplus
}
#endif
