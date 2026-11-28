// Mod browser state shared by the launcher's Mods page and the in-game menu's Mods tab. Network work runs on one
// worker thread; the UI only reads a copied snapshot, so no ImGui call ever waits on a download.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { MODS_UI_MAX_BROWSE = 32, MODS_UI_MAX_INSTALLED = 64 };

typedef struct {
    char name[128];    // stable install key
    char title[160];
    char category[48]; // Browse rows: e.g. "Textures"
    char author[64];
    char image[512];   // preview thumbnail URL (the cache keeps a decoded copy per mod)
    char file[256];
    char url[512];
    int id, file_id;
    int type;
    bool installed, enabled;
} ModsUiItem;

typedef struct {
    ModsUiItem browse[MODS_UI_MAX_BROWSE], installed[MODS_UI_MAX_INSTALLED];
    int browse_n, installed_n;
    int selected;       // index into browse, set by the UI
    bool busy;
    uint64_t done, total;
    char status[256];   // current step or last result
    char error[256];    // plain reason for the last failure
} ModsSnapshot;

void mods_manager_init(const char *data_root);
void mods_manager_refresh(void);          // fetch the GameBanana list
void mods_manager_install(int index);     // one-click download + unpack + install of a browse item
void mods_manager_install_local(const char *path);  // install a zip/7z/rar the player picked from disk
void mods_manager_cancel(void);           // cancels the active download (not a half-done install)
// Ask for the thumbnails of the rows on screen; the worker downloads any missing ones in the background. Repeating
// the same set is a no-op, so the UI can call it every frame.
void mods_manager_request_thumbs(const int *ids, int n);
bool mods_manager_thumbs_pending(void);
void mods_manager_toggle(const char *name, bool enabled);
void mods_manager_remove(const char *name);
void mods_manager_snapshot(ModsSnapshot *out);
bool mods_manager_busy(void);

#ifdef __cplusplus
}
#endif
