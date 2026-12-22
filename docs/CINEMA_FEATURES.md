# Cinema Features Architecture — Sony ILCE-7CM2 (a7C II, Ver. 2.01)

This document covers the verified cinema UI, exposure, display, and workflow modules implemented for the ILCE-7CM2 Ver. `2.01` across `appFw.so` (AArch64 Linux) and `cpapp-b.bin` (ARMv7 Thumb-2).

---

## 1. Shutter Angle v22 (`shutter_dial_c2_v22`)

Sony Ver. `2.01` already includes the Shutter Mode (`MID 0x19f`, `didx 0x1a8`) and Shutter Angle (`BKID 0x02cf1700` / `0x02cf1702`) data model and HUD icons, but leaves menu visibility (`col 9`) disabled and routes dial/touch/menu changes away from the physical shutter-speed driver.

`shutter_dial_c2_v22` (`tools/src/shutter_dial_v22.c`, `tools/builders/build_shutter_dial_v22.py`) upgrades `v21` with full async `SHUT_DRIVE` queue handling (`0x28a4e44`), real `0x2dbe9d4` post-completion convergence, and 91-entry exact `0x4b84510` table modeling across all **13 cinema angles** (`360°, 300°, 216°, 180°, 144°, 120°, 90°, 72°, 45°, 30°, 22.5°, 11.25°, 5.6°`) and all **8 Sony `REC_FRAME_RATE` enums** (`24p, 25p, 30p, 50p, 60p, 100p, 120p`). See [`WAVE6_SHUTTER_V22_REPORT.md`](WAVE6_SHUTTER_V22_REPORT.md) for the complete Wave 6 async state-machine proof.

### Memory & Safety Guarantees
- **RX Code Caves (`appFw.so`):** `0x1656000..0x165605f` (`96 B` `c2_stub`) + `0x1656b00..0x16572ef` (`2,032 B` C logic + `shut_pos_tramp` + `clr_mode`/`clr_ang`; budget `2,048 B`).
- **Wave 11 Mask & Flexible Exposure Fix:** Corrected Ver. 2.01 manual-shutter `ExposureMode` (`0x287a4d0`) bitmask to **`0x06318000u`** (`{15,16,20,21,25,26}` = Movie/S&Q/TL `S` & `M`, fixing the old off-by-1 mask that excluded `Movie M = 16` & `S&Q M = 21`) and updated `switch_shutter_mode(ctx, 1u)` so that after `Initialize` in Flexible Exp. Mode (`em in {27, 28, 29}`) with `Flex Tv == Auto` (`*0x2869084 == 0`), entering Angle mode automatically invokes Sony's native transaction setter `0x2608164` (`Flex Tv = Manual`), immediately unlocking both menu `Shutter Angle` and physical Tv dial stepping!
- **Strictly `0 B` `.data` / `0 B` `.bss`** (linker-enforced via `ASSERT(SIZEOF(.data) == 0)` and `ASSERT(SIZEOF(.bss) == 0)` in `shutter_dial_v22.ld`, because `appFw.so` `PT_LOAD[0]` is mapped `r-xp`).
- **Movie-Mode Isolation:** All shutter drives are gated on `*appfw_system_mode() == 3u` (`0x285f040`) so Stills mode shutter speeds are never altered.

### Six Verified Entry Hooks

| Entry / Hook Site | Function | Behavior & Bugs Fixed |
| --- | --- | --- |
| `0x1e79d64` (`c2_stub`) | `toggle_shutter_mode` | Hardware C2/Trash toggle in Movie mode; bi-directionally snaps Angle ↔ Speed using underflow-free geometric EV matching (`deg100² >= ANG[i]*ANG[i+1]`). |
| `0x268448c` (`step_shutter_angle`) | `angle_step_hook` | Drives dial turns, touch `+/-`, and **direct Touch / Fn / Big6 / Remote Angle pickers** (`delta == 0` when in Angle mode & idle). Tracks `was_busy` across `appfw_set_angle_tx` (`0x26845ec`) so every turn/pick drives **exact once** (zero double-drive). |
| `0x1c25654` (Menu Mode setter) | `menu_set_mode_hook` | Native `MENU -> Shutter Mode` switcher routed through shared `switch_shutter_mode()`. |
| `0x1c25694` (Menu Angle setter) | `menu_set_angle_hook` | Native `MENU -> Shutter Angle` setter with `was_busy` deduplication. |
| `0x1bfe194` (`MID 0x1b1 +0x80`) | `ui_set_mode_hook` | **Touch / Fn / Big6 / Main Control `Shutter Mode` switcher** routed through `switch_shutter_mode()` (zero recursion because `appfw_set_mode_tx` calls `0x1bfe160`). |
| `0x2d9e568` & `0x2ded56c` | `auto_resync_hook` | **Closed-loop post-commit & post-`cpapp` convergence** on format/FPS changes (`PID 0x513`, `0x515..0x51b`, and `INFRA_NOTIFY_CURRENT_SHUT_POSITION`). Uses Sony's exact `ExposureMode` (`0x287a4d0`) manual-shutter bitmask `0x3b18c000u` (`Movie/S&Q/TL` `S`, `M`, `Flex` only — never fights `P`/`A`/`iAuto`, fixing the `0x28a9fa8` inhibit bug where Sony sets `0x28a9fa8 = 1` whenever `mode_shutter == 1`!). Gracefully probes non-cine `1/25, 1/50, 1/100` if `cpapp`'s live 24p table omits `1/24, 1/48, 1/96`. |

### Exact 37-Entry Shutter Table & Normal-Movie FPS Dispatch
- Reads Sony's normal-Movie Rec Frame Rate slots at `0x28660dc` (`0x7e6cc28..0x7e6cd18`, stride `0x28` for `fmt 5..11`), reloading backup `appfw_movie_fmt_bak` (`0x28660a0`) when `fmt == 12` (`-`) and backup `slot[2]` when `slot[0] == 8` (`INVALID`).
- Queries Sony's live 24p cinema table predicates (`0x2e052a8 | 0x2e052ac`) to handle the extra `1/24`, `1/48`, `1/96` steps cleanly without 1-click drift.

---

## 2. Dual-CPU True Cine EI & Cine EI Quick v4 (`ISO 800 / 3200`)

### Dual-CPU Architecture
Sony Ver. `2.01` ships the full Cine EI engine across both CPUs (`PID 0x4029` → `cpapp 0x355c20` + hardware 3D-LUT monitoring EI gain shift `ddl_VfxSetMlutEIGain @ 0x0b7d08e`), gated on both processors for `PRODUCT_MODEL_PP`:

1. **CPU 2 (`cpapp-b.bin`, `cineei_cp_c2_v1`, L16/17 — verified 100% airtight in Wave 4):**
   - Verified directly against a7C II factory BK4 (`CX89700_ALLLANG.bin` `@ 0xed000`): **`BKID 0x02a6001d[+0x492] = 0x0e00`** (`+2.0 EV` = exact **ISO 3200 IMX710 LCG↔HCG `Mconv` threshold**), delivering **0 dB PGA (`AGC = 0x1000`, `AGD = 0`) & 0 dB Digital Gain** at both Base ISO 800 (LCG) and Base ISO 3200 (HCG), with strict recorded-MP4 vs live-view MLUT separation and zero FX3/A7S3 12800 fallback.
   - `0x08a964e`, `0x08a9e9a`, `0x08a9eac` keep `BKID_13[0x07]=0` / `[0x2d]=0` intact so `0x08a5764` (`BaseSens`), `0x0332f28` (`GetEIValue`), `0x08a7754`, and `0x08a7888` (`(EI_SV - BaseISO_SV) << 8 / 3`) execute natively.
2. **CPU 1 (`appFw.so`, `cineei_ui_c2_v4`, L19/20 — Cave 1 `0x1656900..0x1656a80` `384 B` + Cave 2 `0x1657700..0x1657ad0` `976 B`, `0 B` `.data`/`.bss`/`.rodata`, `0` ADRP, `4,134` host C checks + `2,400` ARM64 trampoline simulations PASS):**
   - **Wave 4 Fix #1 (CRITICAL — Eliminates +5..+7 EV MLUT Horizontal-Banding Amplifier):** Replaces `v3`'s single-caller hook (`0x344daf8`, which missed 5 of 6 callers!) with ONE single chokepoint hook at **`0x34efc24`** (`tramp2` @ `0x1657a30`, `148 B`, protecting all 6 callers of `0x34c8c18` `IPC 0x200d/0x15f` `SET_ISO` → `cpapp` MLUT `base_iso`). Gated on BOTH `MovieMode (0x2879804) != 0` AND `LogShooting in {2, 3}` with `BaseSens == 0` fallback — strictly bounding MLUT gain `ratio = (ei << 9) / base_iso` to `[0x80 (-2.0 EV) .. 0x800 (+2.0 EV)]`.
   - **Wave 4 Fix #2 (HIGH — Still-Mode ISO Lock & Stale `BaseSens` Guard):** `PID 0x4029` `tramp1` (`0x352a678 -> 0x16579b8`, `120 B`) checks BOTH `[x29, #0x58]` (`MovieMode != 0`) AND `[x29, #0x50]` (`LogShooting in {2, 3}`): forces `w21 = 0` (`BaseSens = Off`) and leaves ISO untouched in Stills / `Off` / `Flexible ISO`, while deriving matched `(800, Low)` / `(3200, High)` pairs in Movie Cine EI / Quick even across `BaseSens == 0` transitions.
   - **Wave 4 Fix #3 (HIGH — All 20 Direct-ADRP Raw `.bss` Bypasses in Property Table `0x5584c38`):** Hooks all **10 `.set` (`+0x20`, `0x28bb0c8`, HAITA & property-sync)** + all **10 `.act` (`+0x28`, `0x28bb0e4`)** direct-ADRP getters (`BaseISO`, `QuickThresh`, `EIQuick`, `ExpLow`, `ExpHigh`, `EI_Active`, `HighBase`, `StopEV_1e0e/Low/High`) so neither HAITA (`0x24cb320`, ISO dial `0x26a856c`/`0x26a8660`) nor property-sync ever reads unclamped factory NVRAM `0x19` (`51200`) / `0x02` (`'-'`).
   - **Wave 4 Fix #4 (`EI_Active` `0x1e02` Clamp):** Clamps `EI_Active` outside `[1..19]` → `(BaseSens == 2 ? 13 : 7)` on pointer, `.set`, and `.act` getters, blocking persisted dirty NVRAM `0x19` on reboot.
   - **Wave 4 Fix #5 (Live `StopEV` HUD Sync):** Shared `sync_stopev_val_core` (`0x1657718`) & `sync_stopev_ptr_core` (`0x1657700`) keep `StopEV_1e0e`, `StopEV_Low`, and `StopEV_High` 100% live-synced on every Base ISO toggle.
   - **Wave 12 Fix #6 (Cine EI Peaking Coring `Tramp3`, `0x34e8118 -> 0x1657b60..0x1657c10`, `176 B`, `0` ADRP):** Hooks `vdf_set_peaking` (`IPC 0x200d/0x0152`). Proven from `appFw.so 0x59f9e90` & `cpapp-b.bin 0x00d257fc`: `wire_level` on `[x29,#0x5a]` is **`0=Low (least grain), 1=Mid, 2=High (most grain)`**, while `[x29,#0x5b]` (`mag_key`) selects Focus Mag sensitivity boost tables. Wave 12 fast-exits on `Peaking==OFF` or `wire_level==0`, **NEVER modifies `mag_key`**, steps `wire_level` **DOWN** (`High->Mid`, `Mid->Low`), and clamps straight to `0 (Low)` at High Base 3200 (`base_idx >= 13`) or pushed EI (`ei_idx > base_idx`) while keeping Stills / `Log Off` / `Flexible ISO` 100% stock pass-through.
   - **Retained Wave 3 Core:** Mode-aware & Still/Rec-safe inhibits (`LogShooting`, `BaseISO` disabled in `Cine EI Quick`, `EIQuick`, `ExpLow`, `ExpHigh`), `HighBaseISO = 0x14` (`3200`), `QuickThresh = 0x0d` (`3200`), real `HAITA[0x0585]` @ `0x4b2be98`, and curated `ExpHigh` rows `1..13` (`ISO 800..12800`, `-2.0E..+2.0E`, zero raw `${v2}.${v3}E` rows).

---

## 3. Clean FX3 + Film Look Pack v3 (`fx3_pack_c2_v3`)

RX cave `0x1656600..0x1656670` (`112 B`, `8` `wzr`-only `st_accessor` inhibit clearers + `MP_LD` visibility writes — Wave 6 upgrade over `v2` coordinating cleanly with `main_control_c2_v2` & `big6_pro_c2_v1`; see [`WAVE6_MAIN2_BIG6_UX.md`](WAVE6_MAIN2_BIG6_UX.md)):

| Feature | Menu ID(s) | Navigation Path | Verification Notes |
| --- | --- | --- | --- |
| **FL2 & FL3 Creative Looks** | `MID 0x1e1` rows `6, 7` | `Exposure/Color -> Color/Tone -> Creative Look` | Verified live on hardware (`0x2869670` `+0x26..+0x27`). |
| **Embed LUT File** | `MID 0x09f` + container `0x5ac1954` | `Shooting -> Image Quality/Rec -> Log Shooting Setting -> Embed LUT File` | Verified live with `Flexible ISO` & `Cine EI` (`0x28672d0`). Set `Off` for monitoring-only Display LUT. |
| **Cinema Clip Naming** | `MID 0x0da`, `0x0db`, `0x0dc`, `0x0dd`, `0x426` | `Shooting -> File -> File Settings` & `Setup -> Display Option -> Display File Name` | Unlocks `Cam ID + Reel# Settings`, `Camera ID`, `Reel Number`, `Camera Position`, and `Display File Name` (`0x28678e8`, `0x2867910`, `0x2867938`, `0x286cc54`). |
| **Continuous Shooting Speed Boost** | `MID 0x117`, `MID 0x59d` | `Shooting -> Drive Mode -> Cnt Sht Spd Bst Settings` + Custom Key | Wired to live `SET_BOOST_FPS` in `cpapp-b.bin` (`0x2867cd0`, `0x286d53c`). |

---

## 4. FX3/FX2 Big6 Home Screen v2 + Big6 Pro (`big6_home_c2_v2` + `big6_pro_c2_v1`)

Sony ships the entire Cinema Line Big6 Home Screen (`scr7286_0001`, screen ID `0x0007`, layer `0xd`, 29 horizontal + 29 vertical touch layouts in `area_check_data*.dat`) compiled into ILCE-7CM2 Ver. `2.01`.

### `big6_home_c2_v2` (Wave 11: RX cave `0x1656880..0x16568bf`, `64 B` + unlocked `Shooting Screen` container)
- Clears `PRM_home_screen_state` inhibit (`0x28a06d8`) and `MID 0x3eb` (`Swipe Down`) inhibit (`0x286c5ec`).
- Unlocks hidden parent container **`0x5a66b58` (`MENU -> Setup -> Touch Operation -> Shooting Screen`, `+0x4c` `0x5a66ba4`)**, updates `Swipe Down` `mode1` (`0x5a6ad16 -> 0x00010001`), and unhides `MID 0x3eb` (`0x5a6ad26`), row 0 `Open Home Screen` (`0x5a269d2`), and row 1 `Off` (`0x5a26a8a`).
- Appends zero-ADRP `big6_default_swipe_down` (`0x1656898`, hooked at `0x286c5d8`) to auto-default `Swipe Down = Open Home Screen` in volatile `.bss` RAM on first boot after `Initialize` while patching `0x2a6c730 -> nop` so volatile defaults are **never** written to NVRAM (`0` NVRAM writes!).

### `big6_pro_c2_v1` (`0 B` RX cave — Wave 11 Movie Fn `Swipe Down` + `HOME` Custom Key + Swipe-Up Dismiss)
1. **Direct Movie Fn `Swipe Down` (`T0/G10 #4`):** Replaces removed dead `MonOffDurRec` (`0x18d`) with **`Swipe Down` (`didx = 0x3eb`)** for direct Movie Fn toggling (`Open Home Screen <-> Off`).
2. **1-Button Physical `HOME` Custom Key:**
   - All 3 primary Live View screens (`scr0132_0001/0002/0003`) already route `HOME_ON` (`ev=0x021d000a`) → `Other_controller` (`0x595a488`) → `0x1b1d0c4` (`EVENT_FUNC_CUSTOM_HOME_ON`) → `scr7286_0001`, and `scr7286_0001` natively toggles back to Live View on a second press (`0x238bed8`) or exits on `MENU` (`0x238bfec`) / Shutter Half-Press (`0x238cd58`).
   - Enables `HOME` (`didx=0x564`, `mid=0x556`) on all Movie Custom Keys (`CK T4/G0 #5 @ 0x3ea2b76`).
2. **Always-On Swipe Up Dismiss (`0x238c130: cbnz w22, #0x238c16c -> nop`):**
   - Swipe Up on `scr7286_0001` always dismisses Big6 cleanly even if you prefer `Swipe Down = Off` and open Big6 strictly with the `HOME` Custom Key.
3. **Complete 6-Tile Binary Audit of `scr7286_0001` (`0x238f658..0x238f6c4`):**
   All 6 tiles are distinct and 100% live (Aperture is **not** duplicated):

   | Tile Position | Widget | Function | Tap Picker | Notes |
   | --- | --- | --- | --- | --- |
   | **Top-Left `(0, 0)`** | `[9]` | **FPS** (`mid=0x055`, `0x238dbc0`) | `sid=0x91` | Movie / S&Q / Time-lapse frame rate |
   | **Top-Mid `(212, 0)`** | `[8]` | **ISO / EI + Base ISO L/H Badge** (`mid=0x510`) | `0xd7` / `0xd4` | Live with `cineei_ui` |
   | **Top-Right `(424, 0)`** | `[7]` | **Shutter Speed / Shutter Angle** (`mid=0x5cf/0x5d1`) | `0xe1` / `0xe2` | Live with `shutter_dial_c2_v22` |
   | **Bottom-Left `(0, 352)`** | `[6]` | **Aperture** (`mid=0x5d2`, `MID 0x3af=1`) | `0xe1` / `0xe2` | Sole Aperture tile (ND sub-widgets cleanly hidden; preserved untouched) |
   | **Bottom-Mid `(212, 352)`** | `[5]` | **Picture Profile / Select LUT** (`0x1da` / `0x1db`) | `0xd4` | Auto-switches to `Select LUT` when Log Shooting is On |
   | **Bottom-Right `(424, 352)`** | `[4]` | **White Balance** (`mid=0x1d2`) | `0xd6` | Native WB picker |

---

## 5. Main Control Cinema UX v2 (`main_control_c2_v2`)

RX cave `0x1657300..0x16573b0` (`176 B`, `0 B` `.data`/`.bss`, Wave 6 upgrade over `v1` — see [`WAVE6_MAIN2_BIG6_UX.md`](WAVE6_MAIN2_BIG6_UX.md)):

- **Main 1 Dashboard (`scr7001_1003`, `0x5c1ed98`):**
  - Compacts Shutter Speed (`[3]`), Shutter Angle (`[5]`), and Var. Shutter (`[7]`) from `w=2` to `w=1` at `(1,4)` and places **`Shutter Mode` (`mid=0x19f`) directly beside it at `(1,3)`** in Movie `M/S/A/P/S&Q` (repurposing dead ND Filter `[13] @ 0x5998238`, guarded by `main_desc_cond_hook` so `Tv Auto/Manual` keeps `(1,3)` in Flex Exposure!).
  - Unhides native FX2 tiles: **`Shutter Angle` (`mid=0x5d1`, `[4]` & `[5]`)**, **`Base ISO` (`mid=0x1aa`, `[19]` at `(1,7)`)**, and **`ISO/EI` (`mid=0x510`, `[20]` at `(1,8)`)**.
- **Main 2 Dashboard:**
  - Refined Wave 6 zero-overlap cinema layout: places **`Shutter Mode`** at `(2,12)` when in Flex Exposure (`[69] @ 0x5a25820`, zero duplicate `mid` across pages), **`Log Shooting`** (`mid=0x09c`), **`Embed LUT File`** (`mid=0x09e`), and clean Big6/Cinema UX parity with `fx3_pack_c2_v3`.
- **Movie Fn Menu (`0x3e1a1c0`), Custom Key (`0x3e3a0b8`), and Custom Dial (`0x3e11048`):**
  - Adds `Shutter Mode`, `Base ISO`, `ISO/EI`, `Log Shooting`, `Embed LUT File`, and `De-Squeeze Display` to Movie Fn Menu.
  - Adds **`Shutter Mode`** as a Movie Custom Key (`T1/G0 #24`) using unused hidden ND Filter donor events `(0x021600c7, 0x021600c8)` + `ev->mid` hook at `0x1b6c944` (opens the native `0xd4` Speed/Angle picker on any Movie button!).
  - Enables `Base ISO Switch` (`0x51f`, 1-click `800 ↔ 3200`) and `ISO/EI` (`0x51e`) on Movie Custom Keys & Custom Dials/Wheel.

---

## 6. Universal EVF + LCD + HDMI De-Squeeze & Coherent Aspect Engine (`evffill_c2_v1` + `dsqmenu_c2_v2`, Wave 10–12)

Wave 10 replaces `dsqmenu_c2_v1` in every suite plan (`--no-dsq` skips both steps; also included in `menus-only`); **Wave 12** upgrades it to serve as the D-cache coherent LiveView & Per-Clip Playback aspect engine:

- **Menu Path:** `MENU -> Setup -> Display Option -> De-Squeeze Display` (Movie and Stills; ENTER-to-commit `0x02e1` screen), plus Movie Main 2, Movie Fn and Stills/Movie Custom Key slots inherited from `main_control_c2_v2`.
- **11 Choices:** `Off` (default — zero stretch), `1.33x`, `1.5x`, `1.6x`, `1.8x`, `2.0x`, and vertical `1.33x V` … `2.0x V`.
- **Where it works:** Open Gate 3:2/2.4:1 Movie, 16:9 Movie, Video Playback (per-clip `2.4:1`/`3:2`/`16:9`), and Stills (`3:2`, `4:3`, `16:9`, `1:1`), on the **OLED EVF (`1024×768`)**, rear LCD (`720×480`) and HDMI (`1920×1080`), choosing fill / pillarbox / letterbox per panel.
- **`evffill_c2_v1` (L16/17, `cpapp-b.bin`, Wave 12):** CAVE1 (`0x00c2fe30..0x00c2fe8f`, `96 B`) + CAVE2 (`0x00c2ffac..0x00c2ffdf`, `52 B` + `LINE_A_VA` literal `0x00c2fff0`) + 3 AF-visibility hooks. Inspects `*(u32 *)0x017890fc == 2` (Playback) -> reads `PB_ASPECT_REG` (`0x001157d0`), or LiveView -> reads `OG_MODE_REG_CP` (`0x00115780`), eliminating CPAPP L1 I-cache staleness on `2.4:1`/`3:2` framing.
- **`dsqmenu_c2_v2` (L36/37/38, `appFw.so`, Wave 12):** Lock-free `dsq_get()`, CAS `dsq_commit()`, publishes `{ magic = 0x5042415350454354ULL, fn = dsq_set_pb_aspect }` to `libmpr_base + 0x459f10` so `play57proxy_c2_v2` automatically updates `PB_ASPECT_REG` (`0x001157d0`) per clip (preserving `DSQ_REG` `0x001157c0` via RMW + post-DMA `sen_control_cache_cp` + `trigger_vdf_layout()`) and resets to `16:9` on `SetDecCloseParam`.
- Details & pins: [`WAVE10_FEATURES_AND_QEMU.md`](WAVE10_FEATURES_AND_QEMU.md).

---

## 7. Cinema Pro Pack (`cinema_pro_pack_c2_v1`, Wave 5 — Default-On)

RX cave `0x1657ae0..0x1657b20` (`64 B`, `0 B` `.data`/`.bss`, `4,446/4,446` host checks PASS, opt-out via `--no-cinema-pro`):
- Unlocks **13 verified hidden Sony Pro cinema & workflow gems** compiled into Ver. `2.01` `appFw.so` & `cpapp-b.bin` with full binary IPC & event-table proof (zero cosmetic traps or unwired stubs).
- See [`CINEMA_PRO_GEMS_WAVE5.md`](CINEMA_PRO_GEMS_WAVE5.md) for the complete 13-feature table, navigation paths, and rejection audit of non-viable candidates.

---

## 8. Frontier Cinema Pack (`frontier_cinema_c2_v1`), Opt-In 4K Pro Bitrate (`--pro-bitrate`) & NTSC 30p HEVC (`--hevc30`)

See [`WAVE6_FRONTIER_BREAKTHROUGHS.md`](WAVE6_FRONTIER_BREAKTHROUGHS.md) for full binary proofs:
- **`frontier_cinema_c2_v1` (Default-On, `--no-frontier` to skip):** RX cave `0x1657b30..0x1657b3c` (`12 B`, `0 B` `.data`/`.bss`). Unlocks the verified Wave 6 Frontier cinema settings without colliding with any co-resident module.
- **`bitrate_4k_pro_c2_v1` (Opt-In `--pro-bitrate`):** `0 B` RX cave — pure `av-cam.bin` Rate-Control tuple boost across 32 4K/HD recording profiles. **Strictly allowed ONLY with `--mode 4k` and `--mode menus-only`** (enforced by launcher & companion apps so it never overlaps `OG_AV_TBL` in `multi` / `5.7k` / `6.9k` / Beyond-5.7K). **Since Wave 10, `--mode multi` includes the same `200M/280M/150M` + `33M` HEVC Proxy natively** (folded into `og_multi_file` / `og_menu`), plus `300M` / `190M` in its 5.7K/6.9K modes — see [`OPEN_GATE_ARCHITECTURE.md`](OPEN_GATE_ARCHITECTURE.md#7-live-in-camera-multi-mode-open-gate-switching---mode-multi).
- **NTSC 4K 30p 4:2:2 10-bit HEVC (Opt-In `--hevc30`):** Reuses verified `hevc25_c2_v1` on **NTSC** modes (`not --pal`, incompatible with `--hevc25` / `--si-hevc` / PAL-only modes) so `XAVC S 4K 30p (29.97p) 4:2:2 10-bit` records HEVC (H.265) cleanly.

---

## 9. 6-Mode Zero-Ghosting ARM64 NEON Cinema Scopes OSD (`scope_osd_c2_v1`, Wave 6–12 — Default-On)

Level 36/37/38 anonymous `mmap` PIC module (`-O2 -fno-strict-aliasing` ARM64 NEON + `1.5 MB` `state_mem`, **`0 B` `appFw.so` RX cave**, opt-out via `--no-scopes`):
- Upgraded in **Wave 12** with **`drain_wgt` `gx[0x310] == 0` full-clear anti-ghosting** + belt-and-suspenders `gfxeng_was_full_clear()` (eliminating the 82.4% partial-widget ping-pong trails), **`PRC L1` low-latency read-only DMA** (`30–36` DMAs FC/Spectrum, `15–18` DMAs WF/VS/Hist; `3×–6×` fewer `/dev/pcidma` ioctls + `prc_cnt` dup-skip), **ARM64 NEON** burst copy, worker-thread `u16 RGBA4444` pre-pack, and NEON HUD-underlay blit across all **6 modes**: `Off` / `Waveform` / `Vectorscope` / `Histogram` / **`False Color` (ARRI/CineAlta Exposure Key, transparent midtones)** / **`IRE Spectrum` (11-band stepped map, row `1537 @ 0x599e0f0`)** + on-screen **IRE Legend Bar**.
- See [`WAVE6_LIVE_SCOPE_OSD.md`](WAVE6_LIVE_SCOPE_OSD.md) for the complete architecture, thread/DMA safety guarantees, and live control mapping.

---

## 10. Live Custom Film Rolls (`film_rolls_c2_v1`, Wave 10–12 — Default-On, `--no-film-rolls`)

Level 36/37/38 module (`41,864 B` PIC block), **0 B** `appFw.so` RX cave, **0 NVRAM**:

- **Menu Path:** `MENU -> Shooting -> Shooting Display -> Film Roll` (Stills & Movie, greyed in Playback). Donor leaf `0x5a22440` (`didx=0x18c=396`, **`LEAF_GRP=387`** proven from `0x3df8d40[396]`), exclusive Angle donor rows **`ALIASES = [1534, 1535, 1536]`** (`0x599dec8`, `0x599df80`, `0x599e038`).
- **Options:** `Stock Sony` (bit-exact restore) · `Fuji/Ricoh 6` · `Kodak/Cine 6` in Creative Look slots `VV2, FL, FL2, FL3, IN, SH`.
- **Wave 11–12 Hardware Fixes:**
  1. **Wave 12 `commits == 0` Root-Cause Fix:** Replaced wrong `LEAF_GRP=383` and shared `Live View Display` rows `1343/1344` (`didx=392 @ 0x5ad0670`) with exact **`LEAF_GRP=387`** and 3 exclusive Angle donor rows `[1534, 1535, 1536]`, restoring `Live View Display` untouched and ensuring ENTER routes straight through `0x1b6ec5c -> 0x3df8d40[396] -> film_commit()`.
  2. Relocated `FL2`/`FL3` `GamTblData` (`3,456 B`) from `0x010ffbc0` to unused `BLK13` zero banks **`0x0179b100..0x0179be80`** (**14 pure-data CP ISP regions** total), updated `0x3528804..0x3528853` converter + `HAITA[0x066b][17..18]` @ `0x4b2ed19`, and added immediate volatile LiveView color refresh (`0x2506ff0`/`0x2506218`, `0` NVRAM).
- Requires `fx3_pack_c2_v3` to reach `FL2`/`FL3` from the Creative Look menu (`--no-fx3` alone triggers a non-fatal warning).

---

## 11. XPAN `65:24` & `2.35:1` Pano Crop Stills + 60 fps Cinema OSD Toast Engine (`xpan_cp_c2_v1` + `xpan_stills_c2_v1`, Wave 10–11 — `--no-xpan`)

- **Menu Path:** `MENU -> Shooting -> Image Quality/Rec -> Pano Crop` (Stills only; donor leaf `0x5a31d60`, Angle donor rows `1531..1533`).
- **Options:** `Off` (bit-exact stock) · `65:24 XPAN` (`7008×2592` FF L) · `2.35:1` (`7008×2976` FF L).
- **Wave 11 Fixes & 60 fps Cinema OSD Toast Engine (`18,184 B` PIC block, `0` extra hooks/steps/NVRAM):**
  1. Fixed stuck-menu freeze by passing `x20` (`gfxeng + 0xb0`) to `libObj + 0x1133e4` `PrepareSwap`, upgraded `read_active_screen_id()` to top-most `ScreenManager` z-order, and added full-screen `OffBitmap` invalidation (`0x12e478`).
  2. Embedded a **60 fps Cinema OSD Toast Engine** rendering eased translucent banners across Stills & Movie LiveView (`RGBA4444` & `ABGR8888`) on first boot and live transitions of Creative Look / Film Roll, Open Gate (all 6 modes), Pano Crop, De-Squeeze, and Stills Film FX / Double Exposure.

---

## 12. Stills Film FX & 33 MP Double Exposure (`stills_fx_c2_v1`, Wave 10–12 — `--no-stills-fx`)

- **Menu Path:** `MENU -> Shooting -> Shutter/Silent -> Stills Film FX` (Stills only) + Stills Custom Key (`C1`/`C2`/`C3` via `Shooting > Shutter/Silent > Stills Film FX`, `0x3e45c1c`, event donor `0x5a535b0`).
- **7 Modes:** `Off` · `35mm Fine` · `35mm Classic` · `35mm 800T+Hal` · `Double Exp` (Shot 1 saved & armed in RAM `<= 48 MB`; Shot 2 blended at full 33 MP `7008×4672` across `main_jpg` + `screen_nail` + `thum_jpg`, then immediately disarmed) · `Anamorph 1.33x` / `Anamorph 1.6x`.
- **Wave 11–12 Hardware & Performance Fixes:**
  1. **Wave 12 ARM64 NEON Codec & Tight-DMM Latency Breakthrough (`14.1 s -> ~1.5–3.0 s` projected on 33 MP Cortex-A53):** Compiled with `-Os -fno-strict-aliasing` + ARM64 NEON enabled: bit-exact 8-way NEON `sfx_idct_8x8` (with DC-only shortcut) & `sfx_fdct_quant_8x8`, 10-bit Huffman LUT, 64-bit SWAR bit-buffer, L1-hot MCU-by-MCU `Path C-Fast` for Fine/Classic with **lossless raw Chroma DCT passthrough** (0 Chroma IDCT/FDCT/resample), hoisted 8-px NEON 800T halation/grain, and **proactive tight-DMM Q-scale (`145%`) + 3-point early overflow pacing** eliminating the wasted 2nd-pass overflow retry.
  2. **BIONZ XR Headerless-SOI (`FF DB`) JPEG Codec + Single `0x34d40f0` Hook:** Detects both `FF D8` (`had_soi=1`) and headerless `FF DB` (`had_soi=0`), intercepts 100% of `appFw.so` stills paths in one `bl` hook (`56 B` RX cave `0x1656300`), supports `48 MB` 33 MP Extra Fine. Shoot **`RAW + JPEG`** to keep an untouched 33 MP `.ARW` alongside every Film-FX `.JPG`.
  3. **Movie ISP Film Grain Audit:** Confirmed BIONZ XR has no hardware film-grain synthesis block in `cpapp-b.bin` Movie YCbCr ISP (only `MBL CCNR` & `PP_DetailLevel`), so organic Movie grain remains outside pure-data ISP table scope.
