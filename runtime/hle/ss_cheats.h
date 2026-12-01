// Skyward Sword HD cheat helpers: the 1.0x..2.0x speed setting, the shield slot word and the moonjump chord.
// Header-only C with no runtime dependency, so tools/test_ss_cheats.c runs it headless (no game files).
#pragma once
#include <math.h>
#include <stdbool.h>
#include <stdint.h>

// Link's ten shields, in the slot order the "Equip shield" row lists them.
enum {
    SS_SHIELD_WOODEN = 0, SS_SHIELD_BANDED, SS_SHIELD_BRACED, SS_SHIELD_IRON, SS_SHIELD_REINFORCED,
    SS_SHIELD_FORTIFIED, SS_SHIELD_SACRED, SS_SHIELD_DIVINE, SS_SHIELD_GODDESS, SS_SHIELD_HYLIAN, SS_SHIELD_COUNT
};

// Switch button bits, the same positions runtime/hle/input.c's BTN_A / BTN_L use.
enum { SS_BTN_A = 0, SS_BTN_L = 6 };

// The values the RAM cheats write (runtime/ui/cheats.mm), from the public Switch cheat catalog.
#define SS_HEARTS_FULL   0x0050u     // 20 hearts
#define SS_HEARTS_MAX_A  0x00500000u
#define SS_HEARTS_MAX_B  0x00500050u
#define SS_RUPEES_MAX    9999u
#define SS_TYCOON_WALLET 0x00FFu
#define SS_STAMINA_FULL  0x000F4240u
#define SS_LOFTWING_FULL 3u
#define SS_SKYWARD_A     0x0120u
#define SS_SKYWARD_B     0x37u
#define SS_SKYWARD_C     0x50u
#define SS_MOONJUMP_RISE 112.0f

#define SS_SPEED_MIN 1.0f
#define SS_SPEED_MAX 2.0f

// The speed setting: 1.0x..2.0x; a hand-edited nan / inf or an out-of-range value becomes 1.0x / the nearest end.
static inline float ss_speed(float v) {
    if (!isfinite(v)) return SS_SPEED_MIN;
    return v < SS_SPEED_MIN ? SS_SPEED_MIN : v > SS_SPEED_MAX ? SS_SPEED_MAX : v;
}

// The community "speed game" codes at SS_GAME_SPEED_SITE: the game's own timestep is 0.5, and the catalog's labels
// 1.0x / 1.25x / 1.5x / 1.75x / 2x map to the words 1E2C1000 / 1E2D1000 / 1E2E1000 / 1E2E9000 / 1E2F9000.
static inline float ss_game_speed(float label) {
    if (!isfinite(label) || label < 1.125f) return 0.5f;
    if (label < 1.375f) return 0.75f;
    if (label < 1.625f) return 1.0f;
    if (label < 1.875f) return 1.25f;
    return 1.75f;
}

// The word for Link's shield slot: the catalog's shield ids (Fortified and Hylian carry the 0x0030 prefix).
static inline uint32_t ss_shield_word(int shield) {
    static const uint32_t words[SS_SHIELD_COUNT] = {
        0x00200074u, 0x00200075u, 0x00200076u, 0x00200077u, 0x00200078u,
        0x00300079u, 0x0020007Au, 0x0020007Bu, 0x0020007Cu, 0x0030007Du,
    };
    return shield >= 0 && shield < SS_SHIELD_COUNT ? words[shield] : 0u;
}

static inline const char *ss_shield_name(int shield) {
    static const char *const names[SS_SHIELD_COUNT] = {
        "Wooden Shield", "Banded Shield", "Braced Shield", "Iron Shield", "Reinforced Shield",
        "Fortified Shield", "Sacred Shield", "Divine Shield", "Goddess Shield", "Hylian Shield",
    };
    return shield >= 0 && shield < SS_SHIELD_COUNT ? names[shield] : "Unknown";
}

// Moonjump: L and A held together.
static inline bool ss_moonjump(uint64_t buttons) {
    const uint64_t both = 1ull << SS_BTN_L | 1ull << SS_BTN_A;
    return (buttons & both) == both;
}
