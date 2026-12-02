// Textures page (start screen): Henriko Magnifico's 4K pack and any other Kenji-NX texture pack. A pack is a mod
// under runtime/mods (its files sit in <data>/textures, or mods/off_<name> while it is turned off) and the replacement
// itself is a Vulkan renderer feature; this page shows and edits that state. The pack is never downloaded or bundled:
// the link row opens the author's page and the player brings the files.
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
#include "../settings.h"
#include "mods/mods_install.h"
}

extern "C" const char *support_texpack_url(void);  // support.mm: the pack's download page

// The installed list is read from disk once and kept (loading it stats every listed file, 568 for the 4K pack), not
// every frame. It reloads on the first draw after the page was away, right after an action, and at most once a second
// while it stays open.
static ModsInstalledList g_textures;
static bool g_pending;  // an action changed the list: reload before the next frame is drawn
static bool g_restart_note;  // a switch or the cap changed: one note, never one per row
static char g_error[160];  // the last action's plain reason ("" = none)

static void textures_refresh(bool force) {
    static double loaded_at = -1e9;
    double now = ImGui::GetTime();
    if (!force && now - loaded_at < 1.0) return;
    const char *root = rt_data_root();
    mods_installed_free(&g_textures);
    if (root && *root) mods_installed_load(root, &g_textures);
    loaded_at = now;
}

static void tex_size(uint64_t bytes, char *out, size_t n) {
    if (bytes >= 1000000000ull) snprintf(out, n, "%.1f GB", (double)bytes / 1e9);
    else snprintf(out, n, "%.0f MB", (double)bytes / 1e6);
}

// The pack's files are in textures/ when it is on, in mods/off_<name> when it is off.
static void open_pack_folder(const char *root, const ModsInstalled *m) {
    char dir[1100];
    if (m->enabled) snprintf(dir, sizeof dir, "%s/textures", root);
    else snprintf(dir, sizeof dir, "%s/mods/off_%s", root, m->name);
    mkdir(dir, 0755);
    SDL_OpenURL(("file:///" + std::string(dir)).c_str());
}

extern "C" void textures_draw(float scale) {
    // Task 6 adds the install toolbar (zip / folder pickers) and its job lines above opt_begin; nothing here installs.
    textures_refresh(g_pending);
    g_pending = false;
    const char *root = rt_data_root();
    bool can_act = root && *root;

    opt_begin("##textures", scale);
    if (g_restart_note)
        ImGui::TextColored(PAL_WARN_V4, "Restart the game to apply the change.");
    if (g_error[0]) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(PAL_ERR_V4, "%s", g_error);
        ImGui::PopTextWrapPos();
    }

    int textures_n = 0;
    for (int i = 0; i < g_textures.n; i++)
        if (g_textures.items[i].type == MODS_TYPE_TEXTURES) textures_n++;
    opt_section("Installed");
    if (!textures_n) {
        opt_disable_next();
        opt_action("No texture pack installed", "",
                   "Download the pack below, then put its files in the textures folder.");
    }
    static char armed[128];  // the pack whose Remove was pressed once (the second press deletes)
    static double armed_at;
    for (int i = 0; can_act && i < g_textures.n; i++) {
        ModsInstalled &m = g_textures.items[i];
        if (m.type != MODS_TYPE_TEXTURES) continue;
        opt_section(m.title);
        bool en = m.enabled;
        if (opt_toggle("Enabled", &en, true, "Off puts the pack's files aside; on puts them back. Takes effect when "
                       "the game restarts.")) {
            char err[160];
            if (mods_install_set_enabled(root, m.name, en, err, sizeof err)) {
                m.enabled = en;
                g_error[0] = 0, g_pending = true, g_restart_note = true;
            } else snprintf(g_error, sizeof g_error, "%s", err);
        }
        if (opt_action("Open folder", "", "Shows where the pack keeps its files. A turned-off pack's files are in "
                        "the mods folder, under off_<name>."))
            open_pack_folder(root, &m);
        double now = ImGui::GetTime();
        if (armed[0] && !strcmp(armed, m.name) && now - armed_at < 3.0) {
            if (opt_action("Remove: press again", "",
                           "Deletes the pack's files now. The game's own files are untouched.")) {
                char err[160];
                if (mods_install_remove(root, m.name, err, sizeof err)) {
                    g_error[0] = 0, g_pending = true, armed[0] = 0;
                } else snprintf(g_error, sizeof g_error, "%s", err);
            }
        } else if (opt_action("Remove", "", "Deletes the pack's files. The game's own files are untouched.")) {
            snprintf(armed, sizeof armed, "%s", m.name);
            armed_at = now;
        }
        char size[32];
        tex_size(m.bytes, size, sizeof size);
        ImGui::TextDisabled("%d texture%s, %s on disk", m.files_n, m.files_n == 1 ? "" : "s", size);
    }

    opt_section("Replacement");
    if (opt_toggle("Replace textures", &g_settings.texpack, true, "When off, the game's own textures are used. Takes "
                   "effect when the game restarts.")) {
        settings_save();
        g_restart_note = true;
    }
    static const char *const cap_names[] = {"Full", "2048", "1024"};
    static const int cap_values[] = {0, 2048, 1024};
    int cap = g_settings.texpack_max == 2048 ? 1 : g_settings.texpack_max == 1024 ? 2 : 0;
    if (opt_choice("Size cap", &cap, cap_names, 3, 0, "Caps each pack image at upload. Full keeps the pack's own "
                    "size; lower sizes save VRAM. Takes effect when the game restarts.")) {
        g_settings.texpack_max = cap_values[cap];
        settings_save();
        g_restart_note = true;
    }

    opt_section("Download");
    ImGui::PushTextWrapPos(0);
    ImGui::TextDisabled("The pack is free from its author. Download it in your browser, then put its files in the "
                        "textures folder.");
    ImGui::PopTextWrapPos();
    if (opt_action("Get the 4K pack", "Henriko Magnifico",
                   "Opens the 4K pack's download page in your browser."))
        SDL_OpenURL(support_texpack_url());
#ifdef __APPLE__
    ImGui::Dummy(ImVec2(0, 6 * scale));
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(PAL_WARN_V4, "Texture packs need the Vulkan renderer and do not load with Metal yet.");
    ImGui::PopTextWrapPos();
#endif
    opt_end();
}
