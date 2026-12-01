# SRS & Implementation Plan: Skyward Sword HD Switch Cheat Suite

**Issue Reference:** [Ramasanjaya22/SkywardRecomp#23](https://github.com/Ramasanjaya22/SkywardRecomp/issues/23)  
**Date:** 2026-11-29  
**Target Game:** *The Legend of Zelda: Skyward Sword HD* (Nintendo Switch — Title ID `01002DA013484000`; v1.0.0 Build ID `D824D4B1BBD45D03668380D6D041BA4CA00A64FF` & v1.0.1 Build ID `5441AF3C89F97E1D25A8CCF14C742BF82336D8A8`)  
**Target Codebase:** `SkywardRecomp` (`runtime/hle/`, `runtime/settings.*`, `runtime/ui/cheats.mm`, `runtime/game_addresses/`, `tools/patches.py`)  
**Tech Stack:** C (gnu11), Dear ImGui (`runtime/ui/*.mm`), Python (`tools/patches.py`, test wrappers), GitHub Actions CI  
**Recommended Repo Path:** `docs/superpowers/plans/2026-11-29-ss-cheats-srs-plan.md`

---

## Part 1: Software Requirements Specification (SRS)

### 1.1 Purpose & Scope

Issue #23 requests a native Cheats system for *The Legend of Zelda: Skyward Sword HD* (Switch) in SkywardRecomp (the user's list in #23 is illustrative). Currently, `runtime/ui/cheats.mm` is an unmigrated **Link's Awakening (LAS Recomp)** leftover referencing LA save offsets (`0x5540..0x5568`), `Magic Powder`, and LA companions (`BowWow`, `Marin`, `Ghost`, `Flying Rooster`), with all `runtime_v1_0_{0,1}.h` addresses still `0x0`.

This specification replaces the LA Cheats tab with a **Skyward Sword HD Switch Cheat Suite** driven by the verified public Switch Atmosphere / EdiZon cheat catalog for Title ID `01002DA013484000` (v1.0.0 & v1.0.1), cleanly separated into:
- **RAM-based runtime cheats** (`runtime/game_addresses/runtime_v1_0_{0,1}.h` + `runtime/ui/cheats.mm`): live-toggled every frame with **no game-code recompilation needed**.
- **Code-patch / hook-based cheats** (`runtime/game_addresses/patches_v1_0_{0,1}.h` + `tools/patches.py` + `runtime/hle/hooks.c`): runtime-toggleable hooks emitted during `make gen` with strict original-opcode assertions.

### 1.2 Functional Requirements (Mapped to Switch Cheat Catalog)

#### A. Survival & Combat Cheats

| ID | Feature | Behavior & Settings | Switch Catalog Basis (`main+...`) |
|---|---|---|---|
| **FR-1** | Infinite Hearts & Max Hearts | Always-on toggle `cheat_hearts` (existing key) keeps HP at `80` (20 hearts); one-shot button `Max Hearts` unlocks all 20 heart containers (`0x00500050`). | RAM: `0x05AF005A` (`u16` HP), `0x05AF0054` / `0x05AF0058` (Max Hearts); Code: `0x00A68908` (v1.0.0) / `0x00A688A8` (v1.0.1) |
| **FR-2** | Invincibility (No Damage) | Toggle `cheat_invincible` (`bool`, default `false`) prevents Link from taking hit damage while preserving healing. | Code: `0x00AE3E58` (v1.0.1; verify v1.0.0 near `0x00AE3EB8`) |
| **FR-3** | Infinite Stamina | Toggle `cheat_stamina` (`bool`, default `false`) prevents stamina gauge drain during sprint, climb, spin attack, and swim dash. | Code: `0x00A554F8` (`Inf SP`, v1.0.0 & v1.0.1); RAM fallback: `0x06244B58` (`0x000F4240`) |
| **FR-4** | Always-Charged Skyward Strike | Toggle `cheat_skyward_strike` (`bool`, default `false`) keeps the Lightning / Skyward Strike charge ready. | RAM: `0x06244A9E`, `0x06244A37`, `0x0623EAC6` |
| **FR-5** | Extended Hit Range | Toggle `cheat_hit_range` (`bool`, default `false`) widens Link's sword hit reach. | Code: `0x00ACE198` (v1.0.0) / `0x00ACE138` (v1.0.1) |

#### B. Movement, Flight & Gadgets

| ID | Feature | Behavior & Settings | Switch Catalog Basis (`main+...`) |
|---|---|---|---|
| **FR-6** | Walk & Sprint Speed Multiplier | Choice/slider `cheat_move_speed` and `cheat_run_speed` (`1.0x`, `1.25x`, `1.5x`, `2.0x`, default `1.0x`). | Code Move: `0x00A57044` (v1.0.0) / `0x00A56FE4` (v1.0.1); Code Run: `0x00A734CC` (v1.0.0) / `0x00A7346C` (v1.0.1) |
| **FR-7** | Moonjump (Hold Button) | Toggle `cheat_moonjump` (`bool`, default `false`): holding `L + A` (or `ZR`) applies upward vertical velocity (`112.0f`). | RAM: `0x0623E86C` (`f32` `0x42E00000` / `0x42D20000`) |
| **FR-8** | Infinite Loftwing / Spiral Charges | Toggle `cheat_loftwing` (`bool`, default `false`) keeps Loftwing dash / spiral charges at `3`. | RAM: `0x06186B32`, `0x0619936A` (`u8`/`u16` = `3`) |
| **FR-9** | Infinite Beetle Flying Time | Toggle `cheat_beetle` (`bool`, default `false`) keeps Beetle flight timer topped up. | Code: `0x00279CE4` (v1.0.0 & v1.0.1) |

#### C. Economy, Ammo & Equipment

| ID | Feature | Behavior & Settings | Switch Catalog Basis (`main+...`) |
|---|---|---|---|
| **FR-10** | Infinite / Max Rupees & Tycoon Wallet | Toggle `cheat_rupees` (existing key) keeps rupees at max (`9999` or wallet cap); one-shot button `Unlock Tycoon Wallet`. | RAM: `0x05AEB7B2` (`u16` rupees), `0x05AEB742` (`u16` wallet unlock `0x00FF`); Code: `0x00B808A8` |
| **FR-11** | Infinite Consumable Ammo | Toggle `cheat_ammo` (existing key) refills / preserves Slingshot Deku Seeds, Bow Arrows, and Bombs. | RAM: `0x05AEB7B5` (Slingshot ammo; map adjacent Arrow/Bomb offsets locally); Code: `0x00B808A8` |
| **FR-12** | Instant Shield Swap | Choice `Shield` (one-shot write, not persisted): Wooden (`0x74`), Banded (`0x75`), Braced (`0x76`), Iron (`0x77`), Reinforced (`0x78`), Fortified (`0x79`), Sacred (`0x7A`), Divine (`0x7B`), Goddess (`0x7C`), Hylian (`0x7D`). | RAM: `0x05AEB51C` (`u32`, e.g. `0x0030007D` for Hylian Shield) |
| **FR-13** | Game Speed Multiplier *(optional/advanced)* | Choice `cheat_game_speed` (`1.0x`, `1.25x`, `1.5x`, `1.75x`, `2.0x`, default `1.0x`). | Code: `0x0104A198` (v1.0.0) / `0x0104A4E8` (v1.0.1) |

#### D. UI, Persistence & Safety

| ID | Requirement | Specification & Acceptance Target |
|---|---|---|
| **FR-14** | Clean SS HD Cheats UI | Remove all LA items/companions from `runtime/ui/cheats.mm`. Group into `Survival & Combat`, `Movement & Flight`, `Items & Equipment`, and `One Time`. Disable any row whose `GA(SS_*) == 0` via `opt_disable_next()`. |
| **FR-15** | Persistence & Sanitization | Reuse existing `cheat_hearts`, `cheat_ammo`, `cheat_rupees` keys; append new keys at the end of `settings_save()` and `FROZEN_KEYS` in `tools/test_settings_keys.py`. Guard all floats/enums with `isfinite()` and range clamping. |
| **NFR-1** | Null-Address Safety | Every RAM read/write and hook checks `GA(SS_*) != 0` and `game_in_play()` before dereferencing guest memory. |
| **NFR-2** | Opcode Verification | Every code patch in `tools/patches.py` asserts the exact original 32-bit AArch64 instruction word before emitting a runtime-toggleable `rt_ss_*()` call. |
| **NFR-3** | Headless Testability | Pure C validation & shield/speed encoding helpers live in `runtime/hle/ss_cheats.h` with headless C + Python tests in CI. |

---

## Part 2: Master Switch Community Cheat Address Reference (`01002DA013484000`)

Sources: [Ethereal Games](https://etherealgames.com/nintendo-switch/t/the-legend-of-zelda-skyward-sword-hd/atmosphere-edizon-sxos-cheat-codes/), [GBAtemp](https://gbatemp.net/threads/cheat-codes-ams-and-sx-os-add-and-request.520293/page-2035), [Cheat Slips](https://www.cheatslips.com/game/the-legend-of-zelda-skyward-sword-hd/D824D4B1BBD45D03).  
*Guest address in SkywardRecomp = `0x7000000000 + offset`. All addresses below are community-sourced and must be verified locally against `extracted/exefs/main` before flipping from `0x0`.*

### 2.1 Code Patches (`patches_v1_0_{0,1}.h` & `tools/patches.py`)

| `GA_ADDR` Name | Cheat | v1.0.0 (`D824D4B1BBD45D03`) | v1.0.1 (`5441AF3C89F97E1D`) | Community Patch Word / Notes |
|---|---|---|---|---|
| `SS_INF_SP_SITE` | Infinite Stamina (`Inf SP`) | `0x7000A554F8` | `0x7000A554F8` | `D503201F` (`NOP`) |
| `SS_INF_HEALTH_SITE` | 1P Infinite Health | `0x7000A68908` | `0x7000A688A8` | `D65F03C0` (`RET`) |
| `SS_INVINCIBLE_SITE` | 1P Invincible | *(verify near `0x7000AE3EB8`)* | `0x7000AE3E58` | `D65F03C0` (`RET`) |
| `SS_MOVE_SPEED_SITE` | Walk / Move Speed (1.25–2×) | `0x7000A57044` | `0x7000A56FE4` | `fmov` float immediate (`1E2E900F` / `1E2F900F` / `1E20100F`) |
| `SS_RUN_SPEED_SITE` | Sprint / Run Speed (1.25–2×) | `0x7000A734CC` | `0x7000A7346C` | `fmov` float immediate (`1E2E9000` / `1E2F9000` / `1E201000`) |
| `SS_HIT_RANGE_SITE` | Extended Hit Range | `0x7000ACE198` | `0x7000ACE138` | `1E2E1002` (on) / `1E2E1001` (off) |
| `SS_BEETLE_TIME_SITE` | Infinite Beetle Flying Time | `0x7000279CE4` | `0x7000279CE4` | `52806C08` (`mov w8, #0x360`) |
| `SS_MAX_PICKUP_SITE` | Max Rupees + Max Items on Pickup | `0x7000B808A8` | `0x7000B808A8` | `D65F03C0` (`RET`) vs orig `A9BE4FF4` |
| `SS_ENEMY_SUICIDE_SITE` | Enemy Auto-Defeat | *(verify from v1.0.1)* | `0x7000FD4530` | `D65F03C0` (`RET`) vs orig `A9BD57F6` |
| `SS_GAME_SPEED_SITE` | Game Speed (1.25–2×) | `0x700104A198` | `0x700104A4E8` | `1E2C1000` (1×) .. `1E2F9000` (2×) |

### 2.2 Static RAM Addresses (`runtime_v1_0_{0,1}.h` & `runtime/ui/cheats.mm`)

| `GA_ADDR` Name | Cheat / Field | Type & Value | v1.0.0 (`D824D4B1BBD45D03`) | v1.0.1 (`5441AF3C89F97E1D`) |
|---|---|---|---|---|
| `SS_RAM_HEARTS_CUR` | Current Hearts | `u16` (`0x0050` = 20 hearts) | `0x7005AF005A` | `0x7005AF005A` |
| `SS_RAM_HEARTS_MAX` | Max Hearts / Collected | `u32`×2 (`0x00500000`, `0x00500050`) | `0x7005AF0054` | `0x7005AF0054` |
| `SS_RAM_RUPEES` | Current Rupees | `u16` (`0x270F` = 9999) | `0x7005AEB7B2` | `0x7005AEB7B2` |
| `SS_RAM_TYCOON_WALLET` | Tycoon Wallet Flag | `u16` (`0x00FF`) | `0x7005AEB742` | *(verify)* |
| `SS_RAM_SLINGSHOT_AMMO` | Slingshot Ammo | `u16` | `0x7005AEB7B5` | *(verify)* |
| `SS_RAM_STAMINA` | Live Stamina | `u32` (`0x000F4240`) | `0x7006244B58` | `0x7006244B58` |
| `SS_RAM_SHIELD_SLOT` | Equipped Shield | `u32` (`0x0030007D` = Hylian) | `0x7005AEB51C` | `0x7005AEB51C` |
| `SS_RAM_LOFTWING_A` | Spiral / Loftwing Charge A | `u8` (`0x03`) | `0x7006186B32` | `0x7006186B32` |
| `SS_RAM_LOFTWING_B` | Loftwing Charge B | `u16` (`0x03`) | `0x700619936A` | `0x700619936A` |
| `SS_RAM_MOONJUMP_Y` | Link Vertical Velocity | `f32` (`112.0f` = `0x42E00000`) | `0x700623E86C` | `0x700623E86C` |
| `SS_RAM_SKYWARD_A` | Lightning Sword A | `u16` (`0x0120`) | `0x7006244A9E` | *(verify)* |
| `SS_RAM_SKYWARD_B` | Lightning Sword B | `u8` (`0x37`) | `0x7006244A37` | *(verify)* |
| `SS_RAM_SKYWARD_C` | Lightning Sword C | `u8` (`0x50`) | `0x700623EAC6` | *(verify)* |

---

## Part 3: Task-by-Task Implementation Plan

### Phase A — Scaffolding & Framework (Ready Now, No Game Binary Needed)

#### Task A1: Pure C Cheat Helper & Unit Tests
- **Files:** Create `runtime/hle/ss_cheats.h`, `tools/test_ss_cheats.c`, `tools/test_ss_cheats.py`; update `.github/workflows/ci.yml`.
- [ ] **Step 1:** Implement speed-scale clamps (`1.0x..2.0x`), shield ID/durability encoder (`ss_shield_word(int id)` for all 10 SS HD shields), moonjump button check, and safe `isfinite()` helpers in `runtime/hle/ss_cheats.h`.
- [ ] **Step 2:** Write headless C + Python tests (`tools/test_ss_cheats.{c,py}`) and register in `.github/workflows/ci.yml`.

#### Task A2: Settings Struct & INI Persistence
- **Files:** Modify `runtime/settings.h`, `runtime/settings.c`, `tools/test_settings.c`, `tools/test_settings.py`, `tools/test_settings_keys.py`.
- [ ] **Step 1:** Reuse existing `cheat_hearts`, `cheat_ammo`, `cheat_rupees`; add `cheat_stamina`, `cheat_invincible`, `cheat_skyward_strike`, `cheat_hit_range`, `cheat_moonjump`, `cheat_loftwing`, `cheat_beetle`, `cheat_move_speed`, `cheat_run_speed`, `cheat_game_speed`.
- [ ] **Step 2:** Append new keys at the end of `settings_save()` and `FROZEN_KEYS` in `tools/test_settings_keys.py`; add round-trip & clamp tests in `tools/test_settings.{c,py}`.

#### Task A3: Address Placeholders & SS HD Cheats UI
- **Files:** Modify `runtime/game_addresses/runtime_v1_0_{0,1}.h`, `runtime/game_addresses/patches_v1_0_{0,1}.h`, `runtime/hle/hooks.c`, `runtime/ui/cheats.mm`.
- [ ] **Step 1:** Add all `SS_RAM_*` and `SS_*_SITE` entries (initialized to `0x0` until verified locally in Phase B) identically to `v1_0_0` and `v1_0_1` tables; verify with `python3 tools/test_game_addresses.py`.
- [ ] **Step 2:** Remove LA leftovers from `runtime/ui/cheats.mm`; implement `cheats_frame()` (writing RAM cheats guarded by `GA(SS_RAM_*) != 0 && game_in_play()`) and `cheats_draw()` (grouped SS HD sections, disabling unmapped rows cleanly).
- [ ] **Step 3:** Export `rt_ss_*()` hook functions in `runtime/hle/hooks.c` for code-patch cheats.

### Phase B — Local Verification & Activation (Requires Local `extracted/exefs/main`)

#### Task B1: Verify Community Offsets Against Local `exefs/main`
- [ ] **Step 1:** Disassemble each address in §2.1 with `tools/nso.py` + Capstone for v1.0.0 and v1.0.1; confirm exact original 32-bit AArch64 opcodes and verify RAM addresses in §2.2 match `.bss`/`.data` bounds.
- [ ] **Step 2:** Populate verified hex addresses in `runtime/game_addresses/runtime_v1_0_{0,1}.h` and `patches_v1_0_{0,1}.h`.
- [ ] **Step 3:** Add opcode-asserted patch emitters in `tools/patches.py` calling `rt_ss_*()` so every code-patch cheat toggles live in-game without regenerating C code.

#### Task B2: Build & In-Game Playtest (Skyward Sword HD)
- [ ] **Step 1:** Run `python3 tools/test_game_addresses.py`, `python3 tools/test_ss_cheats.py`, `python3 tools/test_settings.py`, `python3 tools/test_settings_keys.py`, and rebuild via `make gen && make`.
- [ ] **Step 2:** Verify RAM cheats live in Skyloft (Infinite Hearts/Max Hearts, Infinite Stamina, Max Rupees + Tycoon Wallet, Shield Swap to Hylian Shield, Infinite Loftwing Charges, Moonjump, Lightning Skyward Sword).
- [ ] **Step 3:** Verify Code-Patch cheats in Faron Woods / Skyloft (Walk/Sprint Speed `1.25x–2x`, Infinite Beetle Time, Extended Hit Range, Invincibility, Game Speed).

---

## Implementation note (2026-12-01)

Shipped in the v0.8.5 tree against the community master list for both build IDs (5441af3c / d824d4b1):

- Hit range and Game speed use the community sites and words from section 2.1 (hit range = `fmov s1` / `fmov s2 #1.0`; game speed = the 0.5 / 0.75 / 1.0 / 1.25 / 1.75 words for the catalog's labels).
- Slingshot ammo is not shipped: the catalog has no ammo code, and `05AEB7B5` was only an inference in section 2.2.
- 1.0.1's max-pickup offset (`00B808A8`) reads as a `ret` in the real main, and enemy-suicide (`00FD4530`) as
  an epilogue; both would corrupt the stack, so neither is used. Infinite stamina and hearts use the catalog's RAM
  codes (`06244B58`, `05AF005A`) instead of the NOP / RET variants.
- User confirmed in game on 2026-12-01: the cheats run safely.
