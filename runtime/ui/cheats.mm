// Skyward Sword HD cheats (Issue #23): RAM writes once per presented frame (runtime/nvn/*/present_hooks) and the
// code patches tools/patches.py emits. SS has no in-play signal yet (runtime/hle/warp.c game_in_play is 0), so the
// menu's settings are the only guard; every write is to the game's own save state in BSS, which a save load refills.
#include "../game_addresses.h"
#include <math.h>
#include <stdint.h>
#include <string.h>

#include "imgui.h"
#include "option_rows.h"

#include "../hle/ss_cheats.h"

extern "C" {
#include "../settings.h"
uint64_t input_buttons(void);  // runtime/hle/input.c
}

template <typename T> static inline T &ram(uint64_t addr) { return *(T *)(uintptr_t)addr; }

static int speed_index(float v, const float *values, int n) {
    int best = 0;
    for (int i = 1; i < n; i++)
        if (fabsf(v - values[i]) < fabsf(v - values[best])) best = i;
    return best;
}

extern "C" void cheats_frame(uint64_t frame) {
    (void)frame;
    if (!g_ga) return;
    if (g_settings.cheat_hearts && GA(SS_RAM_HEARTS_CUR)) {
        uint16_t hp = ram<uint16_t>(GA(SS_RAM_HEARTS_CUR));
        if (hp > 0 && hp < SS_HEARTS_FULL) ram<uint16_t>(GA(SS_RAM_HEARTS_CUR)) = SS_HEARTS_FULL;
    }
    if (g_settings.cheat_stamina && GA(SS_RAM_STAMINA)) ram<uint32_t>(GA(SS_RAM_STAMINA)) = SS_STAMINA_FULL;
    if (g_settings.cheat_rupees && GA(SS_RAM_RUPEES)) ram<uint16_t>(GA(SS_RAM_RUPEES)) = SS_RUPEES_MAX;
    if (g_settings.cheat_ammo && GA(SS_RAM_SLINGSHOT_AMMO)) ram<uint16_t>(GA(SS_RAM_SLINGSHOT_AMMO)) = SS_AMMO_FULL;
    if (g_settings.cheat_loftwing) {
        if (GA(SS_RAM_LOFTWING_A)) ram<uint8_t>(GA(SS_RAM_LOFTWING_A)) = SS_LOFTWING_FULL;
        if (GA(SS_RAM_LOFTWING_B)) ram<uint16_t>(GA(SS_RAM_LOFTWING_B)) = SS_LOFTWING_FULL;
    }
    if (g_settings.cheat_skyward_strike) {
        if (GA(SS_RAM_SKYWARD_A)) ram<uint16_t>(GA(SS_RAM_SKYWARD_A)) = SS_SKYWARD_A;
        if (GA(SS_RAM_SKYWARD_B)) ram<uint8_t>(GA(SS_RAM_SKYWARD_B)) = SS_SKYWARD_B;
        if (GA(SS_RAM_SKYWARD_C)) ram<uint8_t>(GA(SS_RAM_SKYWARD_C)) = SS_SKYWARD_C;
    }
    if (g_settings.cheat_moonjump && GA(SS_RAM_MOONJUMP_Y) && ss_moonjump(input_buttons()))
        ram<float>(GA(SS_RAM_MOONJUMP_Y)) = SS_MOONJUMP_RISE;
}

extern "C" void cheats_draw(float scale) {
    static const float k_spd4[] = {1.0f, 1.25f, 1.5f, 2.0f};
    static const char *const k_spd4_names[] = {"1.0x", "1.25x", "1.5x", "2.0x"};
    static const float k_spd5[] = {1.0f, 1.25f, 1.5f, 1.75f, 2.0f};
    static const char *const k_spd5_names[] = {"1.0x", "1.25x", "1.5x", "1.75x", "2.0x"};

    opt_begin("##cheats", scale);

    opt_section("Survival & Combat");
    if (opt_toggle("Infinite hearts", &g_settings.cheat_hearts, false, "Health stays at 20 hearts."))
        settings_save();
    if (opt_toggle("Invincibility", &g_settings.cheat_invincible, false, "Link takes no damage from hits."))
        settings_save();
    if (opt_toggle("Infinite stamina", &g_settings.cheat_stamina, false,
                   "Stamina does not drain when you sprint, climb or spin."))
        settings_save();
    if (opt_toggle("Charged Skyward Strike", &g_settings.cheat_skyward_strike, false, "The Skyward Strike stays charged."))
        settings_save();
    opt_disable_next("No verified hit-range site for this build");
    if (opt_toggle("Extended hit range", &g_settings.cheat_hit_range, false, "Widens Link's sword reach."))
        settings_save();

    opt_section("Movement & Flight");
    {
        int i = speed_index(g_settings.cheat_move_speed, k_spd4, 4);
        if (opt_choice("Walk speed", &i, k_spd4_names, 4, 0, "Multiplier for Link's walking speed.")) {
            g_settings.cheat_move_speed = k_spd4[i];
            settings_save();
        }
        i = speed_index(g_settings.cheat_run_speed, k_spd4, 4);
        if (opt_choice("Sprint speed", &i, k_spd4_names, 4, 0, "Multiplier for Link's sprint speed.")) {
            g_settings.cheat_run_speed = k_spd4[i];
            settings_save();
        }
        i = speed_index(g_settings.cheat_game_speed, k_spd5, 5);
        if (opt_choice("Game speed", &i, k_spd5_names, 5, 0, "Runs the whole game faster. 1.0x is normal.")) {
            g_settings.cheat_game_speed = k_spd5[i];
            settings_save();
        }
    }
    if (opt_toggle("Moonjump (L + A)", &g_settings.cheat_moonjump, false, "Hold L and A to float upward."))
        settings_save();
    if (opt_toggle("Infinite Loftwing charges", &g_settings.cheat_loftwing, false, "Loftwing spiral charges stay at 3."))
        settings_save();
    if (opt_toggle("Infinite Beetle time", &g_settings.cheat_beetle, false, "The Beetle's flight timer stays full."))
        settings_save();

    opt_section("Items & Equipment");
    if (opt_toggle("Infinite rupees", &g_settings.cheat_rupees, false, "Rupees stay at 9999."))
        settings_save();
    if (opt_toggle("Slingshot ammo", &g_settings.cheat_ammo, false,
                   "Deku Seeds stay at 99. Arrows and bombs are not covered yet."))
        settings_save();
    {
        static int shield = SS_SHIELD_HYLIAN;
        const char *names[SS_SHIELD_COUNT];
        for (int i = 0; i < SS_SHIELD_COUNT; i++) names[i] = ss_shield_name(i);
        if (opt_choice("Equip shield", &shield, names, SS_SHIELD_COUNT, SS_SHIELD_HYLIAN,
                       "Puts the chosen shield in Link's slot. It does not unlock it.") &&
            GA(SS_RAM_SHIELD_SLOT))
            ram<uint32_t>(GA(SS_RAM_SHIELD_SLOT)) = ss_shield_word(shield);
    }

    opt_section("One Time");
    if (opt_button("Max hearts (20)", "Sets the maximum and current health to 20 hearts.") && GA(SS_RAM_HEARTS_MAX)) {
        ram<uint32_t>(GA(SS_RAM_HEARTS_MAX)) = SS_HEARTS_MAX_A;
        ram<uint32_t>(GA(SS_RAM_HEARTS_MAX) + 4) = SS_HEARTS_MAX_B;
        if (GA(SS_RAM_HEARTS_CUR)) ram<uint16_t>(GA(SS_RAM_HEARTS_CUR)) = SS_HEARTS_FULL;
    }
    if (opt_button("Unlock Tycoon Wallet", "Sets the wallet flag. The game may still need the wallet item.") &&
        GA(SS_RAM_TYCOON_WALLET))
        ram<uint16_t>(GA(SS_RAM_TYCOON_WALLET)) = SS_TYCOON_WALLET;

    opt_section("Defaults");
    if (opt_reset_page("Turns every cheat off and puts the speeds back to 1.0x.")) {
        settings_reset_cheats();
        settings_save();
    }

    opt_end();
}
