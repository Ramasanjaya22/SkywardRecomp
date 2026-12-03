// Visuals page (start screen): the player's own ReShade presets, shaders and textures under <data>/reshade. Nothing is
// shipped; the page lists what is there and picks the preset. The effect itself is a Vulkan renderer feature
// (runtime/nvn/vulkan/reshade); the chosen preset and whether it is on are remembered in reshade/selected.txt and
// reshade/enabled.txt, so the effect comes back on at the next start.
#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <string>

#include "imgui.h"
#include "option_rows.h"
#include "palette.h"
#include "platform.h"  // (mkdir(p, m) on Windows)

extern "C" {
#include "../paths.h"
#include "../reshade_import.h"
}
#ifndef __APPLE__
#include "nvn/vulkan/reshade/fx_c.h"
#endif

static ReshadeImportScan g_scan;
static bool g_scanned;
static bool g_select_failed;  // the last pick did not take (file gone or unreadable)
static char g_sel[256];  // selected.txt, read with the scan: not once per frame

static void visuals_rescan(bool force) {
    static double loaded_at = -1e9;
    double now = ImGui::GetTime();
    if (!force && g_scanned && now - loaded_at < 1.0) return;
    const char *root = rt_data_root();
    memset(&g_scan, 0, sizeof g_scan);
    if (root && *root) reshade_import_scan(root, &g_scan);
#ifndef __APPLE__
    las_reshade_user_selection(g_sel, sizeof g_sel);
#endif
    g_scanned = true;
    loaded_at = now;
}

static void open_reshade_folder(const char *root, const char *sub) {
    char dir[1100];
    snprintf(dir, sizeof dir, "%s/reshade/%s", root, sub);
    mkdir(dir, 0755);
    SDL_OpenURL(("file:///" + std::string(dir)).c_str());
}

extern "C" void visuals_draw(float scale) {
    opt_begin("##visuals", scale);
#ifdef __APPLE__
    opt_disable_next();
    opt_action("Vulkan only", "", "Post-processing presets need the Vulkan renderer and do not run with Metal yet.");
#else
    const char *root = rt_data_root();
    bool can_act = root && *root;
    visuals_rescan(false);

    // The presets are listed by their file names; the selection file keeps the name with ".ini".
    const char *names[RESHADE_IMPORT_MAX_PRESETS + 1];
    names[0] = "Off";
    for (int i = 0; i < g_scan.presets_n; i++) names[i + 1] = g_scan.presets[i];
    char sel[256];
    snprintf(sel, sizeof sel, "%s", g_sel);
    size_t sl = strlen(sel);
    if (sl > 4 && !strcmp(sel + sl - 4, ".ini")) sel[sl - 4] = 0;
    int remembered = -1;
    for (int i = 0; i < g_scan.presets_n; i++)
        if (!strcmp(g_scan.presets[i], sel)) remembered = i;

    // The saved ON/OFF choice comes back once per session, so the switch shows what the game will run with (the
    // present path restores it too, for a run that never opens this page).
    static bool restored;
    if (!restored) {
        restored = true;
        las_reshade_restore();
    }
    bool on = las_reshade_enabled();
    opt_section("Post-processing");
    if (!g_scan.presets_n) opt_disable_next("Put a preset in the presets folder first.");
    if (opt_toggle("Post-processing", &on, false, "Runs your ReShade preset on the picture. Remembered for the next start.")) {
        g_select_failed = false;
        if (!on) las_reshade_select_off();
        else {
            char file[128];
            snprintf(file, sizeof file, "%s.ini", g_scan.presets[remembered >= 0 ? remembered : 0]);
            g_select_failed = !las_reshade_select(file);
            visuals_rescan(true);  // picks up the new selected.txt
        }
    }
    int idx = on && remembered >= 0 ? remembered + 1 : 0;
    if (opt_choice("Preset", &idx, names, g_scan.presets_n + 1, 0, "Picks the preset, named as its file is. Off "
                   "turns the effect off.")) {
        g_select_failed = false;
        if (!idx) las_reshade_select_off();
        else {
            char file[128];
            snprintf(file, sizeof file, "%s.ini", names[idx]);
            g_select_failed = !las_reshade_select(file);
            visuals_rescan(true);  // picks up the new selected.txt
        }
    }
    if (g_select_failed) ImGui::TextDisabled("That preset could not be loaded. Rescan and try again.");
    char st[256];
    las_reshade_status(st, sizeof st);
    if (st[0]) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextDisabled("%s", st);
        ImGui::PopTextWrapPos();
    }

    opt_section("Files");
    if (opt_action("Rescan presets", "", "Reads the presets folder again.")) visuals_rescan(true);
    if (!can_act) opt_disable_next();
    if (opt_action("Open presets folder", "", "Shows where your preset .ini files go."))
        open_reshade_folder(root, "presets");
    if (!can_act) opt_disable_next();
    if (opt_action("Open shaders folder", "", "Shows where your shader .fx files go."))
        open_reshade_folder(root, "shaders");
    ImGui::TextDisabled("%d preset%s, %d shader file%s, %d texture%s", g_scan.presets_n,
                        g_scan.presets_n == 1 ? "" : "s", g_scan.shaders, g_scan.shaders == 1 ? "" : "s",
                        g_scan.textures, g_scan.textures == 1 ? "" : "s");
#endif
    opt_end();
}
