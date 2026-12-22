# Wave 15 / 15.1 / 15.2 — `"CINEMA LAB"` Flagship Suite, Master 23-Grid Composition Atlas & High-FPS CinemaScope / Uncropped FF `4K 60p` (ILCE-7CM2 Ver. 2.01)

Wave 15 / 15.1 / 15.2 promotes all flagship Cinema Lab, Master 23-Grid Composition Atlas, and High-FPS tracks into the unified **35-step** `--mode multi` Flagship Suite while maintaining **100% volatile RAM-only safety** (`0` NAND, `0` NVRAM / `Backup_write`, `0` `/usr/data/lut` flash writes, `0` paid Sony commercial license bypasses — paid Custom Grid Lines `5..8` strictly untouched) and full reverse-order Level 38/20/17/14/6 Put-Back to byte-exact stock.

## Wave 15.2 Upgrade — Master 23-Grid Composition Atlas (`frame_guides_c2_v1` v3, `xpan_stills_c2_v1` v2, `cinema_lab[_label]_c2_v1`, 11 Rebuilt `.so` Binaries)
- **Exclusive 48-Row Dead Donor Leaf Upgrade (`didx=0x166`, `leaf_va=0x05a86b50`, `grp=357`, `sid=0x605`, `rbase=0x05a3f828`):**
  - Replaced Wave 15.1's 11-row Leaf 3 (`0x109 / 0x059f9d10`) with Ver. `2.01` `appFw.so`'s sole untouched, 100%-exclusive-`rbase` (`users=1, live=0`), zero-special-case, `>= 23`-row dead `en9=0` leaf (`0x166`, 48 native exclusive rows, using first 23 rows `aliases 1188..1210`; `0x3df8d40[357] == 0x166`, `0 B` new `appFw.so` RX cave). *(Note: 27-row candidates `0x262`/`0x260` were forensically rejected because they share their `rbase` row arrays with live `en9=1` stock leaves `0x261`/`0x25f` and fail `0x3df8d40` ENTER commit resolution.)*
  - Upgraded Custom Key `Tab 0 G12 Marker Display slot[4]` (`0x03e50aa4`) to untouched dead-leaf `0x1fa` event pair **`(0x02160094, 0x02160095)`** (`mid=497 -> 357`, `arr=0x03de06c8`), wired across **34 LiveView shooting screens** with `0` collisions.
- **Complete 23-Item Unified `Composition Grid` Menu (`FG_NGRIDS = 23`, 0-Float Fixed-Point Integer Geometry, 2-Pass Contrast Outline + Warm Ivory-Gold Lines, Auto-Conforming to Active Frame Guide Box or Sensor Viewport, HUD-Preserving, Bit-Idempotent, Clean 2-FB Wipe):**
  - `0: Off` (`1188`), `1: Rule of Thirds` (`1189`), `2: Golden Section` (`1190`), `3: Spiral Section (R)` (`1191`), `4: Spiral Section (L)` (`1192`), `5: Fibonacci Matrix` (`1193`), `6: Dynamic Symmetry` (`1194`), `7: Diagonal Phi Grid` (`1195`), `8: Golden Tri (R)` (`1196`), `9: Golden Tri (L)` (`1197`), `10: Harmonious Tri` (`1198`), `11: Compound Curve (S)` (`1199`), `12: Pyramid` (`1200`), `13: Circular` (`1201`), `14: L-Arrangement` (`1202`), `15: Radial` (`1203`), `16: Diagonal` (`1204`), `17: V-Arrangement` (`1205`), `18: Focal Mass` (`1206`), `19: Cross` (`1207`), `20: Vanishing Point` (`1208`), `21: Framing Depth` (`1209`), `22: Leading Lines` (`1210`).
- **Hub & OSD Compositor Integration:**
  - Updated `cinema_lab_c2_v1` (L19/20) + `cinema_lab_label_c2_v1` (L36/37/38) child #6 from `(0x109, 0x059f9d10)` to `(0x166, 0x05a86b50)`.
  - Updated `xpan_stills_c2_v1` (L36/37/38) with all 23 Composition Grid toast names, expanded dirty-key grid bitfield from 4-bit to 6-bit (`(fg_grid & 0x3Fu) << 24u`) so grids `16..22` never alias `0..6`, and preserved Wave 15.1 Track C `'2BMT'` Film Rolls mailbox + `'2DUH'` Focus Rack LiveView HUD pill behavior 100% untouched.

## Wave 15.1 Field Fixes & Upgrades (4 Tracks, 37 Rebuilt `.so` Binaries)
- **Track A — Cinema Lab Hub & Telemetry (`cinema_lab_c2_v1`, `cinema_lab_label_c2_v1`, `dump_wave10_telemetry.py`):**
  - Fixed Main 1/2 `"J-FINE"` value-string leak under De-Squeeze (`0x3dcc814: 8->1`, `0x1b59914: nop`).
  - Hid duplicate `Image Quality/Rec` `"Cinema Lab"` item (`0x51e4f68: 8->0xb81`, `0x51e4f78: cont_va->0`; `0` `cid=0x008` refs across all 8 tabs) and switched popup screen to generic child-list `scr7001_1004` (`0x2cb, 0x2cb`).
  - Wired **13 children** in Tab 0 G01 & `CONT_008` (adding Track B Leaf 3 `0x109 / 0x059f9d10` `"Composition Grid"`).
  - Fixed `dump_wave10_telemetry.py` 1-session 11/11 Level 36 telemetry readout (`_TelemetryAdapter` + `osn.run_live`).
- **Track B — Golden & Symmetry Composition Grids + Unified OSD Compositor (`frame_guides_c2_v1` v2, `xpan_stills_c2_v1` v2):**
  - Added dedicated Leaf 3 `"Composition Grid"` (`didx=0x109`, `leaf_va=0x059f9d10`, 11 presets: `Off`, `Rule of Thirds`, `Phi Grid`, `Fib Spiral R/L/TR/TL`, `Diagonal Phi`, `Dynamic Sym.`, `Golden Tri R/L`) + Custom Key slot `0x03e50aa4`, conforming to active Frame Guide box or sensor viewport (`0 B` new `appFw.so` RX cave).
  - Unified `xpan_stills_c2_v1` v2 renders solo Composition Grids, Film Rolls `'2BMT'` toast mailbox (`blk+0x34`), and Focus Rack `'2DUH'` bottom-center LiveView armed HUD pill (`blk+0x38`).
- **Track C — Film Rolls Live ISP Refresh & Focus Rack Deferred Auto-Fire (`film_rolls_c2_v1`, `focus_rack_c2_v1`):**
  - `film_rolls_c2_v1`: synchronous Cetus `PID 0x402f` bounce (`ST -> 80 ms -> cur_cl`) to reload `SetupGamParams` live on ISP + `'2BMT'` status toasts guiding Log/PP/slot prerequisites.
  - `focus_rack_c2_v1`: lock-free ScreenManager top-SID reader + **Deferred Menu-Exit Auto-Fire** (arms inside Menu, fires automatically on return to Live View) + `'2DUH'` bottom-center LiveView armed HUD pill + AF-C guard.
- **Track D — Gate 2 Hardware Alignment Fault, `DfeCoreCtrl`, 1080p HD & Recording Parity (`og_multi_*_w15`, `ff60p_*`, `pal50_ff241_lab`, `highfps_scope_*`):**
  - Eliminated Gate 2 synchronous hardware Data Abort (`DFSR=0x001`) in Strongly-Ordered RAM `0x00109000..0x00127fff` via `-mno-unaligned-access`, 8B-aligned `{u32 count, (u32 idx, u32 val)...}` deltas, and 48B 8B-aligned descriptors.
  - Hooked `Camera::DFECore::DfeCoreCtrl` (`0x00873fb0` & `0x00874094`) + mirrored `rec30[0x118] = imx[0x667]` (fixing all 11 DFE/Shading/IBIS/AE callers across Gates 1, 2, and 3).
  - Fixed `og_multi_cp_w15` `0x004c0e1a` `09 d1 -> 08 d1` (1080p HD fix), restored stock `2160` 50p/60p parity in `og_multi_file_w15` (with clean opt-in `--mode menus-only --highfps-scope` for Mode A S35 `4K 2.4:1 @ 50p/60p`), and unified `ff60p_og32_file_c2_v1` with all 251 24p/25p Open Gate writes + full `libmpr` resolver (preserving `24p` OG, `5.7K`/`6.9K` playback, and `og_menu_c2_v1`!).

---

## 1. Five Wave 15 Tracks at a Glance

| Track | Modules (Levels) | Camera Menu / Workflow | Highlights | RAM-only |
| --- | --- | --- | --- | :---: |
| **Track 1 — Pro Scopes v2 & Frame Guides / NEON Matte** | `scope_osd_c2_v1` v2 (L36/37/38), `frame_guides_c2_v1` (L36/37/38), `xpan_stills_c2_v1` v2 (L36/37/38) | `Cinema Lab -> Cinema Scopes`, `Frame Guides`, `Frame Matte`, `Pano Crop` | **9-mode ARM64 NEON Scopes** (`Off / Waveform / Vectorscope / Histogram / False Color / IRE Spectrum / RGB Parade / Traffic Light / Zebra+Focus`) + **Dual-Aspect Cinema Frame Guides** (12 ratios: `2.39:1`, `2.35:1`, `2.00:1`, `1.85:1`, `4:3`, `1:1`, `9:16`, `4:5`, plus dual combos) & **6-step NEON Matte** (`Off / 25% / 50% / 75% / 90% / 100%`), composited at 60 fps alongside the Wave 15 Toast Engine (`xpan_stills_c2_v1` v2). | Yes |
| **Track 2 — `"Cinema Lab"` Main-Menu Hub & 9 Atomic Film Recipes** | `cinema_lab_c2_v1` (L19/20), `cinema_lab_label_c2_v1` (L36/37/38), `film_recipes_c2_v1` (L36/37/38) | **Top-level `MENU -> Cinema Lab` tab** (Tab 0 Group 2 & Container `0x008`, 12 consolidated mod shortcuts) + `Film Recipes` (`didx=0x42f`, 10 rows) | Consolidates all 12 custom cinema/film controls into one dedicated `"Cinema Lab"` menu hub (`0 B` `appFw.so` RX cave; lazy UI-thread `mktext` `"Cinema Lab"` & `"All Cinema & Film Mods"` synthesis via `clab_cond()` + 25 ASLR pointers). **9 Atomic Film Recipes** (`Off`, `Classic Chrome`, `Portra 400`, `Superia 400`, `Cinestill 800T`, `Kodachrome 64`, `Leica M11 Mono`, `Velvia 50`, `Nostalgic Neg`, `Bleach Bypass`) atomically coordinate Film Roll + WB Shift + Stills Film FX with full `0` NVRAM rollback. | Yes |
| **Track 3 — Live S-Log3 `33³` `.cube` RAM MLUT Selector & Single-Shot USB Pusher** | `mlut_ram_c2_v1` (L36/37/38) + host `tools/push_mlut_cube.py` & `tools/ipsx_cube_compiler.py` | `Cinema Lab -> RAM MLUT` (`didx=0x263`, 19 rows) + Movie Custom Key cycle + host `push_mlut_cube.py --cube <file.cube> --slot 1 --go` | **16-slot volatile `mmap` 33³ `.cube` LUT pool** (`0` `/usr/data/lut` flash writes, `0` NVRAM), hooking `appFw.so` LUT loader (`0x3021228`, `0x3021338`, `0x2887b58`). Host `ipsx_cube_compiler.py` compiles standard `17³` or `33³` `.cube` files bit-exact to Sony IPSX 48,128 B binary format and stamps `libJit_mlut_usb_template.so` (`<= 65,520 B`, CRC32-verified) for single-shot live USB injection directly into camera RAM. | Yes |
| **Track 4 — 1:1 Punch-In + Closed-Loop `A<->B` Focus Rack** | `focus_rack_c2_v1` (L36/37/38) | `Cinema Lab -> Focus Rack` (`didx=0x25e`, 11 rows) + Movie Custom Key | Closed-loop **A <-> B programmable Focus Rack** (`Set A`, `Set B`, `Rack A->B`, `Rack B->A`, `1:1 Punch-In`, 5 eased ramp durations `0.5 s .. 4.0 s`), driving native Sony focus-motor IPC with soft cubic ease-in/out and instant manual override (`0` NVRAM). | Yes |
| **Track 5 — High-FPS CinemaScope (`Mode A`) & Opt-In Lab R&D (`Mode B / C / Baseline`)** | **Default:** `og_multi_cp[_pal]_w15_c2_v1` (L16/17), `og_multi_file[_pal]_w15_c2_v1` (L19/20)<br>**Standalone:** `highfps_scope_{cp,file}_c2_v1`<br>**Opt-In Lab:** `pal50_ff241_lab_c2_v1`, `ff60p_lab_c2_v1`, `ff60p_og32_file_c2_v1`, `ff60p_base_c2_v1` | Built into `--mode multi` (`Mode A`); Opt-In CLI flags `--lab-ff60p-baseline`, `--lab-ff60p`, `--lab-ff60p-og32`, `--pal --lab-pal50-ff` | **Mode A (`100%-SAFE GO` — built into `--mode multi`):** S35 `4K 2.4:1` (`3840×1600`) @ `50p/60p` (36 XAVC HS/S/S-I profiles, stock `elst`, 1080p Proxy & S&Q untouched), while relocating NTSC `cp_stock880_lzss` to RW `0x00116000` so RX cave `0x00c2f5c0..0x00c2fc3f` (`1,588 B`) is free for Opt-In Lab R&D!<br>**Opt-In Lab Modes:** Gate 1 `0x0b20` 12-bit Control Baseline (`--lab-ff60p-baseline`), Mode C Uncropped Full-Frame `3.5K -> 4K 60p/50p` `16:9 / 3:2 OG / 2.4:1` (`--lab-ff60p` / `--lab-ff60p-og32`), and Mode B PAL `50p` 95%-FF `2.4:1` (`7008×2784 -> 3840×1600`, `--pal --lab-pal50-ff`). | Yes |

---

## 2. Exact Wave 15 `--mode multi` Step Plan (35 Steps, 1 USB Session)

Apply order guarantees every consumer module loads **before** `Cinema Lab` (`L19 cinema_lab_c2_v1` -> `L37 cinema_lab_label_c2_v1`) and `Film Recipes` (`L37 film_recipes_c2_v1`), and `--put-back` reverses every step in exact LIFO order:

| Steps | Modules | Notes |
| --- | --- | --- |
| `1..13` | `dmmwb4688`, `ogsq[880]`, **`og_multi_cp[_pal]_w15`**, **`og_multi_file[_pal]_w15`**, `lcdfill_c2_v2`, `evffill_c2_v1`, `focusmap_og_c2_v1`, `markers_og_c2_v1`, `play2560_c2_v2`, `avdec_og_c2_v2`, `play57proxy_c2_v2`, `dsqmenu_c2_v2`, `og_menu[_pal]_c2_v1` | Core 6-mode Open Gate + Mode A S35 4K 2.4:1 @ 50p/60p + Universal Playback/Reopen/De-Squeeze/Markers/Focus Map |
| `14..24` | `shutter_dial_c2_v22`, `fx3_pack_c2_v3`, `big6_home_c2_v2`, `cineei_cp_c2_v1`, `cineei_ui_c2_v4`, `main_control_c2_v2`, `sleeper_pack_c2_v1`, `battery_ui_c2_v1`, `big6_pro_c2_v1`, `cinema_pro_pack_c2_v1`, `frontier_cinema_c2_v1` | Full FX3/FX2 Cinema UI, Shutter Angle v22, Cine EI v4, Big6, Main 1/2, Sleepers & Battery UI |
| `25..35` | **`mlut_ram_c2_v1`** -> **`focus_rack_c2_v1`** -> **`frame_guides_c2_v1`** -> **`scope_osd_c2_v1` (v2)** -> `xpan_cp_c2_v1` -> **`xpan_stills_c2_v1` (v2)** -> `film_rolls_c2_v1` -> `stills_fx_c2_v1` -> **`cinema_lab_c2_v1`** -> **`cinema_lab_label_c2_v1`** -> **`film_recipes_c2_v1`** | Wave 15 `"CINEMA LAB"` Flagship Tail (exact reverse on `--put-back`) |

- **New Wave 15 Opt-Out Flags:** `--no-frame-guides`, `--no-film-recipes`, `--no-mlut-ram`, `--no-focus-rack`, `--no-cinema-lab` (passing all 5 reproduces the 29-step Wave 14.1 footprint).
- **Opt-In Mode A & Lab R&D Flags:**
  - `--highfps-scope` (Mode A S35 `4K 2.4:1` `3840x1600 @ 50p/60p` via `highfps_scope_cp` + `highfps_scope_file` + `play2560`/`avdec_og`, requires `--mode menus-only`)
  - `--lab-ff60p-baseline` (Gate 1 `ff60p_base_c2_v1`, allowed on `multi` & `menus-only`)
  - `--lab-ff60p` (Mode C `ff60p_lab_c2_v1`, allowed on `multi` & `menus-only`)
  - `--lab-ff60p-og32` (Mode C `ff60p_lab_c2_v1` + unified `ff60p_og32_file_c2_v1` preserving 24p/25p OG & `og_menu[_pal]`, requires `multi`)
  - `--lab-pal50-ff` (Mode B `pal50_ff241_lab_c2_v1`, requires `multi --pal`)

---

## 3. Exact PowerShell Commands

Set your local environment once per shell (`A7CII_MOD_ROOT` = workspace root holding `a7cii-open-gate-kit-v1`, `a7cii-open-gate-test`, `unpacked_201`):

```powershell
$env:PYTHONDONTWRITEBYTECODE = '1'
$env:A7CII_MOD_ROOT = '<MOD_ROOT>'
$PY = $env:A7CII_PYTHON

# 1. Standard Wave 15.1 "CINEMA LAB" Flagship Suite (35 steps, 6-mode Open Gate + stock 4K 50p/60p parity!)
& $PY -B tools\apply_a7cii_suite.py --mode multi --selftest
& $PY -B tools\apply_a7cii_suite.py --mode multi --go
& $PY -B tools\apply_a7cii_suite.py --mode multi --pal --go      # PAL 25p/50p
& $PY -B tools\dump_wave10_telemetry.py --go                     # Read-only L36 telemetry (all 11 menus in 1 USB session)

# 1b. Opt-In Mode A (100%-SAFE GO): S35 4K 2.4:1 (3840x1600) @ 50p/60p (30 steps)
& $PY -B tools\apply_a7cii_suite.py --mode menus-only --highfps-scope --go

# 2. Single-Shot USB .cube MLUT Push (volatile RAM pool, 0 /usr/data/lut flash writes!)
& $PY -B tools\push_mlut_cube.py --selftest                      # Offline 17^3 + 33^3 compile/stamp/CT6 sim check
& $PY -B tools\push_mlut_cube.py --cube <file.cube> --slot 1 --go
#   (Optional: pass --usb-send --firmware-shown 2.01 to push over live USB Mass Storage/Service Mode in one shot)

# 3. Opt-In Lab R&D Modes (run in strict Bench Gate 1 -> 2 -> 2B -> 3 order, fresh battery pull between gates!)
& $PY -B tools\apply_a7cii_suite.py --mode multi --lab-ff60p-baseline --go   # Gate 1: 0x0b20 12-bit Control Baseline (36 steps)
& $PY -B tools\apply_a7cii_suite.py --mode multi --lab-ff60p --go            # Gate 2: Mode C FF 3.5K->4K 60p 16:9/2.4:1 (36 steps)
& $PY -B tools\apply_a7cii_suite.py --mode multi --lab-ff60p-og32 --go       # Gate 2B: Mode C FF 3:2 OG 60p + 24p OG + og_menu (36 steps)
& $PY -B tools\apply_a7cii_suite.py --mode multi --pal --lab-pal50-ff --go   # Gate 3: Mode B PAL 50p 95%-FF 2.4:1 (36 steps)
```

---

## 4. Physical 4-Step Bench Gate Protocol (Track 5 High-FPS / FF `4K 60p` Lab R&D)

Before treating any `--lab-*` mode as field-ready on physical hardware, validate in this exact 4-step order (cold-boot / 10–15 s battery pull between gates):

1. **Bench Gate 0 — Mode A (`100%-SAFE GO`, included in `--mode multi --go`):**
   - Select a `2.4:1` mode (or apply standalone `highfps_scope_cp_c2_v1` + `highfps_scope_file_c2_v1`), switch to `XAVC HS 4K 60p` (NTSC) / `50p` (PAL) and `XAVC S-I 60p`, record 10 s clips + `1080p` Proxy + `S&Q`.
   - Verify `3840×1600` square pixels, `1080p` Proxy & `S&Q` untouched, native Imola2 playback, and clean reverse Put-Back.
2. **Bench Gate 1 — Instant `0x0b20` 12-Bit Control Baseline (`--mode multi --lab-ff60p-baseline --go`):**
   - Switch to `4K 60p` (NTSC) & `50p` (PAL). Verify full-frame FOV (zero 1.5× crop), zero hangs, clean Real-Time Eye AF lock, accurate `1/120 s` & `1/100 s` exposure, and clean L17 Put-Back without battery pull (proves 100% of the `0x0820` shadow-`ImagerDrvParam` + `ZpdOpb` + `0x00b29ab0` routing stack).
3. **Bench Gate 2 — Mode C Uncropped FF `3.5K -> 4K 60p/50p` (`--lab-ff60p` then `--lab-ff60p-og32`):**
   - Lens-cap black frame at ISO `800` & `3200` (uniform shadows, zero vertical banding/OB offset).
   - Resolution chart vs Gate 1 (`3504 px` vs `2334 px`, `1.5×` linear / `2.25×` pixel detail).
   - Shutter ladder `1/60..1/8000 s` + `1/120 s` (180°) & `1/100 s` (PAL) brightness match vs stock `0x0821`.
   - Full-frame Real-Time Eye AF & Touch Tracking + LSC edge color uniformity.
   - Live `W15_FF60P_REG (0x00117000)` transitions (`16:9` -> `3:2 OG` `0x46460002` -> `2.4:1` `0x46460003` -> `OFF` `0x46460000`) + clean Put-Back.
4. **Bench Gate 3 — Mode B PAL `50p` 95%-FF `2.4:1` (`--mode multi --pal --lab-pal50-ff --go`):**
   - In PAL `4K 50p`, verify `6680×2784 -> 3840×1600` 95%-FF `2.4:1` FOV, zero dual-core L/R seam line, exact `50.000 fps` sync, Eye AF lock, automatic NTSC bypass (`is_pal == 0`), and clean Put-Back.

---

## 5. Wave 15 Memory Map Additions (Zero-Collision Verified)

- **`appFw.so` RX `.rela.dyn` tail (`0x1656000..0x1657dd0`):**
  - `mlut_ram_c2_v1`: `0x16566b0..0x165672b` (`124 B` — 3 LUT-loader trampolines for `0x3021228`, `0x3021338`, `0x2887b58`)
  - `focus_rack_c2_v1`: `0x1656750..0x16567c7` (`120 B` — focus-motor dispatch trampoline for `0x1e79e7c`)
  - `frame_guides_c2_v1`, `film_recipes_c2_v1`, `cinema_lab_c2_v1`, `cinema_lab_label_c2_v1`, `scope_osd_c2_v1` v2: **`0 B`** `appFw.so` RX cave!
- **`cpapp-b.bin` RX tail (`0x00c2f400..0x00c2ffff`) & RW BOOT RAM (`0x00116000..0x0012300f`):**
  - `og_multi_cp_w15` relocates NTSC `cp_stock880_lzss` (`2,026 B`) to RW `0x00116000..0x001167ec`, freeing **`0x00c2f5c0..0x00c2fbf4` (`1,588 B`)** for mutually exclusive Opt-In Lab drivers (`pal50_ff241_lab` / `ff60p_lab` / `ff60p_base`).
  - `0x00117000` (`W15_FF60P_REG`, 4 B RW) + `0x00117040..0x00122fff` (shadow `ImagerDrvParam`, extended 32-entry `ZpdOpb`, custom SPI/CamCore structs; `0` live `ImagerDrvParam` mutation on Put-Back).
- **`libmpr.so` RX tail (`0x2e4700..0x2e4aa0`) & `.bss` tail (`0x459f00..0x459f2b`):**
  - `og_multi_file[_pal]_w15_c2_v1` uses `928 B` (`0x2e4700..0x2e4aa0`, strictly `< play57proxy_c2_v2 @ 0x2e4ac0`, `0` `.rela.dyn` hits) and `8 B` `.bss` (`0x459f00 OG_MODE_REG_LM` + `0x459f04 W15_FF60P_REG`).

---

## 6. Verification Results (Wave 15.2 — Master 23-Grid Composition Atlas + Full Production & QEMU Gate)

- **Host & Cortex-A53 QEMU Unit Tests:** `test_frame_guides_v1` (`5,366/5,366` assertions across all 23 grids: bounding-box containment, exact perpendiculars, Hogarth S-curve 180° symmetry, 5× bit-idempotency, HUD preservation), `test_xpan_stills_v1` (`70,242/70,242` assertions across all 23 grid commits, unique 6-bit `fg_key`, 23 toasts, 2-FB wipe, `'2BMT'` & `'2DUH'`), `test_cinema_lab_v1` (`78/78` assertions) — 100% PASS on both x86-64 host and Cortex-A53 static NEON under WSL2 `qemu-aarch64-static`.
- **Suite 1 (`audit_all_collisions.py`):** **25/25 profiles PASS** (`32` MP + `18` CP + `12` L37 PB = 62 modules; incl. `0x166` Composition Atlas & `0x02160094/95` CK), 0 collisions, 0 guard clashes, 0 `.rela.dyn` overlaps, 100% real Ver. 2.01 stock match.
- **Suite 2 (`verify_all_modes.py`):** **40/40 suite profiles + 28/28 CLI conflict guards + 2/2 warning checks + 14/14 L36 telemetry selftests PASS**.
- **Suite 3 (`verify_og_multi_wave4.py`):** **80/80 `.so` parity & size checks + 12/12 L37 menus + 0 collisions + 0 `__pycache__` PASS**.
- **Suite 4 (`c2_level_run.py --selftest` & CT6/ELF Safety):** **22/22 CLI selftests PASS** across all 11 promoted Wave 15.2 `.so` files on both `kit` & `test`; **568/568 total `kit+test` `.so` files** verified `0` missing CT6 wire & `<= 65,520 B`; all 22/22 promoted `.so` files verified `DT_SONAME=libJit.so`, `0` NVRAM, `0` ADRP/LSE/FP in PIC blocks, and `0` `pwrite64` in L36.
- **Suite 5 (Live WSL2 QEMU AArch64 Smoke `--strict-pins`):** 4/4 key suite matrices PASS (`--mode multi`, `--mode multi --pal`, `--mode menus-only --highfps-scope`, `--mode multi --lab-ff60p`) with `ct6_result_wire_ok()`, live `clab_cond()`, `12/12` L37 leaves incl. **`0x166` (`23/23` transitions + `1+23` runtime `0x01xxxxxx` labels)** (`132` live commits, `171` runtime labels), `11/11` L36 `APPLIED`, clean reverse Put-Back (`appFw .text stock=True`, `CP diff bytes=0`), and Menu Walker **`0 errors / 0 warnings`**.
- **Suite 6 (4-Way Pin Parity + Strict Zero-Leak Repo Audit):** 142/142 4-way pins synced (`test == kit == root == repo`, `0` drift), `0` personal/path leaks, `0` forbidden binaries/headers/`__pycache__`, 100% `ast.parse()` PASS across all Python files.

