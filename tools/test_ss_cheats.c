// The helpers in runtime/hle/ss_cheats.h: speed clamping, the shield table and the moonjump chord. No game files.
#include "hle/ss_cheats.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    // 1.0x..2.0x, and a hand-edited nan / inf / out-of-range value is brought back into it
    assert(ss_speed(1.0f) == 1.0f && ss_speed(1.25f) == 1.25f && ss_speed(1.75f) == 1.75f && ss_speed(2.0f) == 2.0f);
    assert(ss_speed(0.1f) == 1.0f && ss_speed(-5.0f) == 1.0f && ss_speed(9.0f) == 2.0f);
    assert(ss_speed(NAN) == 1.0f && ss_speed(INFINITY) == 1.0f && ss_speed(-INFINITY) == 1.0f);

    // the community "speed game" codes: the labels map to the game's timestep constants
    assert(ss_game_speed(1.0f) == 0.5f && ss_game_speed(1.25f) == 0.75f && ss_game_speed(1.5f) == 1.0f);
    assert(ss_game_speed(1.75f) == 1.25f && ss_game_speed(2.0f) == 1.75f && ss_game_speed(9.0f) == 1.75f);
    assert(ss_game_speed(NAN) == 0.5f);

    // every shield has a word and a name; out of range gives nothing / "Unknown"
    for (int i = 0; i < SS_SHIELD_COUNT; i++) assert(ss_shield_word(i) != 0u && ss_shield_name(i)[0] != '\0');
    assert(ss_shield_word(SS_SHIELD_WOODEN) == 0x00200074u);
    assert(ss_shield_word(SS_SHIELD_FORTIFIED) == 0x00300079u);
    assert(ss_shield_word(SS_SHIELD_HYLIAN) == 0x0030007Du);
    assert(ss_shield_word(-1) == 0u && ss_shield_word(SS_SHIELD_COUNT) == 0u);
    assert(strcmp(ss_shield_name(SS_SHIELD_HYLIAN), "Hylian Shield") == 0);
    assert(strcmp(ss_shield_name(SS_SHIELD_COUNT), "Unknown") == 0);

    // moonjump needs both L and A, not either alone or a third button
    assert(!ss_moonjump(0));
    assert(!ss_moonjump(1ull << SS_BTN_A));
    assert(!ss_moonjump(1ull << SS_BTN_L));
    assert(ss_moonjump(1ull << SS_BTN_A | 1ull << SS_BTN_L));
    assert(ss_moonjump(1ull << SS_BTN_A | 1ull << SS_BTN_L | 1ull << 3));

    puts("ss_cheats: all tests passed");
    return 0;
}
