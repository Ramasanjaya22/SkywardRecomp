# Menu redesign implementation plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [x]`) syntax.

**Goal:** Make the F1 menu and the start screen's settings readable for a first-time player: fewer irrelevant rows, a reason on every greyed row, a restart tag, a reset per page, and key hints.

**Architecture:** All pages draw through the option rows (`runtime/ui/option_rows.mm`). Three new row-level features go there once (a reason line, a `Restart` tag, a `Reset this page` row) and the pages opt in. The rail and shell (`runtime/ui/shell.mm`) get one new element, a hint line under the rows pane.

**Tech Stack:** C++17 ImGui in `runtime/ui/*.mm`, C settings in `runtime/settings.c`, Python wrappers for tests.

**Spec:** `docs/superpowers/specs/2026-12-01-menu-redesign-design.md`

## Global constraints

- The layout stays: rail, rows, description. No fourth column.
- English only. Do not edit `runtime/ui/lang/`.
- Do not rename or reorder saved settings. `tools/test_settings_keys.py` freezes the ini keys and value lists. Run it after every task that touches `runtime/settings.c`.
- Both graphics backends draw this UI through ImGui. Nothing here is backend specific. Say so in the commit message.
- Build with `export PATH="/c/msys64/ucrt64/bin:/c/msys64/usr/bin:$PATH"` and `make build/skywardrecomp.exe`. Do not use the ccache wrapper.
- Stage explicit paths. Never `git add -A`. Never `git push`.
- Nobody captures or automates the player's screen. Checks use logs and tests. The last review is a person opening F1.
- Never close a copy of the game the user is playing.

## File map

| File | Role |
|---|---|
| `runtime/ui/option_rows.h`, `option_rows.mm` | row helpers: reason line, `Restart` tag, reset row |
| `runtime/ui/shell.mm`, `shell.h` | hint line under the rows pane |
| `runtime/ui/menu.mm` | Video, Audio, Saves, Quit pages, page list |
| `runtime/ui/difficulty.mm` | Gameplay page, becomes General |
| `runtime/ui/controls_ui.mm` | Controls page |
| `runtime/ui/cheats.mm`, `runtime/ui/save_editor.mm` | Link's Awakening leftovers, deleted in task 1 |
| `runtime/settings.c`, `runtime/settings.h` | defaults used by the reset row |
| `tools/menu_focus_sweep.sh` | page count `N` |
| `tools/test_menu_rows.py` (new) | static check of labels and reasons |

---

### Task 1: Delete the Link's Awakening UI leftovers

**Objective:** Remove two dead UI files and their declarations.

**Files:**
- Delete: `runtime/ui/cheats.mm`, `runtime/ui/save_editor.mm`
- Modify: `runtime/ui/menu.mm`, `Makefile`

- [x] **Step 1: Prove they are unused.** Run `grep -rn "cheats_draw\|save_editor_draw\|save_editor_on_open" runtime tools Makefile`. Expected: only the two definitions and any `extern` lines. If a real call appears, stop and report it.
- [x] **Step 2: Remove the declarations** of `cheats_draw`, `save_editor_draw` and `save_editor_on_open` from `runtime/ui/menu.mm`, and the two object files from the `Makefile` source list.
- [x] **Step 3: Delete the two files** with `git rm runtime/ui/cheats.mm runtime/ui/save_editor.mm`.
- [x] **Step 4: Keep the `cheat_*` fields in `runtime/settings.h`.** `tools/test_settings_keys.py` freezes their ini keys. Add a comment above them: `// (no menu page uses these: kept so saved files keep loading)`.
- [x] **Step 5: Build.** Run `make -j8 build/skywardrecomp.exe`. Expected: links without an undefined symbol.
- [x] **Step 6: Run** `python tools/test_settings_keys.py`. Expected: `OK`.
- [x] **Step 7: Commit** `git add -u runtime Makefile && git commit -m "UI: delete the Link's Awakening cheats and save editor pages (not drawn since the rail)"`.

### Task 2: Add the greyed-row reason to the option rows

**Objective:** A greyed row shows why, in a small line under its value.

**Files:**
- Modify: `runtime/ui/option_rows.h`, `runtime/ui/option_rows.mm`

- [x] **Step 1: Declare** `void opt_disable_next(const char *reason);` in `option_rows.h` next to `opt_disable_next(void)`. Keep the old overload.
- [x] **Step 2: Store** the reason in a `static const char *g_next_reason` beside `g_next_disabled` in `option_rows.mm`. Clear it where `g_next_disabled` is cleared in `row()`.
- [x] **Step 3: Draw it.** In `row()`, when `off` and a reason is set, draw the text with `PAL_DIM` at `ImGui::GetFontSize() * 0.75f`, right aligned under the value, inside the row rectangle. Raise the row height to `GetFontSize() * 2.2f` only for rows that carry a reason, so the other rows keep their size.
- [x] **Step 4: Build** `make build/rt/ui/option_rows.o`. Expected: no error.
- [x] **Step 5: Commit** `git add runtime/ui/option_rows.h runtime/ui/option_rows.mm && git commit -m "Menu rows: a greyed row shows its reason"`.

### Task 3: Use the reason on every dependent row

**Objective:** Replace each bare `opt_disable_next()` on a dependent row with a reason.

**Files:**
- Modify: `runtime/ui/controls_ui.mm`

- [x] **Step 1: Replace** the calls with these reasons:
  - Mouse sensitivity: `Needs Mouse camera or Mouse combat`
  - Slash deadzone, Diagonal snap, RMB shield bash: `Needs Mouse combat`
  - Free camera sensitivity: `Needs Free camera look`
  - Motion sensitivity: `Needs Motion controls`
  - Calibrate motion: `Needs Motion controls` when the toggle is off, else `No controller with a gyro`
  - Rumble strength: `Needs Rumble`
- [x] **Step 2: Remove** the `Needs ...` sentence from each of those descriptions, since the row now says it.
- [x] **Step 3: Build** `make build/rt/ui/controls_ui.o`.
- [x] **Step 4: Commit** `git add runtime/ui/controls_ui.mm && git commit -m "Controls: dependent rows say what they need"`.

### Task 4: Add the Restart tag

**Objective:** A setting that applies on the next launch carries a visible tag.

**Files:**
- Modify: `runtime/ui/option_rows.h`, `runtime/ui/option_rows.mm`, `runtime/ui/menu.mm`

- [x] **Step 1: Declare** `void opt_restart_next(void);` and keep a `static bool g_next_restart` cleared like the other `g_next_*` flags.
- [x] **Step 2: Draw** the word `Restart` in `PAL_DIM` to the left of the value when the flag is set.
- [x] **Step 3: Call** `opt_restart_next()` before `V-Sync` and `AMD Anti-Lag 2` in `tab_display` (`runtime/ui/menu.mm`).
- [x] **Step 4: Search** `menu.mm` for other descriptions that contain `next launch` or `restart` and tag those rows too. Run `grep -n "next launch\|restart" runtime/ui/menu.mm runtime/ui/controls_ui.mm`.
- [x] **Step 5: Build** both objects. Expected: no error.
- [x] **Step 6: Commit** `git add runtime/ui/option_rows.h runtime/ui/option_rows.mm runtime/ui/menu.mm && git commit -m "Menu rows: a Restart tag on settings that apply on the next launch"`.

### Task 5: Add `Reset this page`

**Objective:** One row at the end of a page restores that page's defaults after one confirmation.

**Files:**
- Modify: `runtime/ui/option_rows.h`, `runtime/ui/option_rows.mm`, `runtime/ui/menu.mm`, `runtime/ui/controls_ui.mm`

- [x] **Step 1: Declare** `bool opt_reset_page(const char *desc);` in `option_rows.h`. It draws a row labelled `Reset this page`. The first activation changes its value text to `Press again to confirm` for three seconds. The second activation inside that time returns true.
- [x] **Step 2: Implement** it in `option_rows.mm` with a `static double g_reset_armed_at` and `ImGui::GetTime()`.
- [x] **Step 3: Add a defaults function per page.** In `runtime/settings.c` add `settings_reset_video()`, `settings_reset_audio()` and `settings_reset_controls()`. Each assigns the same default expressions the global initialiser at the top of `settings.c` uses. Do not copy numbers: factor each default into one shared constant or call the initialiser's own value. Declare them in `runtime/settings.h`.
- [x] **Step 4: Call** `if (opt_reset_page("...")) { settings_reset_video(); settings_save(); }` at the end of `tab_display`, the same for `tab_audio` in `menu.mm` and for the Controls page in `controls_ui.mm`. Exclude `stick_center` and `motion_bias`: those are measured on the player's hardware, not preferences. Say that in the description.
- [x] **Step 5: Extend** `tools/test_settings.c` with one case per reset function: change a field, reset, assert the default.
- [x] **Step 6: Run** `python tools/test_settings.py` and `python tools/test_settings_keys.py`. Expected: both pass.
- [x] **Step 7: Commit** `git add runtime/settings.c runtime/settings.h runtime/ui tools/test_settings.c && git commit -m "Menu: Reset this page on Video, Audio and Controls"`.

### Task 6: Rename Gameplay to General and fill it

**Objective:** The page holds what its name says.

**Files:**
- Modify: `runtime/ui/menu.mm`, `runtime/ui/difficulty.mm`

- [x] **Step 1: Rename** the rail entry from `Gameplay` to `General` in `add_page` (id `"general"`, legacy id stays `6` so test hooks keep working).
- [x] **Step 2: Move** `Show FPS` from `tab_display` into `difficulty.mm` under a section `Display info`, so General has Language, Mirror mode, Skip start screen and Show FPS.
- [x] **Step 3: Update** `N=7` and any page names in `tools/menu_focus_sweep.sh` comments if the count changes. It does not change here.
- [x] **Step 4: Search** for the old id with `grep -rn '"gameplay"' runtime tools`. Fix each hit.
- [x] **Step 5: Build** and run `python tools/test_settings_keys.py`.
- [x] **Step 6: Commit** `git add runtime/ui tools/menu_focus_sweep.sh && git commit -m "Menu: Gameplay page becomes General"`.

### Task 7: Split the Controller section

**Objective:** Controls ends with sections a player can find.

**Files:**
- Modify: `runtime/ui/controls_ui.mm`

- [x] **Step 1: Replace** the single `Controller` section with three: `Sticks and motion` (stick deadzones, Motion controls and its two rows), `Feedback` (Rumble, Rumble strength, Controller light) and `Prompts` (Button icons, Confirm button).
- [x] **Step 2: Build** `make build/rt/ui/controls_ui.o`.
- [x] **Step 3: Commit** `git add runtime/ui/controls_ui.mm && git commit -m "Controls: Sticks and motion, Feedback and Prompts sections"`.

### Task 8: Add the key hint line

**Objective:** The player sees the keys for the page they are on.

**Files:**
- Modify: `runtime/ui/shell.h`, `runtime/ui/shell.mm`

- [x] **Step 1: Find** where `shell_draw` ends the rows pane. Read `shell.mm` around `rail_w` (line 294) and the code that opens the right pane.
- [x] **Step 2: Add** a one-line hint at the bottom of the rows pane. Use `input_pad_family()` and the last-used device (`kbm_last` in `runtime/hle/input.c`, expose a getter if none exists) to choose the text:
  - controller: `A change   Left and Right step   B back`
  - keyboard and mouse: `Click or Enter change   Left and Right step   Esc back`
- [x] **Step 3: Reserve** the line's height so the last row is not covered. Reduce the rows child height by one line in `opt_begin`.
- [x] **Step 4: Build** and run `tools/menu_focus_sweep.sh` only if the user has a free machine for it. It runs a hidden muted copy and does not touch the player's screen. Otherwise skip and say so.
- [x] **Step 5: Commit** `git add runtime/ui runtime/hle/input.c && git commit -m "Menu: key hints under the rows"`.

### Task 9: Static check of labels and reasons

**Objective:** A test fails when a row label breaks the rules.

**Files:**
- Create: `tools/test_menu_rows.py`
- Modify: `.github/workflows/ci.yml`

- [x] **Step 1: Write the failing test.** The script reads `runtime/ui/menu.mm`, `controls_ui.mm` and `difficulty.mm`, extracts each first string argument of `opt_toggle`, `opt_choice`, `opt_slider`, `opt_int`, `opt_action`, `opt_link`, and asserts: length at most 28 characters, no label in all capitals, no em dash or en dash, and every label unique within one file.
- [x] **Step 2: Run** `python tools/test_menu_rows.py`. Expected: fails on any label over 28 characters (check `Stick deadzones and calibration`, 31 characters).
- [x] **Step 3: Shorten** the failing labels. For that one: `Stick deadzones`.
- [x] **Step 4: Run** the test again. Expected: passes.
- [x] **Step 5: Add** the script as a CI step in `.github/workflows/ci.yml` next to the other `tools/test_*.py` steps.
- [x] **Step 6: Commit** `git add tools/test_menu_rows.py .github/workflows/ci.yml runtime/ui && git commit -m "test: menu row labels stay short and unique"`.

### Task 10: Update the player docs

**Objective:** README and the menu description match the new pages.

**Files:**
- Modify: `README.md`

- [x] **Step 1: Find** the lines that name the pages with `grep -n "Gameplay\|Controls tab\|Keyboard map" README.md docs/SETUP.md`.
- [x] **Step 2: Rewrite** them for General, the Restart tag and Reset this page. Plain, short, no marketing words.
- [x] **Step 3: Commit** `git add README.md docs/SETUP.md && git commit -m "docs: menu pages after the redesign"`.

## Review focus

- Task 5 touches saved settings. Check `test_settings_keys.py` and that `stick_center` and `motion_bias` survive a reset.
- Task 6 renames a rail id. Check every test hook and `LARECOMP_MENU_TAB` use.
- Task 2 changes row height. Check that Up and Down order in `tools/menu_focus_sweep.sh` still passes.

## Open points

- There is no UI scale setting in `runtime/settings.h`. Adding one is a separate plan.
- Task 8 depends on a getter for the last input device. If `input.c` has none, add `bool input_last_is_kbm(void)` there.
