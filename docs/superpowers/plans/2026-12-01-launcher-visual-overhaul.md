# Launcher visual overhaul implementation plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Replace the launcher's ad-hoc look with "Skyward Strike": one cyan accent, a 5-step readable type scale, rows as a hairline list, two radii, surfaces that hold text over the artwork, a Controls layout that gives bindings the wide side, a Saves flow with one feedback channel, and a Mods page with explicit order, conflict handling and a file tree. No colour literal outside `palette.h`.

**Architecture:** `runtime/ui/palette.h` is the only colour source. The launcher and the shell register the same effective type sizes (T1-T5) and draw with those fonts instead of scaling one. Every surface is `PAL_PANEL*`, every stroke a hairline, every radius R1 or R2. Mods get an explicit order file the runtime reads (`mods/order.txt`) and a per-mod placed-file list the UI can diff; Saves gets one page with one status channel; the game-font importer is hidden.

**Tech Stack:** C++17 ImGui in `runtime/ui/*.mm`, `runtime/ui/palette.h`, C in `runtime/mods`, `runtime/services/fs.c`, `runtime/save_backup.c`, Python static and integration tests where they need no game files.

**Spec:** `docs/superpowers/specs/2026-12-01-launcher-visual-overhaul-design.md`

## Global constraints

- The spec's tokens are the only allowed values. A screen that seems to need a new radius, surface or accent means the spec is wrong - stop and report, do not add one.
- No behaviour change except where a task says so (Mods order and conflicts, Saves flow). No page ids, legacy ids, settings keys, row order for settings, or focus order changes. `tools/test_menu_rows.py` stays green.
- No new fonts, image assets or dependencies. Baloo 2 SemiBold stays the only UI family.
- Both backends draw this UI through ImGui. Nothing is backend specific; say so in each commit message.
- Build: `export PATH="/c/msys64/ucrt64/bin:/c/msys64/usr/bin:$PATH"` then `make build/skywardrecomp.exe`.
- Nobody launches the game or captures the player's screen for this plan. Checks are the build, the Python tests, and a person opening the launcher at the end.
- Mods tasks must keep `LARECOMP_NO_MODS`, the `off_` prefix, the randomizer-before-mods precedence, both install paths (catalogue, local file), and the legacy `mods/<Mod>/romfs` folder readable.
- Stage explicit paths. Never `git add -A`. Never `git push`.

## File map

| File | Role |
|---|---|
| `runtime/ui/palette.h` | tokens (new names), hairlines, ImVec4 mirrors |
| `runtime/ui/launcher.mm` | Home, Prelaunch, Saves, Mods, dialogs, overlay, toast, Home scrims |
| `runtime/ui/shell.mm`, `shell.h` | header, close button, rail, icon drawing |
| `runtime/ui/option_rows.mm`, `option_rows.h` | rows, badges, sections, description pane, pane share |
| `runtime/ui/controls_ui.mm` | Controls pages: remap, keyboard map, calibrate |
| `runtime/ui/menu.mm` | menu chrome, page text, name dialog, atlas, in-game Saves and Mods |
| `runtime/ui/osk.mm` | on-screen keyboard |
| `runtime/ui/support.mm` | the Support page (row styles come from option_rows) |
| `runtime/mods/mods_install.c`, `.h` | placed-file list per mod, manifest, conflict data |
| `runtime/mods/mods_manager.c`, `.h` | order, conflict snapshot, move/toggle/remove |
| `runtime/services/fs.c` | RomFS overlay order from `mods/order.txt` |
| `runtime/save_backup.c`, `.h` | delete one backup; list stays newest first |
| `tools/test_ui_palette.py` (new) | colour, scale, effect, contrast, scrim, focus checks |
| `tools/test_mods_install.py`, `tools/test_save_backup.py` | extended mods and saves checks |
| `.github/workflows/ci.yml` | run the new test |

---

### Task 1: Write the static test (it must fail)

**Objective:** A test that fails on today's tree for the audit's reasons and passes when the overhaul is done.

**Files:**
- Create: `tools/test_ui_palette.py`
- Modify: `.github/workflows/ci.yml`

- [ ] **Step 1: Colour and effects check.** For `runtime/ui/*.mm`: fail on `IM_COL32(` / `ImVec4(` with numeric colour components (allowed only through `PAL_A(...)` alpha math on a token, and inside `palette.h`); fail on `text_fx`, `sparkle`, `SetWindowFontScale`; fail on a `FontGlobalScale =` right-hand side that is not exactly `s` or `s * 0.5f`.
- [ ] **Step 2: Contrast check.** Parse the `PAL_*` values out of `palette.h`; composite each text token over the worst allowed background (bottom scrim last stop over `#E6F0FF`, Home panel over `#E6F0FF`, settings panel over `#E6F0FF`); assert T1-T3 ≥ 4.5:1 and T4-T5 ≥ 3:1.
- [ ] **Step 3: Scrim check.** Assert the bottom scrim table in `launcher.mm` is monotonic and its last stop is ≥ 0.70.
- [ ] **Step 4: Focus check.** Fail when `shell.mm` / `option_rows.mm` style an interactive item on hover only, without an accent focus ring.
- [ ] **Step 5: Run it.** Expected: fails with ~40+ hits (38 literals in `launcher.mm`, gold in five files, `text_fx`, `sparkle`, `SetWindowFontScale`, contrast).
- [ ] **Step 6: Add it to CI** next to `python3 tools/test_menu_rows.py` (`.github/workflows/ci.yml:54`).
- [ ] **Step 7: Hold the commit** until Task 2 makes it pass; then commit the test with Task 2.

### Task 2: Palette tokens and the first migration

**Objective:** `palette.h` gains the Skyward Strike tokens; the five hardcoded golds become text colours; the fake gold alias is gone.

**Files:**
- Modify: `runtime/ui/palette.h`, `runtime/ui/shell.mm`, `runtime/ui/osk.mm`, `runtime/ui/menu.mm`, `runtime/ui/launcher.mm`, `runtime/ui/option_rows.mm`

- [ ] **Step 1: Add to `palette.h`:** `PAL_PANEL_V4` = rgba(6,13,27,0.96), `PAL_PANEL_HOME_V4` = rgba(6,13,27,0.86), `PAL_NAVY_HI` = (14,34,70), `PAL_HAIRLINE` = white 38, `PAL_HAIRLINE_STRONG` = white 64, `PAL_TEXT2` = (204,224,250); set `PAL_OFF` to (132,150,178). Keep `PAL_ACCENT`, `PAL_ACCENT_DIM_V4`, `PAL_TEXT`, `PAL_DIM`, `PAL_OK/WARN/ERR`.
- [ ] **Step 2: Delete `PAL_SKY*`** and move its callers (PLAY, SUPPORT) to the accent roles; the chip's hardcoded blues become a `PAL_OK` / `PAL_WARN` dot on the panel. Delete `PAL_PANEL_DARK_V4` after its callers move to `PAL_PANEL_V4`.
- [ ] **Step 3: Replace the gold literals** (`shell.mm:276`, `osk.mm:181`, `menu.mm:730`, `launcher.mm:2305`) with their new roles: titles `PAL_TEXT`; `launcher.mm:1500` with `PAL_ACCENT_DIM_V4`.
- [ ] **Step 4: Rename the fake gold.** Delete `kGold = PAL_ACCENT` in `option_rows.mm:25`; selection and focus use `PAL_ACCENT` by name.
- [ ] **Step 5: Build** the touched objects; expected: no error.
- [ ] **Step 6: Run** `python tools/test_ui_palette.py`: gold and `PAL_SKY` hits are gone; surface literals, effects and contrast still fail (expected until Tasks 3-6).

### Task 3: One type scale

**Objective:** T1-T5 at the sizes the spec names; no draw-time font scaling; no faux bold.

**Files:**
- Modify: `runtime/ui/launcher.mm` (font init ~3170-3180, Home title/primary, version block), `runtime/ui/menu.mm` (font init ~340-360), `runtime/ui/shell.mm`, `runtime/ui/option_rows.mm`, `runtime/ui/osk.mm`

- [ ] **Step 1: Launcher atlas:** register 34 / 51 / 69 / 101 / 160 px (T1-T5, `÷ 0.75`); keep the restricted glyph range on T5 and the existing fallback chain; `FontGlobalScale = s * 0.5f` stays.
- [ ] **Step 2: Menu / shell atlas:** register 26 / 38 / 52 px (T1-T3) for both the default family and Baloo (`g_font`, `g_font_big`, `g_menu_font`, `g_menu_font_big`); `FontGlobalScale = scale` stays.
- [ ] **Step 3: Replace every `FontSize * n` draw and every `SetWindowFontScale`** with the token font: reason lines and badges T1; description T2; dialog body T2; busy job T2 and title T4; toast T1; version T1; title T5.
- [ ] **Step 4: Delete faux bold**: the `0.7f * s` second `AddText` (`launcher.mm:3702`) and the `bold` parameter of the local `text` lambda.
- [ ] **Step 5: Build** `make build/rt/ui/launcher.o build/rt/ui/menu.o build/rt/ui/shell.o build/rt/ui/option_rows.o build/rt/ui/osk.o`.
- [ ] **Step 6: Run** `python tools/test_ui_palette.py`: the `FontGlobalScale` and `SetWindowFontScale` checks pass.

### Task 4: Delete the effects

**Objective:** No glow, no gradient text, no feather bands, no sparkles.

**Files:**
- Modify: `runtime/ui/launcher.mm`

- [ ] **Step 1: Delete `text_fx` and `sparkle`**; every caller becomes a plain `dl->AddText` / `ImGui::Text`.
- [ ] **Step 2: Replace the hover band** in `menu_item` (`launcher.mm:1860-1875`) with white 6% fill; the link's hover state is `PAL_TEXT` + a 1 px accent underline from the label's left edge to its right edge.
- [ ] **Step 3: Delete the multi-pass shadows** on the version, update line and checklist (`launcher.mm:3662-3667`); those corners are on the bottom scrim (Task 5).
- [ ] **Step 4: Build** `make build/rt/ui/launcher.o`.
- [ ] **Step 5: Run** `python tools/test_ui_palette.py`: the effect hits are gone.

### Task 5: Home screen

**Objective:** The start screen per the spec, including the bottom scrim and the corner stack that no longer collides.

**Files:**
- Modify: `runtime/ui/launcher.mm` (scrims ~3450-3465, Home block ~3490-3600, `draw_home_chip`, `draw_home_primary`, version/SUPPORT ~3660, toast placement)

- [ ] **Step 1: Scrims:** left scrim stops at 62% width; add the bottom scrim 0 at 62% height → 0.72 at the bottom, monotonic.
- [ ] **Step 2: Card:** `PAL_PANEL_HOME_V4`, R2, 1 px `PAL_HAIRLINE`, inset 40, pad S5; content starts pad S5 below the card top.
- [ ] **Step 3: Title and meta:** T5 `PAL_TEXT`; meta T1 `PAL_DIM` at S1.
- [ ] **Step 4: Chip:** 24 high, pad S2, R1, hairline, 6 px `PAL_OK` / `PAL_WARN` dot, T1.
- [ ] **Step 5: PLAY:** 320 × 64, R1, `PAL_ACCENT` fill, `PAL_NAVY` T2 label; hover white 6%, pressed navy 8%, disabled `PAL_NAVY_HI` + `PAL_OFF`; focus 2 px navy inset ring.
- [ ] **Step 6: Links:** T2 `PAL_TEXT2`, gap S4, hover `PAL_TEXT` + accent underline, focus 2 px accent ring at 8 px pad; sentence case.
- [ ] **Step 7: Corners:** bottom-left checklist T1/T2; bottom-right stack anchored to the bottom - SUPPORT ghost 32 high with its bottom 24 above the edge (hairline, T1, accent stroke on hover, opens `support_kofi_url()`), version T1 `PAL_TEXT2` 8 above it, update line above the version with the action word `PAL_ACCENT`.
- [ ] **Step 8: Toast:** bottom 128, 24 from the edges, 360 × 72, R2, `PAL_PANEL_V4` @0.97, hairline, 2 px left bar in `PAL_OK` / `PAL_ERR`, T1.
- [ ] **Step 9: Build** and run both Python tests.

### Task 6: Rail and header

**Objective:** Gold headers become text; the rail marks the current page with one accent bar; every icon shares one geometry.

**Files:**
- Modify: `runtime/ui/shell.mm` (`draw_icon`, `rail_item`, `shell_draw` header ~270-300), `runtime/ui/launcher.mm` (Settings window width)

- [ ] **Step 1: `draw_icon`:** 24 px box, 1.75 px stroke, outline only - redraw the filled heart, gamepad dots and save block as outlines.
- [ ] **Step 2: `rail_item`:** 216 wide, item 56, R1, icon at x 16, label T2 at x 56; default `PAL_TEXT2`, hover white 4%, selected white 6% + 2 px accent bar + `PAL_TEXT` label + accent icon; disabled `PAL_OFF`.
- [ ] **Step 3: Header:** 72 high, hairline under, title T3 `PAL_TEXT` at S3; close/back 32 × 32 hit, 16 px X at 2 px, `PAL_TEXT2` → `PAL_TEXT` on hover, white 6% behind, R1.
- [ ] **Step 4: Search:** 36 high, T1 hint, hairline idle, 2 px accent focus ring, R1.
- [ ] **Step 5: Window width:** the Settings window cap goes from `1500 * sc` to `1700 * sc` (still `fminf(..., ds.x * 0.9f)`); the in-game menu's 1800 cap stays.
- [ ] **Step 6: Build** and run both tests.

### Task 7: Option rows

**Objective:** Rows become a hairline list with one accent, and the pane split becomes a parameter.

**Files:**
- Modify: `runtime/ui/option_rows.mm`, `option_rows.h`

- [ ] **Step 1: Row frame:** 56 high (72 with a reason), transparent, 1 px bottom hairline 6%, hover white 4%, focus 2 px accent ring at R1; no filled card.
- [ ] **Step 2: Text:** label T2 `PAL_TEXT`; value T2 `PAL_DIM` / `PAL_TEXT` / `PAL_ERR`; arrows and chevron `PAL_TEXT2`, accent when focused.
- [ ] **Step 3: Sections:** T1 caps `PAL_DIM`, S3 above, S1 below, hairline under. Badge `Restart` 20 high, R1, hairline, T1; reason T1 `PAL_DIM`; disabled `PAL_OFF` with no hover.
- [ ] **Step 4: Description pane:** 32 px gutter + vertical hairline, T2 `PAL_TEXT2`, line height 1.3, wrapped at 60 characters; `opt_reset_page` armed value `PAL_WARN`.
- [ ] **Step 5: Pane share:** `opt_begin(const char *id, float scale, float left_share = 0.56f)` stores the share; `left_end` / `right_begin` use it; existing callers need no change.
- [ ] **Step 6: Build** and run `python tools/test_menu_rows.py` and `python tools/test_ui_palette.py`.

### Task 8: Controls pages

**Objective:** The bindings, the keyboard and the stick previews get the wide side; the pages read as one list.

**Files:**
- Modify: `runtime/ui/controls_ui.mm` (keymap `222-231`, configure `260-323`, calibrate `335-398`)

- [ ] **Step 1: Split:** pass `0.35f` from `opt_begin` in `keymap_page`, `configure_inputs` and `calibrate_sticks`; the tab itself keeps the default.
- [ ] **Step 2: Bindings:** the right pane uses the standard row list (56 high, hairline bottom, value right, 2 px accent focus ring); sections T1; the waiting row keeps its countdown in the value; a duplicate binding keeps `PAL_ERR`.
- [ ] **Step 3: Keyboard map:** keys 40 × 40 at a 4 px gap, R1, hairline, hover white 6%, a bound key white 10% with a T1 label; tooltips unchanged; the hidden-keys line T1 `PAL_DIM`.
- [ ] **Step 4: Calibrate:** hairline rings, `PAL_DIM` raw point, accent filtered point; rows keep their order.
- [ ] **Step 5: Build** `make build/rt/ui/controls_ui.o build/rt/ui/option_rows.o`; run `python tools/test_menu_rows.py`; `tools/menu_focus_sweep.sh` where the machine allows.

### Task 9: Prelaunch and the game font

**Objective:** The Prelaunch page loses the font importer from view; the importer's code path stays (the person asked for it hidden, not removed).

**Files:**
- Modify: `runtime/ui/launcher.mm` (`prelaunch_tab` ~2303-2385)

- [ ] **Step 1: Hide the Game font section** in `prelaunch_tab` behind one `static const bool kShowGameFont = false;` at the top of the page; the block (heading, status lines, paragraph, Import fonts / Use substitute buttons, filter) stays compiled and keeps its helpers.
- [ ] **Step 2: Keep the code path reachable.** `import_fonts`, `picked_fonts`, `remove_fonts`, `have_font`, `g_font_msg`, `g_font_err`, `FONT_STD/LANG/EXT`, `font_f` stay; no `#if 0`, no deletion. Flipping the constant restores the section.
- [ ] **Step 3: Leave the font chain** (`"fonts/nintendo_udsgr_std_003.ttf"`) and `runtime/hle/pl.c` untouched.
- [ ] **Step 4: Prelaunch sections** visible (Game files, Data folder) use the standard T1 header + hairline; their buttons are secondary buttons (40 high, R1, hairline, T2); the delete dialog keeps its copy and flow.
- [ ] **Step 5: Build** and run both Python tests.
- [ ] **Step 6: Check** `grep -n "kShowGameFont\|Import fonts" runtime/ui/launcher.mm` - one constant, the section inside it.

### Task 10: Mods data - Eden / yuzu layout, order and conflicts

**Objective:** Mods live where yuzu and Eden put them, the runtime applies the order the player sees, and two mods that place the same file become a visible state.

**Files:**
- Modify: `runtime/mods/mods_install.c`, `mods_install.h`, `runtime/mods/mods_manager.c`, `mods_manager.h`, `runtime/services/fs.c`, `tools/test_mods_install.py`

- [ ] **Step 1: Install into `load/<title id>/<Mod>/`.** The target is `<data>/load/01002DA013484000/<Mod>/romfs` (Eden / yuzu). Normalize every accepted layout into it: `<Mod>/romfs`, `atmosphere/contents/<tid>/romfs`, `contents/<tid>/romfs`, `mods/<Game>/<Mod>/contents/<tid>/romfs`, and keep reading the legacy `mods/<Mod>/romfs` without migrating it. Refuse a pack for another title id or an update/`sys` path, in plain words.
- [ ] **Step 2: exefs is stored, never applied.** If the pack ships `exefs/`, copy it under the mod folder, set a manifest flag (`exefs=1`), and let the UI show one note: "Code mods aren't supported: the exefs part was ignored".
- [ ] **Step 3: Record placed files.** Write `mods/manifests/<name>.files`: one romfs-relative path per line (texture packs keep their basenames). On load, a manifest without that file gets it generated by walking the mod's `romfs` once. Cap the list (4096 entries) and say so in a comment.
- [ ] **Step 4: Order file.** `mods/order.txt`: one mod name per line, top = winner. `mods_manager` reads it, appends any installed name it does not list in name order, and writes it back on a move. `fs.c` scans `load/<title id>/` first, then the legacy `mods/` layouts name-sorted; `off_` and `LARECOMP_NO_MODS` behave exactly as today, and a randomizer seed still comes before every mod.
- [ ] **Step 5: Conflicts.** Add `ModsConflicts` to `mods_manager.h`: per-mod `wins` / `loses` counts plus up to 64 conflicting paths with winner and loser names. Compute it from the `.files` lists of enabled mods only; a path is owned by the first mod in order. Texture basenames count as paths too.
- [ ] **Step 6: Tests** in `tools/test_mods_install.py`: each accepted layout lands in `load/<title id>/<Mod>/romfs`; another title id is refused; an exefs pack installs its romfs and sets the flag; a manifest gets `.files` and an old one gets it generated; `order.txt` round-trips with unknown names appended; two mods on one path yield one conflict with the higher priority as winner; texture basenames conflict the same way; a legacy `mods/<Mod>/romfs` still loads.
- [ ] **Step 7: Build** the touched objects; run `python tools/test_mods_install.py`.

### Task 11: Mods UI - one list, a tree, and a detail pane

**Objective:** The Installed page stops being a table with buttons and shows order, overlaps and files.

**Files:**
- Modify: `runtime/ui/launcher.mm` (`mods_tab_draw` 1413-1620), `runtime/ui/mods.h`, `runtime/ui/menu.mm` (the in-game Mods page uses the same builder)

- [ ] **Step 1: Installed as a list** at the default pane share, yuzu-style: one row per mod (checkbox, title T2, type tag T1, conflict badge `PAL_WARN`, chevron). Toggling the checkbox is the off_ rename; the list is drawn with `opt_begin` rows, one `opt_action` per mod.
- [ ] **Step 2: Detail pane** (`opt_split`): title, author, source, type, enabled, priority, `Open folder` (opens `load/<title id>/<Mod>/`), `Move up` / `Move down`, `Remove` with one confirm, file count, "N of M files win", the exefs note when the manifest carries it, plus one restart note at the top of the page instead of per row.
- [ ] **Step 3: Tree** under the expanded mod: files grouped by their first folder, each conflict marked "win" (accent) or "loses to <mod>" (`PAL_DIM`); clicking a conflicting file selects the winner's row. Cap the drawn tree (e.g. 200 rows) with a "... and N more" line, T1.
- [ ] **Step 4: Filter and actions:** a `Conflicts only` toggle at the top, `Install from file...` and `Refresh catalogue` as secondary buttons; the drag-and-drop target stays.
- [ ] **Step 5: Empty states** in one sentence; errors in `PAL_ERR` on one line.
- [ ] **Step 6: Build** and run both Python tests; check the in-game Mods page compiles against the same builder.

### Task 12: Saves flow

**Objective:** One page, one feedback channel, backups with contents and delete.

**Files:**
- Modify: `runtime/ui/launcher.mm` (`save_data_ui` 2534-2760), `runtime/ui/menu.mm` (`tab_saves` 613+), `runtime/save_backup.c`, `save_backup.h`, `tools/test_save_backup.py`
- Create: `runtime/ui/saves.mm`, `runtime/ui/saves.h` (the one builder both surfaces use)

- [ ] **Step 1: `save_backup_delete(root, name, why, cap)`** in `save_backup.c` (removes one backup folder, refuses a name with a path separator) with a test in `tools/test_save_backup.py`.
- [ ] **Step 2: The start-screen builder** stays in `launcher.mm` (`save_data_ui`): the in-game tab keeps its read-only, one-action backup view (the game holds saves in memory) and says restoring is done from the start screen. No duplicate action code is added.
- [ ] **Step 3: Summary block:** saves folder T1 `PAL_DIM`; "Last backup: <relative> (<Auto|Manual>)" or "No backups yet"; the auto-backup rule in one sentence.
- [ ] **Step 4: Actions:** `Back up now` (primary), `Import save...`, `Open backups folder`; one status line under them (PAL_OK / PAL_ERR) instead of the success modal.
- [ ] **Step 5: Backups list** newest first: when (relative, absolute in the tooltip), Auto/Manual, size; `Restore` and `Delete`, both through one confirm modal that names what is replaced and says the current saves are backed up first; Cancel focused.
- [ ] **Step 6: Found on this PC:** emulator saves under a section header, `Import` opens the same confirm.
- [ ] **Step 7: Build** and run `python tools/test_save_backup.py` and both UI tests.

### Task 13: Dialogs, overlay and keyboard

**Objective:** The last screens use the same tokens and stop scaling one font.

**Files:**
- Modify: `runtime/ui/launcher.mm` (`aspect_prompt`, `menu_tip`, `draw_busy_overlay`, `onedrive_notice`, `data_folder_popup`), `runtime/ui/osk.mm`, `runtime/ui/menu.mm` (name dialog)

- [ ] **Step 1: Modals:** min(560, 0.8 W), R2, pad S4; title T3 `PAL_TEXT`; body T2 `PAL_TEXT2` wrapped at 60 characters; buttons 40 high, R1, S1 gap, primary accent + navy, secondary hairline + text.
- [ ] **Step 2: Busy overlay:** 560 panel, R2, 8 px bar (R1) accent, title T4, job line T2, buttons 40.
- [ ] **Step 3: OSK:** keys 40 × 40, R1, hairline, hover white 6%, chosen key accent ring; typed line T3.
- [ ] **Step 4: Build** and run both tests.

### Task 14: Docs

**Objective:** The rules are written where the next change will look.

**Files:**
- Modify: `docs/architecture.md` (the UI paragraph, line 62), `CONTRIBUTING.md` (the rules list, near line 120)

- [ ] **Step 1: `docs/architecture.md`:** in the paragraph at line 62 add: `palette.h` is the only colour source; the token tables are in `docs/superpowers/specs/2026-12-01-launcher-visual-overhaul-design.md`; effects (glow, gradient text, shadow, draw-time font scaling) are not allowed.
- [ ] **Step 2: `CONTRIBUTING.md`:** one line: a new UI colour goes into `palette.h`; `tools/test_ui_palette.py` enforces that and the contrast rules.
- [ ] **Step 3: Confirm CI** runs `python3 tools/test_ui_palette.py` and `python3 tools/test_mods_install.py`.
- [ ] **Step 4: Commit** with the last code task's message.

## Review focus

- Task 2 changes `PAL_OFF` and deletes `PAL_SKY*`; every caller must be reassigned by role, not by eyeballing similarity.
- Task 3 changes font sizes; check every `CalcTextSize`-driven layout (Home links row, value truncation, `Restart` reserve, keymap key width).
- Task 5 adds the bottom scrim; check the discovery text and the checklist do not sit on the card or on bare artwork at 720p and 4K.
- Task 7 changes the pane share API; confirm the description pane still gets the rest and the search filter still reaches the right pane.
- Task 8 inverts the Controls split; check `LARECOMP_CONTROLS_SUB` (the focus test hook) still lands on the category and the first binding.
- Task 9 removes UI code; check the in-game font loader (`runtime/hle/pl.c`) and `LARECOMP_LAUNCHER_FONT` are untouched.
- Task 10 changes runtime mod precedence; check `LARECOMP_NO_MODS`, `off_`, the randomizer-first order, and a data folder from before this change (no `order.txt`).
- Task 12 removes the success modal; check the failure path still says why (a file held open by the game is the common one).

## Anti-slop review (before the final commit)

Open the launcher and ask, per screen: is there exactly one accent in view; any gradient, glow or shadow; more than two radii; any colour not traceable to `palette.h`; any text on bare artwork; any table where a list with a detail pane is clearer; any modal for a success? A "no" to any question is a spec violation, not a taste call.

## Open points

- The spec retires gold entirely. If a person still wants a warm highlight, the change is one token in `palette.h`.
- Mods ship file conflicts and order, not dependency resolution: GameBanana metadata has no dependency graph. Per-file override rules and profiles are a later plan.
- The menu atlas keeps four pointers mapped onto four sizes; the OSK and `menu.mm` pass them around. Renaming them is a separate cleanup.
- No ticket IDs exist for this plan; Linear work is created from `.scratch/<feature>/issues/` when it is executed.
