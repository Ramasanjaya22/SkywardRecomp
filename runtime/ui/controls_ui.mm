// The settings' Controls tab (in game: menu.mm; start screen: launcher.mm, both through menu_tabs_draw), in option rows
// (runtime/ui/option_rows.h), and its Configure inputs page for the bindings (runtime/input_bind.h): DEVICE and the
// categories on the left, the chosen category's bindings on the right. A on a category moves the cursor to its
// bindings; A on a binding waits for the new button / key (Esc or 5 s without a press cancels; a button already in
// use swaps over); B goes back a step (bindings -> categories -> the tab). Drawn in whichever ImGui context is current.
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "imgui.h"
#include "imgui_internal.h"  // (SetFocusID, NavCursorVisible)
#include "option_rows.h"
#include "palette.h"
#include "shell.h"

extern "C" {
#include "../hd_rumble.h"
#include "../hd_rumble_setup.h"
#include "../input_bind.h"
#include "../settings.h"
#include "../stick.h"
int input_pad_family(void);              // runtime/hle/input.c
SDL_JoystickID input_active_pad(void);   // runtime/hle/input.c: the controller the game reads (0: none yet)
void input_apply_background(void);
bool input_raw_sticks(int32_t raw[4], int32_t out[4]);  // live axes and their filtered output (false: no controller)
int input_capture_stick_center(int32_t out[4]);         // 1 taken, 2 a stick is off-centre, 0 no controller
bool launcher_restart_available(void);                  // runtime/ui/launcher.mm: on the start screen, not in game
bool launcher_restart(void);                            // restarts SkywardRecomp; false if it could not
bool input_pad_hd_rumble(void);                         // RenHDrum (HD Rumble) drives the controller the game reads
bool input_pad_has_gyro(void);                          // the controller the game reads has a gyro
bool input_capture_motion_bias(float out[3]);
}

// ------------------------------------------------------------------ Configure inputs: what's on it
enum { CAT_BUTTONS, CAT_TRIGGERS, CAT_STICKS, CAT_DPAD, N_CAT };
static const char *const k_cat_name[N_CAT] = {"Buttons", "Triggers", "Sticks", "D-pad"};
static const char *const k_cat_hook[N_CAT] = {"buttons", "triggers", "sticks", "dpad"};  // (LARECOMP_CONTROLS_SUB)

struct Bind { int slot; const char *label; const char *section; };  // section: a header before this row
static int cat_rows(int cat, bool pad, Bind *out) {
    int n = 0;
    auto add = [&](int slot, const char *label, const char *section = NULL) { out[n++] = {slot, label, section}; };
    switch (cat) {
    case CAT_BUTTONS:
        add(BIND_A, "A"), add(BIND_B, "B"), add(BIND_X, "X"), add(BIND_Y, "Y"), add(BIND_PLUS, "Plus"),
            add(BIND_MINUS, "Minus");
        break;
    case CAT_TRIGGERS: add(BIND_L, "L"), add(BIND_R, "R"), add(BIND_ZL, "ZL"), add(BIND_ZR, "ZR"); break;
    case CAT_STICKS:  // (a controller's sticks stay its sticks: only their presses are buttons)
        add(BIND_LSTICK, "Press", "Left stick");
        if (!pad) add(BIND_LS_UP, "Up"), add(BIND_LS_DOWN, "Dn"), add(BIND_LS_LEFT, "Lft"), add(BIND_LS_RIGHT, "Rgt");
        add(BIND_RSTICK, "Press", "Right stick");
        if (!pad) add(BIND_RS_UP, "Up"), add(BIND_RS_DOWN, "Dn"), add(BIND_RS_LEFT, "Lft"), add(BIND_RS_RIGHT, "Rgt");
        break;
    case CAT_DPAD: add(BIND_UP, "Up"), add(BIND_DOWN, "Dn"), add(BIND_LEFT, "Lft"), add(BIND_RIGHT, "Rgt"); break;
    }
    return n;
}
static int slot_cat(int slot) {
    Bind b[16];
    for (int c = 0; c < N_CAT; c++)
        for (int i = 0, n = cat_rows(c, false, b); i < n; i++)
            if (b[i].slot == slot) return c;
    return CAT_BUTTONS;
}

// Devices: each connected controller by name (they share one set of bindings; the name picks the button names), or
// "Controller" when none is connected (bindings for one connected later), then the keyboard.
struct Device { SDL_JoystickID id; char name[64]; int fam; bool pad; };
static int pad_fam(SDL_JoystickID id) {
    if (!id || getenv("LARECOMP_PAD_TYPE")) return bind_label_family();  // (none / a test pretending one)
    return input_family_of_type(SDL_GetGamepadTypeForID(id));
}
static int list_devices(Device *d, int cap) {
    int n = 0, np = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&np);
    for (int i = 0; i < np && n < cap - 1; i++) {
        const char *nm = SDL_GetGamepadNameForID(ids[i]);
        d[n].id = ids[i], d[n].pad = true, d[n].fam = pad_fam(ids[i]);
        snprintf(d[n].name, sizeof d[n].name, "%s", nm && *nm ? nm : "Controller");
        if (strlen(d[n].name) > 30) strcpy(d[n].name + 27, "...");  // (fits beside DEVICE)
        n++;
    }
    SDL_free(ids);
    if (!n) d[n].id = 0, d[n].pad = true, d[n].fam = pad_fam(0), snprintf(d[n].name, sizeof d[n].name, "Controller"), n++;
    d[n].id = 0, d[n].pad = false, d[n].fam = 0, snprintf(d[n].name, sizeof d[n].name, "Keyboard"), n++;
    return n;
}

// ------------------------------------------------------------------ state
enum { SUB_NONE, SUB_CONFIGURE, SUB_CALIBRATE, SUB_KEYMAP };
static int g_sub;                  // SUB_*: the page on top of the tab (Configure inputs, Calibrate sticks)
static void calibrate_sticks(float scale);
static void keymap_page(float scale);
static int g_cat = CAT_BUTTONS;    // the category shown on the right
static bool g_dev_pad = true;      // the device chosen: a controller (g_dev_id) or the keyboard
static SDL_JoystickID g_dev_id;
static bool g_in_right;            // the cursor is on a binding (last frame)
static int g_last_frame = -10;     // (a frame without this tab: the page starts over)
static int g_back_frame = -10;     // the frame B / Esc went back a step here (the menu mustn't close on it)
enum { FOCUS_NONE, FOCUS_CONFIGURE, FOCUS_DEVICE, FOCUS_CAT, FOCUS_RIGHT, FOCUS_KEYMAP };
static int g_focus;                // put the cursor on this row when it's drawn

// B / Esc this frame went back a step on the Configure inputs page (menu.mm / launcher.mm: don't close too)
extern "C" bool controls_ui_took_back(void) { return g_back_frame == ImGui::GetFrameCount(); }

static void take_focus(int want) {  // (right after the row: it's the last item)
    if (g_focus != want) return;
    g_focus = FOCUS_NONE;
    ImGui::SetFocusID(ImGui::GetItemID(), ImGui::GetCurrentWindow());
    ImGui::SetNavCursorVisible(true);
    ImGui::SetScrollHereY(0.3f);
}

// The device the page opens on: the keyboard when it was opened with one (Enter / Space), else the controller the game
// reads (or the first connected; "Controller" when there's none)
static void pick_device(bool keyboard) {
    SDL_JoystickID act = input_active_pad();
    int n = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&n);
    if (!act && n > 0) act = ids[0];
    SDL_free(ids);
    g_dev_pad = !keyboard, g_dev_id = act;
}
static bool keyboard_pressed(void) {
    return ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false) ||
           ImGui::IsKeyPressed(ImGuiKey_Space, false) || ImGui::IsKeyPressed(ImGuiKey_RightArrow, false);
}

// A finished capture keeps skywardrecomp.ini current; a swap is said under the list (another row changed too)
static void watch_results(int fam, char *msg, size_t cap) {
    static int seen = -1;
    int rdev, rslot, rother, serial, kind = bind_last_result(&rdev, &rslot, &rother, &serial);
    if (seen < 0) seen = serial;
    if (serial == seen) return;
    seen = serial;
    msg[0] = 0;
    if (kind == 2)
        snprintf(msg, cap, "%s moved to %s (swapped).", bind_input_name(rother),
                 rdev == BIND_DEV_PAD ? bind_pad_label(g_bind_pad[rother], fam) : bind_key_label(g_bind_key[rother]));
    if (kind == 1 || kind == 2 || kind == 5) settings_save();
}

static bool nav_on_item(void) { return ImGui::IsItemFocused() && ImGui::GetCurrentContext()->NavCursorVisible; }

// The keyboard's whole layout at a glance (Controls tab, keyboard device): each key shows the Switch input bound to
// it; clicking a bound key starts a rebind for it. The category list below stays the keyboard-navigable way (this map
// is mouse/touch).
static int key_slot_for(SDL_Scancode sc) {
    if (!sc) return -1;
    for (int s = 0; s < BIND_KEY_COUNT; s++)
        if (g_bind_key[s] == (int16_t)sc) return s;
    return -1;
}
static void keyboard_map(float scale) {
    // {scancode, the key's short label}: the key names stay legible at the menu's cell size; what a bound key does is
    // the tooltip (and the click rebinds it).
    static const struct { SDL_Scancode sc; const char *lab; } rows[5][15] = {
        {{SDL_SCANCODE_ESCAPE, "Esc"}, {SDL_SCANCODE_1, "1"}, {SDL_SCANCODE_2, "2"}, {SDL_SCANCODE_3, "3"},
         {SDL_SCANCODE_4, "4"}, {SDL_SCANCODE_5, "5"}, {SDL_SCANCODE_6, "6"}, {SDL_SCANCODE_7, "7"},
         {SDL_SCANCODE_8, "8"}, {SDL_SCANCODE_9, "9"}, {SDL_SCANCODE_0, "0"}, {SDL_SCANCODE_BACKSPACE, "Bk"},
         {SDL_SCANCODE_UNKNOWN, nullptr}},
        {{SDL_SCANCODE_TAB, "Tab"}, {SDL_SCANCODE_Q, "Q"}, {SDL_SCANCODE_W, "W"}, {SDL_SCANCODE_E, "E"},
         {SDL_SCANCODE_R, "R"}, {SDL_SCANCODE_T, "T"}, {SDL_SCANCODE_Y, "Y"}, {SDL_SCANCODE_U, "U"},
         {SDL_SCANCODE_I, "I"}, {SDL_SCANCODE_O, "O"}, {SDL_SCANCODE_P, "P"}, {SDL_SCANCODE_RETURN, "Ent"},
         {SDL_SCANCODE_UNKNOWN, nullptr}},
        {{SDL_SCANCODE_CAPSLOCK, "Cap"}, {SDL_SCANCODE_A, "A"}, {SDL_SCANCODE_S, "S"}, {SDL_SCANCODE_D, "D"},
         {SDL_SCANCODE_F, "F"}, {SDL_SCANCODE_G, "G"}, {SDL_SCANCODE_H, "H"}, {SDL_SCANCODE_J, "J"},
         {SDL_SCANCODE_K, "K"}, {SDL_SCANCODE_L, "L"}, {SDL_SCANCODE_SEMICOLON, ";"},
         {SDL_SCANCODE_UNKNOWN, nullptr}},
        {{SDL_SCANCODE_LSHIFT, "Sft"}, {SDL_SCANCODE_Z, "Z"}, {SDL_SCANCODE_X, "X"}, {SDL_SCANCODE_C, "C"},
         {SDL_SCANCODE_V, "V"}, {SDL_SCANCODE_B, "B"}, {SDL_SCANCODE_N, "N"}, {SDL_SCANCODE_M, "M"},
         {SDL_SCANCODE_COMMA, ","}, {SDL_SCANCODE_PERIOD, "."}, {SDL_SCANCODE_SLASH, "/"},
         {SDL_SCANCODE_UNKNOWN, nullptr}},
        {{SDL_SCANCODE_LCTRL, "Ctl"}, {SDL_SCANCODE_LALT, "Alt"}, {SDL_SCANCODE_SPACE, "Spc"},
         {SDL_SCANCODE_UP, "Up"}, {SDL_SCANCODE_DOWN, "Dn"}, {SDL_SCANCODE_LEFT, "Lft"},
         {SDL_SCANCODE_RIGHT, "Rgt"}, {SDL_SCANCODE_UNKNOWN, nullptr}},
    };
    ImGui::PushTextWrapPos(0);
    ImGui::TextDisabled("Lit keys are bound: click one to rebind it. Hover a key to see what it does.");
    ImGui::PopTextWrapPos();
    const float h = 40 * scale;
    float w = (ImGui::GetContentRegionAvail().x - 11 * 4 * scale) / 12;
    float wmin = ImGui::CalcTextSize("Cap").x + 8 * scale, wmax = 56 * scale;
    w = w > wmax ? wmax : w < wmin ? wmin : w;
    ImGui::PushFont(g_ui_caption ? g_ui_caption : ImGui::GetFont());
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 3 * scale);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1);
    ImGui::PushStyleColor(ImGuiCol_Border, PAL_HAIRLINE);
    ImGui::PushStyleColor(ImGuiCol_NavCursor, PAL_ACCENT_V4);
    bool onmap[BIND_KEY_COUNT] = {false};
    for (int r = 0; r < 5; r++) {
        for (int c = 0; rows[r][c].lab; c++) {
            SDL_Scancode sc = rows[r][c].sc;
            int slot = key_slot_for(sc);
            if (slot >= 0) onmap[slot] = true;
            ImGui::PushID((int)sc);
            if (slot >= 0) {
                ImGui::PushStyleColor(ImGuiCol_Button, PAL_WHITE_A(16));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, PAL_WHITE_A(28));
                if (ImGui::Button(rows[r][c].lab, ImVec2(w, h))) {
                    bind_capture_cancel();
                    bind_capture_begin(BIND_DEV_KEY, slot);
                }
                ImGui::PopStyleColor(2);
            } else {
                ImGui::BeginDisabled();
                ImGui::Button(rows[r][c].lab, ImVec2(w, h));
                ImGui::EndDisabled();
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s: %s", SDL_GetScancodeName(sc), slot >= 0 ? bind_input_name(slot) : "not bound");
            ImGui::PopID();
            if (rows[r][c + 1].lab) ImGui::SameLine(0, 3 * scale);
        }
    }
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(2);
    ImGui::PopFont();
    // (a key bound to something this layout doesn't draw - F-keys, the right Shift - would otherwise be invisible)
    int hidden = 0;
    for (int sl = 0; sl < BIND_KEY_COUNT; sl++) hidden += !onmap[sl] && g_bind_key[sl] > 0;
    if (hidden)
        ImGui::TextDisabled("%d more bound key%s not drawn here: see Remap buttons and keys.", hidden, hidden == 1 ? "" : "s");
}

// The Keyboard map page: the way to remap on the left, the layout on the right (B / Esc goes back)
static void keymap_page(float scale) {
    if (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        g_back_frame = ImGui::GetFrameCount();
        g_sub = SUB_NONE, g_focus = FOCUS_KEYMAP;
        return;
    }
    opt_begin("##keymap", scale, 0.35f);
    opt_section("Keyboard map");
    if (opt_link("Remap buttons and keys", "Opens the list of every input with its key, to change them one by one.")) {
        pick_device(true);
        g_sub = SUB_CONFIGURE, g_focus = FOCUS_DEVICE, g_in_right = false;
    }
    if (opt_action("Back", "", "Back to the Controls tab.")) g_sub = SUB_NONE, g_focus = FOCUS_KEYMAP;
    opt_split();
    keyboard_map(scale);
    opt_split_end();
}

static void configure_inputs(float scale) {
    Device devs[9];
    int nd = list_devices(devs, 9), di = -1;
    for (int i = 0; i < nd; i++)
        if (devs[i].pad == g_dev_pad && (!g_dev_pad || devs[i].id == g_dev_id)) di = i;
    if (di < 0) di = g_dev_pad ? 0 : nd - 1;  // (that controller is gone: the first one)
    g_dev_pad = devs[di].pad, g_dev_id = devs[di].id;
    const int dev = g_dev_pad ? BIND_DEV_PAD : BIND_DEV_KEY, fam = devs[di].fam;

    int cd, cs, ms;
    bind_capture_active(&cd, &cs, &ms);
    static char msg[160];
    watch_results(fam, msg, sizeof msg);

    // B / Esc: from the bindings back to their category, from the categories back to the tab (a capture takes Esc and
    // every controller button itself: runtime/hle/bindings.c)
    if (cd < 0 && (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))) {
        g_back_frame = ImGui::GetFrameCount();
        if (g_in_right) g_focus = FOCUS_CAT;
        else { g_sub = SUB_NONE, g_focus = FOCUS_CONFIGURE, msg[0] = 0; return; }  // (the tab is drawn instead)
    }
    // Left on a binding: back to its category too
    if (g_in_right && cd < 0 && (ImGui::IsKeyPressed(ImGuiKey_GamepadDpadLeft) || ImGui::IsKeyPressed(ImGuiKey_LeftArrow) ||
                                 ImGui::IsKeyPressed(ImGuiKey_GamepadLStickLeft)))
        g_focus = FOCUS_CAT;

    opt_begin("##configure", scale, 0.35f);
    opt_section("Remap buttons and keys");
    const char *names[9];
    for (int i = 0; i < nd; i++) names[i] = devs[i].name;
    int ndi = di;
    if (opt_choice("Device", &ndi, names, nd, di, NULL)) {
        bind_capture_cancel();
        g_dev_pad = devs[ndi].pad, g_dev_id = devs[ndi].id, msg[0] = 0;
    }
    take_focus(FOCUS_DEVICE);
    for (int c = 0; c < N_CAT; c++) {
        if (g_in_right && c == g_cat) opt_mark_next();
        bool open = opt_link(k_cat_name[c], NULL);
        if (c == g_cat) take_focus(FOCUS_CAT);
        if (nav_on_item() && g_cat != c) g_cat = c, msg[0] = 0;  // (moving down the list shows each)
        if (open) { if (g_cat != c) msg[0] = 0; g_cat = c, g_focus = FOCUS_RIGHT; bind_capture_cancel(); }
    }
    if (bind_is_default(dev)) opt_disable_next();
    if (opt_action("Restore default controls", "", g_dev_pad ? "Puts every controller button back to its default."
                                                            : "Puts every key back to its default.")) {
        bind_capture_cancel();
        bind_reset(dev);
    }
    // (the cursor or the mouse on a row with a description: it shows on the right instead of the bindings)
    bool desc_right = ImGui::IsItemHovered() || nav_on_item();
    desc_right = desc_right && g_focus != FOCUS_RIGHT;
    opt_split();
    if (desc_right) {
        opt_desc_text();
        g_in_right = false;
    } else {
        Bind rows[16];
        int n = cat_rows(g_cat, g_dev_pad, rows);
        opt_section(k_cat_name[g_cat]);
        bool in_right = false;
        for (int i = 0; i < n; i++) {
            const Bind &b = rows[i];
            if (b.section) opt_section(b.section);
            bool waiting = cd == dev && cs == b.slot;
            char val[64];
            if (waiting) snprintf(val, sizeof val, "%s...  %d", g_dev_pad ? "Press a button" : "Press a key", (ms + 999) / 1000);
            else snprintf(val, sizeof val, "%s", g_dev_pad ? bind_pad_label(g_bind_pad[b.slot], fam) : bind_key_label(g_bind_key[b.slot]));
            // the same button / key on two inputs (a hand-edited skywardrecomp.ini): red
            const int16_t *t = g_dev_pad ? g_bind_pad : g_bind_key;
            bool dup = false;
            for (int j = 0, m = g_dev_pad ? BIND_PAD_COUNT : BIND_KEY_COUNT; j < m; j++)
                dup |= j != b.slot && t[j] == t[b.slot] && t[b.slot] > (g_dev_pad ? -1 : 0);
            if (dup && !waiting) opt_warn_next();
            ImGui::PushID(b.slot);
            bool hit = opt_action(b.label, val, NULL, true, waiting || !bind_is_default_slot(dev, b.slot));
            ImGui::PopID();
            if (i == 0) take_focus(FOCUS_RIGHT);
            if (ImGui::IsItemFocused()) in_right = true;
            if (waiting && !ImGui::IsItemVisible()) ImGui::SetScrollHereY(0.5f);  // (a capture started by a test hook)
            if (hit) {
                if (waiting) bind_capture_cancel();
                else { msg[0] = 0; bind_capture_begin(dev, b.slot); }
            }
        }
        g_in_right = in_right;
        if (cd == dev) ImGui::TextDisabled("Esc cancels.");
        else if (msg[0]) ImGui::TextDisabled("%s", msg);
    }
    opt_split_end();
}

// Calibrate sticks (#25): the same deadzone and outer-range rows as the tab, "Set neutral center" / "Reset stick
// calibration", and a live 2D preview of both sticks (raw position, filtered position, deadzone and outer rings).
// Both sticks as rings: deadzone, outer range, and - while a controller is connected - the live raw and filtered points
static void stick_preview(float scale) {
    int32_t raw[4] = {0}, out[4] = {0};
    bool live = input_raw_sticks(raw, out);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    float sz = ImMin((ImGui::GetContentRegionAvail().x - 12 * scale) * 0.5f, 140 * scale);
    if (sz < 40 * scale) sz = 40 * scale;
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(sz, sz));
    ImGui::SameLine(0, 12 * scale);
    ImVec2 p1 = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(sz, sz));
    const float inner[2] = {g_settings.lstick_deadzone, g_settings.rstick_deadzone};
    const char *const names[2] = {"Left", "Right"};
    for (int s = 0; s < 2; s++) {
        ImVec2 p = s ? p1 : p0, c(p.x + sz / 2, p.y + sz / 2);
        float R = sz / 2 - 2 * scale;
        dl->AddCircle(c, R, PAL_HAIRLINE, 0, 1.5f * scale);
        dl->AddCircle(c, R * g_settings.stick_outer_range, PAL_ACCENT_A(90), 0, 1.2f * scale);
        dl->AddCircle(c, R * inner[s], PAL_TEXT2, 0, 1.2f * scale);
        dl->AddLine(ImVec2(c.x - R, c.y), ImVec2(c.x + R, c.y), PAL_WHITE_A(30));
        dl->AddLine(ImVec2(c.x, c.y - R), ImVec2(c.x, c.y + R), PAL_WHITE_A(30));
        if (live) {
            ImVec2 rp(c.x + raw[s * 2] / 32767.0f * R, c.y - raw[s * 2 + 1] / 32767.0f * R);
            ImVec2 op(c.x + out[s * 2] / 32767.0f * R, c.y - out[s * 2 + 1] / 32767.0f * R);
            dl->AddCircleFilled(rp, 3 * scale, PAL_WHITE_A(120));
            dl->AddCircleFilled(op, 4 * scale, PAL_OK);
        }
    }
    ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + sz + 2 * scale));
    if (!live) {
        ImGui::TextDisabled("Connect a controller and move a stick to see it here.");
    } else {
        ImGui::TextDisabled("%s  raw %d / %d", names[0], raw[0], raw[1]);
        ImGui::SameLine(sz + 12 * scale);
        ImGui::TextDisabled("%s  raw %d / %d", names[1], raw[2], raw[3]);
        ImGui::TextDisabled("%s  out %d / %d", names[0], out[0], out[1]);
        ImGui::SameLine(sz + 12 * scale);
        ImGui::TextDisabled("%s  out %d / %d", names[1], out[2], out[3]);
    }
}

// HD Rumble (RenHDrum, runtime/hd_rumble.h): the rows come from the core's own settings table, so a newer
// renhdrum.dll can add one without a rebuild. Only where RenHDrum is part of the build (Windows, Linux x86-64).
static void hd_rumble_rows(void) {
    const char *status = hd_rumble_status();
    if (!status) return;  // (not in this build: macOS, Linux)
    const bool ready = hd_rumble_option_count() > 0;
    opt_section("HD Rumble");
    auto note = [](const char *text) {  // (a sentence under the section title, wrapped to the pane)
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextWrapped("%s", text);
        ImGui::PopStyleColor();
    };
    if (!ready && !hd_rumble_setup_supported()) {  // (it is in the exe, or there is none for this CPU: just say why not)
        if (hd_rumble_embedded_available()) note(status);
        return;
    }
    if (!ready && hd_rumble_setup_supported()) {  // no usable library: set it up here
        float frac = -1;
        char msg[256] = "";
        HdSetupState st = hd_rumble_setup_state(&frac, msg, sizeof msg);
        const bool present = hd_rumble_setup_dll_present();
        note(st == HDS_DONE || st == HDS_FAILED ? msg
             : present ? status
                       : "Not installed. RenHDrum plays the game's HD Rumble on Switch Pro Controllers, DualSense "
                         "and Xbox controllers instead of plain two-motor rumble.");
        char value[16] = "";
        if (st == HDS_DOWNLOADING) {
            if (frac >= 0) snprintf(value, sizeof value, "%d%%", (int)(frac * 100));
            else snprintf(value, sizeof value, "...");
            opt_disable_next("Downloading");
        } else if (st == HDS_DONE) {
            if (launcher_restart_available()) opt_disable_next();  // (Restart now follows)
            else opt_disable_next("Quit to the start screen and restart to use it");
        }
        if (opt_action(present ? "Reinstall RenHDrum" : "Install RenHDrum", value,
                       "Downloads RenHDrum's library from its GitHub release, checks it against the release's "
                       "checksum and keeps it with the game's files. Used from the next start.") &&
            st != HDS_DOWNLOADING && st != HDS_DONE)
            hd_rumble_setup_start();
        if (st == HDS_DONE && launcher_restart_available()) {  // (the library is read once per start)
            static bool failed;
            opt_highlight_next();
            if (opt_action("Restart now", "", "Restarts SkywardRecomp so RenHDrum is used. Your settings are saved first."))
                failed = !launcher_restart();
            if (failed) note("Couldn't restart. Close SkywardRecomp and start it again.");
        }
        if (opt_action("RenHDrum on GitHub", "", "Opens RenHDrum's release page in your browser."))
            SDL_OpenURL(hd_rumble_setup_url());
        return;
    }
    // Quiet by default: one line (what the controller does), the master switch, the one action when a controller needs it, and
    // one row that opens the rest.
    char padn[96], emsg[200];
    HdAccessState as = hd_rumble_access(padn, sizeof padn, emsg, sizeof emsg);
    note(emsg[0] && (as == HDA_FAILED || as == HDA_ASK) ? emsg : status);
    int master = 1;
    hd_rumble_option_get("enable_hd_rumble", &master);
    HdRumbleOption o;
    auto row = [&](const HdRumbleOption &r) {
        int v = 0;
        if (!hd_rumble_option_get(r.key, &v)) return;
        if (!g_settings.rumble || (master == 0 && strcmp(r.key, "enable_hd_rumble"))) opt_disable_next();  // (no reason line: the row above says why)
        bool changed = false;
        const char *help = r.help ? r.help : "";
        if (r.kind == 0) {
            bool b = v != 0;
            if ((changed = opt_toggle(r.label, &b, r.def != 0, help))) v = b;
        } else if (r.kind == 2 && r.choices) {
            char buf[256];
            snprintf(buf, sizeof buf, "%s", r.choices);
            const char *names[8];
            int n = 0;
            for (char *t = buf; t && n < 8;) {
                names[n++] = t;
                if ((t = strchr(t, '|'))) *t++ = 0;
            }
            changed = opt_choice(r.label, &v, names, n, r.def, help);
        } else {
            changed = opt_int(r.label, &v, r.min, r.max, r.step > 0 ? r.step : 1, r.def, r.advanced ? "%d" : "%d%%", help);
        }
        if (changed) hd_rumble_option_set(r.key, v);
    };
    for (int i = 0; hd_rumble_option_at(i, &o); i++)
        if (!strcmp(o.key, "enable_hd_rumble")) row(o);
    // Linux: a controller whose HID device only root can open. Only a click asks the system, once.
    if (as == HDA_ASK || as == HDA_FAILED || as == HDA_WAITING) {
        const bool waiting = as == HDA_WAITING;
        if (waiting) opt_disable_next();
        else opt_highlight_next();
        if (opt_action("Enable controller rumble", waiting ? "Waiting for the system..." : "",
                       "Asks the system once to let your user account talk to this controller's rumble motors (the "
                       "system shows its own authorization prompt). Nothing else changes, and nothing runs at start-up. "
                       "Or put the controller in its Xbox / XInput mode.") &&
            !waiting)
            hd_rumble_access_allow();
    } else if (as == HDA_MANUAL) {  // (no pkexec, or this session can't show the prompt)
        if (const char *fix = hd_rumble_access_command()) {
            if (opt_action("Copy fix command", "",
                           "This session can't show the system's authorization prompt. Copies the same one-time step "
                           "as a terminal command: paste it in a terminal, then plug the controller in again."))
                SDL_SetClipboardText(fix);
        }
    }
    static bool more, advanced;
    opt_toggle("More HD Rumble settings", &more, false, "Strength and tuning for each kind of controller.");
    if (!more) return;
    opt_indent(1);
    for (int i = 0; hd_rumble_option_at(i, &o); i++) {
        if (!strcmp(o.key, "enable_hd_rumble") || (o.advanced && !advanced)) continue;
        if (o.requires_key) {
            int r = 1;
            if (hd_rumble_option_get(o.requires_key, &r) && !r) continue;  // (no effect at the chosen level: hidden)
        }
        row(o);
    }
    opt_toggle("Advanced", &advanced, false, "Shows every HD Rumble setting, for testing.");
    if (opt_button("Reset HD Rumble", "Puts the HD Rumble rows back to RenHDrum's recommended values."))
        hd_rumble_option_reset();
    opt_indent(-1);
}

static void calibrate_sticks(float scale) {
    static char msg[64];
    if (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        g_back_frame = ImGui::GetFrameCount();
        g_sub = SUB_NONE;
        return;
    }
    opt_begin("##calibrate", scale, 0.35f);
    opt_section("Calibrate sticks");
    const float dzmax = STICK_DZ_MAX * 100.0f, dzdef = STICK_DZ_DEFAULT * 100.0f;
    float ldz = g_settings.lstick_deadzone * 100.0f, rdz = g_settings.rstick_deadzone * 100.0f;
    float orr = g_settings.stick_outer_range * 100.0f;
    if (opt_slider("Left stick deadzone", &ldz, 0.0f, dzmax, 1.0f, dzdef, "%.0f%%",
                   "Ignores left stick movement under this share of its range, so a drifting stick rests."))
        g_settings.lstick_deadzone = ldz / 100.0f, settings_save();
    if (opt_slider("Right stick deadzone", &rdz, 0.0f, dzmax, 1.0f, dzdef, "%.0f%%",
                   "Ignores right stick movement under this share of its range (sword and camera drift)."))
        g_settings.rstick_deadzone = rdz / 100.0f, settings_save();
    if (opt_slider("Stick outer range", &orr, STICK_OUTER_MIN * 100.0f, 100.0f, 1.0f, 100.0f, "%.0f%%",
                   "How far the stick must go for full speed. Lower lets a worn stick still reach the edges."))
        g_settings.stick_outer_range = orr / 100.0f, settings_save();
    if (opt_action("Set neutral center", "", "Takes the controller's resting stick values as the centre. Let go of the sticks first.")) {
        int32_t c[4];
        int r = input_capture_stick_center(c);
        if (r == 1) memcpy(g_settings.stick_center, c, sizeof c), settings_save(), snprintf(msg, sizeof msg, "Center calibrated.");
        else if (r == 2) snprintf(msg, sizeof msg, "Release both sticks to calibrate.");
        else snprintf(msg, sizeof msg, "Connect a controller first.");
    }
    if (opt_action("Reset stick calibration", "", "Puts both sticks' centre back to 0.")) {
        memset(g_settings.stick_center, 0, sizeof g_settings.stick_center);
        settings_save();
        snprintf(msg, sizeof msg, "Center reset.");
    }
    if (msg[0]) ImGui::TextDisabled("%s", msg);
    opt_split();
    stick_preview(scale);
    opt_split_end();
}

// ------------------------------------------------------------------ the tab
extern "C" void controls_tab_draw(float scale) {
    int frame = ImGui::GetFrameCount();
    if (frame - g_last_frame > 1) g_sub = SUB_NONE, g_focus = FOCUS_NONE, g_in_right = false;  // (back on the tab)
    g_last_frame = frame;
    // (test) LARECOMP_CONTROLS_SUB=<buttons|triggers|sticks|dpad>[:right][:key]: on that page, the cursor on the category
    // (right: on its first binding; key: the keyboard's) - for a few frames, past the menu putting it on the tab bar
    static bool hook_done;
    static int hook_frames, hook_focus;
    if (!hook_done) {
        hook_done = true;
        if (const char *h = getenv("LARECOMP_CONTROLS_SUB")) {
            pick_device(strstr(h, ":key") != NULL);
            g_sub = SUB_CONFIGURE, hook_focus = strstr(h, "right") ? FOCUS_RIGHT : FOCUS_CAT, hook_frames = 10;
            for (int c = 0; c < N_CAT; c++) if (!strncmp(h, k_cat_hook[c], strlen(k_cat_hook[c]))) g_cat = c;
        }
    }
    if (hook_frames > 0) hook_frames--, g_focus = hook_focus;
    {   // a capture started elsewhere (LARECOMP_BIND_TEST): show it waiting
        int cd, cs;
        if (bind_capture_active(&cd, &cs, NULL) && (g_sub != SUB_CONFIGURE || g_dev_pad != (cd == BIND_DEV_PAD) || g_cat != slot_cat(cs))) {
            if (g_sub != SUB_CONFIGURE) pick_device(cd == BIND_DEV_KEY);
            g_sub = SUB_CONFIGURE, g_dev_pad = cd == BIND_DEV_PAD, g_cat = slot_cat(cs);
        }
    }
    if (g_sub == SUB_CONFIGURE) {
        configure_inputs(scale);
        if (g_sub) return;
    }
    if (g_sub == SUB_CALIBRATE) {
        calibrate_sticks(scale);
        return;
    }
    if (g_sub == SUB_KEYMAP) {
        keymap_page(scale);
        if (g_sub) return;
    }

    opt_begin("##controls", scale);
    opt_section("Inputs");
    if (opt_link("Remap buttons and keys", "Choose the buttons and keys for the game. The menu always opens with F1, Esc, "
                                           "Home or Back + Start, so no binding can lock you out.")) {
        pick_device(keyboard_pressed());
        g_sub = SUB_CONFIGURE, g_focus = FOCUS_DEVICE, g_in_right = false;
    }
    take_focus(FOCUS_CONFIGURE);
    if (opt_toggle("Allow background inputs", &g_settings.bg_input, false,
                   "Controllers keep working while another window is in front. macOS may ask for Input Monitoring "
                   "permission."))
        input_apply_background();

    opt_section("Keyboard and mouse");
    if (opt_action("Keyboard + Mouse preset", "", "WASD keys plus the mouse for the camera and the sword. Turns Mouse camera, "
                                                  "Mouse combat and Free camera look on, and sets the keys.")) {
        bind_capture_cancel();
        bind_apply_kbm_preset();
        settings_save();
    }
    if (opt_link("Keyboard map", "The keyboard's layout with each bound key lit. Click a key to rebind it."))
        g_sub = SUB_KEYMAP;
    take_focus(FOCUS_KEYMAP);
    if (opt_toggle("Mouse camera", &g_settings.mouse_camera, false,
                   "The mouse turns the camera. Needs Free camera look, so it is switched on with this."))
        if (g_settings.mouse_camera) g_settings.free_cam = true;
    opt_toggle("Mouse combat", &g_settings.mouse_combat, false,
               "Left click slashes, middle click thrusts, right click raises the shield, side button aims.");
    // (the options of a switch are shown only while it is on: no greyed-out rows with a reason under each)
    opt_indent(1);
    if (g_settings.mouse_camera || g_settings.mouse_combat)
        opt_slider("Mouse sensitivity", &g_settings.mouse_sens, 0.25f, 4.0f, 0.25f, 1.0f, "%.2f",
                   "How fast the mouse turns the camera and aims.");
    if (g_settings.mouse_combat) {
        opt_slider("Slash deadzone", &g_settings.mouse_deadzone, 2.0f, 32.0f, 1.0f, 4.0f, "%.0f px",
                   "How far the mouse must move before a slash goes that way. Raise it if small hand shakes change your "
                   "slash.");
        opt_slider("Diagonal snap", &g_settings.mouse_diag_snap, 0.25f, 0.80f, 0.05f, 0.4142f, "%.2f",
                   "Raise it to get fewer accidental diagonal slashes: up, down, left and right win more often.");
        opt_toggle("RMB shield bash", &g_settings.mouse_rmb_bash, false,
                   "A new right click also bashes with the shield while you hold the shield up. Off: right click only "
                   "raises the shield and targets.");
    }
    opt_indent(-1);

    opt_section("Sword and camera");
    if (opt_toggle("Free camera look", &g_settings.free_cam, false,
                   "Move the camera with the right stick without holding L. Tap L to switch it on or off for this session. "
                   "Mouse camera needs this: turning it off turns Mouse camera off too."))
        if (!g_settings.free_cam) g_settings.mouse_camera = false;  // (the mouse camera is built on it)
    opt_indent(1);
    if (g_settings.free_cam)
        opt_slider("Free camera sensitivity", &g_settings.free_cam_sens, 0.25f, 2.0f, 0.05f, 1.0f, "%.2f",
                   "How fast the right stick turns the camera.");
    opt_indent(-1);
    opt_toggle("ZR sword jab", &g_settings.zr_attack, false,
               "A tap of ZR jabs with the sword (the right-stick click). Hold ZR still opens the item wheel.");

    opt_section("Movement");
    opt_toggle("D-pad moves Link", &g_settings.dpad_move, false, "The d-pad moves Link like the control stick.");
    opt_toggle("360-degree movement", &g_settings.move_360, false,
               "Link walks in the exact direction of the stick instead of snapping to 8 directions.");

    opt_section("Sticks and motion");
    {
        char d[256];
        snprintf(d, sizeof d, "Deadzone ignores tiny stick movements so Link doesn't drift when you let go. Now: left %.0f%%, right "
                              "%.0f%%, outer range %.0f%%. Opens a page to adjust them and calibrate the centre.",
                 g_settings.lstick_deadzone * 100.0f, g_settings.rstick_deadzone * 100.0f,
                 g_settings.stick_outer_range * 100.0f);
        if (opt_link("Stick deadzones", d)) g_sub = SUB_CALIBRATE;
        stick_preview(scale);
    }
    {   // Motion controls (SKY-64): a gyro pad's swings become sword swings
        char d[320];
        bool gyro = input_pad_has_gyro();
        snprintf(d, sizeof d, "Swing the controller to swing the sword. Works with a controller that has a gyro; the sticks still work.%s",
                 gyro ? "" : " No controller with a gyro (Joy-Con, DualSense, Switch Pro) is connected now.");
        if (opt_toggle("Motion controls", &g_settings.motion_controls, false, d)) settings_save();
        static double done_at;
        static bool done_ok;
        float ms_ = (float)g_settings.motion_sens;
        opt_indent(1);
        if (g_settings.motion_controls) {
            if (opt_slider("Motion sensitivity", &ms_, 50.0f, 300.0f, 10.0f, 100.0f, "%.0f%%",
                           "How big a swing must be to count. Lower is more sensitive."))
                g_settings.motion_sens = (int)(ms_ + 0.5f);
            bool fresh = ImGui::GetTime() - done_at < 3.0;
            if (gyro && opt_action("Calibrate motion", fresh ? (done_ok ? "Done" : "No gyro") : "",
                                   "Put the controller down and hold it still, then press. This stops a controller at rest "
                                   "from swinging the sword by itself.")) {
                float b[3];
                done_ok = input_capture_motion_bias(b);
                done_at = ImGui::GetTime();
                if (done_ok) memcpy(g_settings.motion_bias, b, sizeof b), settings_save();
            }
        }
        opt_indent(-1);
        if (gyro) {  // (Gyro aim needs a controller with a gyro: without one the row is not shown at all)
            if (opt_toggle("Gyro aim", &g_settings.gyro_aim, true,
                           "Turn a controller with a gyro to aim the bow, slingshot, beetle, and first-person view."))
                settings_save();
            opt_indent(1);
            if (g_settings.gyro_aim)
                opt_slider("Gyro aim sensitivity", &g_settings.gyro_sens, 0.1f, 2.0f, 0.1f, 1.0f, "%.2fx",
                           "How far the aim moves when you turn a controller with a gyro.");
            opt_indent(-1);
        }
    }
    opt_section("Feedback");
    opt_toggle("Rumble", &g_settings.rumble, true, "Controller vibration.");
    {
        static const char *const pct[] = {"25%", "50%", "75%", "100%"};
        int i = g_settings.rumble_strength / 25 - 1;
        if (i < 0 || i > 3) i = 3;
        opt_indent(1);
        if (!g_settings.rumble) opt_disable_next("Needs Rumble");
        else if (input_pad_hd_rumble()) opt_disable_next("HD Rumble sets the strength");
        if (opt_choice("Rumble strength", &i, pct, 4, 3, "How strong the vibration is.", false))
            g_settings.rumble_strength = (i + 1) * 25;
        opt_indent(-1);
    }
    hd_rumble_rows();
    {
        static const char *const fam[] = {"Nintendo", "Xbox", "PlayStation"};
        char autol[64];
        snprintf(autol, sizeof autol, "Auto (%s)", fam[input_pad_family() % 3]);
        const char *names[] = {autol, "Nintendo", "Xbox", "PlayStation"};
        opt_section("Prompts");
        opt_choice("Button icons", &g_settings.prompts, names, 4, PROMPTS_AUTO,
                   "The button icons the game shows. Auto: the connected controller's.");
    }
    {
        static const char *const names[] = {"Game layout", "Controller convention"};
        opt_choice("Confirm button", &g_settings.menu_confirm, names, 2, MENU_CONFIRM_CONTROLLER,
                   "Which button confirms in SkywardRecomp's menus.");
    }

    opt_section("Defaults");
    if (opt_reset_page("Puts the rows on this page back. Your key and button bindings, stick calibration and gyro "
                       "calibration stay.")) {
        settings_reset_controls(), settings_save();
        input_apply_background();
    }
    opt_end();
}
