# Wave 27 — IMX710 29.97p / 30p Open Gate Silicon Oracle Assault & `motion_lab_c2_v1`

**Target:** Sony ILCE-7CM2 (a7C II), Firmware Ver. `2.01` (IMX710 33 MP Exmor R CMOS + BIONZ XR ARMv7-R CP + AArch64 Cortex-A53 AP + Imola2 VENC)  
**Scope:** Strictly volatile RAM-only (`0` NAND/NVRAM writes, `0` paid commercial license flag touches, `<= 65,520 B` per `.so`, `DT_SONAME=libJit.so`, `0` ADRP, `0` ARMv8.1 LSE, `0` floating-point arithmetic in PIC blocks).

---

## 1. Executive Summary

Wave 27 answers two major open frontiers for the Sony a7C II (Ver. `2.01`):

1. **Challenging the "30p Open Gate Crashes" Assumption via Concrete ARMv7-R Silicon Oracle Assault (`verify_30p_oracle_assault.py`):**
   - Running the unmodified Concrete ARMv7-R Silicon Oracle (`cp_oracle.py`, Invariants **A–P**) across all 11 NTSC `29.97p` / `59.94p` candidates reveals the **exact physics boundary** behind why naive `ogsq880` crashes at `29.97p` — AND proves **two genuine positive-margin `29.97p` Full-Frame paths** that pass `16/16` Invariants A–P with `0` errors and `0` warnings:
     - **Path (a) — PRIMARY WINNER (BUILT: `og30p_4k_cp_c2_v1` + `og30p_4k_file_c2_v1`):** **100% Full-Frame 4K 3:2 Open Gate (`3840×2560 @ 29.97p`, 10-bit 4:2:2 XAVC HS/S/S-I)** driven by IMX710 11-bit 8-lane `MODE_SEL=0x08` (`3504×2328`, `r0005=0x00` **ZERO V-ROI**, Gate 2G silicon-proven SPI & Dual-Core L/R head!): `T_ro = 12.411 ms` vs `33.367 ms` frame budget -> **`+20.956 ms` (`+4,238` lines) readout margin**, `37.2%` duty cycle, `ZAF_ALT = 2581 << 6748`, Imola2 `294.6 MP/s` (`+70.4%` headroom), stock `DmmCfg 0x57f`, `0` VMAX/HMAX violations!
     - **Path (b) — PROVEN IMPOSSIBLE WITHOUT ZAF_ALT OVERFLOW (HONESTLY PARKED):** Unbinned 12-bit `7008×4672` (`3:2`) @ `29.97p`:
       - At stock `H=500.500, V=4800`: **`T_ro = 33.895 ms > 33.367 ms` (`-528 µs` / `-76` lines hard readout overflow, `101.6%` duty)** — exact root cause of why naive `ogsq880` crashes at 30p!
       - Even pushed all the way to the absolute IMX710 12-bit SLVS-EC physics floor (`H=488.000, V=4923`, `1008 MP/s`): `T_ro = 33.048 ms` (`+318 µs` / `+47` lines, `99.0%` duty), **but `ZAF_ALT = 4955 > VMAX_eff = 4923` STILL OVERFLOWS BY `+32` LINES (`+217 µs`: `4955 × 488 / 72 MHz = 33.584 ms > 33.367 ms`)!** Both `4K 3:2` and `5.7K 3:2` 12-bit unbinned `@ 29.97p` hit this identical hard silicon wall and are therefore **not shipped**.
     - **Path (c) — SECONDARY LAB WINNER (BUILT: `scope30p_12b_cp_c2_v1` + `scope30p_12b_file_c2_v1`):** **12-bit Unbinned 7K-Oversampled Full-Frame 4K `2.40:1` CinemaScope (`3840×1600 @ 29.97p`)** via `MODE_SEL=0x02` 30-block V-ROI (`r0005=0x05`, `act = 7008×2880`) at **100% STOCK `H=500.500, V=4800`** (zero sensor overclock!): `T_ro = 21.132 ms` vs `33.367 ms` -> **`+12.234 ms` (`+1,760` lines) margin**, `63.3%` duty, `ZAF_ALT = 3075 << 4800`, Imola2 `184.1 MP/s` (`+81.5%` headroom), `0` codec level bumps, stock `DmmCfg 0x57f`. *(Honest physical-bench caveat: `r0005=0x05` V-ROI on `MODE_SEL=0x02` awaits Gate 3 physical silicon confirmation; `5.7K/6.9K 2.40:1 @ 29.97p` share the same `+12.234 ms` sensor envelope and require `UseCore=2`, `HEVC L6.0`, Row 3 memory reorder `{0x477, 0x486, 0x474, 0x47a}`, and `dmmwb4688`.)*
2. **In-Camera Computational Photography Engine (`motion_lab_c2_v1`, L36/37/38, Cinema Lab Slot `#25`, `UX_SRC_MOTION = 24u`, `0 B` RX Cave):**
   - Deployed on 100%-exclusive disabled Ver. `2.01` donor leaf **`0x05AF3EA8` (`didx=0x044b >= 0x200`, `grp=1086 < 1425`, `sid=0x0808`, 7 exclusive iconless rows `3377..3383` @ `0x05A91BE0`, `0` RB-tree rebinds, `0` overlaps across `252` peer `appFw.so` headers)**.
   - Ships **Zero-ND Smooth Reflection (`8 / 16 / 32` Silent E-Shutter frames -> ARM64 NEON pure-integer stacker -> `/mnt/sd0/DCIM/102MOTN/MOTNxxxx.JPG`, originals untouched, zero libc heap, anonymous `mmap` scratch unmapped on finish!)**, **Holy-Grail Day-to-Night Exposure-Ramping Timelapse (Sunset & Sunrise `1/3 EV` hysteresis-damped ramp + `>30s` Auto-Bulb `PID 0x4159` handoff + `>= 45 °C` thermal throttle / `>= 55 °C` abort)**, and **Focus-Bracketed Hypertimelapse** with guaranteed **Abort & Restore Stock**.

---

## 2. Concrete ARMv7-R Silicon Oracle Assault Matrix (`29.97p / 30p`)

All 11 configurations below were executed through the unmodified Concrete ARMv7-R Silicon Oracle (`cp_oracle.py` + `evaluate_invariants_a_through_p`, Ver. `2.01` `cpapp-b.bin` + `DmmCfg.bin` + `av-cam.bin`, `verify_30p_oracle_assault.py` -> `out/wave27_30p_oracle_results.json`):

| Case | Configuration (`mode_id`, ADC, `MODE_SEL`, `r0005`) | Active Window | `H_avg` / `VMAX_eff` | `T_ro` (`S3`) vs Budget | Readout Margin | Duty | `ZAF_ALT` vs `VMAX` | VENC (`MP/s`, Headroom) | Oracle Verdict | Status |
|---|---|---|---|---|---|---|---|---|---|---|
| **S0** | Stock `0x0880` 4K `29.97p` 16:9 (`12b`, `0x10`, `0x04`) | `7008×3942` | `500.500` / `4800` | `28.668 / 33.367 ms` | `+4.699 ms` (`+676L`) | `85.9%` | `4181 <= 4800` | `3840×2160` (`248.6`, `+75.0%`) | **PASS (0E/0W)** | Baseline |
| **A1** | **Path (a) 4K 3:2 OG `@29.97p` (`11b 8L`, `0x08`, `0x00`)** | **`3504×2328`** | **`356.017` / `6748`** | **`12.411 / 33.367 ms`** | **`+20.956 ms` (`+4,238L`)** | **`37.2%`** | **`2581 << 6748`** | **`3840×2560` (`294.6`, `+70.4%`)** | **PASS (0E/0W)** | **BUILT (`og30p_4k`)** |
| **A2** | Path (a) 4K 3:2 OG `@59.94p` (`11b 8L`, `0x08`, `0x00`) | `3504×2328` | `356.017` / `3374` | `12.411 / 16.683 ms` | `+4.272 ms` (`+864L`) | `74.4%` | `2581 <= 3374` | `3840×2560` (`589.2`, `+40.7%`) | **PASS (0E/0W)** | Gate 2G Parity |
| **A3** | Path (a) 5.7K 3:2 `@29.97p` on `3504×2328` (`11b`, `0x08`) | `3504×2328` | `356.017` / `6748` | `12.411 / 33.367 ms` | `+20.956 ms` (`+4,238L`) | `37.2%` | `2581 << 6748` | `5760×3840` (`662.9`, `+33.3%`) | PASS (sensor) | Not native 5.7K (`1.64×` upscale) |
| **B1** | Path (b) 4K 3:2 12b `@29.97p` **STOCK H** (`12b`, `0x02`, `0x00`) | `7008×4672` | `500.500` / `4800` | `33.895 / 33.367 ms` | **`-0.528 ms` (`-76L`)** | **`101.6%`** | **`4955 > 4800` (`+155L`)** | `3840×2560` (`294.6`, `+70.4%`) | **FAIL (2E/1W)** | Proves `ogsq880` crash! |
| **B2** | Path (b) 4K 3:2 12b `@29.97p` Tightened (`H=490.286`) | `7008×4672` | `490.286` / `4900` | `33.203 / 33.367 ms` | `+0.163 ms` (`+24L`) | `99.5%` | **`4955 > 4900` (`+55L`)** | `3840×2560` (`294.6`, `+70.4%`) | **WARN (0E/1W)** | ZAF_ALT overflow (`+375 µs`) |
| **B3** | Path (b) 4K 3:2 12b `@29.97p` **H=488 Floor** (`1008 MP/s`) | `7008×4672` | `488.000` / `4923` | `33.048 / 33.367 ms` | `+0.318 ms` (`+47L`) | `99.0%` | **`4955 > 4923` (`+32L`)** | `3840×2560` (`294.6`, `+70.4%`) | **WARN (0E/1W)** | Hard physics wall (`+217 µs` over) |
| **B4** | Path (b) 5.7K 3:2 12b `@29.97p` **H=488 Floor** (`1008 MP/s`) | `7008×4672` | `488.000` / `4923` | `33.048 / 33.367 ms` | `+0.318 ms` (`+47L`) | `99.0%` | **`4955 > 4923` (`+32L`)** | `5760×3840` (`662.9`, `+33.3%`) | **WARN (0E/1W)** | Same wall + `dmmwb4688` |
| **C1** | **Path (c) 4K 2.40:1 12b `@29.97p` STK H (`12b`, `0x02`, `0x05`)** | **`7008×2880`** | **`500.500` / `4800`** | **`21.132 / 33.367 ms`** | **`+12.234 ms` (`+1,760L`)** | **`63.3%`** | **`3075 << 4800`** | **`3840×1600` (`184.1`, `+81.5%`)** | **PASS (0E/0W)** | **BUILT (`scope30p_12b`)** |
| **C2** | Path (c) 5.7K 2.40:1 12b `@29.97p` STK H (`12b`, `0x02`, `0x05`) | `7008×2880` | `500.500` / `4800` | `21.132 / 33.367 ms` | `+12.234 ms` (`+1,760L`) | `63.3%` | `3075 << 4800` | `5760×2400` (`414.3`, `+58.3%`) | PASS (sensor) | Needs `UseCore=2` + `dmmwb4688` |
| **C3** | Path (c) 6.9K 2.40:1 12b `@29.97p` STK H (`12b`, `0x02`, `0x05`) | `7008×2880` | `500.500` / `4800` | `21.132 / 33.367 ms` | `+12.234 ms` (`+1,760L`) | `63.3%` | `3075 << 4800` | `6912×2880` (`596.6`, `+40.0%`) | PASS (sensor) | Needs `UseCore=2` + `HEVC L6.0` + Row3 + `dmmwb4688` |

### Key `av-cam.bin` & `libmpr.so` Ground-Truth Findings for `29.97p`
- Disassembly of Ver. `2.01` `libmpr.so` `_ZN3mpr5pconv23ConvertFrameRateToNumerEN9DefStruct9FrameRateE @ 0x2c3d0c` (jump table `0x2e3618`) proves **`fr == 3` corresponds to `30000/1001` (`29.97p` progressive)** (`fr == 0` = `23.98p`, `fr == 1` = `25p`, `fr == 4` = `50p`, `fr == 5` = `59.94p`, `fr == 7` = `119.88p`).
- Auditing Ver. `2.01` `av-cam.bin` (`0x3a9c1c`, 584 entries) proves **`f8 == 2` isolates `21` 100%-exclusive 4K `29.97p` descriptors** (`8` XAVC S `0x04`, `4` XAVC S-I `0x18`, `9` XAVC HS `0x0e`) with zero overlap against `23.98p`, `25p`, `50p`, or `59.94p`!

---

## 3. Built & 5-Stage Verified 30p Silicon Lab Modules

Both winning opt-in Wave 27 Silicon Lab pairs live in `silicon_30p/` and stage 8 `.so` binaries in `out/`:

### Pair 1: `og30p_4k_cp_c2_v1` (L16/17) + `og30p_4k_file_c2_v1` (L19/20) — **4K 3:2 Open Gate @ `29.97p`**
- **CP ARMv7-R Architecture:** Targets stock `0x0880` (NTSC 4K `29.97p`) exclusively; leaves PAL `25p` (`0x0870`), NTSC `23.98p` (`0x0880` with `VMAX != 2400`), `59.94p` (`0x0821`), and Force-OFF (`0x00115780 == 0x0FF00001`) 100% stock!
  - Programs Gate 2G silicon-proven 11-bit 8-lane `MODE_SEL=0x08` (`act = 3504×2328`, `r0005=0x00` ZERO V-ROI, `H = 356.017`, `V = 3374×2 = 6748`, `S3 = 2510`, `SLV = (0, 3, 0, 3, 0x40)`).
  - Includes full MainTick SLVS-EC hold/restart (`pad=0x40 <-> 0x20`), 4-tick nocache clear, `is_col_changed(9 <-> 10)`, `SyncRCCalc`, `Stage-2 Aspect (3840×2560)`, and `DfeCoreCtrl` NULL safety.
- **MP File Resolver (`libmpr.so` + `av-cam.bin`):** Routes `fr == 3` (`29.97p`) 4K (`3840×2160`) exclusively to `3840×2560`, updates all 21 exclusive `f8 == 2` descriptors (skipping `poff == 0x3C481C` `+0x9E` to maintain `0` byte overlap with `bitrate_4k_pro_c2_v1`).

### Pair 2: `scope30p_12b_cp_c2_v1` (L16/17) + `scope30p_12b_file_c2_v1` (L19/20) — **12-bit 4K `2.40:1` CinemaScope @ `29.97p`**
- **CP ARMv7-R Architecture:** Targets stock `0x0880` (`VMAX_half == 2400`) exclusively with 12-bit unbinned `MODE_SEL=0x02` 30-block V-ROI (`r0005=0x05`, `r0006=1007`, `r0008=1450`, `act = 7008×2880`, **100% stock `H=500.500, V=2400×2=4800`**, `S3 = 3040`, `SLV = (0, 3, 0, 3, 0x20)`).
- **MP File Resolver:** Routes `fr == 3` (`29.97p`) 4K (`3840×2160`) exclusively to `3840×1600`, `0` codec level bumps, stock `DmmCfg 0x57f`.

### 5-Stage Silicon Verification Summary (`verify_wave27_30p_silicon.py` — EXIT `0`)
1. **Stage 1 — Concrete ARMv7-R Oracle Invariants A–P:** **`10/10` PASS (`0` errors, `0` warnings)** across Active `29.97p` + PAL `25p`, NTSC `23.98p`, NTSC `59.94p`, and Force-OFF stock isolation!
2. **Stage 2 — Concrete ARMv7-R Machine-Code Sim:** **`0` errors** on all trampolines, MainTick SLVS-EC hold/restart, 4-tick nocache clear, `is_col_changed`, exhaustive `SyncRCCalc`, `Stage-2 Aspect`, and `DfeCoreCtrl` NULL safety!
3. **Stage 3 — Host + WSL2 QEMU AArch64 `libmpr.so` Resolver Tests:** **`4,320 / 4,320` PASS** (`1,080 × 4`), `0` `.rela.dyn` overlaps, exact stock parity on all non-`29.97p` modes!
4. **Stage 4 — Collision, ELF & Selftest Audit:** **`0` collisions** vs 6 CP peers (`evffill`, `xpan_cp`, `focusmap_og`, `cineei_cp`, `cp_wake_heal`, `cp_wake_heal_pal`), 7 MP peers (`bitrate_4k_pro`, `play2560`, `avdec_og`, `avcam_aspect_compat`, `play57proxy`, `play_cinema_compat`, `hevc25`), and all Wave 27 peers (`avcam_bt_audio`, `imola_cinema_master`); `8/8` `.so` ELF/DT_SONAME/0-LSE/0-NVRAM/`<= 65,520 B`; **`8/8` `c2_level_run --selftest` (`36/36` each = `288/288`)**!
5. **Stage 5 — WSL2 Layer-1 QEMU Apply -> Re-Apply -> Put-Back:**
   - `og30p_4k`: **`all_ok = True`, `appfw_text_restored = True`, `cp_diff_bytes = 0`**
   - `scope30p_12b`: **`all_ok = True`, `appfw_text_restored = True`, `cp_diff_bytes = 0`**

---

## 4. `motion_lab_c2_v1` — In-Camera Smooth Reflection NEON Stacker & Holy-Grail Timelapse

### Exclusive Ver. `2.01` Donor Leaf & Resource Allocation (`0` Collisions)
- **Donor Leaf:** `0x05AF3EA8` (**`didx = 0x044b >= 0x200`**, `grp = 1086 < 1425`, `sid = 0x0808`, stock `en9 (+0x3E) = 0 -> 1`, stock `vis28 = 0x0101` Stills+Movie, stock `fn88 = 0` NULL commit -> cleanly restored to `0` on L38 Put-Back, stock `fn90 = 1 -> 0`).
- **Relocation Audit:** Sole references `[0x051C5760 (master table), 0x05AE2BE8 (dead container 0x05AE2B30: en9=0, vis4c=0, n=0)]`; `rows_ptr = 0x05A91BE0` has sole owner `(0x044b, en9=0)` (**ZERO live-leaf sharing, ZERO RB-tree rebinds**).
- **7 Exclusive Iconless Native Rows (`0x05A91BE0 + i * 0xB8`, aliases `3377..3383`, `+0x32: 0 -> 1`, `ic48 = 0xFFFFFFFFFFFFFFFF`):**
  - Row `0` (`3377`): `Off / Abort & Restore`
  - Row `1` (`3378`): `Smooth Refl 8f (3EV)` — 8 Silent E-Shutter frames -> ARM64 NEON `vrshrn_n_u16(..., 3)`
  - Row `2` (`3379`): `Smooth Refl 16f (4EV)` — 16 Silent E-Shutter frames -> ARM64 NEON `vrshrn_n_u16(..., 4)`
  - Row `3` (`3380`): `Smooth Refl 32f (5EV)` — 32 Silent E-Shutter frames -> ARM64 NEON `vrshrn_n_u16(..., 5)`
  - Row `4` (`3381`): `Holy-Grail Sunset` — Day-to-Night `1/3 EV` ramp + Auto-Bulb `>30s`
  - Row `5` (`3382`): `Holy-Grail Sunrise` — Night-to-Day `1/3 EV` unwind + Bulb disarm
  - Row `6` (`3383`): `Focus HyperTL` — 24-frame focus-bracketed hypertimelapse with lens-ID & thermal guards
- **Footprint & Integration:** **`0 B` AP RX cave, `0 B` CP footprint, `0` NVRAM writes**, Cinema Lab Slot `#25`, `UXMB` v1 toast bus (`UX_SRC_MOTION = 24u`), peer OffBitmap HUD hook at `hdr.e_hook` (`+0x34`, magic `0x4E544F4D` `'MOTN'`).

### Computational Photography Architecture (`motion_lab/`)
1. **Zero-ND Smooth Reflection (`motion_lab_neon.c` + `motion_lab_block.c`):**
   - Triggers `N ∈ {8, 16, 32}` frames via verified Ver. `2.01` `PID 0x40CE` (`shutter_type=2` Silent E-Shutter) + `PID 0x4038`/`0x4039`.
   - Scans `/mnt/sd0/DCIM/<latest != 102MOTN>/` read-only via raw Linux syscalls (`openat`, `getdents64`, `read`) — **original camera JPEGs are never modified or deleted**.
   - Allocates scratch via anonymous `SYS_mmap` (`PROT_RW | MAP_PRIVATE | MAP_ANONYMOUS`, zero libc heap!) and tracks live mappings (`d->mmap_live`), unconditionally `SYS_munmap`ing on finish or abort (`mmap_live == 0`).
   - Decodes Baseline 4:2:0 / 4:2:2 / 4:4:4 JPEGs using pure-integer IEEE-1180 fixed-point 8×8 IDCT (`0` float!), accumulates into `u16` planes (`32 × 255 = 8,160 << 65,535`, zero overflow) with real ARM64 NEON integer SIMD (`uaddw`, `uaddw2`, `rshrn`, `rshrn2`, `uaddlp`, `uadalp`, `uminv`, `umaxv`, `addv`), encodes 4:4:4 composite JPEG (Q92), and writes `/mnt/sd0/DCIM/102MOTN/MOTNxxxx.JPG` (`fsync`).
2. **Holy-Grail Day-to-Night Exposure-Ramping Timelapse:**
   - Reads live 128-bin Zero-DMA HW Histogram (`APPFW_HWHIST_OFF = 0x07E8A3C0`) and CMOS temperature (`APPFW_TEMP_OFF = 0x07E82E90`).
   - Applies pure-integer `ml_ratio_to_mev` (±24-stop fixed-point `log2` in millistops) + EMA filter (`alpha = 0.25`) + `±0.22 EV` deadband + reversal cooldown (`3` frames, `1.5×` threshold) + strict `|Δ| <= 1/3 EV` per frame so transient clouds/headlights never cause exposure flicker.
   - Manual progression: `PID 0x401C` Shutter up to `30s` -> automatic **`PID 0x4159` Bulb** handoff (`32s -> 40s -> 50s -> 64s -> 80s -> 100s -> 120s`, interval automatically extended to `bulb_sec + 2s`) -> `PID 0x4029` ISO ramp (and exact reverse unwind on Sunrise with clean `PID 0x4159` disarm). Highlight-clip guard (`> 3.5%` in bins `124..127` forces `-600 mEV`).
   - **Thermal Guard:** `>= 45 °C` doubles interval & pauses further Bulb expansion; `>= 55 °C` executes immediate thermal abort + stock hardware restore!
3. **Focus-Bracketed Hypertimelapse & Abort/Restore:**
   - Switches to Silent E-Shutter + MF (`PID 0x4023 = 6`), sweeps focus via `PID 0x4020`, guards lens identity via `PID 0x414D` (`ML_ERR_LENS_CHANGED` on swap), stops motor (`PID 0x4175 cmd=6`) and restores original shutter type, focus mode, EV comp, ISO, and Bulb-OFF on finish, abort, or Level 38 Put-Back!

### Verification Results (`build_motion_lab_v1.py` — EXIT `0`)
- **Host x86_64 C Unit Tests (`-O2 -Wall -Wextra -Werror`):** **`5,516 / 5,516` PASS**
- **WSL2 QEMU AArch64 Cortex-A53 REAL NEON SIMD Unit Tests:** **`5,519 / 5,519` PASS** (bit-exact NEON vs `ML_FORCE_SCALAR` across all unaligned lengths & `8/16/32f` + non-pow2 divisors, end-to-end 8/16/32f Smooth Reflection JPEG pipeline with `>10×` wave smoothing & `<3 LSB` static MAE & `0` touched originals & `0` anonymous `mmap` leak, Holy-Grail hysteresis/Sunset/Sunrise/Auto-Bulb/thermal, Focus HyperTL)
- **Capstone PIC + NEON Audit (`23,152 B`, `5,300` insns):** **`0` ADRP, `0` LSE, `0` FP arithmetic ops, real NEON integer SIMD verified (`rshrn`, `rshrn2`, `uadalp`, `uaddlp`, `uaddw`, `uaddw2`, `umaxv`, `uminv`, `addv`), `motion_get()` 100% lock-free (`0 svc/bl/blr`), `0` NVRAM, `0` `pwrite64` in Level 36!**
- **Cross-Module Collision Audit:** **`0` overlaps across `252` peer `appFw.so` headers** (all of `kit`, `test`, and `wave24..27`!)
- **`c2_level_run --selftest`:** **`36/36` PASS** on L36, L37, and L38 (`108/108`)
- **WSL2 Layer-1 QEMU Real-Firmware Smoke + Menu Walker:** **`all_ok = True`**, L37 Apply & Re-Apply `DONE`, L36 Check `APPLIED`, `pb_callbacks`: `didx=0x44b nrows=7 trans=7/7 title_rt=True row_rt=7`, **`menu_walker ok = True (1,425 leaves, 5,867 rows, 0 errors)`**, L38 Put-Back `DONE` (`appfw_text_restored = True`, `cp_diff_bytes = 0`).

---

## 5. Complete Staged Artifact Manifest (`wave27_sensor_frontier/out/`)

| Artifact (`wave27_sensor_frontier/out/`) | Size (B) | SHA-256 |
|---|---:|---|
| `libJit_c2_level16_og30p_4k_cp_c2_v1.so` | `33,920` | `0757c7347262dc7b2344f27164ed9c11baa01c4c0a0bd9f54fdaff2d6b488595` |
| `libJit_c2_level17_og30p_4k_cp_c2_v1.so` | `33,904` | `cce1f1769f40101b672dbca5f4d8eb16c0d642465d12f9ce34a62fa4501dd7f3` |
| `libJit_c2_level19_og30p_4k_file_c2_v1.so` | `16,352` | `edc8985f14d6fce6d05d3ded8ac316a29ac45d91c693ecacbac85b35e1bb5ccf` |
| `libJit_c2_level20_og30p_4k_file_c2_v1.so` | `16,368` | `ebe8a7038e85b86f6ca8edd15aa0bbadfe20aa65e5c5596719b4ce1e004a5cbb` |
| `libJit_c2_level16_scope30p_12b_cp_c2_v1.so` | `29,792` | `a60bef7b7c5a21dfa79afa84bd79f393458637bb8696e25535e8d5e759373609` |
| `libJit_c2_level17_scope30p_12b_cp_c2_v1.so` | `29,792` | `011da7b648204375063f204484aab7fe8e36a374ac2a61a14faf48f17592dbc1` |
| `libJit_c2_level19_scope30p_12b_file_c2_v1.so` | `15,520` | `861b164b12de7966de9ee40d9483038d0675d6c2a3b51828d1fd1fe7fd352e12` |
| `libJit_c2_level20_scope30p_12b_file_c2_v1.so` | `15,536` | `7cfba9c236dacad9320fc684b3ae3d693e6dd565043073404a8f224312d19de8` |
| `libJit_c2_level36_motion_lab_c2_v1.so` | `32,968` | `c34381906252f8c6c9f5ed8f4cb77258a6d590be98ebbc2ba1d73e743faea36c` |
| `libJit_c2_level37_motion_lab_c2_v1.so` | `34,576` | `23361e7e63b750839205e26e0f8bb3fcdd1b3cefb90887b5e6d883e125b95f1c` |
| `libJit_c2_level38_motion_lab_c2_v1.so` | `34,424` | `5b4df0fa3c26c855dc991a306546096773b3c8529178ce6a0d88bf0a2521978d` |

Supporting headers, descriptors, and reproducible scripts in `wave27_sensor_frontier/`:
- `verify_30p_oracle_assault.py` -> `out/wave27_30p_oracle_results.json`
- `silicon_30p/{ntsc30p_cp_drv.h,ntsc30p_cp_drv.c,ntsc30p_cp_tramps.S,ntsc30p_file_resolver.c,ntsc30p_file_tramps.S,build_wave27_30p_silicon_v1.py,verify_wave27_30p_silicon.py}` -> `out/expected_{words,mp}_{og30p_4k,scope30p_12b}_*.h`, `out/{og30p_4k,scope30p_12b}_{cp,file}_c2_v1.json`
- `motion_lab/{ux_toast_bus.h,motion_lab_core.h,motion_lab_neon.c,motion_lab_block.c,motion_lab_loader.c,test_motion_lab_v1.c,build_motion_lab_v1.py}` -> `out/expected_pb_motion_lab_c2_v1.h`, `out/motion_lab_c2_v1.json`, `out/motion_lab_c2_v1_layer1_report.json`
