// Mods page: one state shared by the launcher's Mods entry and the in-game menu's Mods tab.
// The page fetches the public GameBanana list and installs romfs mods / texture packs through runtime/mods;
// downloaded archives are only unpacked into the data folder, never executed. No game file or key is read by the UI.
#pragma once
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct { bool available; } ModsSource;
extern ModsSource g_mods_source;
const char *mods_not_available(void);
// An install finished and the player hasn't been told yet (in-game toast / launcher banner).
bool mods_note_pending(void);
// Browse + Installed body (tables, category filter, active installs, notifications). The caller owns the frame.
void mods_tab_draw(float scale);
// The in-game menu is open: the Mods page then offers Restart Game for a change that waits for a restart.
void mods_set_in_game(bool in_game);

#ifdef __cplusplus
}
#endif
