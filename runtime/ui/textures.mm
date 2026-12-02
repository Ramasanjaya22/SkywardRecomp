// Textures page (start screen): Henriko Magnifico's 4K pack and any other Kenji-NX texture pack. A pack is a mod
// under runtime/mods (its files sit in <data>/textures, or mods/off_<name> while it is turned off) and the replacement
// itself is a Vulkan renderer feature; this page shows and edits that state. The pack is never downloaded or bundled:
// the link row opens the author's page and the player brings the files.
#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <string>
#include <vector>

#include "imgui.h"
#include "option_rows.h"
#include "palette.h"
#include "platform.h"  // (mkdir(p, m) on Windows)

extern "C" {
#include "../paths.h"
#include "../settings.h"
#include "mods/mods_install.h"
#include "mods/mods_manager.h"
}

extern "C" const char *support_texpack_url(void);  // support.mm: the pack's download page
extern "C" SDL_Window *ui_window(void);            // the launcher window (nvn's device.c / metal.m): the pickers' parent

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

// The page's size line needs a stat per file (568 for the 4K pack) and each PNG's IHDR; that walk runs once per list
// state, keyed by what the loaded list already gives (name + files_n + bytes), never per frame. Updates only add a new
// key (the old one stops matching), so the cache stays bounded by the installs done in one launcher session.
struct PackBytes { std::string key; uint64_t disk, vram; };
static std::vector<PackBytes> g_pack_bytes;

static void pack_bytes(const char *root, const ModsInstalled &m, uint64_t *disk, uint64_t *vram) {
    char key[192];
    snprintf(key, sizeof key, "%s|%d|%llu", m.name, m.files_n, (unsigned long long)m.bytes);
    for (const PackBytes &p : g_pack_bytes)
        if (p.key == key) {
            *disk = p.disk, *vram = p.vram;
            return;
        }
    *disk = m.bytes, *vram = 0;  // the list's own total is the fallback if the sidecar can't be read
    if (mods_texture_pack_bytes(root, m.name, disk, vram) && g_pack_bytes.size() < 128)
        g_pack_bytes.push_back({key, *disk, *vram});
}

// The pack's files are in textures/ when it is on, in mods/off_<name> when it is off.
static void open_pack_folder(const char *root, const ModsInstalled *m) {
    char dir[1100];
    if (m->enabled) snprintf(dir, sizeof dir, "%s/textures", root);
    else snprintf(dir, sizeof dir, "%s/mods/off_%s", root, m->name);
    mkdir(dir, 0755);
    SDL_OpenURL(("file:///" + std::string(dir)).c_str());
}

// The install pickers sit above the rows, outside the focus manager (the Mods page's toolbar): the mod manager runs
// the install on its own thread (zip unpacks to staging; a picked folder is read-only staging), so the page never blocks.
static void SDLCALL picked_pack_zip(void *user, const char *const *files, int) {
    (void)user;
    if (files && files[0]) mods_manager_install_local(files[0]);
}
static void SDLCALL picked_pack_folder(void *user, const char *const *files, int) {
    (void)user;
    if (files && files[0]) mods_manager_install_local_folder(files[0]);
}

// The mapper's refusal also covers every drop with nothing usable in it; on this page that means no pack files.
static const char *job_reason(const ModsJobUi &j) {
    if (!j.err[0]) return "see the Mods page";
    if (!strcmp(j.err, "this mod isn't a romfs mod or a texture pack")) return "no textures found in that download";
    return j.err;
}

extern "C" void textures_draw(float scale) {
    const char *root = rt_data_root();
    bool can_act = root && *root;
    if (can_act) mods_manager_init(root);  // idempotent: installs must work even if the Mods page was never opened

    ImGui::BeginDisabled(!can_act);
    static const SDL_DialogFileFilter pack_filter[] = {{"Texture pack (zip)", "zip"}};
    if (ImGui::Button("Install from zip...##tex"))
        SDL_ShowOpenFileDialog(picked_pack_zip, NULL, ui_window(), pack_filter, 1, NULL, false);
    ImGui::SameLine();
    if (ImGui::Button("Install from folder...##tex"))
        SDL_ShowOpenFolderDialog(picked_pack_folder, NULL, ui_window(), NULL, false);
    ImGui::EndDisabled();

    // The manager's job lines, the Mods page's pattern: progress while running, one Cancel for all, then the result
    // until Dismiss. A job that finished since the last draw reloads the list now, not at the next 1 Hz tick.
    static unsigned g_jobs_finished;  // bit per manager slot (finished at the last draw)
    ModsSnapshot snap;
    mods_manager_snapshot(&snap);
    unsigned finished = 0;
    bool running = false;
    for (int i = 0; i < snap.jobs_n; i++) {
        if (snap.jobs[i].finished) finished |= 1u << snap.jobs[i].slot;
        else running = true;
    }
    if (finished & ~g_jobs_finished) g_pending = true;
    g_jobs_finished = finished;
    for (int i = 0; i < snap.jobs_n; i++) {
        const ModsJobUi &j = snap.jobs[i];
        if (j.finished) continue;
        float frac = j.total ? (float)((double)j.done / (double)j.total) : 0.0f;
        ImGui::Text("%s  %s", j.title, j.status);
        ImGui::ProgressBar(frac, ImVec2(-1, 12 * scale), j.total ? "" : j.status);
    }
    if (running && ImGui::Button("Cancel installs##tex")) mods_manager_cancel();
    for (int i = 0; i < snap.jobs_n; i++) {
        const ModsJobUi &j = snap.jobs[i];
        if (!j.finished) continue;
        if (j.ok) ImGui::TextColored(PAL_OK_V4, "Installed: %s - restart the game to use it.", j.title);
        else ImGui::TextColored(PAL_ERR_V4, "Install failed: %s - %s", j.title, job_reason(j));
        ImGui::SameLine();
        if (ImGui::SmallButton((std::string("Dismiss##tex") + std::to_string(j.slot)).c_str()))
            mods_manager_dismiss(j.slot);
    }

    textures_refresh(g_pending);
    g_pending = false;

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
        char size[32], vram[32];
        uint64_t disk = m.bytes, vid = 0;
        pack_bytes(root, m, &disk, &vid);
        tex_size(disk, size, sizeof size);
        tex_size(vid, vram, sizeof vram);
        ImGui::TextDisabled("%d texture%s, %s on disk, ~%s VRAM (approx)", m.files_n, m.files_n == 1 ? "" : "s",
                            size, vram);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("VRAM is estimated at each pack image's full RGBA8 size (w x h x 4). DDS files are "
                              "compressed and count 0.");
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
