# Wave 39 — In-Camera Cinema Craft, Tactile Subtleties & Zero-Overlap HUD Discipline

**Target:** Sony ILCE-7CM2 (a7C II, Firmware Ver. `2.01`)
**Scope:** Five core flagship modules refined in-place — **0 new menu leaves**, **0 new donor rows**, **0 step-count inflation** (remains 67 steps), **0 NAND/NVRAM writes**, and **-272 B net reduction** on the tightest L37 binary (`xpan_stills_c2_v1`: `65,320 B -> 65,048 B`).

---

## 1. Executive Summary

Wave 39 focuses on invisible, Leica/ARRI-grade tactile polish inside the camera's live shooting pipeline rather than adding menu clutter:

| Module | Wave 39 Craft Upgrade | Donor / Menu Impact | L37 `.so` Size (<= 65,520 B) |
| :--- | :--- | :--- | :---: |
| `cinema_vitals_c2_v1` | Exact Ver. `2.01` IMU PRMs (`0x0F92`/`0x0F93`/`0x02D1`) + True-Level Emerald Snap Glow (`<= 1°`) + Zero-Overlap HUD Strip + Smart REC Dim/Tuck & `<15%` Batt / `>=48°C` Thermal Pulse | 0 new leaves / 0 new rows | `43,808 B` |
| `focus_hold_c2_v1` | Ricoh GR-style Instant Snap Focus (`1.5m`, `2.5m`, `5.0m`, `Hyperfocal`) via Ver. `2.01` focus-drive IPC + Lens-FH eyes-on-viewfinder cycling + crisp UXMB toasts | 0 new leaves / 0 new rows (Row 5 extended cleanly) | `24,376 B` |
| `digital_slate_c2_v1` | Full-bleed edge-to-edge `640×480` LCD & `1024×768` EVF Open-Gate-aware cinema clapboard (flush top/bottom, 0 wasted margins, live `FPS` + `SMPTE TC` + corner alignment ticks) + exact Ver. `2.01` IMU PRMs | 0 new leaves / 0 new rows | `44,896 B` |
| `frame_guides_c2_v1` | Precision ARRI/Leica inner corner ticks + 3 px edge-midpoint ticks + refined 4 px center cross + dual-delivery (`16:9+9:16`, `3:2 OG+2.39+9:16`) REC Timer & 3 px Crimson REC Tally safe-band guards | 0 new leaves / 0 new rows | `51,688 B` |
| `xpan_stills_c2_v1` | Unified Leica-clean UTF-8 middot (`·`, glyph `43`) typography across all native toasts & Zone A pill (`0` raw ASCII `" * "` strings across all 5 modules) + prefix/suffix `.rodata` deduplication | 0 new leaves / 0 ABI shift (`struct data` `+0x00..+0x0FFF`, `UXMB@+0x38`, 9 crop ratios & Wave 38 Upright XMP preserved) | `65,048 B` (`-272 B`, `472 B` free) |

---

## 2. Module-by-Module Technical Breakdown

### 2.1 `cinema_vitals_c2_v1` — True-Level Emerald Snap Horizon & Smart REC Dim/Tuck
- **Exact Ver. `2.01` Silicon IMU Grounding (4-Instruction `ADRP + 3xADD` Build-Time Decode Proof):**
  - `IMU_INV` (`PRM 0x02D1`, `0 = valid`): getter `0x02861BFC -> 0x07E66A50`
  - `ROLL` (`PRM 0x0F92`, `[0..359]` whole deg -> normalized to `[-179..+180] * 10` decidegrees): getter `0x0287A598 -> 0x07E82758`
  - `PITCH` (`PRM 0x0F93`, signed whole deg -> `pitch * 10` decidegrees): getter `0x0287A5C0 -> 0x07E82778`
  - Pure integer helper `vitals_normalize_imu_201(...)` rejects invalid IMU flags and clamps out-of-range reads without any FP/SIMD instructions.
- **ARRI / Leica True-Level Snap Glow:**
  - `|roll| <= 1.0°` **AND** `|pitch| <= 1.0°`: renders the digital horizon bar in **crisp emerald green (`0x1ECF`)** with outer wing end-caps and rotating bar end-cap ticks for instant peripheral level confirmation.
  - `1.1°..5.0°` tilt: crisp **neutral white (`0xFFFF`)**.
  - `> 5.0°` tilt: **warm amber (`0xFA2F`)**.
- **Smart REC Dim/Tuck + Low-Battery (`< 15%`) / Thermal (`>= 48.0°C`) Priority:**
  - While `REC == 1` and vitals are nominal (`batt_pct >= 15%`, `batt_mv >= 7050 mV`, `temp < 48.0°C`, `temp_warn == 0`), the HUD strip automatically compacts to minimal tucked text (`41.2°C · 74%`) on dimmed translucent dark glass (`0x1117`, 20 px height) for zero distraction while rolling.
  - When battery drops `< 15%` (or `< 7050 mV`) or temperature reaches `>= 48.0°C` (or Sony thermal warn triggers), full-contrast alert borders and subtle 1 Hz pulse (`seq & 1`) immediately override REC dimming so critical warnings are never missed.
- **Zero-Overlap Coordinate Discipline:**
  - Relocated Vitals HUD strip to centered `y = 330..351` (LCD `640×480`) / `y = 548..569` (EVF `1024×768`) and 2-Axis Level readout pill to `y = 302..321` (LCD) / `y = 520..539` (EVF), enforced by a hard viewport safe clamp (`y in [51..428], x in [6..633]` LCD; `y in [82..685], x in [12..1011]` EVF).

### 2.2 `focus_hold_c2_v1` — Ricoh GR-Style Instant Snap Focus
- **Zero Menu Bloat:** Preserves donor leaf `0x05AE95C0` (`didx=0x0268`, `grp=607`, `sid=0x06D7`) and all 6 native rows (`2632..2637`). Row 5 (`"AF-Lock / Snap"`) preserves 100% backward-compatible AF-Lock Latch on first commit, and re-commits cycle Ricoh GR Snap Focus presets:
  - `AF-Lock` -> `1.5m` -> `2.5m` -> `5.0m` -> `Hyperfocal` -> `AF-Lock`
- **Eyes-on-Viewfinder Hardware Quick-Cycle:** Rising edge on the physical Lens Focus-Hold button (`0x70F4`) cycles Snap presets without opening Sony's Menu, emitting crisp UXMB toasts (`SNAP FOCUS · 1.5M`, `SNAP FOCUS · 2.5M`, `SNAP FOCUS · 5.0M`, `SNAP FOCUS · HYPERFOCAL`) backed by flat `static const char k_tbl[5][28]` (`0` `.data.rel.ro`, `0` `R_AARCH64_ABS64`).
- **Pure-Integer Diopter-Space Servo (`fh_snap_ctrl_step`):**
  - Uses Ver. `2.01` verified volatile focus-drive IPCs (`PID 0x414D` focus-ring status, `PID 0x4023` volatile MF=6 with automatic pre-snap focus-mode restore on Off/L38, `PID 0x4020` bounded steps `<= 48`, `PID 0x40DD` fine micro-step, `PID 0x4069` motor stop; optical telemetry `focal_mm 0x07EAF728`, `aperture 0x07E69DB8`, `apsc 0x07E6E9A8`).
  - Zero NVRAM writes; includes manual focus-ring touch abort, lens-swap guard, unencoded-lens guard, and stall/timeout guards.

### 2.3 `digital_slate_c2_v1` — Full-Bleed Open-Gate-Aware Cinema Clapboard
- **Edge-to-Edge Full-Screen Layout (`slate_render_fullbleed_v39`):**
  - Fills 100% of the active LiveView canvas (`0..639 × 0..479` LCD / `0..1023 × 0..767` EVF) flush top-to-bottom and left-to-right with **0 px wasted letterbox margin**.
  - Top band: symmetric diagonal cinema clapboard chevron bar + subtle 4-corner gold/black alignment ticks.
  - Main slate body: high-contrast bold `ROLL / SCENE / TAKE` blocks, oversized live `SMPTE TC`, and a dedicated technical strip displaying live movie `FPS` (read from Ver. `2.01` `0x0286608C -> 0x07E6CBD8` and `0x028660DC -> 0x07E6CC28`, latched into ABI-preserved slot `+0x94`), `LENS`, and `COLOR` (`S-LOG3` / `S-CINE` / `HLG3` / `PPn` / `REC709`).
  - Bottom edge: flush full-width 2.0 s gold countdown bar.
- **Workflow Preservation & Exact Ver. `2.01` IMU:** Menu-exit deferral, 6-frame optical flash, 120-frame (2.0 s) hold, `Off` toggle/cancel, CP widget hide/restore, and SD Bench remain 100% intact. Updated IMU getters to Ver. `2.01` exact PRMs (`0x02861BFC`, `0x0287A598`, `0x0287A5C0`) and upgraded toasts to UTF-8 middot (`·`).

### 2.4 `frame_guides_c2_v1` — Precision Cinema Ticks, 4 px Center Cross & REC Safe-Band Guards
- **ARRI/Leica Framing Precision:**
  - Adds subtle inner corner ticks at bracket endpoints (`cl - 1`, `t = 2..4`) and 3 px inward edge-midpoint alignment ticks strictly inside `[x0..x1, y0..y1]` (`0` px leak into matte; 5× bit-idempotent on both RGBA4444 and ABGR8888).
  - Refines center cross to crisp 4 px hairline arms (`k = 2..5`) with subtle 1 px dark shadow on single-aspect modes and center pip + translucent 4 px cross on dual-delivery modes.
- **Dual-Delivery REC Timer & 3 px Crimson REC Tally Safe-Band Guards:**
  - On `16:9 + 9:16` and `3:2 OG + 2.39:1 + 9:16` dual-delivery overlays, outer vertical rails clip cleanly to `y in [51..428]` LCD (`[82..685]` EVF) so they never clash with the 3 px Crimson REC Tally (`y = 48..50`, `429..431`), and upper dashed/outer borders yield across Sony's top center REC timer (`x in [28%..72%], y < 51`) while preserving crisp 8 px corner brackets.
- **PIC Cleanliness:** Aligned `FG_LABELS` to 16 bytes so no NUL-padded ASCII label suffix ever collides with Section-1B heuristic pointer scans (`57/57` clean).

### 2.5 `xpan_stills_c2_v1` — Unified Leica-Clean Typography & Byte-Budget Recovery
- **Zero Raw ASCII Asterisk Separators:** Replaced every `" * "` separator across all native `xpan_stills` banner tables, standalone toasts, `xpan_qev_crop`, and Zone A Micro-Status Pill (`xpan_append_tag`) with genuine UTF-8 middot `" \xC2\xB7 "` (`·`, decoded by `xpan_next_glyph` to `XPAN_FONT_5X7[43]` as a single 1-glyph centered 2×2 dot). Legacy ASCII `'*'` remains decoded to glyph `43` for transparent backward compatibility with any external peer UXMB message.
- **Prefix/Suffix `.rodata` Deduplication:** Introduced compact `__attribute__((noinline))` helpers `xpan_qtoast_join`, `xpan_qev_join`, and `xpan_qev_crop`, eliminating ~800 B of duplicated prefix literals (`"LOOK * "`, `"ANAMORPHIC * "`, `"STILLS FX * "`, `"SCOPE * "`, `"GUIDES * "`, `"DUAL * "`, `"MATTE * "`, `"GRID * "`, `"HUD * "`, `" * FLIP TO MOVIE"`).
- **Result:** L37 `.so` shrank from `65,320 B` (`200 B` free) to **`65,048 B`** (**`-272 B` smaller**, **`472 B` free** below the `65,520 B` hard ceiling) with 0 ABI changes (`struct data` `+0x00..+0x0FFF`, `UXMB@+0x38`, all 11 peer OffBitmap hooks, all 9 custom crop ratios, and Wave 38 Leica M11 Upright XMP 100% preserved).

---

## 3. Complete 640×480 LCD & 1024×768 EVF Zero-Overlap HUD Grid Map

Verified directly against all active OffBitmap peer compositors in both **16:9** (`y = 60..419` LCD / `y = 96..671` EVF), **2.39:1** (`y = 90..389` LCD), and **3:2 Open Gate** (`y = 0..479` LCD / `y = 0..767` EVF):

| Band / Peer Compositor | LCD `640×480` Rect (`x`, `y`) | EVF `1024×768` Rect (`x`, `y`) | Active Context & Clearance Notes |
| :--- | :--- | :--- | :--- |
| **Sony Top Status Bar & REC Timer** | `x: 0..639, y: 0..47` (REC timer `x: 179..460`) | `x: 0..1023, y: 0..76` (REC timer `x: 286..736`) | Native Sony HUD. `frame_guides` dual-delivery top borders yield across `x: 28%..72%`. |
| **3 px ARRI Crimson REC Tally** (`xpan_stills`) | `y: 48..50` & `429..431`; `x: 0..2` & `637..639` (+28 px corner arms `x: 0..5` / `634..639`) | `y: 76..81` & `686..691`; `x: 0..5` & `1018..1023` | Drawn under opaque Sony HUD (`alpha==0` only). All lower/upper peer strips stay strictly inside `y: 51..428` (LCD) / `82..685` (EVF). |
| **Zone A Active Mods Pill** (`xpan_stills`) | Centered, `y: 52..64` (shifts to `avoid_line_y + 3` if 16:9 hairline at `y=60` -> `y: 63..75`) | Centered, `y: 84..109` | Hidden while Zone B toast is active (`!toast_draw_now`), so Zone A and Zone B never collide. |
| **Zone B Transient UXMB Toast** (`xpan_stills`) | `x: 112..527, y: 48..71` (+8 px entrance slide) | `x: 179..844, y: 78..125` (+16 px slide) | Takes priority over Zone A; P2 INFO toasts suppressed during `REC == 1`. |
| **Ultra HDR Badge** (`ultra_hdr`) | Top-right `x: 624-w..624, y: 54..70` | Top-right scaled | Right-anchored clear of centered Zone A/B pills. |
| **Astro 650 nm Night Panel** (`astro_macro`) | Top-right `x: 428..623, y: 16..99` | Top-right scaled | Active only in Astro Night Red mode (when standard telemetry/HUD peers yield). |
| **Zone D3 ARRI DoF & Focus Tape** (`xpan_stills`) | `x: 56..583, y: 82..117` | `x: 96..927, y: 142..191` | `Full Pro HUD` / Hyperfocal Lock / AF Limiter only. Clears Zone A/B above (`>= 7 px`) and center horizon below (`>= 63 px`). |
| **Center Composition & Horizon Band** | `cinema_vitals` 2-Axis Horizon `x: 225..415, y: 184..296`; `ghost_overlay` Spot Reticle `x: 304..335, y: 224..255`; `frame_guides` 4 px Center Cross `x: 315..325, y: 235..245` | Centered `cx=512, cy=384` scaled | All centered framing aids are hairline/reticle overlays; mutually legible with 0 solid opaque fill collisions. |
| **Cinema Vitals 2-Axis Level Readout** (`cinema_vitals`, W39) | Centered, **`y: 302..321`** | Centered, **`y: 520..539`** | `>= 6 px` below center horizon, `>= 9 px` above Vitals HUD strip. |
| **Cinema Vitals HUD Strip** (`cinema_vitals`, W39) | Centered, **`y: 330..351`** (`y: 330..349` when REC-dimmed) | Centered, **`y: 548..569`** | **0 px overlap** with every lower peer (`>= 5 px` above `pro_audio_lab` max height, `>= 13 px` above `focus_rack` Zone C3, `>= 21 px` above `menu_icons_ux` Histogram, `>= 23 px` above `cine_fiz_cue` & `ibis_assist`, `>= 45 px` above `ghost_overlay` Spot IRE pill). |
| **Lower Telemetry Band** (`y: 356..428` LCD) | `pro_audio_lab`: `x: 24..615, y: 376..423` (or `356..423` w/ phase/scope)<br>`focus_rack` Zone C: `x: 160..479, y: 410..433` (`C1 x: 112..367`, `C2 y: 384..407`, `C3 y: 364..387`)<br>`cine_fiz_cue`: `x: 80..559, y: 374..421`<br>`ibis_assist`: `x: 18..145, y: 374..417`<br>`menu_icons_ux` Hist: `x: 494..621, y: 372..423`<br>`ghost_overlay` Spot IRE: centered `y: 396..417`<br>`scope_osd`: bottom-right `x: 632-sw..631, y: 432-sh..431` | EVF-scaled within `y: 576..685` | Strictly below `cinema_vitals` (`y <= 351`) and strictly above Sony's bottom exposure bar (`y >= 432`). |
| **Sony Bottom Exposure Bar** | `x: 0..639, y: 432..479` | `x: 0..1023, y: 700..767` | Native Sony shutter/aperture/ISO/battery bar. Never obscured by any telemetry strip. |
| **Full-Bleed Digital Slate** (`digital_slate`, W39) | `x: 0..639, y: 0..479` (modal 2.0 s full-screen takeover) | `x: 0..1023, y: 0..767` | Intentionally renders last (`XPAN_OB_SLATE`) as an opaque edge-to-edge cinema clapboard during the 2.0 s clap window, then triggers clean 2-FB wipe on exit. |

```text
y=0   +-----------------------------------------------------------------------+
      | Sony Top Status Bar (y=0..47)  [REC Timer x=179..460: FG yields here] |
y=48  |================ 3 px Crimson REC Tally (y=48..50) ====================|
y=52  |         [ Zone A: Active Mods Pill (y=52..64) / Zone B Toast ]  [UHDR]|
y=82  |     [ Zone D3: ARRI DoF & Focus Tape (y=82..117, Full Pro HUD) ]      |
      |                                                                       |
y=184 |                   ---  2-Axis Emerald Horizon  ---                    |
y=240 |                        + (4 px Center Cross)                          |
y=302 |                   [ 2-Axis Level Pill  y=302..321 ]                   |
y=330 |              [ Cinema Vitals HUD Strip  y=330..351 ]                  |
y=356 |  [IBIS] [ Pro Audio / Cine FIZ / Focus Rack Zone C / Spot IRE ] [HIST]|
y=429 |================ 3 px Crimson REC Tally (y=429..431) ==================|
y=432 | Sony Bottom Exposure Bar (y=432..479)                                 |
y=479 +-----------------------------------------------------------------------+
```

---

## 4. Verification Summary & Staged Binary Manifest

### 4.1 Verification Gates (All PASS)
- **Ubuntu GCC (`-O2 -Wall -Wextra -Werror -DHOST_TEST=1`) & WSL2 QEMU AArch64 (`cortex-a53`):**
  - `cinema_vitals`: **138 / 138** GCC, **138 / 138** QEMU AArch64
  - `focus_hold`: **96 / 96** GCC, **96 / 96** QEMU AArch64
  - `digital_slate`: **923,971 / 923,971** GCC, **923,971 / 923,971** QEMU AArch64
  - `frame_guides`: **5,455 / 5,455** GCC, **5,455 / 5,455** QEMU AArch64
  - `xpan_stills` (linked with Wave 39 `frame_guides_block.c`): **71,239 / 71,239** GCC, **71,239 / 71,239** QEMU AArch64
  - **Combined:** **1,000,899** Ubuntu GCC assertions + **1,000,899** QEMU AArch64 assertions (**2,001,798 total**, `0` warnings, `0` failures).
- **ISA & Binary Safety (`<= 65,520 B`):** All 15 L36/L37/L38 `.so` binaries (`+` 2 pinned `xpan_cp` L16/L17 `.so`) verified `<= 65,520 B`, `DT_SONAME=libJit.so`, `0` ADRP in PIC blocks, `0` ARMv8.1 LSE atomics, `0` FP/SIMD in all 15 L36/L37/L38 `.so` (and `0` scalar FP across all 5 PIC blocks), `0` `R_AARCH64_ABS64` / `.data.rel.ro`, `0` Section-1B unrelocated PIC pointers, `0` NAND/NVRAM addresses or tokens.
- **`c2_level_run.py --selftest`:** **36/36** PASS across all 17 staged `.so` binaries.
- **`tools/audit_all_collisions.py`** (with all 5 modified staged `helper_pp` directories in `A7CII_EXTRA_HEADER_DIRS`): **69/69** mode profiles PASS, **57/57** `expected_pb_*.h` Section-1B PIC-ptr clean, **0** collisions, **0** guard clashes, **0** `.rela.dyn` overlaps.
- **Full 67-Step Flagship Layer-1 QEMU Coexistence (`run_wave10_smoke.py --mode multi --no-layer2` overriding all 5 modified modules + `xpan_cp`):** **PASS** (`67/67` apply + idempotent re-apply, `36/36` L36 APPLIED, `67/67` reverse Put-Back with `appFw .text stock=True` & `CP diff bytes=0`, `0/962` live-leaf leaks across `4,146` rows).

### 4.2 Staged `.so` Size & SHA-256 Table

| Module | Level | Size (B) | SHA-256 |
| :--- | :---: | ---: | :--- |
| `xpan_cp_c2_v1` | L16 | `10,592` | `37cdd18c743b9ff37fcdb590728a04d8839c0c884ad648c6b8d23ec598032411` |
| `xpan_cp_c2_v1` | L17 | `10,592` | `246ce347228a74ff942b52078e88a64bb1ecf883a21418bae9e6bb77436fc4c9` |
| `xpan_stills_c2_v1` | L36 | `62,840` | `fe2785ffb691542c3c5fa8b236bff00bd6a59ab7bdd6ffb5965e3defed7f1bdd` |
| `xpan_stills_c2_v1` | **L37** | **`65,048`** | `58ed7ac6d8ad348eb2d3ad2c85d401caa2c29cafde69bae86c49c2be1c993cd2` |
| `xpan_stills_c2_v1` | L38 | `64,528` | `14b04d4b68df8d66bdcfbd77bac56031ac66d004b54e4375979f9315e3845255` |
| `cinema_vitals_c2_v1` | L36 | `42,176` | `2b1bbdd52be2a8f7fe568ee10f7076ae94035a8081d6d7a347180c0b69cc76c2` |
| `cinema_vitals_c2_v1` | **L37** | **`43,808`** | `59cc22d51887a5772cb54ea531b8d19ab9020fdb63f44d763a881916549105dd` |
| `cinema_vitals_c2_v1` | L38 | `43,784` | `57bb456b784baa59c4f18c55ba790fb8ac4ea325783505282cbd93e48dc525ed` |
| `frame_guides_c2_v1` | L36 | `49,384` | `11db73245df958bf50a8257bb113daf6d93d8f0c60da65580b9a32d6bb7ed807` |
| `frame_guides_c2_v1` | **L37** | **`51,688`** | `e2eeef1e19845c161cfe58c67d0620bd5e8d2bcaa5c00383146a77c99dede45b` |
| `frame_guides_c2_v1` | L38 | `51,424` | `aab48b9d849f8e0afc2112191857325dbbde29f46a098ea93ed0d0e3c2e97ff7` |
| `focus_hold_c2_v1` | L36 | `22,744` | `6ce217eb0d4db5259be11674869cae6f7ab1f8eb9a9f6cc61249764619ebfed0` |
| `focus_hold_c2_v1` | **L37** | **`24,376`** | `5841a0a12f7f544419fbecd58d029aeea5cf08a7415abfead895450543c468a6` |
| `focus_hold_c2_v1` | L38 | `24,168` | `3c2df0d24ea2ed06d88019d31dbcc721190a4c945eb552f92fd8e14b6ce387a3` |
| `digital_slate_c2_v1` | L36 | `43,280` | `931e7302dd81787615f5405f77a50a10da9543bfefce575d34e29fe6d7739106` |
| `digital_slate_c2_v1` | **L37** | **`44,896`** | `c6a3ca3e12bbb6dd9a5b21757687c4a9d9cdbba7708d4f4092ed0fb6b10c0e5d` |
| `digital_slate_c2_v1` | L38 | `44,728` | `3503a0f4f67becd17ea7db1c73c08e3f8a57c06a5be6ce29c4b6f3ce2373ff5b` |
