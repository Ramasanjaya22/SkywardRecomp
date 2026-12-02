// The shared launcher / in-game shell: page registry, nav rail, and the focus manager the option rows report to.
// See shell.h. Nothing here caches an ImFont* or an ImGuiID across frames: the two surfaces have separate contexts.
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>

#include "imgui.h"
#include "imgui_internal.h"  // (SetFocusID, NavCursorVisible, NavMoveRequestCancel)
#include "shell.h"
#include "palette.h"
#include "osk.h"
extern "C" {
#include "../hle.h"  // LOG (the focus-check diagnostic)
}

static std::vector<ShellPage> g_pages[2];
static char g_sel[2][32];

static int surface_index(unsigned surface) { return surface == SHELL_LAUNCHER ? 0 : 1; }

void shell_pages_reset(unsigned surface) { g_pages[surface_index(surface)].clear(); }
void shell_page_add(unsigned surface, const ShellPage *page) { g_pages[surface_index(surface)].push_back(*page); }
const ShellPage *shell_pages(unsigned surface, int *count) {
    std::vector<ShellPage> &v = g_pages[surface_index(surface)];
    if (count) *count = (int)v.size();
    return v.empty() ? NULL : v.data();
}

void shell_select(unsigned surface, const char *id) {
    char *dst = g_sel[surface_index(surface)];
    snprintf(dst, 32, "%s", id ? id : "");
}

const ShellPage *shell_current(unsigned surface) {
    std::vector<ShellPage> &v = g_pages[surface_index(surface)];
    if (v.empty()) return NULL;
    const char *sel = g_sel[surface_index(surface)];
    for (size_t i = 0; i < v.size(); i++)
        if (!strcmp(v[i].id, sel)) return &v[i];
    snprintf(g_sel[surface_index(surface)], 32, "%s", v[0].id);  // the first page when nothing is selected yet
    return &v[0];
}

const char *shell_selected(unsigned surface) {
    const ShellPage *p = shell_current(surface);
    return p ? p->id : "";
}

bool shell_select_legacy(unsigned surface, int legacy_id) {
    std::vector<ShellPage> &v = g_pages[surface_index(surface)];
    for (size_t i = 0; i < v.size(); i++)
        if (v[i].legacy_id == legacy_id) return shell_select(surface, v[i].id), true;
    return false;
}

// ------------------------------------------------------------------ focus manager
static std::vector<std::string> s_rows;
static std::vector<int> s_panes;
static std::vector<char> s_horizontal;  // (the row's left / right change its value)
static int s_first = -1, s_focused = -1;
static bool s_req, s_take_first;
static int s_req_row = -1;
static bool s_rail_req, s_dbg_forget;
static const char *s_shown_page[2];  // the page last drawn on each surface

void sf_begin_frame(void) { s_rows.clear(), s_panes.clear(), s_horizontal.clear(), s_first = s_focused = -1; }
void sf_begin_page(void) {  // (idempotent: called by the shell before the builder and by opt_begin)
    if (!s_req) return;
    s_take_first = true;
    s_req = false;
    ImGui::NavMoveRequestCancel();  // (this frame's Down goes to the first row instead)
}
void sf_add_row(const char *label, int pane, bool enabled, bool focused, bool horizontal) {
    int i = (int)s_rows.size();
    s_rows.push_back(label ? label : "");
    s_panes.push_back(pane);
    s_horizontal.push_back(horizontal ? 1 : 0);
    if (enabled && s_first < 0) s_first = i;
    if (focused) s_focused = i;
}
bool sf_row_horizontal(int i) { return i >= 0 && i < (int)s_horizontal.size() && s_horizontal[i]; }
bool sf_take_first(bool row_enabled) {
    if (s_take_first && row_enabled) {
        s_take_first = false;
        return true;
    }
    return false;
}
bool sf_take_request(int index) {
    if (s_req_row < 0 || s_req_row != index) return false;
    s_req_row = -1;
    return true;
}
bool sf_nav_step(int dir) {
    int from = s_focused, n = (int)s_panes.size();  // (the frame before's rows)
    if (from < 0 || from >= n) return false;        // (the cursor isn't on an option row)
    int to = from + dir;
    while (to >= 0 && to < n && s_panes[to] != s_panes[from]) to += dir;  // (the same pane)
    if (to < 0 || to >= n) {
        if (dir < 0) return false;  // Up from the top row: out of the page
        to = from;                  // Down from the last row: stays
    }
    s_req_row = to;
    return true;
}
int sf_rows(void) { return (int)s_rows.size(); }
const char *sf_label(int i) { return i >= 0 && i < (int)s_rows.size() ? s_rows[i].c_str() : ""; }
int sf_first(void) { return s_first; }
int sf_focused(void) { return s_focused; }
void sf_want_first(bool on) { s_req = on; }
void sf_request_rail(void) { s_rail_req = true; }
void sf_debug_forget(void) { s_dbg_forget = true; }

// ------------------------------------------------------------------ search
static char s_search[128];
static bool s_search_active, s_took_back;
void shell_search_clear(void) { s_search[0] = 0; }
bool shell_took_back(void) { return s_took_back; }
void shell_note_back(void) { s_took_back = true; }
bool shell_search_match(const char *label, const char *desc) {
    if (!s_search[0]) return true;
    auto has = [](const char *hay, const char *needle) {
        if (!hay) return false;
        size_t n = strlen(needle);
        for (; *hay; hay++) {
            size_t i = 0;
            while (i < n && hay[i] && tolower((unsigned char)hay[i]) == tolower((unsigned char)needle[i])) i++;
            if (i == n) return true;
        }
        return false;
    };
    return has(label, s_search) || has(desc, s_search);
}

// ------------------------------------------------------------------ rail
static void draw_icon(ImDrawList *dl, int icon, ImVec2 c, float r, ImU32 col) {
    const float t = fmaxf(1.4f, r * 0.16f);
    switch (icon) {
    case SHELL_ICON_VIDEO:
        dl->AddRect(ImVec2(c.x - r, c.y - r * 0.72f), ImVec2(c.x + r, c.y + r * 0.72f), col, r * 0.25f, 0, t);
        dl->AddTriangleFilled(ImVec2(c.x - r * 0.22f, c.y - r * 0.4f), ImVec2(c.x - r * 0.22f, c.y + r * 0.4f),
                              ImVec2(c.x + r * 0.42f, c.y), col);
        break;
    case SHELL_ICON_AUDIO:  // three bars
        for (int i = -1; i <= 1; i++)
            dl->AddLine(ImVec2(c.x + i * r * 0.5f, c.y - r * (i ? 0.55f : 0.85f)),
                        ImVec2(c.x + i * r * 0.5f, c.y + r * (i ? 0.55f : 0.85f)), col, t * 1.3f);
        break;
    case SHELL_ICON_GAMEPAD:
        dl->AddCircle(c, r * 0.78f, col, 0, t);
        dl->AddLine(ImVec2(c.x - r * 0.38f, c.y), ImVec2(c.x - r * 0.05f, c.y), col, t);
        dl->AddLine(ImVec2(c.x - r * 0.215f, c.y - r * 0.17f), ImVec2(c.x - r * 0.215f, c.y + r * 0.17f), col, t);
        dl->AddCircle(ImVec2(c.x + r * 0.32f, c.y - r * 0.12f), r * 0.11f, col, 0, t);
        dl->AddCircle(ImVec2(c.x + r * 0.12f, c.y + r * 0.2f), r * 0.11f, col, 0, t);
        break;
    case SHELL_ICON_SLIDER:  // three settings lines with a knob
        for (int i = -1; i <= 1; i++) {
            float y = c.y + i * r * 0.55f;
            dl->AddLine(ImVec2(c.x - r, y), ImVec2(c.x + r, y), col, t);
            dl->AddCircleFilled(ImVec2(c.x + (i == 0 ? r * 0.35f : -r * 0.3f * i), y), r * 0.22f, col);
        }
        break;
    case SHELL_ICON_SAVE:
        dl->AddRect(ImVec2(c.x - r * 0.85f, c.y - r * 0.85f), ImVec2(c.x + r * 0.85f, c.y + r * 0.85f), col,
                    r * 0.15f, 0, t);
        dl->AddRect(ImVec2(c.x - r * 0.45f, c.y - r * 0.8f), ImVec2(c.x + r * 0.45f, c.y - r * 0.15f), col,
                    r * 0.08f, 0, t * 0.85f);
        break;
    case SHELL_ICON_MOD:  // a box
        dl->AddRect(ImVec2(c.x - r * 0.8f, c.y - r * 0.8f), ImVec2(c.x + r * 0.8f, c.y + r * 0.8f), col, r * 0.2f,
                    0, t);
        dl->AddLine(ImVec2(c.x - r * 0.8f, c.y), ImVec2(c.x + r * 0.8f, c.y), col, t);
        dl->AddLine(ImVec2(c.x, c.y), ImVec2(c.x, c.y + r * 0.8f), col, t);
        break;
    case SHELL_ICON_EXIT:
        dl->AddRect(ImVec2(c.x - r * 0.8f, c.y - r * 0.85f), ImVec2(c.x + r * 0.1f, c.y + r * 0.85f), col, 0, 0, t);
        dl->AddLine(ImVec2(c.x - r * 0.1f, c.y), ImVec2(c.x + r * 0.95f, c.y), col, t);
        dl->AddLine(ImVec2(c.x + r * 0.6f, c.y - r * 0.35f), ImVec2(c.x + r * 0.95f, c.y), col, t);
        dl->AddLine(ImVec2(c.x + r * 0.6f, c.y + r * 0.35f), ImVec2(c.x + r * 0.95f, c.y), col, t);
        break;
    case SHELL_ICON_FOLDER:
        dl->AddRect(ImVec2(c.x - r * 0.9f, c.y - r * 0.55f), ImVec2(c.x + r * 0.9f, c.y + r * 0.7f), col, r * 0.15f,
                    0, t);
        dl->AddLine(ImVec2(c.x - r * 0.9f, c.y - r * 0.2f), ImVec2(c.x + r * 0.9f, c.y - r * 0.2f), col, t * 0.8f);
        break;
    case SHELL_ICON_WRENCH:
        dl->AddLine(ImVec2(c.x - r * 0.7f, c.y + r * 0.7f), ImVec2(c.x + r * 0.25f, c.y - r * 0.25f), col, t * 1.4f);
        dl->AddCircle(ImVec2(c.x + r * 0.45f, c.y - r * 0.45f), r * 0.35f, col, 0, t * 1.3f);
        break;
    case SHELL_ICON_HEART: {  // the classic heart curve, outlined like the rest
        ImVec2 pts[14];
        for (int i = 0; i < 14; i++) {
            float a = (float)i / 14.0f * 6.2831853f;
            float hx = 16 * sinf(a) * sinf(a) * sinf(a);
            float hy = 13 * cosf(a) - 5 * cosf(2 * a) - 2 * cosf(3 * a) - cosf(4 * a);
            pts[i] = ImVec2(c.x + hx * r / 17.0f, c.y - hy * r / 17.0f);
        }
        dl->AddPolyline(pts, 14, col, ImDrawFlags_Closed, t);
        break;
    }
    case SHELL_ICON_TEX: {  // a 2x2 picture grid (a texture pack)
        float half = r * 0.85f, gap = r * 0.18f, cell = half - gap * 0.5f;
        for (int i = 0; i < 2; i++)
            for (int j = 0; j < 2; j++) {
                float x = c.x + (i ? gap * 0.5f : -half), y = c.y + (j ? gap * 0.5f : -half);
                dl->AddRect(ImVec2(x, y), ImVec2(x + cell, y + cell), col, r * 0.12f, 0, t);
            }
        break;
    }
    case SHELL_ICON_FX: {  // a sun: a ring with eight rays (a post-processing look)
        dl->AddCircle(c, r * 0.38f, col, 0, t);
        for (int i = 0; i < 8; i++) {
            float ang = (float)i * 0.7853982f, cs = cosf(ang), sn = sinf(ang);
            dl->AddLine(ImVec2(c.x + cs * r * 0.62f, c.y + sn * r * 0.62f), ImVec2(c.x + cs * r * 0.95f, c.y + sn * r * 0.95f), col, t);
        }
        break;
    }
    }
}

// One rail entry. Returns true when chosen.
static bool rail_item(const ShellPage *p, bool selected, bool disabled, float scale, bool request_focus,
                      bool *focused_out) {
    float h = 46 * scale, w = ImGui::GetContentRegionAvail().x;
    ImVec2 a = ImGui::GetCursorScreenPos();
    ImGui::PushStyleColor(ImGuiCol_NavCursor, PAL_CLEAR_V4);
    ImGui::BeginDisabled(disabled);
    bool clicked = ImGui::InvisibleButton(p->id, ImVec2(w, h), ImGuiButtonFlags_EnableNav);
    ImGui::EndDisabled();
    ImGui::PopStyleColor();
    bool focused = ImGui::IsItemFocused();
    if (focused_out) *focused_out = focused;
    bool hot = ImGui::IsItemHovered() || focused;
    if (request_focus && selected) {
        ImGui::SetFocusID(ImGui::GetItemID(), ImGui::GetCurrentWindow());
        ImGui::SetNavCursorVisible(true);
    }
    ImDrawList *dl = ImGui::GetWindowDrawList();
    float r = 3 * scale;
    if (selected) dl->AddRectFilled(a, ImVec2(a.x + w, a.y + h), PAL_WHITE_A(16), r);
    else if (hot) dl->AddRectFilled(a, ImVec2(a.x + w, a.y + h), PAL_WHITE_A(10), r);
    if (selected) dl->AddRectFilled(a, ImVec2(a.x + 2 * scale, a.y + h), PAL_ACCENT, r);
    ImU32 col = disabled ? PAL_OFF : selected || hot ? PAL_TEXT : PAL_TEXT2;
    ImU32 icol = disabled ? PAL_OFF : selected ? PAL_ACCENT : col;
    draw_icon(dl, p->icon, ImVec2(a.x + 28 * scale, a.y + h * 0.5f), 12 * scale, icol);
    float fs = ImGui::GetFontSize(), ty = a.y + (h - fs) * 0.5f;
    dl->AddText(ImVec2(a.x + 56 * scale, ty), col, p->label);
    return clicked;
}

bool shell_draw(unsigned surface, float scale, ImFont *font, ImFont *font_big, unsigned chrome) {
    std::vector<ShellPage> &pages = g_pages[surface_index(surface)];
    const ShellPage *cur = shell_current(surface);
    if (!cur) return false;
    bool back = false;
    // Esc / B while the search box has the keys clears it instead of closing the window (the caller checks
    // shell_took_back)
    s_took_back = false;
    if (s_search_active && (ImGui::IsKeyPressed(ImGuiKey_Escape, false) ||
                            ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false))) {
        s_took_back = true;
        s_search[0] = 0;
    }

    ImGuiIO &io = ImGui::GetIO();
    (void)io;
    bool popup = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId), typing = ui_text_busy();
    // L / R (or Q / E) switch pages, skipping greyed-out ones
    if (!popup && !typing) {
        int step = ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false) || ImGui::IsKeyPressed(ImGuiKey_E, false) ? 1
                 : ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false) || ImGui::IsKeyPressed(ImGuiKey_Q, false) ? -1 : 0;
        if (step) {
            int n = (int)pages.size(), at = (int)(cur - pages.data());
            for (int k = 1; k <= n; k++) {
                const ShellPage &p = pages[(at + step * k + n * 2) % n];
                if (!(p.flags & SHELL_PAGE_NEEDS_GAME) || surface != SHELL_LAUNCHER) {
                    shell_select(surface, p.id);
                    cur = &p;
                    sf_request_rail();  // (as the old tab bar: the cursor stays on the rail, Down enters the page)
                    break;
                }
            }
        }
    }

    // header: the page's name, and close / back at the right
    ImGui::PushFont(font_big);
    ImGui::TextColored(PAL_TEXT_V4, "%s", cur->label);
    ImGui::PopFont();
    if (chrome & (SHELL_CHROME_CLOSE | SHELL_CHROME_BACK)) {
        float bx = 32 * scale;
        ImGui::SameLine(ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x - bx);
        ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::PushStyleColor(ImGuiCol_NavCursor, PAL_CLEAR_V4);
        bool hit = ImGui::InvisibleButton("##shell_back", ImVec2(bx, bx), ImGuiButtonFlags_EnableNav);
        ImGui::PopStyleColor();
        bool hot = ImGui::IsItemHovered() || ImGui::IsItemFocused();
        ImU32 col = hot ? PAL_ACCENT : PAL_TEXT2;
        ImDrawList *dl = ImGui::GetWindowDrawList();
        if (hot) dl->AddRectFilled(p, ImVec2(p.x + bx, p.y + bx), PAL_WHITE_A(16), 3 * scale);
        float m = bx * 0.32f, t = 2 * scale;
        if (chrome & SHELL_CHROME_BACK) {  // a left arrow
            dl->AddLine(ImVec2(p.x + bx - m, p.y + m), ImVec2(p.x + m, p.y + bx * 0.5f), col, t);
            dl->AddLine(ImVec2(p.x + m, p.y + bx * 0.5f), ImVec2(p.x + bx - m, p.y + bx - m), col, t);
        } else {  // an X
            dl->AddLine(ImVec2(p.x + m, p.y + m), ImVec2(p.x + bx - m, p.y + bx - m), col, t);
            dl->AddLine(ImVec2(p.x + bx - m, p.y + m), ImVec2(p.x + m, p.y + bx - m), col, t);
        }
        if (hit) back = true;
        ImGui::GetWindowDrawList()->AddLine(ImVec2(ImGui::GetWindowPos().x, p.y + bx + 4 * scale),
                                            ImVec2(ImGui::GetWindowPos().x + ImGui::GetWindowWidth(), p.y + bx + 4 * scale),
                                            PAL_HAIRLINE, 1);
        ImGui::Dummy(ImVec2(0, 10 * scale));
    }

    float rail_w = fminf(216 * scale, ImGui::GetContentRegionAvail().x * 0.32f);
    ImGui::PushFont(font);
    ImGui::BeginChild("##rail", ImVec2(rail_w, 0), ImGuiChildFlags_None, ImGuiWindowFlags_NavFlattened);
    // The cursor starts (and returns, after a page switch) on the selected rail entry: ImGui's default is the window
    // itself, from which Down would go nowhere.
    bool page_changed = s_shown_page[surface_index(surface)] != cur->id;
    s_shown_page[surface_index(surface)] = cur->id;
    if (page_changed) s_search[0] = 0;  // (a filter belongs to the page it was typed on)
    bool rail_take = s_rail_req || page_changed, rail_focused = false;
    s_rail_req = false;
    for (size_t i = 0; i < pages.size(); i++) {
        const ShellPage &p = pages[i];
        bool disabled = (p.flags & SHELL_PAGE_NEEDS_GAME) && surface == SHELL_LAUNCHER;
        bool focused = false;
        bool chosen = rail_item(&p, !strcmp(p.id, cur->id), disabled, scale, rail_take, &focused);
        rail_focused = rail_focused || focused;
        if (chosen && !disabled) shell_select(surface, p.id), cur = &p, sf_request_rail();
    }
    // search: filters the option rows of the page (label and description)
    ImGui::SetCursorPosY(ImGui::GetWindowHeight() - ImGui::GetStyle().WindowPadding.y - ImGui::GetFrameHeight());
    ImGui::SetNextItemWidth(-1);
    if (ImGui::InputTextWithHint("##shell_search", "Search", s_search, sizeof s_search)) sf_want_first(true);
    s_search_active = ImGui::IsItemActive();
    ImGui::EndChild();

    bool down = !popup && !typing && (ImGui::IsKeyPressed(ImGuiKey_GamepadDpadDown) ||
                                      ImGui::IsKeyPressed(ImGuiKey_GamepadLStickDown) ||
                                      ImGui::IsKeyPressed(ImGuiKey_DownArrow));
    bool right = !popup && !typing && (ImGui::IsKeyPressed(ImGuiKey_GamepadDpadRight) ||
                                       ImGui::IsKeyPressed(ImGuiKey_GamepadLStickRight) ||
                                       ImGui::IsKeyPressed(ImGuiKey_RightArrow));
    bool left = !popup && !typing && (ImGui::IsKeyPressed(ImGuiKey_GamepadDpadLeft) ||
                                      ImGui::IsKeyPressed(ImGuiKey_GamepadLStickLeft) ||
                                      ImGui::IsKeyPressed(ImGuiKey_LeftArrow));
    bool up = !popup && !typing && (ImGui::IsKeyPressed(ImGuiKey_GamepadDpadUp) ||
                                    ImGui::IsKeyPressed(ImGuiKey_GamepadLStickUp) ||
                                    ImGui::IsKeyPressed(ImGuiKey_UpArrow));
    // The navigation stack, decided against the frame before's rows (the list is cleared below, just before the page
    // draws): rail = the outer column, the page = the inner one, rows are its items.
    //   Right / Down from the rail      -> the page: its first option row, or its first plain control
    //   Left from the page              -> the rail (unless the focused row uses left / right for its value)
    //   Up / Down in a row page         -> the row before / after
    //   Up from the top row             -> the rail
    //   B / Esc                         -> the caller's context pop (menu closes, Settings returns Home)
    int prev_row = sf_focused();
    bool rows_page = sf_rows() > 0;
    bool first_control = false;
    if ((down || right) && prev_row < 0) {
        if (rows_page) {
            sf_want_first(true);
            ImGui::NavMoveRequestCancel();
        } else if (rail_focused) {  // (entering the page; once inside, Down is ImGui's move between its controls)
            first_control = true;
            ImGui::NavMoveRequestCancel();
        }
    } else if (down) {
        if (sf_nav_step(1)) ImGui::NavMoveRequestCancel();
    } else if (up && rows_page) {
        if (prev_row >= 0 && sf_nav_step(-1)) ImGui::NavMoveRequestCancel();
        else sf_request_rail();
    } else if (left) {
        // A choice / slider row owns left (it steps its value), so the spatial move back exists wherever left is free.
        if (prev_row < 0 || !sf_row_horizontal(prev_row)) {
            ImGui::NavMoveRequestCancel();  // (never ImGui's spatial pick into the rail)
            sf_request_rail();
        }
    }

    ImGui::SameLine(0, 12 * scale);
    // A row page scrolls in its own row list; scrolling this outer child would move whole sections under the cursor.
    ImGuiWindowFlags page_flags = ImGuiWindowFlags_NavFlattened;
    if (rows_page) page_flags |= ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    ImGui::BeginChild("##page", ImVec2(0, 0), ImGuiChildFlags_None, page_flags);
    sf_begin_frame();
    if (first_control) {  // (a page drawn with plain ImGui widgets)
        ImGui::SetKeyboardFocusHere();
        ImGui::SetNavCursorVisible(true);
    }
    sf_begin_page();  // (also for builders without opt_begin, e.g. the launcher's Saves page)
    cur->build(scale);
    if (s_search[0] && sf_rows() == 0) ImGui::TextColored(PAL_DIM_V4, "No matches for \"%s\".", s_search);
    ImGui::EndChild();

    // LARECOMP_MENU_FOCUS_LOG=1 (test; tools/menu_focus_sweep.sh): every fresh Down / Up is checked against the rows
    // in drawing order, as the old tab-bar diagnostic did: Down from the rail lands on the first enabled row, Down
    // goes to the next row (the last stays), Up to the row before, Up from the top row back to the rail.
    static int dbg_on = -1;
    static const char *dbg_page;
    static int dbg_focus = -1;
    static int dbg_due, dbg_want;
    static bool dbg_down;
    static std::string dbg_from;
    if (dbg_on < 0) dbg_on = getenv("LARECOMP_MENU_FOCUS_LOG") != NULL;
    if (dbg_on) {
        if (s_dbg_forget) s_dbg_forget = false, dbg_page = NULL;
        if (dbg_page != cur->id) dbg_page = cur->id, dbg_focus = -1, dbg_due = 0;  // (a page switch: on the rail)
        bool fd = ImGui::IsKeyPressed(ImGuiKey_GamepadDpadDown, false) || ImGui::IsKeyPressed(ImGuiKey_DownArrow, false);
        bool fu = ImGui::IsKeyPressed(ImGuiKey_GamepadDpadUp, false) || ImGui::IsKeyPressed(ImGuiKey_UpArrow, false);
        if ((fd || fu) && !dbg_due) {
            int n = sf_rows();
            if (n == 0)
                LOG("[menu] focus check: %s on %s SKIP (no option rows)\n", fd ? "first Down" : "Up", cur->label);
            else {
                // (the cursor moves over the next frames: ImGui applies a focus request the frame after it is made)
                dbg_want = fd ? (dbg_focus < 0 ? sf_first() : dbg_focus + 1 < n ? dbg_focus + 1 : dbg_focus)
                              : (dbg_focus > 0 ? dbg_focus - 1 : -1);
                dbg_down = fd, dbg_from = dbg_focus >= 0 ? sf_label(dbg_focus) : "the nav rail", dbg_due = 3;            }
        }
        if (dbg_due && --dbg_due == 0) {
            int got = sf_focused();
            LOG("[menu] focus check: %s on %s from %s -> %s (want %s) %s\n", dbg_down ? "Down" : "Up", cur->label,
                dbg_from.c_str(), got >= 0 ? sf_label(got) : "the nav rail",
                dbg_want >= 0 ? sf_label(dbg_want) : "the nav rail", got == dbg_want ? "OK" : "FAIL");
        }
        dbg_page = cur->id, dbg_focus = sf_focused();
    }
    ImGui::PopFont();
    return back;
}
