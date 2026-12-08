#include "settings.h"
#include "nvn/gpu_caps.h"  // the OS gate and the reason it answers with (settings_log_upscaler_clamp)

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>

#include "hle.h"
#include "hle/mouse_sword.h"  // MS_*: one range and one default for the mouse combat settings (settings, menu, step)
#include "input_bind.h"
#include "stick.h"  // STICK_*: the stick deadzone's range and defaults (runtime/stick.h and its tests)

#define SETTINGS_FILE settings_file()

// LARECOMP_SETTINGS=<path>: another settings file (test runs never touch the player's skywardrecomp.ini)
static const char *settings_file(void) {
    const char *e = getenv("LARECOMP_SETTINGS");
    return e && *e ? e : "skywardrecomp.ini";
}

const char *const g_enemy_colour_modes[N_ENEMY_COLOUR_MODES] = {"Off", "Random per seed", "Random every load"};
// Saved value names/positions frozen in tools/test_settings_keys.py: append only.
static const char *const k_enemy_colour_keys[N_ENEMY_COLOUR_MODES] = {"off", "seed", "load"};  // (skywardrecomp.ini)
const char *const g_screen_filters[N_SCREEN_FILTERS] = {"Off", "Grayscale", "Vivid", "4K Mod (Civer)"};
// Saved value names/positions frozen in tools/test_settings_keys.py: append only.
static const char *const k_screen_filter_keys[N_SCREEN_FILTERS] = {"off", "grayscale", "vivid", "civer"};  // (else: off)
// Saved value names/positions frozen in tools/test_settings_keys.py: append only.
static const char *const k_latency_keys[] = {"off", "anti_lag", "reflex"};  // (LATENCY_OFF, LATENCY_ANTI_LAG, LATENCY_REFLEX)

Settings g_settings = {
    .aspect = ASPECT_UNLOCKED,
    .fullscreen = false,
    .volume = 1.0f,
    .free_cam_sens = 1.0f,
    .mouse_sens = 1.0f,
    .mouse_deadzone = MS_DEFAULT_DEADZONE,   // (vanilla: the slice's old fixed thresholds)
    .mouse_diag_snap = MS_DEFAULT_DIAG_SNAP,
    .lstick_deadzone = STICK_DZ_DEFAULT,      // (runtime/stick.h; "Stick deadzone" in the menu)
    .rstick_deadzone = STICK_DZ_DEFAULT,
    .stick_outer_range = STICK_OUTER_DEFAULT,
    .stick_center = {0, 0, 0, 0},
    .motion_controls = false,
    .motion_sens = 100,
    .gyro_aim = true,
    .gyro_sens = 1.0f,
    .motion_bias = {0, 0, 0},
    .dsu_enabled = false,
    .dsu_host = "127.0.0.1",
    .dsu_port = 26760,
    .reverb = true,
    .movie_audio = true,
    .rumble = true,
    .skip_launcher = false,
    .rumble_strength = 100,
    .controller_light = true,
    .menu_confirm = MENU_CONFIRM_CONTROLLER,
    .show_fps = false,
    .vsync = false,
    .fullscreen_monitor = 0,
    .anti_lag = true,
    .latency = LATENCY_ANTI_LAG,  // (the anti_lag default: Anti-Lag 2 on, Reflex never by default)
    .framegen = FRAMEGEN_OFF,
    .texpack = true,  // (a pack in <data root>/textures replaces matching game textures)
    .texpack_max = 0,  // (Full: pack PNGs upload at their own size)
    .anisotropy = 16,
    .inv_keys = true,
    .tracker = true,
    .tracker_filters = -1,
    .chaos_letters = CHAOS_LETTERS_MAP,
    .diff_damage = 1.0f,
    .walk_speed = 1.0f,
    .walk_speed_dungeons = false,
    .cheat_move_speed = 1.0f, .cheat_run_speed = 1.0f, .cheat_game_speed = 1.0f,
    .upscaler = UPSCALE_SHARP,  // (MetalFX on macOS, AMD FSR 1 on Windows)
    .upscaler_auto = true,
    .sharpen = false,
    .res_auto = true,
    .livesplit_host = "localhost:16834",
#ifndef __APPLE__
    .bg_input = true,  // (as before the setting; on macOS it needs Input Monitoring permission, so Off there)
#endif
};

// The game's own text languages: its RomFS carries these per region (regionUS/USen|USes|USfr, regionEU/EUen|EUes|...,
// regionJP/JPja, regionKR/KRkr, regionTW/TWch, regionCN/CNch), and the game picks one from the system language it
// reads back (runtime/services/am.c), exactly as it does on the console. Codes as the Switch reports them, except for
// the Chinese ones: the game only recognizes zh-Hans / zh-Hant and falls back to Japanese when told zh-CN / zh-TW.
// Saved value names/positions frozen in tools/test_settings_keys.py: append only.
const char *const g_language_codes[N_LANGUAGES] = {"auto", "ja", "en-US", "es", "fr", "de", "it", "nl", "ru", "ko",
                                                   "zh-Hans", "zh-Hant"};
const char *const g_language_names[N_LANGUAGES] = {"Auto", "Japanese", "English", "Spanish", "French", "German",
                                                   "Italian", "Dutch", "Russian", "Korean", "Chinese (Simplified)",
                                                   "Chinese (Traditional)"};

// LANG_AUTO: the host's own language (LANG=es_ES.UTF-8 -> es), en-US when it is none of the game's. Linux only:
// macOS / Windows apps get no locale variables from the system, so Auto is English there (pick one in settings).
static const char *host_language(void) {
#ifndef __linux__
    return "en-US";
#endif
    const char *e = getenv("LC_ALL");
    if (!e || !*e) e = getenv("LC_MESSAGES");
    if (!e || !*e) e = getenv("LANG");
    if (!e || !*e || !strcmp(e, "C") || !strcmp(e, "POSIX")) return "en-US";
    if (!strncmp(e, "zh", 2) && (!e[2] || strchr("_-.@", e[2]))) {
        char locale[64];
        snprintf(locale, sizeof locale, "%s", e);
        locale[strcspn(locale, ".@")] = 0;
        for (char *p = locale; *p; ++p) *p = (char)tolower((unsigned char)*p);
        bool traditional = false;
        char *next;
        for (char *part = strtok_r(locale, "_-", &next); part; part = strtok_r(NULL, "_-", &next)) {
            // An explicit script takes precedence over the region, e.g. zh-Hans-HK.
            if (!strcmp(part, "hant")) return "zh-Hant";
            if (!strcmp(part, "hans")) return "zh-Hans";
            if (!strcmp(part, "tw") || !strcmp(part, "hk") || !strcmp(part, "mo")) traditional = true;
        }
        return traditional ? "zh-Hant" : "zh-Hans";
    }
    char l[8] = {0};
    size_t n = 0;
    for (const char *p = e; *p && *p != '.' && *p != '@' && *p != '_' && n < sizeof l - 1; p++) l[n++] = *p;
    static const struct { const char *loc, *code; } map[] = {{"ja", "ja"}, {"ko", "ko"}, {"ru", "ru"}, {"nl", "nl"},
                                                             {"de", "de"}, {"it", "it"}, {"fr", "fr"}, {"es", "es"}};
    for (size_t i = 0; i < sizeof map / sizeof *map; i++)
        if (!strcmp(l, map[i].loc)) return map[i].code;
    return "en-US";
}

const char *settings_language(void) {
    int i = g_settings.language;
    return i > LANG_AUTO && i < N_LANGUAGES ? g_language_codes[i] : host_language();
}

const char *settings_language_name(void) {
    const char *c = settings_language();
    for (int i = 0; i < N_LANGUAGES; i++)
        if (!strcmp(c, g_language_codes[i])) return g_language_names[i];
    return "English";
}

int g_default_upscaler = UPSCALE_SHARP;
int g_default_res_mode = 1;  // SkywardRecomp: SS HD renders 1080p; Match made a 1280x720 window render 720p (blurry)
bool g_gpu_integrated;

static const char *res_name(int m) {
    static char n[8];
    if (m >= 1 && m <= 8) { snprintf(n, sizeof n, "%dx", m); return n; }
    return m == RES_DYNAMIC ? "dynamic" : m == RES_Q75 ? "75%" : m == RES_Q50 ? "50%" : m == RES_Q25 ? "25%" : "match";
}

void settings_resolve_defaults(bool integrated) {
    const char *e = getenv("LARECOMP_INTEGRATED");
    if (e && *e) integrated = atoi(e) != 0;
    g_gpu_integrated = integrated;
    g_default_upscaler = integrated ? UPSCALE_BILINEAR : UPSCALE_SHARP;
    g_default_res_mode = 1;  // 1x (720p on an integrated GPU, output_scale.c); Dynamic is not a default until it is reliable
    if (g_settings.upscaler_auto) g_settings.upscaler = g_default_upscaler;
    if (g_settings.res_auto) g_settings.res_mode = g_default_res_mode;
    LOG("[settings] %s GPU: upscaler %s (%s), resolution %s (%s), anti-aliasing %s\n", integrated ? "integrated" : "discrete / other",
        g_settings.upscaler == UPSCALE_BILINEAR ? "bilinear" : g_settings.upscaler == UPSCALE_FSR1 ? "fsr1" : g_settings.upscaler == UPSCALE_FSR ? "fsr" : g_settings.upscaler == UPSCALE_FSR_AA ? "fsr_aa" : g_settings.upscaler == UPSCALE_DLSS ? "dlss" : g_settings.upscaler == UPSCALE_DLAA ? "dlaa" : "metalfx",
        g_settings.upscaler_auto ? "default" : "chosen", res_name(g_settings.res_mode), g_settings.res_auto ? "default" : "chosen",
        g_settings.antialias == AA_SMAA ? "smaa" : "off");
}

int g_gpu_tier = GPU_TIER_MID;
const char *const g_gpu_tier_names[3] = {"Low", "Mid", "High"};

// shortcut: tiers come from memory size alone (<4 GB or integrated: low, <8 GB: mid), not from a GPU database; upgrade
// if a 6 GB card is found to be too slow for High.
void settings_set_gpu(const char *name, bool integrated, unsigned long long vram_mb) {
    g_gpu_tier = integrated || vram_mb < 4096 ? GPU_TIER_LOW : vram_mb < 8192 ? GPU_TIER_MID : GPU_TIER_HIGH;
    LOG("[settings] gpu %s: %llu MB, tier %s\n", name, vram_mb, g_gpu_tier_names[g_gpu_tier]);
}

void settings_apply_recommended(int t, int best_temporal) {
    Settings *s = &g_settings;
    bool temporal = t == GPU_TIER_HIGH && best_temporal >= 0;  // (the best engine this GPU runs: FSR 4 / 3.1 or DLSS)
    // FSR's Native AA is the same engine at the display's size: FSR 4 where the GPU runs it (RDNA 4), else 3.1. DLSS
    // keeps its scaling mode: DLAA's full-size pass would eat the frame budget a 120 fps target leaves.
    int engine = best_temporal == UPSCALE_FSR ? UPSCALE_FSR_AA : best_temporal;
    s->upscaler_auto = !temporal, s->upscaler = temporal ? engine : g_default_upscaler;
    s->res_auto = true, s->res_mode = g_default_res_mode;
    s->antialias = t == GPU_TIER_LOW || temporal ? AA_OFF : AA_SMAA;  // (a temporal upscaler anti-aliases itself)
    s->shadow_quality = t == GPU_TIER_HIGH ? SHADOW_HIGH : SHADOW_DEFAULT;
    s->ao_quality = t == GPU_TIER_HIGH ? AO_HIGH : AO_SWITCH;
    s->anisotropy = t == GPU_TIER_LOW ? 4 : t == GPU_TIER_MID ? 8 : 16;
    // 120 fps: the game's timestep follows the target (hle/framepace.c). Frame generation Auto fills the headroom of a
    // display faster than the game's cadence and turns itself off, with a logged reason, when there is none or the GPU
    // can't make frames (nvn/vulkan/framegen_sched.h). Only the cards that run a temporal engine were measured for it;
    // a lower tier picked from the menu goes back to the game's own rate.
    s->fps_target = temporal ? FPS_120 : FPS_AUTO;
    s->framegen = temporal ? FRAMEGEN_AUTO : FRAMEGEN_OFF;
}

void settings_apply_pending(int best_temporal) {
    if (!g_settings.recommended_pending) return;
    g_settings.recommended_pending = false;
    settings_apply_recommended(g_gpu_tier, best_temporal);
    LOG("[settings] recommended video settings for tier %s applied (upscaler %d, fps %d, framegen %d)\n",
        g_gpu_tier_names[g_gpu_tier], g_settings.upscaler, g_settings.fps_target, g_settings.framegen);
    settings_save();
}

// The "auto" upscaler on a High-tier card that runs a temporal engine is that engine - what the recommended preset picks
// (settings_apply_recommended: FSR 4 / 3.1 as Native AA, DLSS in its scaling mode) - on every start, not only once at the
// first PLAY: a player past that question, a saved "auto" and an FSR 4 library installed later all get it. An upscaler the
// player named (upscaler_auto false) is never touched, and "auto" stays "auto" in the file, so it follows the GPU's engines.
void settings_resolve_temporal_default(int best_temporal) {
    if (!g_settings.upscaler_auto || g_gpu_tier != GPU_TIER_HIGH || best_temporal < 0) return;
    int engine = best_temporal == UPSCALE_FSR ? UPSCALE_FSR_AA : best_temporal;
    if (g_settings.upscaler == engine) return;
    g_settings.upscaler = engine;
    LOG("[settings] upscaler auto: %s (the best temporal engine this GPU runs)\n", engine == UPSCALE_DLSS ? "DLSS" : "FSR Native AA");
}

static Settings g_defaults;  // g_settings as built, before the file: what the menu's "Reset this page" goes back to

void settings_reset_video(void) {  // (the window's own state - fullscreen, monitor, aspect - is left as it is)
    Settings *d = &g_defaults, *s = &g_settings;
    s->anisotropy = d->anisotropy, s->anti_lag = d->anti_lag, s->latency = d->latency, s->framegen = d->framegen;
    s->antialias = d->antialias;
    s->ao_quality = d->ao_quality, s->blur_removal = d->blur_removal, s->fps_target = d->fps_target;
    s->hide_hero_icon = d->hide_hero_icon, s->lod_bias = d->lod_bias, s->screen_filter = d->screen_filter;
    s->shadow_quality = d->shadow_quality, s->sharpen = d->sharpen, s->vsync = d->vsync;
    s->upscaler_auto = true, s->upscaler = g_default_upscaler;  // (what this GPU defaults to, not the build's)
    settings_resolve_temporal_default(gpu_caps_best_temporal());  // (and on a High card, the engine it runs)
    s->res_auto = true, s->res_mode = g_default_res_mode;
}

void settings_reset_audio(void) {
    g_settings.volume = g_defaults.volume, g_settings.reverb = g_defaults.reverb;
    g_settings.movie_audio = g_defaults.movie_audio;
}

void settings_reset_cheats(void) {  // (one-time writes - max hearts, wallet, shield - are actions, not settings)
    Settings *d = &g_defaults, *s = &g_settings;
    s->cheat_hearts = d->cheat_hearts, s->cheat_ammo = d->cheat_ammo, s->cheat_rupees = d->cheat_rupees;
    s->cheat_stamina = d->cheat_stamina, s->cheat_invincible = d->cheat_invincible;
    s->cheat_skyward_strike = d->cheat_skyward_strike, s->cheat_hit_range = d->cheat_hit_range;
    s->cheat_moonjump = d->cheat_moonjump, s->cheat_loftwing = d->cheat_loftwing, s->cheat_beetle = d->cheat_beetle;
    s->cheat_move_speed = d->cheat_move_speed, s->cheat_run_speed = d->cheat_run_speed;
    s->cheat_game_speed = d->cheat_game_speed;
}

void settings_reset_controls(void) {  // (what the player measured - stick centres, gyro bias - and the bindings stay)
    Settings *d = &g_defaults, *s = &g_settings;
    s->bg_input = d->bg_input, s->dpad_move = d->dpad_move, s->free_cam = d->free_cam;
    s->free_cam_sens = d->free_cam_sens, s->lstick_deadzone = d->lstick_deadzone, s->rstick_deadzone = d->rstick_deadzone;
    s->stick_outer_range = d->stick_outer_range, s->menu_confirm = d->menu_confirm, s->move_360 = d->move_360;
    s->motion_controls = d->motion_controls, s->motion_sens = d->motion_sens, s->gyro_aim = d->gyro_aim, s->gyro_sens = d->gyro_sens, s->prompts = d->prompts;
    s->mouse_camera = d->mouse_camera, s->mouse_combat = d->mouse_combat, s->mouse_deadzone = d->mouse_deadzone;
    s->mouse_diag_snap = d->mouse_diag_snap, s->mouse_rmb_bash = d->mouse_rmb_bash, s->mouse_sens = d->mouse_sens;
    s->rumble = d->rumble, s->rumble_strength = d->rumble_strength, s->zr_attack = d->zr_attack;
}

static int framegen_parse(const char *val) {  // 0 Off, 1 Auto, 2..8 fixed; 3x accepted, >8 clamps; text -> Off
    if (!strcmp(val, "off")) return FRAMEGEN_OFF;
    if (!strcmp(val, "auto")) return FRAMEGEN_AUTO;
    char *end;
    long n = strtol(val, &end, 10);
    if (*end == 'x') end++;  // (a hand-written "3x")
    while (*end == ' ' || *end == '\t') end++;
    if (end == val || *end || n < 0) {
        if (end == val || *end) LOG("[settings] framegen %s: not a number, Off\n", val);
        return FRAMEGEN_OFF;
    }
    if (n == 0) return FRAMEGEN_OFF;
    if (n == 1) return FRAMEGEN_AUTO;
    return n > FRAMEGEN_MAX ? FRAMEGEN_MAX : (int)n;
}

// The ini keeps the stored value (never rewritten by a load); the renderer and the menu use the gate's answer for it.
// One line, once, naming both sides and the table's reason, so a Vulkan-only value read on macOS is explicable from the
// log rather than only from the picture. gpu_caps_gate() is the one owner of the answer; this only says it.
void settings_log_upscaler_clamp(void) {
    static bool logged;
    if (logged) return;
    GpuEngine stored = (GpuEngine)g_settings.upscaler;
    GpuEngine used = gpu_caps_gate(stored);
    if (used == stored) return;
    logged = true;
    LOG("[settings] upscaler %s kept: %s; using %s\n", gpu_caps_key(stored),
        gpu_caps_reason_text(gpu_caps_why(stored)), gpu_caps_key(used));
}

void settings_load(void) {
    static bool loaded;
    if (loaded) return;
    loaded = true;
    g_defaults = g_settings;
    // (the LAS Recomp era's name: carried over once, so an existing data folder keeps its settings)
    const char *e = getenv("LARECOMP_SETTINGS");
    if (!(e && *e)) {
        FILE *have = fopen("skywardrecomp.ini", "r");
        if (have) fclose(have);
        else if (rename("larecomp.ini", "skywardrecomp.ini") == 0) LOG("[settings] larecomp.ini -> skywardrecomp.ini\n");
    }
    FILE *f = fopen(SETTINGS_FILE, "r");
    if (!f) return;
    char line[256];
    bool tip_key = false, aspect_key = false, look_key = false;
    bool have_lstick = false, have_rstick = false, have_latency = false;
    int old_stick_deadzone = -1;  // (v0.8.4 had one deadzone for both sticks, in percent)
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        char key[64];
        char val[128] = {0};
        int fields = sscanf(line, " %63[^= ] = %127[^\n]", key, val);
        if (fields < 1) continue;
        if (fields != 2) continue;
        if (!strcmp(key, "aspect")) g_settings.aspect = !strcmp(val, "original") ? ASPECT_ORIGINAL : ASPECT_UNLOCKED;
        else if (!strcmp(key, "fullscreen")) g_settings.fullscreen = atoi(val) != 0;
        else if (!strcmp(key, "volume")) g_settings.volume = (float)atof(val);
        else if (!strcmp(key, "reverb")) g_settings.reverb = atoi(val) != 0;
        else if (!strcmp(key, "movie_audio")) g_settings.movie_audio = atoi(val) != 0;
        else if (!strcmp(key, "show_fps")) g_settings.show_fps = atoi(val) != 0;
        else if (!strcmp(key, "vsync")) g_settings.vsync = atoi(val) != 0;
        else if (!strcmp(key, "texpack")) g_settings.texpack = atoi(val) != 0;
        else if (!strcmp(key, "texpack_max")) {  // (1024 / 2048: a PNG cap; anything else is Full = 0)
            int n = atoi(val);
            g_settings.texpack_max = n == 1024 || n == 2048 ? n : 0;
        }
        else if (!strcmp(key, "fullscreen_monitor")) g_settings.fullscreen_monitor = atoi(val);
        else if (!strcmp(key, "anti_lag")) g_settings.anti_lag = atoi(val) != 0;
        else if (!strcmp(key, "latency")) {  // (the new axis; a file from before it has only anti_lag)
            for (int i = 0; i < 3; i++)
                if (!strcmp(val, k_latency_keys[i])) g_settings.latency = i, have_latency = true;
        }
        else if (!strcmp(key, "framegen")) g_settings.framegen = framegen_parse(val);
        else if (!strcmp(key, "fps")) {  // (auto, 30, 60, 90, 120, unlocked: anything else is auto)
            int n = atoi(val);
            g_settings.fps_target = !strcmp(val, "unlocked") ? FPS_UNLOCKED
                                  : n == 30 || n == 60 || n == 90 || n == 120 ? n : FPS_AUTO;
        }
        else if (!strcmp(key, "anisotropy")) {  // (0, 2, 4, 8, 16: other values round down)
            int n = atoi(val);
            g_settings.anisotropy = n >= 16 ? 16 : n >= 8 ? 8 : n >= 4 ? 4 : n >= 2 ? 2 : 0;
        }
        else if (!strcmp(key, "lod_bias")) g_settings.lod_bias = fminf(0.0f, fmaxf(-2.0f, (float)atof(val)));
        else if (!strcmp(key, "resolution")) {  // (auto: never chosen, the GPU's default)
            int n = atoi(val);
            g_settings.res_auto = !strcmp(val, "auto");
            if (g_settings.res_auto) { g_settings.res_mode = g_default_res_mode; continue; }
            g_settings.res_mode = !strcmp(val, "dynamic") ? RES_DYNAMIC : (!strcmp(val, "75%") || !strcmp(val, "67%")) ? RES_Q75 :
                                  !strcmp(val, "50%") ? RES_Q50 : !strcmp(val, "25%") ? RES_Q25 :
                                  (n >= 1 && n <= 2) ? n : (n >= 3 && n <= 8) ? 2 : RES_MATCH;  // (3x/4x hidden: not optimised yet; 5x-8x were removed)
            if (n >= 3 && n <= 8) LOG("[settings] resolution %dx -> 2x (3x and 4x are hidden for now)\n", n);
        }
        else if (!strcmp(key, "upscaler")) {  // (metalfx / fsr1: this OS's; auto: never chosen, the GPU's default)
            g_settings.upscaler_auto = !strcmp(val, "auto");
            if (!g_settings.upscaler_auto) g_settings.upscaler = !strcmp(val, "bilinear") ? UPSCALE_BILINEAR
                : !strcmp(val, "fsr") ? UPSCALE_FSR : !strcmp(val, "fsr1") ? UPSCALE_FSR1
                : !strcmp(val, "dlss") ? UPSCALE_DLSS : !strcmp(val, "dlaa") ? UPSCALE_DLAA
                : !strcmp(val, "fsr_aa") ? UPSCALE_FSR_AA : UPSCALE_SHARP;
            else g_settings.upscaler = g_default_upscaler;
        }
        else if (!strcmp(key, "antialias")) g_settings.antialias = !strcmp(val, "off") ? AA_OFF : AA_SMAA;  // ("fxaa": SMAA now)
        else if (!strcmp(key, "sharpen")) g_settings.sharpen = atoi(val) != 0;
        else if (!strcmp(key, "shadows")) g_settings.shadow_quality = !strcmp(val, "high") ? SHADOW_HIGH : SHADOW_DEFAULT;
        else if (!strcmp(key, "ambient_occlusion")) g_settings.ao_quality = !strcmp(val, "high") ? AO_HIGH : !strcmp(val, "off") ? AO_OFF : AO_SWITCH;
        else if (!strcmp(key, "inv_keys")) g_settings.inv_keys = atoi(val) != 0;
        else if (!strcmp(key, "dpad_move")) g_settings.dpad_move = atoi(val) != 0;
        else if (!strcmp(key, "free_cam")) g_settings.free_cam = atoi(val) != 0;
        else if (!strcmp(key, "zr_attack")) g_settings.zr_attack = atoi(val) != 0;
        else if (!strcmp(key, "free_cam_sens")) g_settings.free_cam_sens = (float)atof(val);
        else if (!strcmp(key, "mouse_camera")) g_settings.mouse_camera = atoi(val) != 0;
        else if (!strcmp(key, "mouse_combat")) g_settings.mouse_combat = atoi(val) != 0;
        else if (!strcmp(key, "mouse_sens")) g_settings.mouse_sens = (float)atof(val);
        else if (!strcmp(key, "mouse_deadzone")) g_settings.mouse_deadzone = (float)atof(val);
        else if (!strcmp(key, "mouse_diag_snap")) g_settings.mouse_diag_snap = (float)atof(val);
        else if (!strcmp(key, "mouse_rmb_bash")) g_settings.mouse_rmb_bash = atoi(val) != 0;
        else if (!strcmp(key, "lstick_deadzone")) g_settings.lstick_deadzone = (float)atof(val), have_lstick = true;
        else if (!strcmp(key, "rstick_deadzone")) g_settings.rstick_deadzone = (float)atof(val), have_rstick = true;
        else if (!strcmp(key, "stick_outer_range")) g_settings.stick_outer_range = (float)atof(val);
        else if (!strcmp(key, "stick_deadzone")) old_stick_deadzone = atoi(val);  // (carried into both sticks below)
        else if (!strcmp(key, "stick_center")) {
            int lx = 0, ly = 0, rx = 0, ry = 0;
            if (sscanf(val, "%d,%d,%d,%d", &lx, &ly, &rx, &ry) == 4)
                g_settings.stick_center[0] = lx, g_settings.stick_center[1] = ly,
                g_settings.stick_center[2] = rx, g_settings.stick_center[3] = ry;
        }
        else if (!strcmp(key, "motion_controls")) g_settings.motion_controls = atoi(val) != 0;
        else if (!strcmp(key, "motion_sens")) g_settings.motion_sens = atoi(val);
        else if (!strcmp(key, "gyro_aim")) g_settings.gyro_aim = atoi(val) != 0;
        else if (!strcmp(key, "gyro_sens")) g_settings.gyro_sens = (float)atof(val);
        else if (!strcmp(key, "dsu_enabled")) g_settings.dsu_enabled = atoi(val) != 0;
        else if (!strcmp(key, "dsu_host")) strlcpy(g_settings.dsu_host, val, sizeof g_settings.dsu_host);
        else if (!strcmp(key, "dsu_port")) g_settings.dsu_port = atoi(val);
        else if (!strcmp(key, "motion_bias"))
            sscanf(val, "%f,%f,%f", &g_settings.motion_bias[0], &g_settings.motion_bias[1], &g_settings.motion_bias[2]);
        else if (!strcmp(key, "rumble")) g_settings.rumble = atoi(val) != 0;
    else if (!strcmp(key, "skip_launcher")) g_settings.skip_launcher = atoi(val) != 0;
        else if (!strcmp(key, "rumble_strength")) g_settings.rumble_strength = atoi(val);
        else if (!strcmp(key, "controller_light")) g_settings.controller_light = atoi(val) != 0;
        else if (!strcmp(key, "background_input")) g_settings.bg_input = atoi(val) != 0;
        else if (!strcmp(key, "move_360")) g_settings.move_360 = atoi(val) != 0;
        else if (!strcmp(key, "blur_removal")) g_settings.blur_removal = atoi(val) != 0;
        else if (!strcmp(key, "hide_hero_icon")) g_settings.hide_hero_icon = atoi(val) != 0;
        else if (!strcmp(key, "mirror_mode")) g_settings.mirror_mode = false;  // (hidden: always off, issue #57)
        else if (!strcmp(key, "prompts")) g_settings.prompts = !strcmp(val, "nintendo") ? PROMPTS_NINTENDO : !strcmp(val, "xbox") ?
                                                              PROMPTS_XBOX : !strcmp(val, "playstation") ? PROMPTS_PLAYSTATION : PROMPTS_AUTO;
        else if (!strcmp(key, "menu_confirm")) g_settings.menu_confirm = !strcmp(val, "game") ? MENU_CONFIRM_GAME
                                                                                                  : MENU_CONFIRM_CONTROLLER;
        else if (!strcmp(key, "language")) {  // ("auto" or one of the game's codes; anything else: auto)
            // (zh-CN / zh-TW: what a settings file from before this wrote; the game reads zh-Hans / zh-Hant)
            const char *v = !strcmp(val, "zh-CN") ? "zh-Hans" : !strcmp(val, "zh-TW") ? "zh-Hant" : val;
            g_settings.language = LANG_AUTO;
            for (int i = 1; i < N_LANGUAGES; i++)
                if (!strcmp(v, g_language_codes[i])) g_settings.language = i;
        }
        else if (!strcmp(key, "tracker")) g_settings.tracker = atoi(val) != 0;
        else if (!strcmp(key, "tracker_filters")) g_settings.tracker_filters = atoi(val);
        else if (!strcmp(key, "menu_tip_seen")) g_settings.menu_tip_seen = atoi(val) != 0, tip_key = true;
        else if (!strcmp(key, "aspect_asked")) g_settings.aspect_asked = atoi(val) != 0, aspect_key = true;
        else if (!strcmp(key, "look_asked")) g_settings.look_asked = atoi(val) != 0, look_key = true;
        else if (!strcmp(key, "recommended_pending")) g_settings.recommended_pending = atoi(val) != 0;
        else if (!strcmp(key, "onedrive_kept")) g_settings.onedrive_kept = atoi(val) != 0;
        else if (!strcmp(key, "chaos_letters"))
            g_settings.chaos_letters = !strcmp(val, "off") ? CHAOS_LETTERS_OFF : !strcmp(val, "explored") ? CHAOS_LETTERS_EXPLORED : CHAOS_LETTERS_MAP;
        else if (!strcmp(key, "cheat_hearts")) g_settings.cheat_hearts = atoi(val) != 0;
        else if (!strcmp(key, "cheat_ammo")) g_settings.cheat_ammo = atoi(val) != 0;
        else if (!strcmp(key, "cheat_rupees")) g_settings.cheat_rupees = atoi(val) != 0;
        else if (!strcmp(key, "cheat_stamina")) g_settings.cheat_stamina = atoi(val) != 0;
        else if (!strcmp(key, "cheat_invincible")) g_settings.cheat_invincible = atoi(val) != 0;
        else if (!strcmp(key, "cheat_skyward_strike")) g_settings.cheat_skyward_strike = atoi(val) != 0;
        else if (!strcmp(key, "cheat_hit_range")) g_settings.cheat_hit_range = atoi(val) != 0;
        else if (!strcmp(key, "cheat_moonjump")) g_settings.cheat_moonjump = atoi(val) != 0;
        else if (!strcmp(key, "cheat_loftwing")) g_settings.cheat_loftwing = atoi(val) != 0;
        else if (!strcmp(key, "cheat_beetle")) g_settings.cheat_beetle = atoi(val) != 0;
        else if (!strcmp(key, "cheat_move_speed")) g_settings.cheat_move_speed = (float)atof(val);
        else if (!strcmp(key, "cheat_run_speed")) g_settings.cheat_run_speed = (float)atof(val);
        else if (!strcmp(key, "cheat_game_speed")) g_settings.cheat_game_speed = (float)atof(val);
        else if (!strcmp(key, "cheat_hookshot")) g_settings.cheat_hookshot = atoi(val) != 0;
        else if (!strcmp(key, "no_buff_drops")) g_settings.no_buff_drops = atoi(val) != 0;
        else if (!strcmp(key, "diff_damage")) g_settings.diff_damage = (float)atof(val);
        else if (!strcmp(key, "walk_speed")) g_settings.walk_speed = (float)atof(val);
        else if (!strcmp(key, "walk_speed_dungeons")) g_settings.walk_speed_dungeons = atoi(val) != 0;
        else if (!strcmp(key, "diff_ohko")) g_settings.diff_ohko = atoi(val) != 0;
        else if (!strcmp(key, "diff_hero")) g_settings.diff_hero = atoi(val) != 0;
        else if (!strcmp(key, "timer")) g_settings.timer = atoi(val) != 0;
        else if (!strcmp(key, "timer_position")) g_settings.timer_pos = !strcmp(val, "right") ? TIMER_POS_RIGHT : TIMER_POS_LEFT;
        else if (!strcmp(key, "livesplit")) g_settings.livesplit = atoi(val) != 0;
        else if (!strcmp(key, "livesplit_host")) strlcpy(g_settings.livesplit_host, val, sizeof g_settings.livesplit_host);
        else if (!strcmp(key, "tunic")) col_parse(&g_settings.tunic, val);  // (colour rows: runtime/cosmetic_colour.c)
        else if (!strcmp(key, "hearts")) col_parse(&g_settings.hearts, val);
        else if (!strcmp(key, "hair")) col_parse(&g_settings.hair, val);
        else if (!strcmp(key, "shield")) col_parse(&g_settings.shield, val);
        else if (!strcmp(key, "skin")) col_parse(&g_settings.skin, val);
        else if (!strcmp(key, "leaves")) col_parse(&g_settings.leaves, val);
        else if (!strcmp(key, "grass")) col_parse(&g_settings.grass, val);
        else if (!strcmp(key, "sand")) col_parse(&g_settings.sand, val);
        else if (!strcmp(key, "screen_filter")) {
            for (int i = 0; i < N_SCREEN_FILTERS; i++) if (!strcmp(val, k_screen_filter_keys[i])) g_settings.screen_filter = i;
        }
        else if (!strcmp(key, "enemy_colours")) {
            for (int i = 0; i < N_ENEMY_COLOUR_MODES; i++) if (!strcmp(val, k_enemy_colour_keys[i])) g_settings.enemy_colours = i;
        }
        else bind_settings_load(key, val);  // bind_pad_* / bind_key_*: runtime/hle/bindings.c
    }
    fclose(f);
    if (have_latency) g_settings.anti_lag = g_settings.latency == LATENCY_ANTI_LAG;  // (the new key wins)
    else g_settings.latency = g_settings.anti_lag ? LATENCY_ANTI_LAG : LATENCY_OFF;  // (migrate the old bool)
    if (old_stick_deadzone >= 0 && !have_lstick && !have_rstick)  // (the one deadzone both sticks shared: keep it)
        g_settings.lstick_deadzone = g_settings.rstick_deadzone = old_stick_deadzone / 100.0f;
    if (!tip_key) g_settings.menu_tip_seen = true;  // (a settings file from before the note: not a first launch)
    if (!aspect_key) g_settings.aspect_asked = true;  // (likewise: the aspect ratio was chosen already)
    if (!look_key) g_settings.look_asked = g_settings.aspect_asked;  // (a file from before it: asked only on a first launch)
    if (g_settings.volume < 0) g_settings.volume = 0;
    if (g_settings.volume > 2) g_settings.volume = 2;
    if (!isfinite(g_settings.free_cam_sens)) g_settings.free_cam_sens = 1.0f;  // a hand-edited nan/inf must not reach the ini
    if (g_settings.free_cam_sens < 0.25f) g_settings.free_cam_sens = 0.25f;
    if (g_settings.free_cam_sens > 2.0f) g_settings.free_cam_sens = 2.0f;
    if (!isfinite(g_settings.mouse_sens)) g_settings.mouse_sens = 1.0f;
    if (g_settings.mouse_sens < 0.25f) g_settings.mouse_sens = 0.25f;
    if (g_settings.mouse_sens > 4.0f) g_settings.mouse_sens = 4.0f;
    if (!isfinite(g_settings.mouse_deadzone) || g_settings.mouse_deadzone <= 0) g_settings.mouse_deadzone = MS_DEFAULT_DEADZONE;
    if (g_settings.mouse_deadzone < MS_MIN_DEADZONE) g_settings.mouse_deadzone = MS_MIN_DEADZONE;
    if (g_settings.mouse_deadzone > MS_MAX_DEADZONE) g_settings.mouse_deadzone = MS_MAX_DEADZONE;
    if (!isfinite(g_settings.mouse_diag_snap) || g_settings.mouse_diag_snap <= 0) g_settings.mouse_diag_snap = MS_DEFAULT_DIAG_SNAP;
    if (g_settings.mouse_diag_snap < MS_MIN_DIAG_SNAP) g_settings.mouse_diag_snap = MS_MIN_DIAG_SNAP;
    if (g_settings.mouse_diag_snap > MS_MAX_DIAG_SNAP) g_settings.mouse_diag_snap = MS_MAX_DIAG_SNAP;
    if (!isfinite(g_settings.lstick_deadzone)) g_settings.lstick_deadzone = STICK_DZ_DEFAULT;
    if (g_settings.lstick_deadzone < 0) g_settings.lstick_deadzone = 0;
    if (g_settings.lstick_deadzone > STICK_DZ_MAX) g_settings.lstick_deadzone = STICK_DZ_MAX;
    if (!isfinite(g_settings.rstick_deadzone)) g_settings.rstick_deadzone = STICK_DZ_DEFAULT;
    if (g_settings.rstick_deadzone < 0) g_settings.rstick_deadzone = 0;
    if (g_settings.rstick_deadzone > STICK_DZ_MAX) g_settings.rstick_deadzone = STICK_DZ_MAX;
    if (!isfinite(g_settings.stick_outer_range)) g_settings.stick_outer_range = STICK_OUTER_DEFAULT;
    if (g_settings.stick_outer_range < STICK_OUTER_MIN) g_settings.stick_outer_range = STICK_OUTER_MIN;
    if (g_settings.stick_outer_range > STICK_OUTER_MAX) g_settings.stick_outer_range = STICK_OUTER_MAX;
    for (int i = 0; i < 4; i++) {
        if (g_settings.stick_center[i] < -32767) g_settings.stick_center[i] = -32767;
        if (g_settings.stick_center[i] > 32767) g_settings.stick_center[i] = 32767;
    }
    if (g_settings.motion_sens < 50) g_settings.motion_sens = 50;
    if (g_settings.motion_sens > 300) g_settings.motion_sens = 300;
    if (!isfinite(g_settings.gyro_sens)) g_settings.gyro_sens = 1.0f;
    if (g_settings.gyro_sens < 0.1f) g_settings.gyro_sens = 0.1f;
    if (g_settings.gyro_sens > 2.0f) g_settings.gyro_sens = 2.0f;
    if (g_settings.dsu_port < 1 || g_settings.dsu_port > 65535) g_settings.dsu_port = 26760;  // (a hand-edited port)
    if (!g_settings.dsu_host[0]) snprintf(g_settings.dsu_host, sizeof g_settings.dsu_host, "127.0.0.1");
    for (int i = 0; i < 3; i++)
        if (!isfinite(g_settings.motion_bias[i])) g_settings.motion_bias[i] = 0;
    if (g_settings.rumble_strength < 25 || g_settings.rumble_strength > 100) g_settings.rumble_strength = 100;
    float *cheat_speeds[] = {&g_settings.cheat_move_speed, &g_settings.cheat_run_speed, &g_settings.cheat_game_speed};
    for (size_t i = 0; i < sizeof cheat_speeds / sizeof *cheat_speeds; i++) {
        if (!isfinite(*cheat_speeds[i])) *cheat_speeds[i] = 1.0f;
        if (*cheat_speeds[i] < 1.0f) *cheat_speeds[i] = 1.0f;
        if (*cheat_speeds[i] > 2.0f) *cheat_speeds[i] = 2.0f;
    }
    LOG("[settings] loaded %s\n", SETTINGS_FILE);
    settings_log_upscaler_clamp();
}

void settings_save(void) {
    FILE *f = fopen(SETTINGS_FILE, "w");
    if (!f) { LOG("[settings] cannot write %s\n", SETTINGS_FILE); return; }
    // The old anti_lag toggle and the new latency axis stayed one choice until the Latency row replaces it.
    int legacy_antilag = g_settings.latency == LATENCY_REFLEX ? 0 : g_settings.anti_lag;
    int saved_latency = g_settings.latency == LATENCY_REFLEX ? LATENCY_REFLEX
                        : legacy_antilag ? LATENCY_ANTI_LAG : LATENCY_OFF;
    fprintf(f, "# SkywardRecomp settings (edited from the in-game menu: F1, Esc, or Minus+Plus on a controller)\n");
    fprintf(f, "aspect = %s\n", g_settings.aspect == ASPECT_ORIGINAL ? "original" : "unlocked");
    fprintf(f, "fullscreen = %d\n", g_settings.fullscreen);
    fprintf(f, "volume = %.2f\n", g_settings.volume);
    fprintf(f, "reverb = %d\n", g_settings.reverb);
    fprintf(f, "movie_audio = %d\n", g_settings.movie_audio);
    fprintf(f, "show_fps = %d\n", g_settings.show_fps);
    if (g_settings.fps_target > 0) fprintf(f, "fps = %d\n", g_settings.fps_target);
    else fprintf(f, "fps = %s\n", g_settings.fps_target == FPS_UNLOCKED ? "unlocked" : "auto");
    fprintf(f, "anisotropy = %d\n", g_settings.anisotropy);
    fprintf(f, "lod_bias = %.2f\n", g_settings.lod_bias);
    fprintf(f, "upscaler = %s\n", g_settings.upscaler_auto ? "auto" : g_settings.upscaler == UPSCALE_METALFX ? "metalfx" :
                                   g_settings.upscaler == UPSCALE_FSR1 ? "fsr1" : g_settings.upscaler == UPSCALE_FSR ? "fsr" :
                                   g_settings.upscaler == UPSCALE_DLSS ? "dlss" : g_settings.upscaler == UPSCALE_DLAA ? "dlaa" :
                                   g_settings.upscaler == UPSCALE_FSR_AA ? "fsr_aa" : "bilinear");
    fprintf(f, "antialias = %s\n", g_settings.antialias == AA_SMAA ? "smaa" : "off");
    fprintf(f, "sharpen = %d\n", g_settings.sharpen);
    fprintf(f, "shadows = %s\n", g_settings.shadow_quality == SHADOW_HIGH ? "high" : "default");
    fprintf(f, "ambient_occlusion = %s\n", g_settings.ao_quality == AO_HIGH ? "high" : g_settings.ao_quality == AO_OFF ? "off" : "switch");
    fprintf(f, "resolution = %s\n", g_settings.res_auto ? "auto" : res_name(g_settings.res_mode));
    fprintf(f, "inv_keys = %d\n", g_settings.inv_keys);
    fprintf(f, "dpad_move = %d\n", g_settings.dpad_move);
    fprintf(f, "free_cam = %d\n", g_settings.free_cam);
    fprintf(f, "zr_attack = %d\n", g_settings.zr_attack);
    fprintf(f, "free_cam_sens = %.2f\n", g_settings.free_cam_sens);
    fprintf(f, "mouse_camera = %d\nmouse_combat = %d\nmouse_sens = %.2f\n", g_settings.mouse_camera, g_settings.mouse_combat,
            g_settings.mouse_sens);
    fprintf(f, "mouse_deadzone = %.1f\nmouse_diag_snap = %.2f\nmouse_rmb_bash = %d\n", g_settings.mouse_deadzone,
            g_settings.mouse_diag_snap, g_settings.mouse_rmb_bash);
    fprintf(f, "lstick_deadzone = %.2f\n", g_settings.lstick_deadzone);
    fprintf(f, "rstick_deadzone = %.2f\n", g_settings.rstick_deadzone);
    fprintf(f, "stick_outer_range = %.2f\n", g_settings.stick_outer_range);
    fprintf(f, "stick_center = %d,%d,%d,%d\n", g_settings.stick_center[0], g_settings.stick_center[1],
            g_settings.stick_center[2], g_settings.stick_center[3]);
    fprintf(f, "motion_controls = %d\nmotion_sens = %d\ngyro_aim = %d\ngyro_sens = %.2f\n", g_settings.motion_controls, g_settings.motion_sens, g_settings.gyro_aim, g_settings.gyro_sens);
    fprintf(f, "motion_bias = %.4f,%.4f,%.4f\n", g_settings.motion_bias[0], g_settings.motion_bias[1], g_settings.motion_bias[2]);
    fprintf(f, "rumble = %d\n", g_settings.rumble);
    fprintf(f, "skip_launcher = %d\n", g_settings.skip_launcher);
    fprintf(f, "rumble_strength = %d\n", g_settings.rumble_strength);
    fprintf(f, "controller_light = %d\n", g_settings.controller_light);
    fprintf(f, "background_input = %d\n", g_settings.bg_input);
    fprintf(f, "move_360 = %d\nblur_removal = %d\nhide_hero_icon = %d\n", g_settings.move_360, g_settings.blur_removal,
            g_settings.hide_hero_icon);
    // Saved value names/positions frozen in tools/test_settings_keys.py: append only.
    static const char *const prompts[] = {"auto", "nintendo", "xbox", "playstation"};
    fprintf(f, "prompts = %s\n", prompts[g_settings.prompts & 3]);
    fprintf(f, "menu_confirm = %s\n", g_settings.menu_confirm == MENU_CONFIRM_CONTROLLER ? "controller" : "game");
    fprintf(f, "mirror_mode = %d\n", g_settings.mirror_mode);
    fprintf(f, "language = %s\n", g_language_codes[g_settings.language > LANG_AUTO && g_settings.language < N_LANGUAGES
                                                     ? g_settings.language : LANG_AUTO]);
    fprintf(f, "tracker = %d\n", g_settings.tracker);
    if (g_settings.tracker_filters >= 0) fprintf(f, "tracker_filters = %d\n", g_settings.tracker_filters);
    fprintf(f, "aspect_asked = %d\n", g_settings.aspect_asked);
    fprintf(f, "look_asked = %d\n", g_settings.look_asked);
    fprintf(f, "menu_tip_seen = %d\n", g_settings.menu_tip_seen);
    fprintf(f, "onedrive_kept = %d\n", g_settings.onedrive_kept);
    // Saved value names/positions frozen in tools/test_settings_keys.py: append only.
    static const char *const letters[] = {"off", "explored", "map"};
    fprintf(f, "chaos_letters = %s\n", letters[g_settings.chaos_letters]);
    fprintf(f, "cheat_hearts = %d\ncheat_ammo = %d\ncheat_rupees = %d\n", g_settings.cheat_hearts, g_settings.cheat_ammo,
            g_settings.cheat_rupees);
    fprintf(f, "cheat_hookshot = %d\n", g_settings.cheat_hookshot);
    fprintf(f, "no_buff_drops = %d\n", g_settings.no_buff_drops);
    fprintf(f, "diff_damage = %.2f\ndiff_ohko = %d\ndiff_hero = %d\n", g_settings.diff_damage, g_settings.diff_ohko,
            g_settings.diff_hero);
    fprintf(f, "walk_speed = %.2f\n", g_settings.walk_speed);
    fprintf(f, "walk_speed_dungeons = %d\n", g_settings.walk_speed_dungeons);
    fprintf(f, "timer_position = %s\n", g_settings.timer_pos == TIMER_POS_RIGHT ? "right" : "left");
    fprintf(f, "timer = %d\nlivesplit = %d\nlivesplit_host = %s\n", g_settings.timer, g_settings.livesplit,
            g_settings.livesplit_host);
    static const struct { const char *key; const CosColour *c; } cols[] = {
        {"tunic", &g_settings.tunic}, {"hearts", &g_settings.hearts}, {"hair", &g_settings.hair},
        {"shield", &g_settings.shield}, {"skin", &g_settings.skin},
        {"leaves", &g_settings.leaves}, {"grass", &g_settings.grass}, {"sand", &g_settings.sand}};
    for (size_t i = 0; i < sizeof cols / sizeof *cols; i++) {
        char v[16];
        col_format(cols[i].c, v, sizeof v);
        fprintf(f, "%s = %s\n", cols[i].key, v);
    }
    fprintf(f, "enemy_colours = %s\n", k_enemy_colour_keys[g_settings.enemy_colours]);
    fprintf(f, "screen_filter = %s\n", k_screen_filter_keys[g_settings.screen_filter]);
    bind_settings_save(f);
    fprintf(f, "vsync = %d\n", g_settings.vsync);
    fprintf(f, "fullscreen_monitor = %d\n", g_settings.fullscreen_monitor);
    fprintf(f, "anti_lag = %d\n", legacy_antilag);
    // Saved value names/positions frozen in tools/test_settings_keys.py: append only.
    fprintf(f, "cheat_stamina = %d\ncheat_invincible = %d\ncheat_skyward_strike = %d\ncheat_hit_range = %d\n",
            g_settings.cheat_stamina, g_settings.cheat_invincible, g_settings.cheat_skyward_strike, g_settings.cheat_hit_range);
    fprintf(f, "cheat_moonjump = %d\ncheat_loftwing = %d\ncheat_beetle = %d\n",
            g_settings.cheat_moonjump, g_settings.cheat_loftwing, g_settings.cheat_beetle);
    fprintf(f, "cheat_move_speed = %.2f\ncheat_run_speed = %.2f\ncheat_game_speed = %.2f\n",
            g_settings.cheat_move_speed, g_settings.cheat_run_speed, g_settings.cheat_game_speed);
    fprintf(f, "texpack = %d\n", g_settings.texpack);
    fprintf(f, "texpack_max = %d\n", g_settings.texpack_max);
    // Saved value names/positions frozen in tools/test_settings_keys.py: append only.
    if (g_settings.framegen >= 2) fprintf(f, "framegen = %d\n", g_settings.framegen);
    else fprintf(f, "framegen = %s\n", g_settings.framegen == FRAMEGEN_AUTO ? "auto" : "off");
    fprintf(f, "latency = %s\n", k_latency_keys[saved_latency]);
    fprintf(f, "dsu_enabled = %d\ndsu_host = %s\ndsu_port = %d\n", g_settings.dsu_enabled, g_settings.dsu_host, g_settings.dsu_port);
    fprintf(f, "recommended_pending = %d\n", g_settings.recommended_pending);
    fclose(f);
}
