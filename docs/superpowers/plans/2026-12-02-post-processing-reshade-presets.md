# ReShade post-processing: Henriko presets in the launcher

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The launcher runs the player's own ReShade presets on the game image: the Henriko bundle's `HenrikoMagnifico_Ultra_v8.ini`, `Vibrant` and their `NO_MOTION_BLUR` copies (plus any preset the player imports), each selectable with one switch. Nothing is injected, downloaded or bundled: the runtime compiles the `.fx` shaders the player already has and applies the preset in its own Vulkan pass - the model Longshot proved, credited.

**Architecture:** Port Longshot's native ReShade-FX runtime (`I:/Games/Longshot/gpu/vk/reshade/`, ~1,800 lines, GPL-3.0, owner's copyright) into `runtime/nvn/vulkan/reshade/`, over the unmodified upstream ReShade FX compiler (`third_party/reshade_fx`, BSD-3-Clause, 616 KB, pinned commit `7bf9de8b`). One call in the present path runs the selected preset on the game picture before `vk_present_draw`; the launcher page picks the preset and enables it. The player's files live in `<data root>/reshade/{presets,shaders,textures}`; the Henriko drop that installs the texture pack also stages them.

**Tech Stack:** C++17 (the ported runtime and the FX compiler), C for the present-path call site, ImGui for the page, Python + a C++ harness for the game-free FX compile check.

**Spec:** none written; the contract below is the spec. Reference: [Longshot's ReShade presets doc](I:/Games/Longshot/docs/user/reshade-presets.md) (the behaviour to match).

## What is true today (verified 2026-12-02)

1. SkywardRecomp has no post-processing: the present path (`backend_present_now`, `runtime/nvn/vulkan/device.c:1113`) draws the game image into the window image (`vk_present_draw`) and then ImGui. Nothing reads a preset.
2. Longshot has the whole subsystem, as *its own* implementation - it does not inject ReShade: `gpu/vk/reshade/fx_compile.cpp` (129), `fx_files` (92), `fx_pipeline_cache` (69), `fx_preset` (130), `fx_runtime` (897), `fx_texture` (46), plus `fx_builtin.h`/`fx_clarity.h` presets and a menu (`gpu/vk/menu/reshade.cpp`, 241). Its public API is small: `enabled`, `depth_requested`, `select(int)`, `select_user(name)`, `user_presets()`, `status()`, `tick()`, `record(cmd, picture, level, native_hdr)`, plus preview/compare calls.
3. The compiler is vendored unmodified from crosire/reshade under BSD-3-Clause (`third_party/reshade_fx/`, 18 files); Longshot supplies only the include resolver. Longshot's own runtime and built-in shaders are GPL-3.0-or-later.
4. The Henriko bundle ships 4 presets, 51 top-level `.fx` shaders in `reshade-shaders/Shaders` (with `CShade/`, `FXShaders/`, motion-blur and motion-estimation subfolders) and LUT textures in `reshade-shaders/Textures`. **Measured: `HenrikoMagnifico_Ultra_v8.ini` and `..._Ultra_NO_MOTION_BLUR_v8.ini` are byte-identical**; `Vibrant` differs from `Ultra` in four uniforms only. The page must show what the files actually are, not promise four different looks.
5. The Ultra preset runs ten techniques, including `Glamarye_Fast_Effects_with_Fake_GI`, `DRME@MotionEstimation.fx`, `LinearMotionBlur@LinearMotionBlur.fx`, `prod80_02_Bloom` and `qUINT_lightroom` - multi-pass, depth-dependent and history-dependent shaders. Per-shader compile failures are expected for some of them; the runtime reports them in plain words (Longshot's rule: an import failure leaves the current look).
6. Texture-pack support (the companion plan, `2026-12-02-4k-texture-pack-gui.md`) already stages the player's downloaded tree and walks it; the same staging is where presets and shaders are found.

## The contract

- **Player-supplied, never shipped.** No ReShade binary, preset, shader or texture is committed or downloaded. The launcher reads what the player dropped.
- **Vulkan only.** Metal has no path; the page shows one note (same rule as texture packs). Nothing in `renderer.m` changes.
- **Off by default.** Post-processing costs GPU time and VRAM; `enabled` starts false, the chosen preset is remembered.
- **Live, at the scene size.** Selecting a preset compiles and applies while the game runs (Longshot's model), no restart; the status line reports the compile result and the first failing technique in plain words.
- **The UI stays clean.** Presets apply to the game picture (after the upscaler/sharpen, before the menu overlay), so ImGui and the OSD are never graded.
- **Licensing.** `third_party/reshade_fx` stays byte-identical to the upstream subset, `LICENSE.md` and `PROVENANCE.md` next to it, a row in `THIRD_PARTY_NOTICES.md`. Ported Longshot files keep a header crediting "Longshot's <file>" and the AGENTS exception (owner's copyright, GPL-3.0 there -> MIT here).
- **Text:** short labels (<= 28 chars), sentence case, English.

## Global constraints

- No game files, no pack files, no shader files in commits (the 51 `.fx` files are the player's copy; tests use tiny synthetic `.fx` sources).
- Build: `export PATH="/c/msys64/ucrt64/bin:/c/msys64/usr/bin:$PATH"`; the ported files compile as C++17 with the existing Makefile (globs `runtime/nvn/vulkan/*.cpp`? verify and add the subdirectory to the source list).
- Nobody launches the game; the owner does the visual QA.
- Work on `development`; one task = one commit; explicit paths only; never `git push`.

## File map

| File | Role |
|---|---|
| `third_party/reshade_fx/` (new) | upstream FX parser/preprocessor/SPIR-V generator, BSD-3, `LICENSE.md`, `PROVENANCE.md`, `tree-sha256` |
| `Makefile` | `BACKEND_SRC` globs only `runtime/nvn/vulkan/*.c|*.cpp` (no recursion): add `reshade/` and a `third_party/` object rule |
| `runtime/nvn/vulkan/reshade/fx_files.*`, `fx_compile.*`, `fx_preset.*`, `fx_pipeline_cache.*`, `fx_texture.*`, `fx_runtime.*` (new) | the ported runtime (namespaces `rt::reshade`), one credit header each |
| `runtime/nvn/vulkan/device.c` | the one call: `rt::reshade::record(cmd, picture, level, false)` in `backend_present_now`, after `output_scale` + `vk_present_draw` inputs are computed, before `vk_present_draw`; the frame's camera depth handed in |
| `runtime/nvn/vulkan/exec.c` | `depth_requested` handshake: expose the frame's camera depth (the image the AO path reads) for the pass |
| `runtime/ui/visuals.mm` (new) | the page: enable, preset row, rescan, open folders, status |
| `runtime/ui/menu.mm` | register the page (launcher branch, id 15) |
| `runtime/ui/shell.h`, `shell.mm` | `SHELL_ICON_FX` (a small "magic" glyph, outline) |
| `runtime/reshade_import.c/.h` (new) | scan `<data>/reshade/{presets,shaders,textures}`, list presets, stage a dropped bundle's `reshade-shaders/` + `*.ini` |
| `runtime/ui/textures.mm` | the drop's post-install step calls `reshade_import_stage` (companion plan) |
| `tools/test_reshade_fx.py` (new), `tools/check_fx.py` (new, ported) | game-free FX compile check over synthetic shaders |
| `tools/test_menu_rows.py`, `.github/workflows/ci.yml` | page label check; CI step |
| `README.md`, `THIRD_PARTY_NOTICES.md`, `docs/architecture.md` | the route, the licences, the subsystem |

---

### Task 1: Vendor the compiler, unchanged

**Objective:** `third_party/reshade_fx` builds into the app; licences and provenance recorded.

**Files:** Create `third_party/reshade_fx/**` (copy of `I:/Games/Longshot/third_party/reshade_fx`), modify `Makefile`, `THIRD_PARTY_NOTICES.md`.

- [ ] **Step 1:** Copy the directory as-is (18 files, sources under `source/`), keeping `LICENSE.md` and `PROVENANCE.md`; verify the copy's tree hash against `PROVENANCE.md`'s `tree-sha256`.
- [ ] **Step 2:** `BACKEND_SRC` is `$(wildcard runtime/nvn/vulkan/*.c) $(wildcard runtime/nvn/vulkan/*.cpp)` (`Makefile:116/133`) and does not recurse: add `BACKEND_SRC += $(wildcard runtime/nvn/vulkan/reshade/*.cpp) $(wildcard third_party/reshade_fx/source/*.cpp)`, a pattern rule for the vendored tree (`$(B)/third_party/%.o: third_party/%.cpp`), and both directories to the header dependency variable the Vulkan objects use. No other flags beyond the project's C++17; `-w` only if the vendored code warns (state it in the commit).
- [ ] **Step 3:** `THIRD_PARTY_NOTICES.md`: ReShade FX, Patrick Mours, BSD-3-Clause, upstream commit `7bf9de8b`.
- [ ] **Step 4:** Build `make build/skywardrecomp.exe` (or the new objects) - the compiler links unused.

### Task 2: Port the runtime, in three parts

**Objective:** `rt::reshade` with Longshot's behaviour: presets parse, shaders compile to SPIR-V, passes record into a command buffer. The port is split because the source couples to Longshot's renderer types; each part compiles on its own with no behaviour wired yet.

**Files:** Create `runtime/nvn/vulkan/reshade/*` (from `I:/Games/Longshot/gpu/vk/reshade/`); modify the Vulkan source list in `Makefile` (`BACKEND_SRC` does not recurse: add `runtime/nvn/vulkan/reshade/*.cpp` to both platform branches).

Every ported file opens with the credit line: `// Longshot's <file> (GPL-3.0), used here under MIT per the owner's 2026-11-25 exception.` Namespace `rt::reshade`. The project builds C++17 (`Makefile:222`), the source uses C++20 `std::span`: replace it with `const std::vector<std::filesystem::path>&`.

- [ ] **Task 2a: files, compiler, preset (no Vulkan types).** Port `fx_files`, `fx_compile`, `fx_preset`. `compile_fx`, `parse_preset`, `load_preset`, `preset_definitions` keep their shapes. Build the objects - this part links nothing from the renderer.
- [ ] **Task 2b: GPU resources.** Port `fx_texture` and `fx_pipeline_cache`, replacing Longshot's `Texture`/`vk_internal.h` types with ours (`TexBackend`, `vk.h`, the upload command buffer). Build the objects.
- [ ] **Task 2c: the effect runtime.** Port `fx_runtime` (897 lines: passes, uniforms, textures, depth, status), keeping `record(cmd, picture, level, native_hdr)` meaning "grade `picture` at mip `level` in place". `tick()`/`status()` are called from the render thread only; no UI call waits on a compile. Drop `fx_builtin.h`/`fx_clarity.h` - the only built-in preset is Off. Build the objects and the exe; `python tools/test_reshade_fx.py` (Task 6) stays red on purpose.

### Task 3: The present hook

**Objective:** A selected preset visibly grades the game image, never the UI.

**Files:** Modify `runtime/nvn/vulkan/device.c`, `runtime/nvn/vulkan/exec.c`.

- [ ] **Step 1:** In `backend_present_now`, after `output_scale`/widescreen crop and before `vk_present_draw`: if `rt::reshade::enabled`, `record(vk_cmd(), b, 0, false)` into a scratch target at the output size, then present that target with the existing crop/pv values. Disabled: zero work, no allocation.
- [ ] **Step 2:** Depth: when `rt::reshade::depth_requested`, hand the pass the frame's camera depth (exec.c's `pass_depth_tb` image path at the camera size); pre-upscale size is correct - Longshot does the same (`vk_temporal.cpp:241`).
- [ ] **Step 3:** Profiling: wrap the pass in `pp_mark` stages so `LARECOMP_VK_PROF` counts it; the fps line is unchanged.
- [ ] **Step 4:** Build; run the app to the launcher only (not the game) - the hook compiles.

### Task 4: Import and staging

**Objective:** The player's presets, shaders and textures are found and listed; the Henriko drop stages them.

**Files:** Create `runtime/reshade_import.c/.h`; modify `runtime/ui/textures.mm`, `Makefile`.

- [ ] **Step 1:** Layout `<data>/reshade/presets/*.ini`, `reshade/shaders/**/*.fx|fxh`, `reshade/textures/**/*.png`; create the folders on first scan.
- [ ] **Step 2:** `reshade_import_scan()` -> preset names (file stems, sorted) + which shaders/textures exist; `reshade_import_stage(src_root)` copies a dropped bundle's `reshade-shaders/` (Shaders -> shaders, Textures -> textures) and every root `*.ini` whose first line contains `Techniques=` into the layout. Cap: 4096 files, 1 GiB - a bundle with more is refused with a plain reason.
- [ ] **Step 3:** The Textures page's install job calls `reshade_import_stage` after the texture copy, in the same job/status line; a bundle without presets installs textures only (not an error).
- [ ] **Step 4:** `python tools/test_mods_install.py` stays green (staging is additive); a new fixture in `tools/test_reshade_fx.py` covers stage+scan on synthetic files.

### Task 5: The Visuals page

**Objective:** One launcher page with the switches, inside the focus manager.

**Files:** Create `runtime/ui/visuals.mm`; modify `runtime/ui/menu.mm`, `runtime/ui/shell.h`, `runtime/ui/shell.mm`, `tools/test_menu_rows.py`.

- [ ] **Step 1:** `visuals_draw(float scale)`: `opt_toggle("Post-processing", ...)`; `opt_choice` preset row (Off + `reshade_import_scan` names); `opt_action("Rescan presets", ...)`; `opt_action` "Open presets folder" / "Open shaders folder"; a status line from `rt::reshade::status()` (compile result or the first failing technique), `opt_end()`.
- [ ] **Step 2:** The Henriko names show as the files name them; no invented labels. On macOS one note row: "Vulkan only".
- [ ] **Step 3:** Register: `add_page(surface, "visuals", "Visuals", SHELL_ICON_FX, visuals_draw, 0, 15)` in the launcher branch; `SHELL_ICON_FX` in `shell.h`/`draw_icon`.
- [ ] **Step 4:** Add `runtime/ui/visuals.mm` to `test_menu_rows.py`; `python tools/test_menu_rows.py` and `python tools/test_ui_palette.py` green; build the objects.

### Task 6: Game-free test

**Objective:** The compiler path is proven without a GPU or the game.

**Files:** Create `tools/test_reshade_fx.py`, `tools/check_fx.py` (ported from `I:/Games/Longshot/scripts/reshade/check_fx.py` + `tests/test_reshade_fx.py`); modify `.github/workflows/ci.yml`.

- [ ] **Step 1:** The check compiles synthetic `.fx` sources through `third_party/reshade_fx` (needs SPIR-V headers: the Vulkan SDK's `spirv/unified1`, installed in CI like the rest of Vulkan).
- [ ] **Step 2:** Cases: a one-pass grade compiles; a two-pass technique with a half-size intermediate compiles; a missing include is reported with the file name; a preset INI with a missing `Techniques` entry lists it by name; the staging cap refuses an oversized tree.
- [ ] **Step 3:** CI step beside the other Python checks; YAML validated.

### Task 7: Docs and the owner's QA

**Files:** Modify `README.md`, `THIRD_PARTY_NOTICES.md`, `docs/architecture.md`.

- [ ] **Step 1:** README: one paragraph under the texture-pack section - the presets come in the same download, the launcher's Visuals page picks one, Vulkan only, off by default.
- [ ] **Step 2:** `docs/architecture.md`: the reshade subsystem, the present hook, the import layout, one short paragraph each.
- [ ] **Step 3: Owner QA (nobody else runs the game).** Install the Henriko bundle, open Visuals, pick `HenrikoMagnifico_Ultra_v8.ini`; expected: a `[reshade]` status line naming compiled techniques, and any failures named; the scene visibly graded; the menu and OSD ungraded; `Vibrant` differs (stronger saturation); turning it off restores the image; GPU cost visible in the fps line. Note for QA: `Ultra` and `Ultra_NO_MOTION_BLUR` are the same file in this bundle; motion-blur techniques may fail to compile (history/depth features) - that is reported, not hidden.

## Not in this plan

- ReShade the injector/overlay/D3D backends: none of it. This is Longshot's native-FX model.
- Metal post-processing (Vulkan only for now; a Metal port would follow the same contract).
- Shipping presets or building ours: only the player's files.
- The in-game menu page (launcher only, per the owner's ask).
- A compare overlay (Longshot has one; add later if QA wants it).
