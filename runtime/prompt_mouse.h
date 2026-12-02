// Which mouse button a prompt glyph shows (runtime/nvn/texpatch.c) while the keyboard / mouse is the last input. With
// Mouse combat on (runtime/hle/input.c mouse_sword_step): right click = ZL + R (target + shield), Mouse 4 held = aim
// (and ZL while held), left click = a sword swing (right-stick tilt), middle click = a thrust (right-stick click). A
// key bound to the input wins: its name shows instead. Pure: tools/test_prompt_mouse.c.
#pragma once
#include <stdbool.h>

#include "input_bind.h"

enum { PROMPT_MOUSE_NONE, PROMPT_MOUSE_LMB, PROMPT_MOUSE_RMB, PROMPT_MOUSE_MMB, PROMPT_MOUSE_M4 };
enum { PROMPT_SLOT_RS_TILT = BIND_KEY_COUNT };  // (the right-stick tilt: four bind slots, one glyph)

static inline int prompt_mouse(int slot, bool kbm_last, bool mouse_combat, bool aiming, bool key_bound) {
    if (!kbm_last || !mouse_combat || key_bound) return PROMPT_MOUSE_NONE;
    switch (slot) {
    case BIND_R: return PROMPT_MOUSE_RMB;
    case BIND_ZL: return aiming ? PROMPT_MOUSE_M4 : PROMPT_MOUSE_RMB;
    case PROMPT_SLOT_RS_TILT: return PROMPT_MOUSE_LMB;
    case BIND_RSTICK: return PROMPT_MOUSE_MMB;
    default: return PROMPT_MOUSE_NONE;
    }
}
