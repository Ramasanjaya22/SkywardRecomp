# Keyboard + Mouse Prompt Icons Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** While the keyboard / mouse is the last input, the game's button prompts show what the player actually presses. Mouse-driven prompts show a mouse icon: left, right or middle click, or Mouse 4. Key-driven prompts show the key's name inside a keycap.

**Architecture:** The override already exists. `runtime/nvn/texpatch.c` redraws the label of the game's own prompt glyphs (BtnA_, BtnZL_, ...) as they are uploaded. Since KB+M support, it draws the bound key as plain text (`bind_prompt_key`). This plan adds icon masks:
- **Dev time:** the FFmpeg CLI turns CC0 source PNGs into 256x256 8-bit coverage masks, embedded as one committed C header. This follows the pattern of `runtime/ui/assets/cursor_data.h`.
- **Runtime:** a mask is written into the existing label canvas (`cv`, `CV` = 256). The existing code fits it into the button shape and composites it in the label colour.

The code is shared by both backends, so Vulkan and Metal need no change.

**Tech Stack:** C11, FFmpeg CLI (MSYS2 `/ucrt64/bin/ffmpeg`: `pad`, `scale`, `alphaextract`, `drawtext`, `overlay` are present), `xxd`, Python test wrappers run by `.agents/run_tests.ps1`.

**Spec:** owner requests of 2026-12-01 in this conversation:
- "override UI mouse+keyboard, gunakan FFmpeg untuk icon-nya yang di override"
- "masukan icon LMB/MMB/M4 yg UI friendly, keycap keyboard"

There is no separate spec doc.

## Global Constraints

- Icon art: CC0 or MIT only, credited in README Credits. Source: Kenney "Input Prompts" (CC0), https://kenney.nl/assets/input-prompts. Font for generated text: `third_party/fonts/DejaVu/DejaVuSans-Bold.ttf` (already shipped, its LICENSE alongside). No Nintendo art.
- "UI friendly" means all of these:
  - every icon comes from one pack and one style (Kenney "Default", outline variants);
  - the mouse body has the same height in every mouse icon;
  - the pressed button is the only filled part;
  - the icons stay readable at the game's 48x48 glyph size.
- FFmpeg is a build-time tool only: no new runtime link and no new DLL. Do not use the runtime's movie FFmpeg for this.
- The generated header is committed, so building the game does not need the FFmpeg CLI.
- Player-facing text is plain, short and English. Do not edit `runtime/ui/lang/`.
- A key bound to a slot always wins over a mouse icon.
- `texpatch.c` is shared by Vulkan and Metal; say so in the commit messages.
- Run tests only with `pwsh -NoProfile -File .agents/run_tests.ps1 <filter>`.
- Stage explicit paths. One task = one commit. Never `git push`. Never close a game the owner is playing.

## Mouse → prompt map (from `mouse_sword_step` and `fill_state`, `runtime/hle/input.c:926-949`)

| Mouse | Drives | Glyph that shows the icon |
|---|---|---|
| Right click | ZL + R (target + shield) | BtnR_; BtnZL_ when not aiming |
| Mouse 4 (held) | aim, and ZL while held (`input.c:941`) | BtnZL_ while Mouse 4 is held |
| Left click | sword swing (a right-stick flick) | the right-stick glyph (found in Task 2) |
| Middle click | thrust (right-stick click) | the right-stick-click glyph (found in Task 2) |

All of these apply only with Mouse combat on, because `mouse_sword_step` zeroes the buttons otherwise. A key bound to the slot wins: for the stick tilt, any of `BIND_RS_UP..RIGHT` bound counts as bound.

## Review Focus

1. Device switch mid-game (pad → mouse → pad): every changed glyph must go back to the controller label. `labels_hash()` must include the icon id, or the backends never re-upload. Pinned in Task 4, step 1.
2. Mouse 4 press and release: the ZL glyph must flip RMB → M4 → RMB with no stutter. That is one generation bump per edge, never one per frame. Pinned in Task 3's test (aiming flag) and Task 4, step 4 (in game).
3. Mouse combat off, or a key bound to the slot: show the key or the controller label, never a mouse icon. Pinned in Task 3's test.
4. Long key names ("Shift", "Enter", "Space") inside a keycap at 48x48: the text must be readable. If it is not, the wide-keycap fallback rule applies. Pinned in Task 5, steps 1 and 4.
5. FFmpeg not on PATH: the icon test still checks the committed header and skips only the regeneration check, with a printed reason. Pinned in Task 1's test.

---

### Task 1: Icon masks with FFmpeg

**Files:**
- Create: `runtime/nvn/assets/prompt_icons/`, the source PNGs from Kenney Input Prompts, Default style, outline variants:
  - `mouse_left.png`, `mouse_right.png`, `mouse_middle.png` (the scroll-wheel one), `mouse.png` (no button highlighted);
  - `key_square.png` (a blank square keycap), `key_wide.png` (a blank wide keycap, about 2:1).
- Create: `tools/gen_prompt_icons.sh`
- Create: `runtime/nvn/assets/prompt_icons_data.h` (generated, committed)
- Create: `tools/test_prompt_icons.py`

**Interfaces:**
- Produces in `prompt_icons_data.h`: `kPromptIconLmb`, `kPromptIconRmb`, `kPromptIconMmb`, `kPromptIconM4`, `kPromptKeySquare`, `kPromptKeyWide`. Each is `static const unsigned char[65536]`: row-major 256x256 coverage, where 0 is transparent and 255 is solid.
- Produces: `tools/gen_prompt_icons.sh [out.h]`. The default output is the committed header.

- [ ] **Step 1: Write the failing test** `tools/test_prompt_icons.py`

For each of the six arrays, parse the hex literals and assert:
- the array has 65536 bytes and all four corner bytes are 0;
- the share of bytes > 127 is between 0.03 and 0.60.

Also assert:
- **keycaps are outlines:** the centre 64x64 block of `kPromptKeySquare` and of `kPromptKeyWide` is under 5% covered, so there is room for the text;
- **same mouse height:** the covered rows (first to last row with any byte > 127) of the four mouse icons differ by at most 4 px;
- **the pressed button differs:** `kPromptIconLmb`, `kPromptIconRmb`, `kPromptIconMmb` and `kPromptIconM4` are pairwise different.

If `ffmpeg` is on PATH, run `bash tools/gen_prompt_icons.sh <tmp>/out.h` and assert byte-identical output. If not, print `ffmpeg not found: regeneration check skipped`.

- [ ] **Step 2: Run it and check that it fails**

Run: `pwsh -NoProfile -File .agents/run_tests.ps1 prompt_icons`. Expected: FAIL (header missing).

- [ ] **Step 3: Write `tools/gen_prompt_icons.sh`**

Every icon goes through the same chain, so all share one scale. The 1.15 margin keeps the outline off the canvas edge. Mouse icons are padded to the square of their height, so the mouse body height is equal. Keycaps are padded to their width, so the wide key fills the width.

```sh
ffmpeg -v error -y -i "$src" \
  -vf "pad='max(iw,ih)*1.15':'max(iw,ih)*1.15':(ow-iw)/2:(oh-ih)/2:color=black@0,scale=256:256:flags=lanczos,alphaextract,format=gray" \
  -f rawvideo "$tmp/$name.raw"
```

M4 has no icon in the pack. It is built from `mouse.png` with FFmpeg: a bold "4" (`DejaVuSans-Bold.ttf`, about 40% of the mouse's height) is drawn on the left side of the body with `drawtext` before the chain above, so it shows in the alpha channel. Use `drawtext=...:fontcolor=white@1:borderw=0` on an `rgba` frame.

Header layout:
- `#pragma once`;
- one comment line: "Kenney Input Prompts (CC0); the M4 '4' in DejaVu Sans Bold";
- "Regenerate with: tools/gen_prompt_icons.sh";
- each `xxd -i -n <name>` output with `unsigned char` changed to `static const unsigned char` and the `_len` lines dropped.

The output carries no paths or timestamps, so it is deterministic.

- [ ] **Step 4: Generate, look, then test**

Run: `C:/msys64/usr/bin/bash.exe -lc 'export PATH=/ucrt64/bin:/usr/bin:$PATH; cd /i/Games/_skyrecomp-work/skyrecomp && bash tools/gen_prompt_icons.sh'`. Also write each mask as a PNG into `.scratch/kbm-prompt-icons/` (`ffmpeg -f rawvideo -pix_fmt gray -s 256x256 -i x.raw x.png`) and look at them, scaled to 48 px too.

Then run: `pwsh -NoProfile -File .agents/run_tests.ps1 prompt_icons`. Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add runtime/nvn/assets/prompt_icons runtime/nvn/assets/prompt_icons_data.h tools/gen_prompt_icons.sh tools/test_prompt_icons.py
git commit -m "Prompt icons: mouse buttons, Mouse 4 and keycap masks from Kenney's Input Prompts (CC0), made with FFmpeg"
```

---

### Task 2: Find the right-stick glyphs

Today `role_of` (`texpatch.c:85`) knows only BtnA_..BtnMinus_; the header says "Stick glyphs stay". The left-click and middle-click icons need the glyph names for the right stick (tilt) and the right-stick click, and those names are not known yet.

**Files:**
- Modify: `runtime/nvn/texpatch.c`: the `role_of` table and the role enum (line 41)

**Interfaces:**
- Produces: roles `R_RSTICK` (tilt / move) and `R_RSTICK_PUSH` (click), appended after `R_SKIN` in the enum so existing values do not move.

- [ ] **Step 1: List the names**

Add a temporary `LARECOMP_TEXPATCH_NAMES=1` log in the archive scan. It logs every texture name that starts with `Btn` or contains `Stick` and is not in the table. Run the game to the title screen (`--play`) and read the log. Remove the log before committing.

- [ ] **Step 2: Add the roles**

Add `{"<right-stick name>", R_RSTICK}` and `{"<right-stick push name>", R_RSTICK_PUSH}`, with a comment naming what each shows.

If the right-stick click has no glyph of its own, add only `R_RSTICK`, and note in the plan's checkbox that MMB has no glyph. The MMB icon is still generated for later use. If no right-stick glyph exists at all, stop and tell the owner: LMB and MMB then have nowhere to show in game.

- [ ] **Step 3: Build and check**

Run: `make build/rt/nvn/texpatch.o`. Expected: ok. With `LARECOMP_PROMPTS=xbox`, the new roles must not change anything yet: `restyled()` and `draw_label` ignore them until Task 4.

- [ ] **Step 4: Commit**

```bash
git add runtime/nvn/texpatch.c
git commit -m "Prompts: recognise the right-stick glyphs (shared texpatch)"
```

---

### Task 3: Which icon a prompt shows

**Files:**
- Create: `runtime/prompt_mouse.h`
- Create: `tools/test_prompt_mouse.c`, `tools/test_prompt_mouse.py` (copy the `test_kbm_preset.py` wrapper; the header includes no SDL)
- Modify: `runtime/input_bind.h`, `runtime/hle/bindings.c` (next to `bind_prompt_key`, ~127), `runtime/hle/input.c` (next to `input_kbm_last`)

**Interfaces:**
- Produces, in `runtime/prompt_mouse.h` (pure, no globals):
  - `enum { PROMPT_MOUSE_NONE, PROMPT_MOUSE_LMB, PROMPT_MOUSE_RMB, PROMPT_MOUSE_MMB, PROMPT_MOUSE_M4 };`
  - `enum { PROMPT_SLOT_RS_TILT = BIND_KEY_COUNT };` (the right-stick tilt, which has no single bind slot)
  - `static inline int prompt_mouse(int slot, bool kbm_last, bool mouse_combat, bool aiming, bool key_bound);` implementing the "Mouse → prompt map" table above.
- Produces: `bool input_mouse_aim(void);` in `input.c` / `input_bind.h`. It returns `mouse_btns.aim`, and the reason goes in a one-line comment: the ZL glyph follows it.
- Produces: `int bind_prompt_mouse(int slot);` in `bindings.c`. It equals `prompt_mouse(slot, input_kbm_last(), g_settings.mouse_combat, input_mouse_aim(), key_bound)`, where `key_bound` is `g_bind_key[slot] != 0` for a real slot, or any of `g_bind_key[BIND_RS_UP..BIND_RS_RIGHT]` for `PROMPT_SLOT_RS_TILT`.

- [ ] **Step 1: Write the failing test** `tools/test_prompt_mouse.c`

```c
assert(prompt_mouse(BIND_R,  true, true, false, false) == PROMPT_MOUSE_RMB);
assert(prompt_mouse(BIND_ZL, true, true, false, false) == PROMPT_MOUSE_RMB);
assert(prompt_mouse(BIND_ZL, true, true, true,  false) == PROMPT_MOUSE_M4);   // aiming: Mouse 4 holds ZL
assert(prompt_mouse(BIND_R,  true, true, true,  false) == PROMPT_MOUSE_RMB);
assert(prompt_mouse(PROMPT_SLOT_RS_TILT, true, true, false, false) == PROMPT_MOUSE_LMB);
assert(prompt_mouse(BIND_RSTICK, true, true, false, false) == PROMPT_MOUSE_MMB);
assert(prompt_mouse(BIND_ZL, false, true, false, false) == PROMPT_MOUSE_NONE);  // a pad was last
assert(prompt_mouse(BIND_ZL, true, false, false, false) == PROMPT_MOUSE_NONE);  // mouse combat off
assert(prompt_mouse(BIND_ZL, true, true, false, true)  == PROMPT_MOUSE_NONE);   // a key is bound: the key shows
assert(prompt_mouse(PROMPT_SLOT_RS_TILT, true, true, false, true) == PROMPT_MOUSE_NONE);
static const int none[] = {BIND_A, BIND_B, BIND_X, BIND_Y, BIND_LSTICK, BIND_L, BIND_ZR, BIND_PLUS, BIND_MINUS, BIND_UP};
for (unsigned i = 0; i < sizeof none / sizeof *none; i++)
    assert(prompt_mouse(none[i], true, true, false, false) == PROMPT_MOUSE_NONE);
```

- [ ] **Step 2: Run it and check that it fails**

Run: `pwsh -NoProfile -File .agents/run_tests.ps1 prompt_mouse`. Expected: FAIL (`prompt_mouse.h` not found).

- [ ] **Step 3: Write the header, `input_mouse_aim` and `bind_prompt_mouse`** as described in Interfaces.

- [ ] **Step 4: Test and build**

Run: `pwsh -NoProfile -File .agents/run_tests.ps1 prompt_mouse`, expect PASS. Then run `make build/rt/hle/bindings.o build/rt/hle/input.o` (MSYS2 PATH and ccache from AGENTS.md), expect no errors.

- [ ] **Step 5: Commit**

```bash
git add runtime/prompt_mouse.h runtime/input_bind.h runtime/hle/bindings.c runtime/hle/input.c tools/test_prompt_mouse.c tools/test_prompt_mouse.py
git commit -m "Prompts: which mouse button each glyph shows while the mouse is the last input"
```

---

### Task 4: Draw the mouse icons

**Files:**
- Modify: `runtime/nvn/texpatch.c`:
  - header comment (lines 17-18);
  - `key_text` / `labels_hash` / `restyled` (~300-317);
  - `draw_label` (~592) and its caller (~755);
  - the `texpatch_apply` early-out loop (~1129), which loops over `R_A..R_MINUS`.
- Modify: `Makefile`: `$(B)/rt/nvn/texpatch.o: runtime/nvn/assets/prompt_icons_data.h` (same pattern as `launcher.o: backdrop_data.h`, ~294)

**Interfaces:**
- Consumes: the masks (Task 1), `R_RSTICK` / `R_RSTICK_PUSH` (Task 2), and `bind_prompt_mouse` / `PROMPT_MOUSE_*` / `PROMPT_SLOT_RS_TILT` (Task 3).
- Produces: `static int mouse_icon(int role)`. It maps `R_A..R_MINUS` through `k_slot_of_role`, `R_RSTICK` to `PROMPT_SLOT_RS_TILT` and `R_RSTICK_PUSH` to `BIND_RSTICK`, then calls `bind_prompt_mouse`. Anything else gives `PROMPT_MOUSE_NONE`.

- [ ] **Step 1: Wire the state**

- `labels_hash()`: mix in `mouse_icon(r)` for every glyph role, including the two stick roles (Review Focus 1, 2).
- `restyled()`: true when `mouse_icon(role) != PROMPT_MOUSE_NONE`.
- The Nintendo-style early-out loop in `texpatch_apply`: also cover the two stick roles.
- The stick roles must never get Xbox / PS labels: for them, `draw_label` returns false unless an icon shows, which keeps the glyph unchanged.

- [ ] **Step 2: Draw**

`draw_label(int role, int style, const char *key, int icon, float *cv, bool *symbol)`: `key` first (unchanged), then `icon`. Set `cv[i] = mask[i] / 255.0f` from the matching `kPromptIcon*`, set `*symbol = true`, and return true. Add `_Static_assert(sizeof kPromptIconLmb == CV * CV, "prompt icon size")`. The caller passes `mouse_icon(role)`.

The existing symbol fit sizes the icon to `fminf(iw, ih) * 0.62f` of the button shape. Mouse icons are taller than wide, so they fit by height: use `0.80f` for icons, so the mouse is not tiny inside a round button. Write that in a one-line comment.

- [ ] **Step 3: Build and test**

Run: `make build/skywardrecomp.exe`, then `pwsh -NoProfile -File .agents/run_tests.ps1`. Expected: build ok, and all tests pass except the known `test_vulkan_overlap` (SKY-19).

- [ ] **Step 4: In game (the owner, or with the owner's OK)**

Launch from `build` with `C:\msys64\ucrt64\bin` on PATH, then apply the Keyboard + Mouse preset. On Skyloft, check:
- the Z-target / shield prompt shows right click;
- holding Mouse 4 flips the ZL prompt to M4, and releasing flips it back, with no hitch;
- a sword prompt shows left click;
- a thrust prompt, if the game shows one, shows middle click;
- touching the pad brings the controller labels back;
- with Mouse combat off, the controller labels show.

Put a screenshot of each in `.scratch/kbm-prompt-icons/`.

- [ ] **Step 5: Commit**

```bash
git add runtime/nvn/texpatch.c Makefile
git commit -m "Prompts: mouse buttons show as mouse icons (shared texpatch, Vulkan and Metal)"
```

---

### Task 5: Keys inside a keycap

**Files:**
- Modify: `runtime/nvn/texpatch.c`: `draw_label`, the key branch (~594), and the fit at ~785
- Modify: `README.md`: the Keyboard + mouse section and Credits

**Interfaces:**
- Consumes: `kPromptKeySquare`, `kPromptKeyWide` (Task 1).
- Produces: `static bool draw_keycap(float *cv, const char *key)`.

- [ ] **Step 1: Decide the cap from the name**

A key name of 1-3 characters ("E", "F", "Q", "M", "Tab", "Esc") uses the square cap. A longer name ("Shift", "Enter", "Space") uses the wide cap.

The text is drawn with the existing `draw_text` into a scratch canvas. It is then scaled into the cap's inner box, at 60% of the cap's inner height, and centred. Keep it within the inner width with a 10% side margin. Finally it is added to `cv` (`cv = fmaxf(cap, text)`).

Fallback (Review Focus 4): if the scaled text would be under 9 px tall at the glyph's size, draw the plain text with no cap, as today. The glyph's size is the shape's `iw` times the fit factor, which is known only in the caller. To do this, pass `iw` / `ih` into `draw_label`, or move the fit factor into it, whichever is the smaller change.

- [ ] **Step 2: Fit the cap**

A keycap label is a symbol (`*symbol = true`). Square caps use the icon factor `0.80f` from Task 4. Wide caps fit by width: `0.85f * iw`.

- [ ] **Step 3: Build and test**

Same commands as Task 4, step 3. Expected: the same results.

- [ ] **Step 4: In game**

With the KB+M preset, check:
- E (interact), F (item), Q (free camera) and R (item wheel) show inside square caps;
- Shift (sprint) and Space (jump) show inside wide caps, readable at normal distance at 1080p.

If a wide cap is unreadable, the 9 px fallback must have kicked in. Lower the threshold only if the owner agrees. Put screenshots in `.scratch/kbm-prompt-icons/`.

- [ ] **Step 5: Docs, then commit**

- README Keyboard + mouse, after the table: "While you play with keyboard and mouse, button prompts show your keys and mouse buttons."
- Credits: "- **[Kenney's Input Prompts](https://kenney.nl/assets/input-prompts)** by Kenney. CC0: the mouse and key icons in button prompts (`runtime/nvn/assets/prompt_icons/`)."

```bash
git add runtime/nvn/texpatch.c README.md
git commit -m "Prompts: keys show inside a keycap (shared texpatch, Vulkan and Metal)"
```
