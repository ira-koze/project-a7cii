# Wave 25 — ARRI-Style Cinema Textures, Imola2 `--tune-grain`, Astro & Macro Lab, Field Utilities & Deep Earlier-Wave Polish (`ILCE-7CM2`, Ver. `2.01`)

Wave 25 closes every remaining high-impact gap across the Wave 1–24 research blueprints and earlier-wave polish backlog—expanding **Cinema Lab** to **23 live items** (`49` default Flagship steps with Proven `911 ms` Suspend-to-RAM Wake-Heal, `50` with opt-in `--tune-grain`, `19` read-only Level 36 telemetry checks), while maintaining **0 B** new CP/AP RX cave footprint on every new Level 37 module, **0** NVRAM/NAND writes, **0** paid Sony commercial license touches (`0` `LICENSE_TYPE_*`), and **100% untouched** silicon-proven `cp_wake_heal[_pal]_c2_v1` & `scope120p*` binaries.

---

## 1. Track A — ARRI-Style Optical Cinema Textures & Imola2 `--tune-grain`

### 1.1 `cinema_textures_c2_v1` (Cinema Lab Slot `#21`, Levels 36/37/38, `0 B` RX Cave, Default ON)

Decouples Sony's BIONZ XR luminance noise reduction and edge-coring tables from chroma noise reduction so filmmakers can dial organic filmic texture without introducing chroma blotching or touching EVF calibration:

- **Donor Allocation (Zero Collisions across 465 peer headers):** `LEAF_DIDX = 0x0454`, `LEAF_VA = 0x059C1C90`, `LEAF_GRP = 1095`, `LEAF_SID = 0x0811`, `6` exclusive native rows `3405..3410 @ 0x059861A0` (`0` RB-tree rebinds).
- **Strictly Fenced CP RAM Windows (`14` spans, `5,762 B` volatile snapshot inside anonymous `8 KB` RAM buffer):**
  - `MBL YKNR` (`0x01AB153E..0x01AB373E`): 4 pure `u16` gain-curve sub-spans (`4,224 B`).
  - `CAMNRS` (`0x018A3914..0x018A4914`): 4 pure `u16` spatial-NR sub-spans (`1,280 B`).
  - `CalcNrLfnr` (`0x018A8A14..0x018A9214`): 3 pure `u16` LFNR sub-spans (`122 B`).
  - `YAP` (`0x0189B614..0x0189BA14`): 32× `u32` monotonic edge/coring LUT + 4× `u16` thresholds (`136 B`).
- **Hard DMA Fence:** Explicitly rejects any address inside `MBL CCNR` (`0x018AA114..0x018ACB14`) or `OLED EVF` (`0x0227AD94..0x0228324E`) — chroma NR and EVF remain 100% factory stock.
- **6 Optical Profiles:** `K445 Stock` (bit-exact snapshot restore), `G733 Organic 500T` (`10%` YKNR / `15%` CAMNRS / `70%` YAP), `P180 Soft Pro-Mist` (`35%` YKNR / `40%` CAMNRS / `55%` YAP), `D210 Deep Contrast` (shadow-weighted `80%→50%` YKNR / `80%` CAMNRS / `115%` YAP), `S16 Fine Grain` (`20%` YKNR / `25%` CAMNRS / `85%` YAP), and `Restore Stock Now`.
- **Safety & Live Refresh:** Guards every DMA write on `rec_status == 0` (`appFw + 0x7e54c38`, getter `0x285c1e0`), triggers synchronous Cetus ISP refresh via `PID 0x40f3` (`0x34cd848`, `flg=0`), emits priority toasts via `UXMB` v1 (`UX_SRC_TEXTURE = 20u`), and exports `e_restore` at `H + 0x34` for bit-exact Level 38 Put-Back.
- **Verification:** `119/119` Host + WSL2 QEMU AArch64 unit tests PASS, `0` collisions across `465` headers, Layer-1 QEMU + `menu_walker ok=True`.

### 1.2 Opt-In Imola2 `--tune-grain` (`imola_tune_grain_c2_v1`, Levels 19/20, `0 B` Cave, `--tune-grain`)

- **VIPT Cache-Safe `av-cam.bin` Patch (`3` aligned AArch64 instructions inside `ImolaEncStart`):**
  - `0x21ed28`: `ldrb w10, [sp, #0x49]` → `movz w10, #0` (`HevcSaoMode = 0` — disables Sample Adaptive Offset grain smoothing)
  - `0x21ed30`: `ldrb w10, [sp, #0x4a]` → `movz w10, #0xfa` (`DbfAlpha = -6` — softens HEVC loop-filter deblocking)
  - `0x21ed38`: `ldrb w10, [sp, #0x4b]` → `movz w10, #0xfa` (`DbfBeta = -6`)
- **Zero CP Footprint:** Completely disjoint from `cpapp-b.bin` and `cp_wake_heal[_pal]_c2_v1`, so `--tune-grain` stacks cleanly with Proven `911 ms` Wake-Heal (`50` steps on Flagship NTSC/PAL).
- **Verification:** `32/32` Host + QEMU AArch64 tests PASS, Layer-1 QEMU Apply/Re-Apply/Put-Back PASS.

---

## 2. Track B — Astro & Macro Lab (`astro_macro_lab_c2_v1`, Cinema Lab Slot `#22`, `0 B` RX Cave, Default ON)

Combines three freestanding fixed-point (`0` float, `0` libm, `0` NVRAM) field engines under one 8-row Cinema Lab module (`LEAF_DIDX = 0x0057`, `LEAF_VA = 0x05AE7018`, `LEAF_GRP = 87`, `LEAF_SID = 0x0544`, `8` exclusive native rows `362..369 @ 0x05AB2F28`, `MAGIC = 'ASTR'`, `e_hook @ +0x34`, `UX_SRC_ASTRO = 21u`):

1. **Native CP Hardware `>30s` Bulb Intervalometer:** Drives Sony's verified Ver. `2.01` Cetus Bulb Timer (`PID 0x4159`, presets `60s × 25`, `120s × 25`, `300s × 10`), waits cleanly on `STILL_LOCK` / idle state, and automatically doubles the inter-frame cooling gap when live CMOS temperature reaches `≥ 45 °C` for dark-current control.
2. **Automated Optical-DoF `A→B` Focus Stacker:** Reads live lens focal length, aperture, and focus encoder positions (`PID 0x414D` / `0x4175`), calculates step count from true optical Circle of Confusion (`29 µm` FF / `19 µm` APS-C, `70%` standard or `50%` Ultra overlap, clamped `2..99` shots), engages Silent Electronic Shutter via verified live **`PID 0x40CE`** (`0x034CD308`, `{0=Auto, 1=Mech, 2=Elec}` — avoiding dead 0-caller stub `0x40B1`) and volatile MF via `PID 0x4023`, and restores prior shutter/focus modes cleanly on finish or abort.
3. **Real-Time Star HFR / FWHM Focus-Peak Meter:** Samples a `128×128` UYVY luma ROI from live CP PRC descriptors (100% read-only `dir==0` DMA), computes sub-pixel Half-Flux Radius with pure 64-bit integer `isqrt64`, rejects clipped cores (`Y ≥ 250`), plots a 32-sample V-curve ring buffer, and renders in **650 nm pure crimson (`G==0 && B==0`)** via `xpan_stills_c2_v1`'s lock-free peer `OffBitmap` hook (`e_hook @ +0x34`).

- **Verification:** `201/201` Host + WSL2 QEMU AArch64 tests PASS, `0` collisions across `154` headers, Layer-1 QEMU + `menu_walker ok=True` (`1,425` leaves, `0` errors).

---

## 3. Track C — Universal AF Focus Limiter, SD Write Benchmark, Shutter-Close Guard & 23-Child Cinema Lab

- **Universal AF Focus Range Limiter `A–B` (`focus_rack_c2_v1` Row 13, alias `2522`):** Adds a 50 Hz closed-loop software AF Focus Range Limiter working on **any** E-mount lens (even lenses without a physical focus-limiter switch), publishing `lim_active` via `w24_hyp_peer` so `xpan_stills_c2_v1` surfaces an `[AF LIM]` Zone A/D3 HUD indicator. (`319/319` Host + QEMU PASS.)
- **Digital Slate Pro Telemetry + SD Benchmark + Shutter-Close Guard (`digital_slate_c2_v1`):**
  - Clean-room JSON schema `"a7cii.slate.v1"` enriched with live **Sensor Hours-Meter** (`0x7e80880`), **CMOS & Board °C**, and **Pitch/Roll** attitude.
  - **Row 6 (`609`) — In-Camera SD Real-Write Speed Benchmark:** Streams a timed temporary sequential write (`BENCH.TMP`), `fsync`, and `unlinkat`, reporting real sustained `MB/s` via `UXMB` toast with zero residue.
  - **Row 7 (`610`) — 1-Tap Volatile RAM Shutter-Close-on-Power-Off Guard:** Invokes verified `PID 0x4146` cleanly without touching NVRAM. (`103/103` Host + QEMU PASS.)
- **23-Child Cinema Lab Hub (`cinema_lab_c2_v1` + `cinema_lab_label_c2_v1`) & `xpan_stills_c2_v1` Compositor:** Expanded to `23` children (`#21 Cinema Textures 0x0454/0x059C1C90`, `#22 Astro & Macro Lab 0x0057/0x05AE7018`) with full F-11 opt-out compaction, `[AF LIM]` HUD pill, and `astro_macro_lab` peer `OffBitmap` render dispatch (`70,637/70,637` + `100/100` PASS).

---

## 4. Track D — Deep Earlier-Wave Polish (`[P2-01]`, `[P2-03]`, `[P2-04]`, `[P3-01]`, `[P3-02]`, `[AP-UVC]`)

Six earlier-wave modules were hardened and rebuilt under Wave 25 (`19` `.so` binaries, `684/684` selftest + NTSC & PAL Layer-1 QEMU PASS):

| Tag | Module | Wave 25 Upgrade |
| --- | --- | --- |
| **`[P2-01]`** | `dsqmenu_c2_v2` | Playback-mode toggle support, cached preflight halving swipe DMA transactions (`6 → 3`), `5 × 15 ms` busy retry, and `UXMB` confirmation toast (`38,231/38,231` PASS). |
| **`[P2-03]`** | `stills_fx_c2_v1` | `250 ms` burst lock retry, deferred `disarm_pending` 0-leak worker drain, and `UXMB` toasts while preserving Row 9 Per-Stock Grain (`0..9`) & Row 10 `/DCIM/101CLEAN/` clean copy (`12/12` Host+QEMU PASS). |
| **`[P2-04]`** | `film_rolls_c2_v1` | 6-slot `auto_saved_cl` Creative Look restore mapped to verified Ver. `2.01` Creative Look enum IDs (`VV2=4, FL=5, IN=6, SH=7, FL2=17, FL3=18`; `18,057/18,057` PASS). |
| **`[P3-01]`** | `cineei_ui_c2_v4` | Preserves full Focus Peaking sensitivity at clean Low Base ISO 800 (`ei_idx <= 7u`) while retaining high-EI noise stepping (`8,458 + 4,992` PASS). |
| **`[P3-02]`** | `big6_home_c2_v2` | Strictly gates `big6_clr_home_state` on active Movie/Stills shooting modes (`sm == 2 || sm == 3`; `536/536` PASS). |
| **`[AP-UVC]`** | `og_menu[_pal]_c2_v1` | Prologue-guarded `0x288badc` → live `usb_streaming_mode` (`0x7eddbb8`) check enforcing 16:9 safe output during USB-C Webcam streaming + `"UVC ACTIVE * 16:9 SAFE (FILM LIVE)"` toast (`8/8` NTSC & PAL PASS). |

---

## 5. CLI Quick Reference (Wave 25)

```powershell
$env:PYTHONDONTWRITEBYTECODE='1'
python -B tools\apply_a7cii_suite.py --mode multi --lab-ff60p-2f --selftest              # 49-step Flagship + Proven Wake-Heal offline check
python -B tools\apply_a7cii_suite.py --mode multi --lab-ff60p-2f --go                    # Apply 49-step Flagship + Proven Wake-Heal in ONE USB session
python -B tools\apply_a7cii_suite.py --mode multi --lab-ff60p-2f --tune-grain --go       # 50-step Flagship + Opt-In Imola2 --tune-grain (Wake-Heal ON!)
python -B tools\apply_a7cii_suite.py --mode multi --pal --go                             # 49-step PAL Flagship + Proven PAL Wake-Heal
python -B tools\apply_a7cii_suite.py --mode multi --lab-ff60p-2f --af-spot --no-wake-heal --go  # 51-step Flagship + Opt-In Real Spot XS/XL Custom AF
python -B tools\apply_a7cii_suite.py --telemetry all --go                                # Read-only L36 telemetry check (19 menus, 0 RAM writes)
```
