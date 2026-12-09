<h1 align="center"><img alt="SkywardRecomp" src="docs/media/logo.svg" height="56"></h1>

Static recompilation of *The Legend of Zelda: Skyward Sword HD* (Switch, v1.0.0 and v1.0.1) into a native
app with a Vulkan renderer (Metal on macOS). Derived from [LAS Recomp](https://github.com/peiikai/LASRecomp).

<a href="https://recomplauncher.com/game/skywardrecomp"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

<a href="https://ko-fi.com/ramaas8"><img alt="Support on Ko-fi" src="https://ko-fi.com/img/githubbutton_sm.svg" height="32"></a>
<a href="https://github.com/sponsors/Ramasanjaya22"><img alt="Sponsor on GitHub" src="https://img.shields.io/badge/Sponsor-GitHub-EA4AAA?logo=githubsponsors&logoColor=white&style=for-the-badge" height="32"></a>
<a href="https://recompedia.com"><img alt="Listed on Recompedia" src="https://img.shields.io/badge/Listed_on-Recompedia-1F6FEB?style=for-the-badge" height="32"></a>

> **Unofficial fan project, not affiliated with or endorsed by Nintendo.** "The Legend of Zelda" and "Skyward Sword"
> are trademarks of Nintendo. This repository contains **no** game code, assets, fonts, keys or game files.
> You must supply your own legally obtained copy of the game; the build generates C code locally from your files,
> and that output (`generated/`, `extracted/`, `input/`) is git-ignored and must never be shared.

## Highlights

- **Henriko Magnifico's 4K texture pack** is supported: install the zip you downloaded from the **Textures** page and the
  game's textures are replaced with the 4K ones (Vulkan renderer; see Texture packs below).
- His **ReShade presets** run on the game picture, and **NVIDIA DLSS / DLAA** and **AMD FSR 3.1 / 4** are built in.
- **Keyboard + mouse**, a **mods manager** (including Linkle of the Sky), 21:9 ultrawide and 30 to 120 fps.

## How to play

You need your own *Skyward Sword HD* **1.0.0 base game** (`01002DA013484000`, `v0`, no update): its `.nsp` or `.xci`
with your Switch's `prod.keys`, a decrypted `.dnsp` or `.dxci` or a [`.nup`](https://github.com/a55uka/nup) (no keys needed),
or a folder with its `exefs` and `romfs`.

- **RecompLauncher:** install SkywardRecomp there and pick your copy (and `prod.keys` for a `.nsp`/`.xci`). It builds the
  game code once and keeps it up to date; its setup is in [`recomplauncher.json`](recomplauncher.json).
- **By hand:** download the Windows zip from [Releases](https://github.com/Ramasanjaya22/SkywardRecomp/releases),
  unzip it somewhere you can write to, run `skywardrecomp.exe` and choose your copy (and `prod.keys` for a `.nsp`/`.xci`)
  on the start screen.
- **Scripts:** `skywardrecomp --prepare --game=<folder or .nsp/.xci/.nup/.dnsp/.dxci> --keys=<prod.keys>` sets it up without a window
  (`progress <0..1> <step>` lines on stdout), then `skywardrecomp --play` starts the game.

## Demo

[![Watch the demo on YouTube](docs/media/thumbnail.jpg)](https://youtu.be/9IO_0E08EZA)

▶ [Watch the 1-minute demo on YouTube](https://youtu.be/9IO_0E08EZA)

## Screenshots

Running natively on Windows (Vulkan, 21:9 ultrawide).

| | |
|---|---|
| ![Skyloft field](docs/media/screenshot-1.png) | ![Skyloft bell](docs/media/screenshot-2.png) |
| ![Fighting a Deku Baba in Faron Woods](docs/media/shot-baba-fight.jpg) | ![Faron Woods meadow](docs/media/shot-pouch-meadow.jpg) |
| ![In-game Visuals menu with ReShade presets](docs/media/shot-reshade-presets.jpg) | ![In-game Mods browser](docs/media/shot-mods-browser.jpg) |

## Mods

Texture and model mods load in game. Nothing below is shipped here; each is its author's work, and you get it from their
page.

- **[Henriko Magnifico](https://www.henrikomagnifico.com/zelda-skyward-sword-4k):** the 4K texture pack and the ReShade
  presets (see Texture packs below).
- **[Linkle of the Sky](https://gamebanana.com/mods/646616)** by Natalie_Inkwell: Linkle's model in place of Link's. The
  Mods page installs it in one click.

Two examples:

| | |
|---|---|
| ![Character model mod](docs/media/mod-2b.png) | ![Character model mod](docs/media/mod-cj.png) |

## Progress

**Overall: 100%**

```
[████████████████████] 100%
```

Boot to the title screen, audio, the Vulkan and Metal renderers, frame pacing, ultrawide, keyboard + mouse, mods, texture
packs, ReShade presets and the launcher are done. CI builds and tests Windows, Linux and macOS.

## Setup

Start here: [docs/SETUP.md](docs/SETUP.md) (requirements, game files, prod.keys, troubleshooting).

See [Saving and transferring data](docs/saves.md) for backups and emulator save transfers.

## Settings menu

F1 opens it in the game; the start screen has the same pages, except Cheats. A greyed row says what it needs, for example "Needs Mouse combat". A **Restart** tag marks a setting that applies on the next launch. **Reset this page** at the bottom of Video, Audio, Controls and Cheats puts that page back to its defaults after a second press; window state (Fullscreen, monitor, aspect), key bindings and your stick and gyro calibration stay. **Cheats** turns on the optional cheats; each row says what it does.

**NVIDIA DLSS / DLAA** (Video → upscaler) needs an NVIDIA RTX GPU and the Windows x64 or Linux x86_64 release
(they ship NVIDIA's DLSS runtime next to the exe). It is greyed out on other GPUs and builds, and the row says why. **AMD FSR 3.1 / 4** works on any GPU; the Windows x64 release ships AMD's FSR DLLs next to the exe. On Linux x86_64 press **Install FSR 4** under it (start screen Settings or the in-game menu): it downloads a native build of FSR 4 (about 70 MB, checked against the release's SHA256SUMS) into your data folder, no restart needed.

**It is on by default** where it can run: with the Upscaler left on its default (Reset this page puts it back), a card with 8 GB or more of video memory that runs DLSS (RTX) or FSR (any GPU with the runtime above) uses it, DLSS first; the FSR row is then FSR in its Native AA mode. Pick any other upscaler (or switch the engine off) and your choice stays. Cards with less memory, and integrated GPUs, keep the plain upscaler.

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
The app itself ships a small MIT-licensed starter set (the **SkywardRecomp_Subtle** and **SkywardRecomp_Glamarye**
presets with the shaders they use: Deband, CAS and Glamarye Fast Effects), copied into `reshade/` the first time it runs
and never over a file you have. Its authors and licenses are in `reshade/NOTICES.md`.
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
  release ships AMD's signed `amd_fidelityfx_*_vk.dll` under AMD's license (`AMD-FidelityFX-LICENSE.md`). On Linux x86_64 the
  start screen installs a native library built from that DLL with **[fsr4up-vk](https://github.com/auz466/fsr4up-vk)** by
  Austin (MIT; `tools/build_fsr_native.sh`, published on its own release by `.github/workflows/fsr-native.yml`).
- **[RenHDrum](https://github.com/trzz1214/RenHDrum)** by Three-Dola: Switch HD Rumble for Pro Controller, DualSense and Xbox pads;
  the Windows x64 and Linux x86_64 builds embed its prebuilt library (v0.7.2, MIT OR Apache-2.0; `RenHDrum-LICENSE.txt`).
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