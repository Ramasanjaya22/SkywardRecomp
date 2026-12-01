// Hook points: instructions of the game's code that call into the runtime (tools/patches.py HOOKS). The generated
// code at a hook site runs `rt_hook(c, site)` first; what a hook does lives here, so changing it rebuilds the app,
// not the game code.
//
// rt_hook returns 0: run the site's own instruction, 1: the hook did it all, 2..: jump to the site's targets
// (HOOKS[site][1], in order).
#include "../cpu.h"
#include "../rt.h"
#include "../settings.h"
#include "ss_cheats.h"

// SS has no hook sites yet (tools/patches.py HOOKS is empty): a new one gets its own name in the patch table and a
// case here.
int rt_hook(Cpu *c, uint64_t site) {
    (void)c, (void)site;
    return 0;
}

// tools/patches.py's SS HD cheat sites: each keeps its own instruction when the menu's setting is off.
int rt_ss_invincible(void) { return g_settings.cheat_invincible; }
float rt_ss_move_speed(void) { return ss_speed(g_settings.cheat_move_speed); }
float rt_ss_run_speed(void) { return ss_speed(g_settings.cheat_run_speed); }
int rt_ss_beetle(void) { return g_settings.cheat_beetle; }
int rt_ss_hit_range(void) { return g_settings.cheat_hit_range; }
float rt_ss_game_speed(void) { return ss_game_speed(g_settings.cheat_game_speed); }
