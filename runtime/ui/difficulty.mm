// Gameplay tab (was Difficulty): the plain settings levers, as option rows (option_rows.h). Settings persist in
// skywardrecomp.ini (g_settings).
#include <stdio.h>

#include "imgui.h"
#include "option_rows.h"

extern "C" {
#include "../settings.h"
int game_in_play(void);
}

// Plain levers, each at the game's own value by default (Default, off), as option rows (option_rows.h).
extern "C" void difficulty_draw(float scale) {
    opt_begin("##general", scale);
    opt_section("Game");
    {
        // what the game is told the console's language is: its text follows this (runtime/settings.c)
        char autol[64];
        snprintf(autol, sizeof autol, "Auto (%s)", settings_language_name());
        const char *names[N_LANGUAGES];
        names[0] = autol;
        for (int i = 1; i < N_LANGUAGES; i++) names[i] = g_language_names[i];
        opt_restart_next();
        if (opt_choice("Language", &g_settings.language, names, N_LANGUAGES, LANG_AUTO,
                       "The game's text language, as its own system setting. Applies when the game restarts."))
            settings_save();
    }
    // (Mirror mode is hidden: with it on, the world flipped/displaced as dynamic resolution hunted (issue #57),
    // and fixing the composite detection was not worth the false-positive risk. g_settings.mirror_mode stays
    // false - see settings.c.)
    if (opt_toggle("Skip start screen", &g_settings.skip_launcher, false, "Start the game directly on launch."))
        settings_save();
    opt_section("On screen");
    opt_toggle("Show FPS", &g_settings.show_fps, false, "Shows the frame rate in the top right corner.");
    // (LA's levers - hookshot, Guardian Acorns, walk speed, damage, timer, LiveSplit - are gone: their
    // patch sites are LA addresses, 0 in SS)
    opt_end();
}
