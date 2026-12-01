# Menu redesign: design contract

Scope: the F1 menu and the start screen's settings. Both draw through `runtime/ui/shell.mm` (left rail, page on the right) and the option rows in `runtime/ui/option_rows.mm`. The layout stays: rail on the left, option rows in the middle, description on the right.

## What the audit found (read from code, no screenshots)

1. **Leftovers from Link's Awakening are still in the tree.** `runtime/ui/cheats.mm` has "Secret Seashells" style content and `runtime/ui/save_editor.mm` lists "Golden Leaves", "Instruments of the Sirens" and "Secret Seashells". Neither is a rail page, but `menu.mm` still declares `cheats_draw` and `save_editor_draw`. `AGENTS.md` says not to build on them.
2. **The Gameplay page is almost empty.** `difficulty.mm` draws four rows (General, Language, Mirror mode, Skip start screen). The name promises more than it holds, and "Skip start screen" and "Language" are not gameplay.
3. **Nothing says which setting needs a restart.** V-Sync and AMD Anti-Lag 2 only say it in their description.
4. **No way back to defaults.** A changed row is drawn brighter, but a player has to find each one and flip it.
5. **No key hints.** The controller and keyboard behaviour (A change, left and right step, B back, Esc clears search) is only in code comments.
6. **Video has 21 rows with no summary.** The sections now exist, but the page gives no sense of what is on and what is off.
7. **Rows that depend on others** are now greyed, but the grey state has no reason attached. The reason is only in the description.
8. **The Controls page is 26 rows long.** The Controller section mixes four unrelated things (deadzones, gyro, rumble, button icons).

## Design rules

- One screen, three columns: rail, rows, description. Do not add a fourth.
- Labels in sentence case. Section titles in capitals. No row label longer than 28 characters.
- A row says what it does in its description, in one or two plain sentences. No jargon without a one-line explanation.
- A greyed row shows its reason in a small line under its value, for example `Needs Mouse combat`.
- A setting that applies on the next launch carries the tag `Restart` next to its value.
- The bottom of the rows pane shows the key hints for the current input device.
- Each page ends with `Reset this page`. It asks once, then restores the defaults of that page only.
- No new colours. Use the palette in `runtime/ui/palette.h` (`PAL_*`). No new fonts.
- English only. Do not edit `runtime/ui/lang/`.

## Pages after the redesign

| Page | Rows | Change |
|---|---|---|
| Video | Display, Performance, Resolution and upscaling, Image quality, Look | add `Restart` tags, add `Reset this page` |
| Audio | Volume, Room reverb, Movie audio | add `Reset this page` |
| Controls | Inputs, Keyboard and mouse, Sword and camera, Movement, Controller | move rumble, button icons and confirm button to a new `Feedback` section, add `Reset this page` |
| Gameplay | rename to General | holds Language, Mirror mode, Skip start screen, Show FPS |
| Mods | unchanged | none |
| Saves | Back up now, Open backups folder, Backups | none |
| Quit / Build | unchanged | none |

## Out of scope

- A UI scale option. The shell already scales with `ImGui::GetFontSize() / 34`. Check first whether a player can change it before proposing a row.
- Touch layout, translations, the Mods page, the Build page.
- Anything under `generated/`.

## Evidence

The row list of each page is logged by the existing hook `LARECOMP_OPT_FOCUS_LOG` (see `opt_row_count` and `opt_row_label` in `runtime/ui/option_rows.h`) and swept by `tools/menu_focus_sweep.sh`. Implementation is checked with those and with the settings tests. A person has to look at the rendered pages. No agent captures the player's screen.
