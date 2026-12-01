# Launcher visual overhaul: design contract

Scope: the look and the flows of everything drawn under `runtime/ui/` - Home, the shell (rail, header, option rows, dialogs, toasts), the Controls pages, Prelaunch, Saves and Mods. Page list and settings copy were settled by the menu redesign (`2026-12-01-menu-redesign-design.md`); this contract changes the look, the hierarchy, the Controls layout, the Saves flow, the Mods management UI and removes the game-font importer.

## What the audit found (from code, with measured values)

1. **Two type systems on unrelated scales.** The launcher registers 30/52/92 px × 1.75/1.85/2.3 (`launcher.mm:3174-3177`) and the menu 39/72 px (`menu.mm:356-357`); nine more sizes are derived through `SetWindowFontScale` and `FontSize * n`. The same page is ~35% larger on Home.
2. **A 211.6 px gradient title** (`launcher.mm:3177`, filled white→cyan with a 3 px shadow at `3497`): 2.2× the next size.
3. **The Home card does not read as a surface**: `rgba(8,22,52,205)` at radius 22 with a 27% cyan border (`launcher.mm:3585`).
4. **No bottom scrim**: the left gradient stops at 74% width (`launcher.mm:3457`) and version, SUPPORT and the checklist sit on bright cloud. Measured worst case: `PAL_DIM` over the 130-alpha stop on `#E6F0FF` is **2.2:1**.
5. **Two accents, one undeclared.** Cyan is the rail bar, row border, arrows, chevrons, links, progress and checkmarks, while gold `(0.93,0.76,0.33)` is hardcoded in five places (`shell.mm:276`, `osk.mm:181`, `menu.mm:730`, `launcher.mm:1500`, `2305`) and `kGold` in `option_rows.mm:25` is actually cyan.
6. **The palette is no longer the source**: 38 `IM_COL32` literals in `launcher.mm`, 5 in `option_rows.mm`, 3 in `shell.mm`.
7. **Surface and radius zoo**: opacities 0.80/0.86/0.94/0.96/0.98; radii 4/8/9/10/12/14/16/22.
8. **Rows are cards, not a list**: 100 px per row at Home scale (`option_rows.mm:116`), each a 9 px box with a 40-alpha fill; Video's 21 rows need 2.1 screens.
9. **No value hierarchy**: default and changed values differ by ~6% brightness (`option_rows.mm:208`); a disabled value is ≈2.5:1 on the card.
10. **Four focus languages**: rail pill + bar (`shell.mm:230`), row 2 px box (`option_rows.mm:162`), link glow band (`launcher.mm:1861`), close 8 px square (`shell.mm:289`).
11. **Icons vary 40% in weight** (outlined vs filled cases, r 9, `shell.mm:150-210`).
12. **Fake depth everywhere**: gradient text, 3-pass shadows, faux bold at +0.7 px (`launcher.mm:3702`), hover glow, dead `sparkle()`.
13. **The toast collides** with the corner stack: toast y = H−98, version H−134, SUPPORT under it (`launcher.mm:1376`, `3666`).
14. **The Controls sub-pages are squeezed.** `opt_begin` hardcodes 56/44 (`option_rows.mm:80`): the category list keeps 56% and the bindings get 44%; on Keyboard map two rows hold the left and the whole keyboard crams into 44% (`controls_ui.mm:222-231`, `286-323`).
15. **Prelaunch ends in a wall of file names.** Game font (`launcher.mm:2366-2385`) spends a paragraph on five `.bfttf` names and two buttons. The game font is not needed; the importer UI goes.
16. **Saves has three feedback channels and no flow.** `save_data_ui` (`launcher.mm:2534-2760`) mixes actions, an emulator table and a backup table in one scroll; the restore choice is a table row plus a separate `Cancel` row plus a modal; success produces a banner, a modal and a toast; the backup list shows no contents and no delete; the in-game tab (`menu.mm:613`) is a second, different version of the same page.
17. **Mods management is a table with buttons.** Installed is a 4-column table with a per-row toggle and Remove (`launcher.mm:1537-1620`); the restart notice repeats in every finished-job line; conflict resolution exists only as "rename the folder with a prefix" because the runtime applies mods in name order, first match wins (`fs.c:377-385`); nothing tells the player which mod wins a shared file or that two mods overlap.
18. **Mod data cannot express conflicts.** A manifest stores the file list only for texture packs (`mods_install.h`: `files`); romfs mods store nothing, so overlaps cannot be computed. There is no user-visible order: the runtime sorts folder names.

## Direction: "Skyward Strike"

Flat slate-navy panels over the game's sky, lit by one line of cyan. Surfaces are opaque enough to protect text and nearly square, separated by hairlines instead of glow; the artwork shows only around the Home card. Hierarchy comes from size and value, never from weight (Baloo 2 ships one weight and ImGui has no letter-spacing). It reads as a calm system utility on all three OSes and needs no blur, shadow or backend-specific effect.

### Hierarchy

- Five type levels exist (T1-T5); a screen shows at most three of them.
- The loudest element on a screen is its title. No decoration may out-shout it.
- Inside a row: label T2 `PAL_TEXT`; value T2 `PAL_DIM` at default, `PAL_TEXT` when changed, `PAL_ERR` when wrong - a real luminance step, not the current 6%.
- A section header is T1 caps `PAL_DIM` with a hairline under: smaller and dimmer than the labels it groups.
- Status (`PAL_OK/WARN/ERR`) never shares an element with the accent: one signal per element.

### Readability

- Body text is T2 = **38 px effective at 1080p** (never below 36); T1 26 is meta only, never a sentence.
- Every text token must reach 4.5:1 over its actual background, or 3:1 at T3 and larger. Nothing is drawn over bare artwork: the scrim under the corner text is at least 0.72.
- Descriptions wrap at 60 characters; line height 1.3-1.35; left aligned (centred only for a dialog title or a one-shot message).
- A row list uses two text sizes at most: T2 for label and value, T1 for its section header and badges.
- Plain words, sentence case. No ALL-CAPS navigation or body text.

## Tokens

All values are **effective px at 1080p**. `palette.h` is the only place they live.

### Type (one family: the shipped Baloo 2 SemiBold)

| Token | Effective | Line | Launcher atlas (÷ 0.75) | Shell atlas | Use |
|---|---|---|---|---|---|
| `T1` | 26 | 34 | 34 | 26 | meta, badges, hints, reason lines, version |
| `T2` | 38 | 50 | 51 | 38 | rows, body, links, buttons, descriptions |
| `T3` | 52 | 68 | 69 | 52 | page and dialog titles, PLAY label |
| `T4` | 76 | 100 | 101 | - | launcher only: busy title |
| `T5` | 120 | 156 | 160 | - | launcher only: Home title |

Delete every `FontSize * n` draw size and every `SetWindowFontScale`.

### Colour roles (`palette.h`)

| Role | Value | Where |
|---|---|---|
| `PAL_PANEL_V4` | rgba(6,13,27,0.96) | settings panel, menu window, dialogs' parent |
| `PAL_PANEL_HOME_V4` (new) | rgba(6,13,27,0.86) | Home card only |
| `PAL_NAVY` / `PAL_NAVY_HI` | (8,22,52) / (14,34,70) | text and pressed fill on the accent; disabled primary fill |
| `PAL_HAIRLINE` (new) | white 38 | every 1 px separation |
| `PAL_HAIRLINE_STRONG` (new) | white 64 | modal and popup edge |
| `PAL_TEXT` | (236,244,255) | labels, changed values |
| `PAL_TEXT2` (new) | (204,224,250) | default values, descriptions, body |
| `PAL_DIM` | (150,176,212) | T2 or larger only; never over the artwork |
| `PAL_OFF` | (132,150,178) | disabled label and value |
| `PAL_ACCENT` | (140,215,255) | the one accent |
| `PAL_ACCENT_DIM_V4` | (0.36,0.62,0.86) | pressed state |
| `PAL_OK/WARN/ERR` | keep | status only, never decoration |

Delete the five gold literals (header titles become `PAL_TEXT`); retire `PAL_SKY*`.

**Accent rule:** the accent may only be a primary button fill, a 2 px focus ring, a 2 px selected-rail bar, or a 1 px hovered-link underline. Never borders, dividers, icons, values or status.

### Space, shape, depth

- Space grid 8: S1 8, S2 16, S3 24, S4 32, S5 48, S6 64.
- Radii: R1 4 (buttons, chips, rail items, focus rings, inputs), R2 10 (card, panel, dialogs, toast).
- Hairlines: 1 px; `PAL_HAIRLINE` for separation, `STRONG` for a modal edge.
- Elevation: two levels - page (transparent over a scrim) and floating (panel + hairline + 0.55 full-screen scrim). No drop shadows.
- Scrims: left as today, stopped at 62% width; bottom from 0 at 62% height to **0.72** at the bottom.
- Icons: 24 px box, 1.75 px stroke, outline only.

### Motion

None added. Hover, press, focus, selection, page switches and text colour are instant. The existing toast fade stays; progress stays linear.

## Component specs

### Home

- Card: `PAL_PANEL_HOME_V4`, R2, 1 px `PAL_HAIRLINE`, inset 40, pad S5.
- Title: T5 `PAL_TEXT`, no effect; meta T1 `PAL_DIM` at S1.
- Chip: 24 high, pad S2, R1, hairline, 6 px `PAL_OK` / `PAL_WARN` dot, T1.
- PLAY: 320 × 64, R1, `PAL_ACCENT` fill, `PAL_NAVY` T2 label; hover white 6%, pressed navy 8%, disabled `PAL_NAVY_HI` + `PAL_OFF`; focus 2 px navy inset ring.
- Links: T2 `PAL_TEXT2`, gap S4; hover `PAL_TEXT` + 1 px accent underline; focus 2 px accent ring at 8 px pad.
- Bottom left: headline T2 `PAL_TEXT` + four 28 px rows T1 `PAL_TEXT2`, 12 px icons, check marks `PAL_OK`.
- Bottom right, anchored to the bottom: SUPPORT ghost 32 high, bottom 24 above the edge, R1, hairline, T1 `PAL_TEXT2`, hover accent stroke, opens `support_kofi_url()`; version T1 `PAL_TEXT2` 8 above the button; update line T1 above the version, action word `PAL_ACCENT`.

### Rail

- 216 wide, right hairline; item 56, R1, 24 px icon box at x 16, label T2 at x 56.
- Default `PAL_TEXT2`, hover white 4%, selected white 6% + 2 px accent bar + `PAL_TEXT` label + accent icon; disabled `PAL_OFF`.
- Search: 36 high, T1 hint, hairline idle, accent focus ring, R1.

### Header

- 72 high, hairline under; title T3 `PAL_TEXT` at S3; close/back 32 × 32 hit, 16 px X at 2 px `PAL_TEXT2` → `PAL_TEXT`, white 6% behind, R1.

### Option rows

- Rows and description share the pane 56/44 by default; the share is a parameter (Controls passes 0.35). The rows pane is separated by a S3 gutter with a vertical hairline.
- Row: 56 high (72 with a reason), transparent, 1 px bottom hairline 6%, hover white 4%, focus 2 px accent ring at R1. No filled cards.
- Label T2 `PAL_TEXT`; value T2 `PAL_DIM` / `PAL_TEXT` / `PAL_ERR`; arrows and chevron `PAL_TEXT2`, accent when focused.
- Section T1 caps `PAL_DIM`, S3 above, S1 below, hairline under. `Restart` badge 20 high, R1, hairline, T1. Reason T1 `PAL_DIM`.
- Disabled: label and value `PAL_OFF`, no hover. `Reset this page` armed value `PAL_WARN`.
- Description T2 `PAL_TEXT2`, line height 1.3, max 60 characters.

### Controls pages

- `opt_begin` takes the left pane share (default 0.56); the Controls sub-pages pass **0.35**, so bindings, keyboard and stick previews get the wide side.
- Remap buttons and keys: left = device, categories, restore (T2 rows); right = bindings as the standard row list. A waiting row shows the accent ring and "Press a button... N s" in the value; a duplicate binding is `PAL_ERR`.
- Keyboard map: keys 40 × 40 at a 4 px gap, R1, hairline, hover white 6%, a bound key white 10% with a T1 label; tooltips unchanged.
- Calibrate sticks: hairline rings, `PAL_DIM` raw point, accent filtered point.

### Prelaunch

- Two sections: Game files and Data folder, standard T1 headers; buttons 40 high, R1, hairline, T2.
- **The Game font section is hidden**: no import button, no file-name paragraph, no status lines. The runtime keeps loading `fonts/` for the game's own text (`runtime/hle/pl.c`, unchanged); the launcher's font chain drops its `fonts/nintendo_udsgr_std_003.ttf` fallback.

### Saves (flow)

One page, top to bottom:

1. **Summary**: saves folder in T1 `PAL_DIM`; newest backup as "Last backup: 2 days ago (Auto)" or "No backups yet"; the auto-backup rule in one sentence.
2. **Actions**: `Back up now` (primary), `Import save...`, `Open backups folder` (secondary). One status line under them for the result (PAL_OK / PAL_ERR); no success modal.
3. **Backups**: newest first, row per backup: when (relative, absolute in the tooltip), Auto/Manual, size, `Restore` and `Delete`. Selecting a row fills the right pane with what it contains (slots, seeds) and the restore button.
4. **Restore** opens one confirm modal: what replaces what, "your current saves are backed up first", Restore / Cancel with Cancel focused.
5. **Delete** confirms the same way and removes that one backup (new `save_backup_delete`).
6. **Found on this PC** (emulator saves) below a section header: emulator, profile, modified, `Import`; the confirm explains that current saves are backed up first.
7. Empty states say what to do next, in one sentence. The in-game Saves tab stays a read-only backup view (the running game holds its saves in memory and writes them at its next save) and says so.

### Mods (management)

Contract:

- **Storage is the Eden / yuzu layout.** A mod is a folder under `<data>/load/01002DA013484000/<Mod>/` with `romfs/...` (and optionally `exefs/...`), exactly where yuzu's and Eden's "Open Mod Data Location" sends players; a SCENE pack drops in unchanged. On install, these are all accepted and normalized into that layout:
  1. `<Mod>/romfs/...` or `<Mod>/exefs/...` (yuzu / Eden),
  2. `atmosphere/contents/01002DA013484000/romfs/...` (LayeredFS pack),
  3. `contents/01002DA013484000/romfs/...` (SD root without `atmosphere/`),
  4. `mods/<Game>/<Mod>/contents/01002DA013484000/romfs/...` (SimpleModManager tree),
  5. `mods/<Mod>/romfs/...` (what this launcher installed before this change - still read, not migrated).
- **Only the Skyward Sword HD title id** (`01002DA013484000`) is accepted; a pack for another title, or an update/`sys` path, is refused with a plain reason.
- **exefs packs are stored but not applied**: SkywardRecomp cannot patch game code. A pack with `exefs/` installs its `romfs/` part and carries one visible note, "Code mods aren't supported: the exefs part was ignored".
- **A list like yuzu's, with the missing safety net.** One row per mod folder: enable checkbox, title, type tag (`Textures` / `Files`), conflict badge ("3 shared files", `PAL_WARN`), chevron. Enable = off_ rename (the launcher's existing mechanism), Remove deletes the folder, `Open folder` opens `load/<title id>/<Mod>/` in the desktop file manager (yuzu's "Open Mod Data Location").
- **Priority is explicit.** yuzu and Eden leave duplicate files to the player with no winner shown. Here `mods/order.txt` (a SkywardRecomp addition; the emulator format has no order file) lists names top-first; absent, the folder-name order the runtime uses today applies. Move up / down with a row control, or drag with the mouse; 1 = wins.
- **Conflicts are computed, not hidden.** Each installed mod stores the romfs paths it places; two enabled mods with the same path conflict; the winner is the higher priority. Texture basenames conflict the same way. The badge counts them; a filter `Conflicts only`; nothing blocks play.
- **Tree.** Expanding a mod shows its `romfs` files grouped by folder, each conflicting file marked "win" (accent) or "loses to <mod>" (`PAL_DIM`). One click on a conflicting file selects the winner mod's row.
- **Detail pane** (right): title, author, source, type, enabled, priority, `Open folder`, move up/down, `Remove` (confirm), file count, "N of M files win", the restart note once at the top of the page, not per row.
- **Install from file...** next to the catalogue refresh; the drop target stays.
- Empty state: "No mods installed. Browse, or install a .zip from disk."
- Browse stays a separate page (catalogue); its rows keep Install / Installed states.

Data:

- `load/01002DA013484000/<Mod>/` - the mod itself (Eden / yuzu layout), `romfs/` applied, `exefs/` stored and ignored.
- `mods/manifests/<name>.files` - one placed romfs path per line (relative to the mod's `romfs/`); written at install, generated lazily for mods installed before this change.
- `mods/order.txt` - one name per line, top = winner; unknown names are appended in name order.
- `mods_conflicts(root, out, cap)` - per-mod win/lose counts and a bounded list of conflicting paths with winner and loser names.

### Dialogs, overlays, keyboard

- Modal: min(560, 0.8 W), R2, pad S4; title T3 `PAL_TEXT`; body T2 `PAL_TEXT2`, wrapped at 60 characters; buttons 40 high, R1, S1 gap; primary accent + navy, secondary hairline + `PAL_TEXT`.
- Busy: 560 panel, R2, 8 px bar (R1) accent, title T4, job line T2, buttons 40.
- Toast: 360 × 72, 24 from the edges, bottom 128, R2, `PAL_PANEL_V4` @0.97, hairline, 2 px left bar in `PAL_OK` / `PAL_ERR`, T1.
- OSK: keys 40 × 40, R1, hairline, hover white 6%, chosen key accent ring; typed line T3.

## Research (how mod managers handle this)

- Priority-ordered mod lists with drag to resolve overwrites: Nexus wiki (file conflicts) and the NexusMods.App conflict-management issue propose winner/loser icons and drag ordering; MO2's wiki documents per-mod conflict trees with alternatives from other mods.
- Separate "unsolved" vs "resolved" conflict states with badges (Vortex UI overview).
- Dependency graphs matter when metadata exists; GameBanana mods carry none, so this plan ships file conflicts and order, not a dependency solver.
- "One list, four verbs, plain words" (EDGEdeck design): the Installed page uses Enable, Move, Remove, Install - nothing else.

Sources: <https://wiki.nexusmods.com/index.php/File_Conflicts:_Nexus_Mod_Manager_vs_Vortex>, <https://github.com/Nexus-Mods/NexusMods.App/issues/2270>, <https://github-wiki-see.page/m/ModOrganizer2/modorganizer/wiki/Mod-Managers-Comparison>, <https://wiki.nexusmods.com/index.php/User_Interface_Overview>, <https://edgemodders.github.io/EDGEdeck/design.html>. Switch pack layout and storage convention: <https://switch.hacks.guide/extras/game_modding>, <https://github.com/nadrino/SimpleModManager>, and Atmosphere's own "no order file" request <https://github.com/Atmosphere-NX/Atmosphere/issues/776>. Emulator layout and mod dialog: <https://codeberg.org/smj2k/yuzu/wiki/FAQ> (`Mod directory/mod name/romfs`), <https://emudeck.github.io/emulators/steamos/yuzu/>.

## Anti-slop gate (must not ship)

Gradient text; faux bold by offset redraw; multi-pass text shadows; hover glow bands; decorative sparkles; every surface translucent and rounded; opacity or radius per call site; accent borders on accent fills; two accent hues; accent on dividers, icons, values or status; ALL-CAPS navigation or body; emoji or "x"/"!" as icons; pill-shaped chips and toasts; full-row filled cards; 200 px display type; arbitrary 26/44/74/82 px constants; `SetWindowFontScale`; mixing Baloo with DejaVu inside one surface; hand-made clickable rects inside dialogs; motion as decoration; tables where a list with a detail pane is clearer; a modal for a success message.

## Verification

- `tools/test_ui_palette.py` (new): fails on colour literals in `runtime/ui/*.mm` outside `palette.h`; on `text_fx` / `sparkle`; on `SetWindowFontScale`; on a `FontGlobalScale` other than `s` or `s * 0.5f`; on hover-only focus styling. It composites text tokens over the worst allowed background (bottom scrim 0.72 over `#E6F0FF`, Home panel over `#E6F0FF`, settings panel over `#E6F0FF`) and asserts T1-T3 ≥ 4.5:1, T4-T5 ≥ 3:1; it asserts the bottom scrim stops are monotonic with last stop ≥ 0.70.
- `tools/test_menu_rows.py` keeps the copy rules.
- `tools/test_mods_install.py` (extended): `.files` written at install and generated for an old manifest; `order.txt` parsed with unknown names appended; two mods with one path conflict and the higher priority wins; texture basenames conflict the same way.
- `tools/test_save_backup.py` (extended): delete removes exactly one backup; restore still backs up the current saves first.
- `tools/menu_focus_sweep.sh` where the machine allows it.
- Build `make build/skywardrecomp.exe`; both backends draw this through ImGui (say so in the commit).
- A person opens Home, Settings, Controls, Saves and Mods at 720p, 1080p and 4K with mouse and controller.

## Out of scope

- New fonts, image assets or dependencies; page transitions or new animation.
- Mod dependency resolution (no metadata from GameBanana), per-file override rules, profiles, per-pattern conflict rules.
- Translations, touch, the in-game game HUD, a UI scale setting.
