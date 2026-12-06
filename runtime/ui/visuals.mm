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

    // Tuning: the picked preset's own numbers, for the effects whose look most wants a hand. A value is written back
    // into the preset's section and the preset reloaded on release (a reload recompiles the effect).
    if (on && remembered >= 0) {
        struct Knob { const char *section, *key, *label, *desc; float lo, hi; };
        static const Knob knobs[] = {
            {"qUINT_mxao.fx", "MXAO_SSAO_AMOUNT", "AO strength", "Shadowing in corners and creases.", 0.0f, 3.0f},
            {"qUINT_mxao.fx", "MXAO_SSIL_AMOUNT", "Indirect light", "Light the AO pass bounces into the picture.", 0.0f, 8.0f},
            {"qUINT_ssr.fx", "SSR_REFLECTION_INTENSITY", "Reflections", "Screen-space reflection strength.", 0.0f, 2.0f},
            {"RadiantGI.fx", "samples", "GI samples", "RadiantGI's ray count: higher is smoother, costs more.", 8.0f, 128.0f},
            {"RadiantGI.fx", "GI_Ray_Length", "GI ray length", "How far RadiantGI's rays reach.", 0.5f, 5.0f},
            {"RadiantGI.fx", "Target_Lighting", "GI brightness", "RadiantGI's target lighting level.", 0.1f, 2.0f},
        };
        static char loaded_name[256];
        static std::string preset_text;
        char want[256];
        snprintf(want, sizeof want, "%s.ini", names[remembered + 1]);
        if (strcmp(loaded_name, want)) {
            char path[1200];
            snprintf(path, sizeof path, "%s/reshade/presets/%s", root, want);
            preset_text.clear();
            if (FILE *f = fopen(path, "rb")) {
                char buf[65536];
                size_t n = fread(buf, 1, sizeof buf - 1, f);
                buf[n] = 0;
                preset_text.assign(buf, n);
                fclose(f);
            }
            snprintf(loaded_name, sizeof loaded_name, "%s", want);
        }
        bool any = false;
        for (const Knob &k : knobs) {
            const size_t sec = preset_text.find(std::string("[") + k.section + "]");
            if (sec == std::string::npos) continue;
            const size_t end = preset_text.find("\n[", sec + 1);
            const std::string key = std::string(k.key) + "=";
            const size_t at = preset_text.find("\n" + key, sec);
            if (at == std::string::npos || (end != std::string::npos && at > end)) continue;
            float value = strtof(preset_text.c_str() + at + 1 + key.size(), nullptr);
            if (!any) opt_section("Tuning"), any = true;
            opt_slider(k.label, &value, k.lo, k.hi, (k.hi - k.lo) / 100.0f, value, "%.2f", k.desc);
            if (ImGui::IsItemDeactivatedAfterEdit()) {
                char number[32];
                snprintf(number, sizeof number, "%.2f", value);
                const size_t line_end = preset_text.find('\n', at + 1);
                preset_text.replace(at + 1 + key.size(),
                                    (line_end == std::string::npos ? preset_text.size() : line_end) - (at + 1 + key.size()),
                                    number);
                char path[1200];
                snprintf(path, sizeof path, "%s/reshade/presets/%s", root, want);
                if (FILE *f = fopen(path, "wb")) {
                    fwrite(preset_text.data(), 1, preset_text.size(), f);
                    fclose(f);
                }
                g_select_failed = !las_reshade_select(want);
                visuals_rescan(true);
            }
        }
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
