# Henriko 4K texture pack: launcher section implementation plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A dedicated launcher section that manages Henriko Magnifico's Skyward Sword 4K texture pack (and any other Kenji-NX texture pack): the player downloads the pack themselves from henrikomagnifico.com, drops the zip or folder on the launcher, the launcher detects the payload, installs it, and gives clean switches - enable/disable, size cap, remove, open folder. The pack is never bundled, downloaded or committed.

**Architecture:** The pack is a Kenji-NX texture pack, not a romfs mod, so it flows through the two systems that already exist: `runtime/mods/mods_install.c` installs texture archives flat into `<data root>/textures/` (manifest, enable = move to `mods/off_<name>/`, remove), and `runtime/nvn/texpack_packs.c` + `runtime/nvn/vulkan/textures.c` replace game textures by XXH3-128 hash at load. The new page (`runtime/ui/textures.mm`) is a GUI over that data, plus one real renderer change: an upscaled pack must be uploaded at its own resolution - today a PNG is resampled down to the guest texture's size, so a "4K" pack would look exactly like the original.

**Tech Stack:** C in `runtime/mods`, `runtime/nvn`, C++17 ImGui in `runtime/ui/*.mm`, `zip_safe` for archives, Python static and integration tests (no game files, no GPU needed).

**Spec:** none written; the contract below is the spec. Reference: README "Texture packs (Vulkan, experimental)".

## What is true today (read from the code, 2026-12-02)

1. The loader works: `texpack_packs_init` scans `<data root>/textures/` recursively (depth 4, 4096 files), matching Kenji-NX names; `pack_select` in `runtime/nvn/vulkan/textures.c` finds them by exact name, then by hash. The loader is Vulkan-only; Metal has no pack support.
2. **An upscaled pack does not display upscaled.** `pack_use_png` calls `recreate_image_rgba8`, which allocates at `b->width/b->height` - the *guest* texture's dimensions (SS is ASTC, so PNG-as-RGBA8 is the only replacement path). The 4K PNG is sampled down to e.g. 128x128. A DDS must match the guest's exact dimensions (`p->w == t->layout.width`). Henriko's pack therefore installs but changes nothing visually.
3. **The install is refused for this pack.** `mods_install.c` collects Kenji-named files into `m.files[16384]` (semicolon list in the manifest) and stops with "this texture pack has too many files". Henriko 1.1.0c = 568 PNGs x ~57 bytes/name = ~32 KB. (Measured from the owner's copy.)
4. Reinstalling the same pack refuses on the first duplicate basename ("a texture with that name is already installed") - there is no update/replace.
5. Install is zip-only (`mods_manager_install_local`); the pickers exist (`SDL_ShowOpenFileDialog`, `SDL_ShowOpenFolderDialog` in `choose_data_folder`).
6. The pack the player downloads is a **Ryujinx portable bundle**: `portable/mods/contents/01002da013484000/textures/*.png` (the payload, 568 files, 1.7 GB) beside `Ryujinx.exe`, ~20 DLLs and ReShade presets. `collect_textures` already walks arbitrarily deep and keeps only Kenji-named files, so the payload is found and the emulator junk ignored.
7. Texture-pack mods and romfs mods share the Mods page; texture packs have no surface of their own and no on/off switch for the replacement itself.

## The contract (decisions, all required)

- **Manual download only.** The launcher never downloads or bundles the pack. One link row opens https://www.henrikomagnifico.com/zelda-skyward-sword-4k and one description line says to download it there first. Nothing from the player's copy is ever committed (no Nintendo files; the pack's own `LICENSE.txt` governs the player's copy).
- **Install = drop what you downloaded.** "Install from zip..." (file picker, `.zip`) and "Install from folder..." (folder picker) both feed the existing staging path; detection is the existing Kenji-name walk. The folder picker skips the unzip (the picked folder *is* the staging; the installer only reads it). This plan installs the texture files; the same drop also stages the bundle's presets and shaders once `2026-12-02-post-processing-reshade-presets.md` lands.
- **Packs keep the mods data model.** Flat files in `<data root>/textures/`, manifest in `mods/manifests/`, enable/disable by moving files to `mods/off_<name>/`, remove deletes the files. The file list moves to the `mods/manifests/<name>.files` sidecar so 568 files (and more) fit.
- **Update beats refuse.** Installing a pack whose files are already there replaces those files and removes the pack's orphans (files owned by *another* mod are never touched), keeping the one-mod entry.
- **Upscaled packs display at their own size.** PNG: RGBA8 image allocated at the pack's dimensions, mips from the pack (per-mip files, else resampled from level 0). DDS: accepted when the pack's dimensions are an exact power-of-two ratio (1, 2, 4, 8, 16, 32) of the guest's, uploaded block for block at the pack size. Mip count = the pack's own chain. Replacement stays off for depth textures.
- **A size cap saves GPUs.** One choice row - Full / 2048 / 1024 - clamps each *PNG* pack image's level-0 dimensions at upload (the existing `texpack_packs_png_sample` minification; nearest-neighbour aliasing at the cap is accepted). DDS packs cannot be minified block-wise and keep their size. Default: Full.
- **One global switch.** `texpack` (default on): when off, no replacement is attempted (the gate sits in the renderer's pack lookup - `texpack_packs.c` stays standalone-testable). `LARECOMP_TEXPACK=0/1` overrides, like `LARECOMP_NO_MODS`. Enable/disable and the switch take effect at the next launch (the scan is once per process) - one restart note, never per-row.
- **One page, launcher only.** "Textures" (`legacy_id` 14, launcher branch beside Build/Support), built from `option_rows` rows. Texture-pack mods leave the Mods page (it keeps romfs mods). macOS shows the same page with the Vulkan-only note; the rows still work (files install; nothing renders).
- **Player-facing text:** short, sentence case, English, no new fonts or icons beyond one rail glyph drawn from primitives.

## Global constraints

- No game files, no pack files, no generated art in any commit. Tests build synthetic fixtures (tiny PNGs and Kenji-shaped names) - never the owner's 1.7 GB copy.
- Both backends: this is a Vulkan-only *feature*; do not fork the UI for Metal. The Metal path must keep compiling untouched (`renderer.m` never sees pack state).
- UI gates: `python tools/test_ui_palette.py` (palette tokens only) and `python tools/test_menu_rows.py` (labels <= 28 chars, unique) stay green.
- Nobody launches the game. Verification is the build, the Python tests, and the owner's manual QA round at the end.
- Build: `export PATH="/c/msys64/ucrt64/bin:/c/msys64/usr/bin:$PATH"` then `make build/skywardrecomp.exe` (quick check: single objects). Python tests run from the same shell (they compile C).
- Work on `development`; one task = one commit; stage explicit paths, never `git add -A`; never `git push` this repo.

## File map

| File | Role |
|---|---|
| `runtime/nvn/texpack_packs.c`, `.h` | pack scan (unchanged shape); new: `texpack_packs_plan_dimensions` (guest -> upload dims + mips, cap applied), `texpack_packs_png_dims` (IHDR only, no decode) |
| `runtime/nvn/vulkan/textures.c` | `pack_use_png`, `pack_select`, `recreate_image_rgba8`, the mip upload loop: allocate and upload at pack dims |
| `runtime/nvn/vulkan/vk.h` | `TexBackend`: `pack_w/h/levels` (0 = guest size, no pack) |
| `runtime/mods/mods_install.c`, `.h` | file list in the `.files` sidecar (any count); replace/update; `mods_install_from_folder` staging reuse |
| `runtime/mods/mods_manager.c`, `.h` | `mods_manager_install_local_folder(dir)`; the installed list gains `files_n` and `bytes` for texture mods |
| `runtime/settings.c`, `.h` | `texpack` (bool) and `texpack_max` (0/1024/2048) keys + defaults + `LARECOMP_TEXPACK` |
| `runtime/ui/textures.mm` (new) | the Textures page: status, install actions, per-pack rows, the switch, the cap, the link |
| `runtime/ui/menu.mm` | register the page (`add_page`, launcher branch, id 14); Mods page filters to romfs mods |
| `runtime/ui/shell.h`, `shell.mm` | `SHELL_ICON_TEX` (2x2 picture grid, outline) |
| `tools/test_texpack_packs.c`, `.py` | extend the existing harness (name builder + DDS/PNG readers) with the dimension/mip/cap plan and a PNG IHDR reader; the Python runner drives it |
| `tools/test_mods_install.c`, `.py` | 568-file fixture, sidecar, update/replace, folder staging, toggle/remove all files, conflicts |
| `tools/test_menu_rows.py` | add `runtime/ui/textures.mm` to `FILES` |
| `.github/workflows/ci.yml` | run `tools/test_texpack_packs.py` beside the mods step |
| `README.md`, `docs/architecture.md` | the pack section rewritten around the page (manual download, Vulkan, cap) |

---

### Task 1: The pack-math harness (it must fail)

**Objective:** A game-free test that fails today for the reasons above and passes when the plan is done.

**Files:** Modify `tools/test_texpack_packs.c` (the harness already exists and is wired into `make test_texpack`), create `tools/test_texpack_packs.py`; modify `.github/workflows/ci.yml`.

- [ ] **Step 1:** The runner compiles the C harness against `runtime/nvn/texpack_packs.c` (pattern: `tools/test_mods_install.py`) and drives subcommands. Fixtures are synthetic folders under a temp root; PNGs are 1x1 and 4x4 files emitted by the Python runner (zlib + struct, no PIL).
- [ ] **Step 2: Plan dimensions.** Assert `texpack_packs_plan_dimensions(guest_w, guest_h, guest_levels, pack_w, pack_h, pack_levels, cap, out)`: pack 512x512 over guest 128x128 -> upload 512x512, 10 mips; cap 2048 with pack 4096x4096 -> 2048x2048 and mips recomputed; per-mip pack files keep the pack's chain; DDS multiple check (512/128 = 4 ok, 384/128 refused); cap never *upscales* a pack smaller than the guest.
- [ ] **Step 3: PNG dims.** `texpack_packs_png_dims` reads IHDR without decoding (wrong magic -> false).
- [ ] **Step 4:** Run it; expected: it fails to compile/link (`texpack_packs_plan_dimensions`, `texpack_packs_png_dims` do not exist). Hold the commit until Task 3 provides them.
- [ ] **Step 5:** Add the CI step beside the mods-install step (validate the YAML with `python -c "import yaml; yaml.safe_load(open('.github/workflows/ci.yml'))"`).

### Task 2: The data layer fits a real pack

**Objective:** A 568-file pack installs, updates, toggles and removes through the existing mapper; a folder installs like a zip.

**Files:** Modify `runtime/mods/mods_install.c`, `runtime/mods/mods_install.h`, `runtime/mods/mods_manager.c`, `runtime/mods/mods_manager.h`, `tools/test_mods_install.c`, `tools/test_mods_install.py`.

- [ ] **Step 1:** Move the texture file list out of `m.files[16384]` into the `mods/manifests/<name>.files` sidecar (one basename per line, same file romfs mods already use). The manifest keeps `type`, `title`, `enabled`; `load_sidecar` (or its `files=` fallback for old manifests) is the single reader for `move_textures`, `mods_install_remove`, `mods_conflicts` and the Mods file tree. No fixed file-count ceiling beyond the existing `MAX_TEXTURES 4096` / `MAX_PACKS`.
- [ ] **Step 2:** Replace on reinstall: when every listed basename already exists, `mods_install_from_staging(..., int replace, ...)` overwrites the pack's own files, deletes orphans of the same mod (files in the old list not in the new one, and not owned by another mod), and rewrites the manifest. Duplicate basenames owned by *another* mod still refuse with the existing message.
- [ ] **Step 3:** `mods_manager_install_local_folder(const char *dir)`: the folder is staged read-only (no unzip); same job slot, progress and cancel as `mods_manager_install_local`. `zip_safe` stays zip-only; the folder path is the 7z/rar escape hatch (the file dialog's 7z/rar entries keep refusing with a plain reason).
- [ ] **Step 4:** `mods_installed_load` fills `files_n` and `bytes` for texture mods (one `stat` walk, cached in the snapshot; `mods_manager` copies them into `ModsUiItem`).
- [ ] **Step 5:** Fixtures in `tools/test_mods_install.c`: a `portable/mods/contents/01002da013484000/textures/` tree with 600 Kenji-named files (~34 KB of names, over the old cap), a second install of 598 files (2 removed) updating in place, a folder install, toggle -> every file under `mods/off_<name>/`, remove -> zero leftovers, conflicts across two overlapping packs.
- [ ] **Step 6:** `python tools/test_mods_install.py` green; `make build/rt/mods/mods_install.o build/rt/mods/mods_manager.o`.

### Task 3: Upscaled packs display at their size (Vulkan)

**Objective:** The renderer uploads a pack image at the pack's dimensions, not the guest's; the cap clamps it.

**Files:** Modify `runtime/nvn/texpack_packs.c`, `runtime/nvn/texpack_packs.h`, `runtime/nvn/vulkan/textures.c`, `runtime/nvn/vulkan/vk.h`.

- [ ] **Step 1:** Add `texpack_packs_plan_dimensions` and `texpack_packs_png_dims` to `texpack_packs.c` (pure math, no Vulkan) exactly as Task 1 specified; `texpack_packs_png_sample` is the minifier.
- [ ] **Step 2:** `TexBackend` gains `pack_w/h/levels` (0 = no pack). `pack_use_png`: plan the dims (pack PNG vs cap), `recreate_image_rgba8` allocates at the planned dims and mips, level 0 and per-mip files upload at the planned size; a pack smaller than the guest uploads at the guest size (never downscale the game).
- [ ] **Step 3:** `pack_select`'s DDS check becomes the plan function's power-of-two rule; block upload and mip slicing run at the pack size (`texpack_packs_dds_level` unchanged).
- [ ] **Step 4:** Depth textures and render-target formats keep refusing replacement (existing checks stay).
- [ ] **Step 5:** `python tools/test_texpack_packs.py` green (Task 1's harness). `make build/rt/nvn/texpack_packs.o build/rt/nvn/vulkan/textures.o`.
- [ ] **Step 6:** Risk named for review: anything that assumed `b->width == guest width` (views, blits, dump) - grep `b->width` in `runtime/nvn/vulkan/` and state each site in the commit message.

### Task 4: The switch and the cap in settings

**Objective:** `texpack` and `texpack_max` persist, load and save like every other setting, with the env override.

**Files:** Modify `runtime/settings.c`, `runtime/settings.h`, `runtime/nvn/texpack_packs.c`.

- [ ] **Step 1:** Settings struct: `bool texpack` (default true), `int texpack_max` (0 = full; 1024/2048 choices). Parse beside the other bools (`settings.c:245` area), save beside `vsync` (`:502` area); new values keep old INIs valid.
- [ ] **Step 2:** `LARECOMP_TEXPACK=0/1` and `LARECOMP_TEXPACK_MAX=<n>` override at read time (pattern: `LARECOMP_NO_MODS` in `fs.c`). The switch is a gate in `runtime/nvn/vulkan/textures.c` (the caller), not inside `texpack_packs.c`: that file is compiled standalone by `tools/test_texpack_packs.py`, so `texpack_packs_enabled()` keeps meaning "files found". The cap is read by `pack_use_png`'s planning call.
- [ ] **Step 3:** `python tools/test_settings.py` and `tools/test_settings_keys.py` green (add the keys if those tests enumerate them); build the objects.

### Task 5: The Textures page

**Objective:** One launcher page, registry entry, icon, all rows inside the focus manager.

**Files:** Create `runtime/ui/textures.mm`; modify `runtime/ui/menu.mm`, `runtime/ui/shell.h`, `runtime/ui/shell.mm`, `tools/test_menu_rows.py`.

- [ ] **Step 1:** `textures_draw(float scale)` with `opt_begin("##textures", scale)` / `opt_end()`: a status section (installed packs, or "No texture pack installed"), one section per installed texture mod - a `opt_toggle` enable row, an `opt_action` "Open folder", an `opt_action` "Remove" (one confirm dialog) - a "Replacement" section with the global `opt_toggle` and the cap `opt_choice`, an `opt_action` "Get the 4K pack" opening the Henriko URL (export the URL helper from `support.mm`, never copy the string), and one restart note at the top when anything changed.
- [ ] **Step 2:** Toolbar above `opt_begin` (outside focus, like the Mods page): "Install from zip...", "Install from folder..." wired to the two pickers; running jobs render with the Mods page's job-line pattern (title, progress bar, one Cancel).
- [ ] **Step 3:** Register in `menu.mm`'s launcher branch: `add_page(surface, "textures", "Textures", SHELL_ICON_TEX, textures_draw, 0, 14)` (grep `add_page(.*14)` first; a collision makes `LARECOMP_LAUNCHER_SHOT` select the wrong page). Declare it inside the `extern "C"` block.
- [ ] **Step 4:** `SHELL_ICON_TEX` in `shell.h` and `draw_icon` (outline 2x2 grid in the 24 px box, stroke `max(1.4f, r * 0.16f)`).
- [ ] **Step 5:** The Mods page filters its installed list to romfs mods (texture mods live here); the in-game Mods tab keeps romfs mods only.
- [ ] **Step 6:** Add `runtime/ui/textures.mm` to `tools/test_menu_rows.py` `FILES`; `python tools/test_menu_rows.py` and `python tools/test_ui_palette.py` green; `make build/rt/ui/textures.o build/rt/ui/menu.o build/rt/ui/shell.o`.

### Task 6: Install wiring and status

**Objective:** Dropping the owner's actual download works end to end from the page.

**Files:** Modify `runtime/ui/textures.mm`, `runtime/ui/launcher.mm` (only if a shared helper moves), `runtime/mods/mods_manager.c`.

- [ ] **Step 1:** Zip path: picker -> `mods_manager_install_local(path)` (existing); folder path: picker -> `mods_manager_install_local_folder(dir)` (Task 2). Both run as manager jobs; the page shows the same job lines as the Mods page.
- [ ] **Step 2:** Title: derived from what was dropped - the zip's base name or the folder's name, slugged (`safe_name`); "Zelda Skyward Sword 4K 1.1.0c (Switch) (4K)" becomes "Zelda Skyward Sword 4K 1.1.0c". No version parsing beyond the name the player sees.
- [ ] **Step 3:** Status line per pack: `N textures, X.X GB on disk, ~Y GB VRAM` - `files_n`/`bytes` from Task 2, VRAM estimated from `texpack_packs_png_dims` over the pack's files (sum w*h*4; label it "approx").
- [ ] **Step 4:** Detection feedback: when a drop yields no Kenji files, the job fails with "no textures found in that download" (plain reason, staging cleaned).
- [ ] **Step 5:** Build the exe; both menu tests green.

### Task 7: Docs, CI, and the owner's QA round

**Objective:** The docs tell the player the real route; CI covers everything; the owner checks it in the game.

**Files:** Modify `README.md`, `docs/architecture.md`, `.github/workflows/ci.yml`.

- [ ] **Step 1:** README's texture-pack section: the launcher route first (download at the link, drop the zip or folder, restart), the cap, "Vulkan only", the manual filename route kept as the power-user note. Update the feature table row.
- [ ] **Step 2:** `docs/architecture.md`: the textures page, the sidecar, and the pack-dims rule in one short paragraph each.
- [ ] **Step 3:** CI runs `tools/test_texpack_packs.py` (and the extended `tools/test_mods_install.py` already runs); YAML validated.
- [ ] **Step 4:** Close-out: `make build/skywardrecomp.exe`, then the full Python set (`test_texpack_packs`, `test_mods_install`, `test_settings`, `test_settings_keys`, `test_menu_rows`, `test_ui_palette`), `git status` clean, `gh run list` green.
- [ ] **Step 5: Owner QA (nobody else runs the game).** With the owner's own copy of "Zelda Skyward Sword 4K 1.1.0c (Switch) (4K)": install from the folder, restart, and check: the log line `[texpack] 568 pack file(s) in ...`, the first `[texpack] replaced ...` lines, a scene the owner knows (e.g. Skyloft plaza) visibly sharper at 2x+ internal resolution, VRAM in the driver panel sane, then the cap at 2048 (restart) and the switch off (restart) both taking effect. A texture that never replaced is logged once and the game texture is kept - that is the documented miss, not a bug to hide.

## Not in this plan

- ReShade presets (Ultra/Vibrant/no-motion-blur `.ini`): a separate plan, `2026-12-02-post-processing-reshade-presets.md` - the runtime compiles the player's own `.fx` presets (Longshot's model) and the same drop stages them. This plan does not read them.
- Any download automation, catalog entry or bundling of the pack (the owner's rule: manual download only).
- 7z/rar extraction (`zip_safe` stays zip-only; the folder route covers them).
- Metal pack support (stays Vulkan-only; the page says so).
- An in-game Textures tab (launcher only, per the owner's ask).
- Per-file enable/disable inside a pack (the player edits the folder; "Open folder" is the route).
- Re-encoding packs to DDS or downscaling on install (a later task if the cap's nearest-neighbour look disappoints in QA).
