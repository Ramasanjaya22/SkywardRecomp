# SkywardRecomp

Work-in-progress static recompilation of *The Legend of Zelda: Skyward Sword HD* (Switch, v1.0.0 and v1.0.1) into a native
Windows app with a Vulkan renderer. Derived from [LAS Recomp](https://github.com/peiikai/LASRecomp).

<a href="https://recomplauncher.com/game/skywardrecomp"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

<a href="https://ko-fi.com/ramaas8"><img alt="Support on Ko-fi" src="https://ko-fi.com/img/githubbutton_sm.svg" height="32"></a>
<a href="https://github.com/sponsors/Ramasanjaya22"><img alt="Sponsor on GitHub" src="https://img.shields.io/badge/Sponsor-GitHub-EA4AAA?logo=githubsponsors&logoColor=white&style=for-the-badge" height="32"></a>
<a href="https://recompedia.com"><img alt="Listed on Recompedia" src="https://img.shields.io/badge/Listed_on-Recompedia-1F6FEB?style=for-the-badge" height="32"></a>

> **Unofficial fan project, not affiliated with or endorsed by Nintendo.** "The Legend of Zelda" and "Skyward Sword"
> are trademarks of Nintendo. This repository contains **no** game code, assets, fonts, keys or game files.
> You must supply your own legally obtained copy of the game; the build generates C code locally from your files,
> and that output (`generated/`, `extracted/`, `input/`) is git-ignored and must never be shared.

## How to play

You need your own *Skyward Sword HD* **1.0.0 base game** (`01002DA013484000`, `v0`, no update): its `.nsp` or `.xci`
with your Switch's `prod.keys`, or a folder with its `exefs` and `romfs`.

- **RecompLauncher:** install SkywardRecomp there and pick your copy (and `prod.keys` for a `.nsp`/`.xci`). It builds the
  game code once and keeps it up to date; its setup is in [`recomplauncher.json`](recomplauncher.json).
- **By hand:** download the Windows zip from [Releases](https://github.com/Ramasanjaya22/SkywardRecomp/releases),
  unzip it somewhere you can write to, run `skywardrecomp.exe` and choose your copy (and `prod.keys` for a `.nsp`/`.xci`)
  on the start screen.
- **Scripts:** `skywardrecomp --prepare --game=<folder or .nsp/.xci> --keys=<prod.keys>` sets it up without a window
  (`progress <0..1> <step>` lines on stdout), then `skywardrecomp --play` starts the game.

## Demo

[![Watch the demo on YouTube](docs/media/screenshot-1.png)](https://youtu.be/3KJOw7pbSQ0)

▶ [Watch the 2-minute demo on YouTube](https://youtu.be/3KJOw7pbSQ0)

## Screenshots

Running natively on Windows (Vulkan, 21:9 ultrawide).

| | |
|---|---|
| ![Skyloft field](docs/media/screenshot-1.png) | ![Skyloft bell](docs/media/screenshot-2.png) |

## Mods

Texture and model mods load in game. Two examples (mod authors' work, not shipped here):

| | |
|---|---|
| ![Character model mod](docs/media/mod-2b.png) | ![Character model mod](docs/media/mod-cj.png) |

## Progress

**Overall: ~80%** (estimate as of 2026-12-01)

```
[████████████████░░░░] 80%
```

| Area | Progress | State |
|---|---|---|
| Loader, kernel/HLE services, boot to title screen | `██████████` 100% | done |
| Threading (condvar lost-wakeup fix), frame pacing (30 / 60 / 90 / 120 fps) | `██████████` 100% | done |
| Audio (audren voices) | `██████████` 100% | done |
| App builds and tests pass on Windows, Linux and macOS (CI) | `██████████` 100% | done |
| Vulkan renderer: textures, depth/stencil, dual-source blend (eyes) | `██████████` 100% | done, eyes confirmed in game 2026-11-18 |
| Character lighting | `██████████` 100% | confirmed in game 2026-11-18 |
| Shadow rendering | `██████████` 100% | confirmed in game 2026-11-18, no shadow bug |
| Save-file names (`□□` glyphs) | `██████████` 100% | fixed (swkbd UTF-16), confirmed in game 2026-11-19 |
| LA-specific HLE modules and address tables replaced for SS | partial | the LA randomizer, warp menu, patch and hook tables are removed (2026-12-01); the patch table holds only SS names; runtime address tables still `0x0` until a feature needs them |
| Ultrawide, resolution options | `██████████` 100% | 21:9 textures, shadows and characters confirmed in game 2026-11-19 |
| 60 / 90 / 120 fps | supported | frame-rate setting Auto/30/60/90/120/Unlocked (Settings, and RecompLauncher's Frame Rate); 90 s `--play` baseline 59-60 fps; 90/120/Unlocked still experimental |
| Long-session stability / full playthrough | `███░░░░░░░` 30% | 150 s+ runs OK, no full playthrough |
| Keyboard + mouse (mouse camera, mouse combat, key map) | `██████████` 100% | see Keyboard + mouse below |
| Mods (model mods, install / order / conflicts) | supported | see Mods above |
| Texture packs (4K pack, install / enable / remove, size cap) | experimental | Vulkan only; see Texture packs below |
| ReShade presets (your own presets and shaders, picked on the Visuals page) | experimental | Vulkan only; see ReShade presets below |
| Launcher and menu (one theme, Low / Mid / High video preset, first-run look question) | `██████████` 100% | done |

Where shown, the percentage is a rough milestone estimate, not a measured figure; the two rows above are qualitative because the available evidence supplies no defensible percentage for them after 2026-11-22. Evidence: `TASKS.md:28` (old SS-table 30% was LA leftovers), `TASKS.md:165` (90 s 59-60 fps baseline), commits `316eec43`, `068ceed6`, `9d4fbbfd`, `61de4f7c` (frame-rate setting/pacing), and the current address tables (2 verified SS addresses in each patch table, runtime tables all `0x0`).

## Setup

Start here: [docs/SETUP.md](docs/SETUP.md) (requirements, game files, prod.keys, troubleshooting).

See [Saving and transferring data](docs/saves.md) for backups and emulator save transfers.

## Settings menu

F1 opens it in the game; the start screen has the same pages, except Cheats. A greyed row says what it needs, for example "Needs Mouse combat". A **Restart** tag marks a setting that applies on the next launch. **Reset this page** at the bottom of Video, Audio, Controls and Cheats puts that page back to its defaults after a second press; window state (Fullscreen, monitor, aspect), key bindings and your stick and gyro calibration stay. **Cheats** turns on the optional cheats; each row says what it does.

**NVIDIA DLSS / DLAA** (Video → upscaler) needs an NVIDIA RTX GPU and the Windows x64 or Linux x86_64 release
(they ship NVIDIA's DLSS runtime next to the exe). It is greyed out on other GPUs and builds, and the row says why. **AMD FSR 3.1 / 4** works on any GPU; the Windows x64 release ships AMD's FSR DLLs next to the exe.

## Keyboard + mouse

Controls tab → **Keyboard and mouse** → **Keyboard + Mouse preset** applies the preset and turns on Mouse camera, Mouse combat and Free camera look (the mouse camera needs Free camera). Mouse sensitivity appears under them; with Mouse combat on, so do slash deadzone, diagonal snap and the RMB shield bash toggle. **Keyboard map** shows the bound keys on a layout.

![PC control guide: keyboard and mouse layout](docs/media/controls-keyboard-mouse.jpg)

| Input | Action |
|---|---|
| W A S D | move |
| Mouse | camera |
| Left click | sword slash, in the direction you move the mouse (small motion keeps the last direction) |
| Middle click | thrust |
| Right click | target + shield; with **RMB shield bash** on, a fresh press also bashes |
| C | shield bash |
| Mouse 4 (held) | aim the item, then left click uses it |
| Shift / Space / E / F | sprint / jump / interact / item action |
| Q | free camera toggle |
| R | item wheel |
| Tab / M / Enter | inventory / map / pause |
| Esc | overlay menu |

The key layout is not yet checked in a full game session and may change.

## Building (Windows)

See [docs/BUILD-windows.md](docs/BUILD-windows.md) (MSYS2 UCRT64, clang, Vulkan 1.3 GPU, AVX2/FMA CPU).

## Texture packs (Vulkan, experimental)

Download the pack from its author's page. The start screen's **Textures** page links Henriko Magnifico's 4K pack in its
**Get the 4K pack** row; the app never downloads, bundles or ships a pack.

Open **Textures** on the start screen, press **Install from zip...** or **Install from folder...** and pick what you
downloaded. The whole download is fine: the launcher looks through it and keeps the texture files, so you don't have to
find the textures folder yourself. Restart the game afterwards. The log shows a `[texpack] N pack file(s) in ...` line,
then `[texpack] replaced ...` lines as textures swap in.

**Replace textures** turns replacement on or off. **Size cap** sets the largest uploaded image (Full, 2048 or 1024);
lower sizes save VRAM. Each installed pack has its own enable toggle, **Open folder** and **Remove**. The switch and the
cap apply at the next launch. Texture packs need the Vulkan renderer: they're experimental and don't load with Metal
yet.

Power users can skip the launcher. Put DDS or PNG files in `textures/` under the data root (next to `extracted/` and
`save/`); subfolders are scanned too. Filenames follow Kenji-NX: `<prefix>_<32 hex XXH3-128>_<w>x<h>x<d>.dds`, for
example `tex2d_99aa06d3014798d86001c324468d497f_1024x1024x1.dds`. A PNG is found by its hash and uploaded at the
pack's size (a smaller PNG stays at the game's size), with mips from the pack or resampled from level 0; the size cap
clamps it. A DDS uploads block for block at its own size, so its dimensions must be a power-of-two multiple of the game
texture's. Only BC1, BC3, BC5 and BC7 files matching the game texture's format are used; depth textures are never
replaced. The first 20 replacements are logged as `[texpack] replaced <texture> with <file>`, then the total at exit; a
missing file or a wrong format is logged once and the game texture is kept. Kenji-NX's level/slice form (`..._0x0.dds`)
is accepted too.

### ReShade presets (Vulkan, experimental)

The Henriko download also carries ReShade presets and their shaders. The same **Install from zip...** or **Install from
folder...** step copies them into `reshade/` under the data root; nothing from the download is bundled with the app.
Open **Visuals** on the start screen, switch **Post-processing** on and pick a preset by its file name. It applies live,
on the game picture only, so the menu and on-screen text are never graded. The line under the switch reports what
compiled and names any technique that failed. It's off at every launch and needs the Vulkan renderer; Metal has no
post-processing yet.

## Legal

- Code in this repository: MIT, see [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
- The license does not cover Nintendo's game or trademarks.
- Do not open issues or PRs containing game files, keys, extracted data or instructions for obtaining them.

## Credits

SkywardRecomp stands on the work of these projects. Thank you.

- **[LAS Recomp](https://github.com/peiikai/LASRecomp)** by Peiikai: the base of this project (recompiler pipeline,
  runtime, HLE services, Vulkan backend). MIT.
- **nxnative** and **MacNativeGames**: the runtime and target layer that LAS Recomp builds on (see
  `ss-reference/COPIES-mac-port.md` for exact sources). MIT.
- **Ryujinx**: Maxwell shader translator sources (`third_party/ryujinx`). MIT.
- **[Kenji-NX](https://git.ryujinx.app/projects/Kenji-NX)**: texture-pack filename scheme and XXH3-128 identity (`runtime/nvn/xxh3_128.c`). MIT.
- **[Dear ImGui](https://github.com/ocornut/imgui)** by Omar Cornut. MIT.
- **[SMAA](https://github.com/iryoku/smaa)** by Jorge Jimenez et al.
- **[NVIDIA DLSS](https://github.com/NVIDIA/DLSS)**: the DLSS / DLAA upscaler; the Windows x64 and Linux x86_64
  releases ship its runtime (`nvngx_dlss.dll`, `libnvidia-ngx-dlss.so`) under NVIDIA's license (`NVIDIA-DLSS-LICENSE.txt`).
- **[AMD FidelityFX SDK](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK)**: the FSR 3.1 / 4 upscaler; the Windows x64
  release ships AMD's signed `amd_fidelityfx_*_vk.dll` under AMD's license (`AMD-FidelityFX-LICENSE.md`).
- **[RenderDoc](https://renderdoc.org)** by Baldur Karlsson: used for GPU capture debugging.
- **[libnx / switchbrew](https://github.com/switchbrew/libnx)**: Switch OS structures and service references.
- **BIZ UDPGothic, Baloo 2, DejaVu** fonts: see `third_party/fonts/`.
- **[Kenney's Cursor Pack](https://kenney.nl/assets/cursor-pack)** by Kenney. CC0: the in-app mouse cursor (`runtime/ui/assets/cursor.png`).

Not affiliated with any of the above or with Nintendo.

## Support

SkywardRecomp is free and always will be. If it is useful to you, you can buy me a coffee:

- Ko-fi: <https://ko-fi.com/ramaas8>
- GitHub Sponsors: <https://github.com/sponsors/Ramasanjaya22>

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md).