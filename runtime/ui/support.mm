// Support page (start screen): the two ways to donate. Voluntary only - every feature and every release stays free
// and MIT-licensed (scope A of the 2026-11-27 monetization plan). Links open in the desktop browser.
#include <SDL3/SDL.h>

#include "imgui.h"
#include "option_rows.h"

extern "C" const char *support_kofi_url(void) { return "https://ko-fi.com/ramaas8"; }
extern "C" const char *support_texpack_url(void) { return "https://www.henrikomagnifico.com/zelda-skyward-sword-4k"; }

extern "C" void support_draw(float scale) {
    opt_begin("##support", scale);
    opt_section("Donate");
    if (opt_action("Ko-fi", "One-time tip", "Tip once, any amount ($3 and $5 are the suggested ones). "
                   "SkywardRecomp stays free."))
        SDL_OpenURL(support_kofi_url());
    opt_highlight_next();
    if (opt_action("GitHub Sponsors", "Monthly or one-time", "Sponsor through GitHub, monthly or once. "
                   "No release is ever locked behind a payment."))
        SDL_OpenURL("https://github.com/sponsors/Ramasanjaya22");
    ImGui::Dummy(ImVec2(0, 10 * scale));
    ImGui::PushTextWrapPos(0);
    ImGui::TextDisabled("Donations pay the maintainer's time. The launcher, the game and its source stay free for "
                        "everyone.");
    ImGui::PopTextWrapPos();
    opt_end();
}
