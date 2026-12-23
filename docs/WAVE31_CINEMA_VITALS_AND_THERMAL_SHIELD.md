# Wave 31 Track 3 — Cinema Vitals HUD, 2-Axis Cine Level, Proactive Thermal Shield 48C & Black-Box Logger (`cinema_vitals_c2_v1`)

**Target:** Sony ILCE-7CM2 (a7C II, Firmware Ver. `2.01`, ARMv8.0-A Cortex-A53)  
**Module:** `cinema_vitals_c2_v1` (Standalone Levels `36 / 37 / 38`, Cinema Lab `Tab 0 G02` Slot `#17` of `18`)  
**Peer ABI:** Zero-Cave 6-arg OffBitmap Peer Hook (`LEAF_VA + 0xA8`, magic `'VITL'` `0x4C544956u`, version `1`, `e_avail = 0x40`, `e_hook = 0xCA0`)  
**Toast Bus:** Lock-free `UXMB` v1 (`UX_SRC_VITALS = 28u`)

---

## 1. Capabilities & 6 Runtime Modes

All overlays composite strictly **Porter-Duff UNDER** Sony's native HUD (`dst_hud OVER src_vitals`) inside `y = 48..431` with **`0 px` collision** on Sony's top bar (`y < 48`) and bottom status bar (`y >= 432`).

| Row | Alias | Menu Label | Behavior & Safety Guarantees |
|---:|---:|---|---|
| `0` | `2961` | `Off` | **Pure-Stock `0 px` Rule:** render hook returns `0` immediately, worker exits cleanly, `DMYL` thermal yield disarmed, lazy `64 KB` scratch unmapped (`mmap_live == 0`). |
| `1` | `2962` | `Vitals HUD Pill` | Compact bottom-safe Leica glass pill (`y = 396..419`) displaying fused SoC/Sensor temperature (`39.4C →/↑/↓` + rolling `dT/dt` ETA to `54.0 °C`), battery voltage & runtime estimate (`7.84V · 74M`), and `SYS_statfs` SD remaining record time (`SD 412M @ 200M`). |
| `2` | `2963` | `2-Axis Cine Level` | Pure-integer Q14 fixed-point Roll° & Pitch° artificial horizon (`±0.5°` emerald-green lock with crisp center bullseye, `0.6°..2.0°` warm amber, `>2.0°` cyan) + numeric readout pill (`R+0.2° P-0.4° · LOCK` in `y = 358..379`). |
| `3` | `2964` | `Full Vitals + Level` | Combined 2-Axis Cine Level (`y = 358..379`) + compact Vitals HUD Pill (`y = 396..419`) with a verified `16 px` clear gap (`y = 380..395`, `0 px` overlap). |
| `4` | `2965` | `Thermal Shield 48C` | **Proactive Overheat Protection:** Monitors fused thermistors with strict `48.0 °C` (`480 dC`) engage / `45.0 °C` (`450 dC`) release hysteresis (`0` deadband chatter). On engage: acquires a strict 1:1 refcounted thermal yield on `scope_dmm_yield` (`DMYL`, preserving any manual peer yields), posts calm amber `UXMB` v1 toast `"THERMAL SHIELD · 48C"`, and switches the HUD pill to amber (`>= 48.0 °C`) / crimson (`>= 52.0 °C`). On cooldown `<= 45.0 °C`: releases thermal yield and posts `"THERMAL SHIELD CLEAR · 45C"`. |
| `5` | `2966` | `Black Box Log` | Runs Thermal Shield 48C + continuously appends timestamped telemetry rows to `/mnt/sd/PRIVATE/CINEMALAB/THERMAL_LOG.CSV` (`10` exact columns) and refreshes privacy-redacted `/mnt/sd/PRIVATE/CINEMALAB/VITALS_REPORT.JSON` (`schema: "a7cii.vitals.v1"`, `0` serials, `0` PII, `0` M4ROOT touches, Menu-safe SD write deferral whenever Menu/Dialogs are open). |

---

## 2. Exclusive Dead-Owner Donor Allocation Proof (Ver. `2.01` `appFw.so`)

Evaluated exclusively from the assigned shortlist `{0x239 @ 0x059A6158, 0x3b7 @ 0x05AAE590}` (strictly disjoint from `w31-pro-audio-lab`'s `{0x232, 0x3b4}`):

- **`0x239 @ 0x059A6158` — REJECTED:** Referenced directly inside live stock `TAB 5 G03` (`gid=30`, `0x051ED980`), carries a non-null icon (`0x0200483E`) and non-null `+0x98` function pointer (`0x01C30678`).
- **`0x3B7 @ 0x05AAE590` — SELECTED (100% Exclusive Dead-Owner):**
  - `LEAF_VA = 0x05AAE590`, `LEAF_DIDX = 0x03B7` (`>= 0x200`), `LEAF_GRP = 938` (`< 1425`, `ec_map[938] == 0x03B7`), `LEAF_SID = 0x379E`.
  - Only **2** `R_AARCH64_RELATIVE` references across all of `appFw.so`: master leaf table (`0x051C4F00`) and sole parent container `cid=0x03B6 @ 0x05AB9DF0` (`vis4c == 0` AND `vis4e == 0`, 100% dead). Zero direct references in stock Tabs `0..7`.
  - **All 6 native contiguous rows** (`0x05A68758..0x05A68AF0`, stride `0xB8`, aliases `2961..2966`) belong **natively** to `grp = 938`, have sole owner `(0x03B7, 0x05AAE590, en9=0)`, `en9 == 0`, `stmv == (1, 1)`, `ic0c == 0xFFFFFFFF`, `ic48 == 0xFFFFFFFFFFFFFFFF`, and `row+0x64 == 0x379E`.
  - Result: **`0` RB-tree rebinds (`pb_trees`)**, **`0` `clab_rel_ptrs`**, **`0` live-leaf row leaks**, and **`0` overlaps** across all `129` scanned `appFw.so` headers!
  - Leaf activation patches stale donor help text (`+0x04: 0x021C6553 -> 0xFFFFFFFF`), screen descriptor (`+0x20: 0x000000B2 -> 0x000002E1`), and flips `en9` (`+0x3E: 0 -> 1`) **strictly last** (and reverses `1 -> 0` first on Level 38 put-back after draining the worker, `DMYL`, and scratch mmap).

---

## 3. Verified Ver. `2.01` Hardware Telemetry Sources (`0` Invented Offsets)

Every `appFw.so` offset and 5-instruction getter prologue (ending in `RET = 0xD65F03C0`) is verified at build time against real Ver. `2.01` `appFw.so` (`SHA-256: 2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b`) and re-checked dynamically via `prologue_ok()` before every read:

| Telemetry Source | Ver. `2.01` Getter / Path | Data VA / ABI | Purpose |
|---|---|---|---|
| Kernel Thermal Zones | `/sys/class/thermal/thermal_zone{0..3}/temp` | `mC` / `dC` integer sysfs | `0.1 °C` resolution primary thermal feed |
| Sony CMOS Imager Temp | `0x0287AE30` (`5I`, `RET`) | `0x07E82E90` (`i32 °C`) | Sensor thermistor fusion + `0x07E73728`/`0x07E5DF90` warn flags |
| Sony BIONZ XR Board Temp | `0x0287AE58` (`5I`, `RET`) | `0x07E82EB0` (`i32 °C`) | Board thermistor fusion (`max(sysfs, cmos, board)`) |
| Battery Voltage & Capacity | `0x02864EE4` (`5I`, `RET`) + `/sys/class/power_supply/{battery,BAT0}/{voltage_now,capacity}` | `0x07E6B790` (`u32 mV`) | Live voltage (`mV`), NP-FZ100 piecewise-linear `%` & runtime estimate |
| 2-Axis IMU Roll & Pitch | `0x0287A570` / `0x0287A598` (`5I`, `RET`) | `0x07E82720` / `0x07E82758` (`i32 deg*10`) | `0.1°` live roll & pitch for Q14 artificial horizon |
| Movie Format & FPS | `0x0286608C` / `0x028660DC` (`5I`, `RET`) | `0x07E6CBD8` / `0x07E6CC28` | Active recording bitrate lookup (`50..280 Mbps`) |
| SD Free Space | AArch64 `SYS_statfs` (`NR=43`) on `/mnt/sd` | `120 B` ABI (`f_bsize @ +8`, `f_bavail @ +32`) | Pure-integer remaining minutes (`(free_bytes * 8) / (bitrate_mbps * 60e6)`) |
| LiveView / Menu Guard | `0x0285F040` (`sysmode`), `0x0285C1E0` (`rec`), `0x01E4BA34`/`0x01E4BD4C` (`ScreenMgr`) | `0x07E5D428`, `0x07E54C38`, `0x075B1BB0` | Menu-safe Black-Box SD write deferral & redraw gating |

---

## 4. Staged Binaries, SHA-256 Pins & Verification Evidence

| Artifact | Size | SHA-256 | Gates Verified |
|---|---:|---|---|
| `pb_block` (`expected_pb_cinema_vitals_c2_v1.h`) | `24,992 B` | `adc0a12216ac1e64c5da2fadc7f825c2d369284459ae9720cd32452598f97abc` | `5,484` insns, `0` ADRP, `0` LSE, `0` FP-arith, `0` FP/SIMD regs, `0` NVRAM, lock-free `vitals_get()`, `e_hook=0xca0`, `64,416 B < 256 KB` scratch |
| `libJit_c2_level36_cinema_vitals_c2_v1.so` | `35,112 B` | `2d5ce1e98cee1e04a4c7ee16c160420b0685521c6846577547d3dbaf88e9c461` | `<= 65,520 B`, `DT_SONAME=libJit.so`, `0` `DT_NEEDED`, `0` undef, `0` FP/SIMD regs, **`0` `pwrite64`**, `36/36` selftest |
| `libJit_c2_level37_cinema_vitals_c2_v1.so` | `36,744 B` | `a4d995ec1584c660e6a19bb437c63c1af24bf407ac0de317bdd2ca584ef3dbb4` | `<= 65,520 B`, `DT_SONAME=libJit.so`, `0` `DT_NEEDED`, `0` undef, `0` FP/SIMD regs, `0` LSE, `36/36` selftest |
| `libJit_c2_level38_cinema_vitals_c2_v1.so` | `36,720 B` | `315fe67bfc363cea866b5966be8b30728e35c0818238ed83dcef584d7a374e38` | `<= 65,520 B`, `DT_SONAME=libJit.so`, `0` `DT_NEEDED`, `0` undef, `0` FP/SIMD regs, clean worker/DMYL/mmap drain, `36/36` selftest |

### Full Verification Summary
- **Hard Safety Boundaries:** `0 B` AP RX cave, `0 B` CP RX cave, `0` `libObj` vtable hooks, `0` NVRAM writes, `0` NAND writes, `0` paid Sony commercial license touches, `0` live-leaf row leaks, `0` PII/serials.
- **Host x86_64 C Unit Tests (`test_cinema_vitals_v1.c`, `-O2 -Wall -Wextra -Werror`):** **`107/107` PASS** (`sizeof(vitals_scratch_t) = 64,416 B < 256 KB`, `dT/dt` trend & ETA math, `48.0 °C / 45.0 °C` hysteresis with `0` chatter, Q14 trig & `±0.5°` lock geometry, SD minutes across bitrates, cooperative `DMYL` refcount isolation, Menu-safe SD deferral, `0 px` OFF rule, `mmap_live == 0`).
- **WSL2 QEMU `aarch64` Cortex-A53 C Unit Tests:** **`107/107` PASS** (`0` failures).
- **Cross-Module Collision & Static Firmware Anti-Leak Audit:** **`0` collisions** across `129` scanned `appFw.so` headers; `audit_all_collisions.verify_pb_stock_against_firmware` & `verify_no_live_leaf_row_leaks_static`: **`0` mismatches, `0` leaks**.
- **CT6 Wire Contract (`c2_level_run --selftest`):** **`3× 36/36` PASS** (`L36`, `L37`, `L38`).
- **WSL2 Layer-1 QEMU Coexistence Smoke (`cinema_vitals_c2_v1_layer1_report.json`):** `8` modules (`cinema_lab`, `xpan_cp`, `scope_osd`, `frame_guides`, `xpan_stills`, `ghost_overlay`, `cinema_vitals_c2_v1`, `cinema_lab_label`):
  - `all_ok = True` (apply + idempotent reapply + L36 check + L38/L17/L20 put-back all PASS)
  - `pb_callbacks = 8/8 PASS` (`0x3b7 @ 0x05AAE590`: `6/6` transitions, `6/6` runtime row labels, `leaf_title_runtime = True`)
  - `menu_walker.ok = True` (`1,425` leaves, `5,837` rows, `0` errors)
  - `menu_list_bounds.ok = True` (`max_tab0 = 15 <= 20`, `0` errors)
  - `live_leaf_row_leaks.ok = True` (`0` leaks)
  - `putback_clean`: `8/8` steps, `appfw_text_restored = True`, `cp_diff_bytes = 0 B`.
- **Independent Outside Python Verifier (`verify_cinema_vitals.py` -> `cinema_vitals_verify_report.json`):** `all_ok = True` on real QEMU ARM64 outputs:
  - `renders/THERMAL_LOG.CSV`: `20` rows, exact `10` columns (`elapsed_s,temp_c,trend_dc_min,batt_mv,batt_pct,sd_free_mb,est_rec_min,roll_deg10,pitch_deg10,shield_active`), monotonic `elapsed_s`, exact hysteresis (`engage @ row 8 / 48.3 °C`, `release @ row 16 / 44.8 °C`, `0` chatter), `0` PII/serials.
  - `renders/VITALS_REPORT.JSON`: `schema = "a7cii.vitals.v1"`, `privacy_redacted = true`, `peak = 52.4 °C`, `min = 38.2 °C`, `avg = 45.3 °C`, `shield_triggers = 1`, `0` PII/serials.
  - 4 real `640×480` ARM64 OSD PNGs (`renders/{vitals_hud,level_locked,thermal_shield_alert,full_vitals_level}.png`): **`0 px` overlap with `y < 48` and `y >= 432`** across all 4 renders, plus `0 px` overlap in `y = 380..395` between the 2-Axis Level readout and Vitals HUD pill.

---

## 5. Exact Wiring Contract for `w31-integrator`

1. **Cinema Lab Menu Container (`tools/builders/build_cinema_lab_v1.py`, `Tab 0 G02` Slot `#17` of `18`):**
   ```python
   ("Cinema Vitals", 0x03B7, 0x05AAE590),  # Tab 0 G02 Slot #17 of 18 (Wave 31 Track 3)
   ```
2. **UXMB v1 Toast Source ID (`tools/src/ux_toast_bus.h`):**
   ```c
   #define UX_SRC_VITALS 28u
   ```
3. **Zero-Cave Peer Compositor Registration (`tools/src/wave24_frontier_peer.h` & `tools/src/xpan_stills_block.c`):**
   ```c
   #define PEER_VITALS_LEAF_VA   0x05AAE590ULL
   #define PEER_VITALS_MAGIC     0x4C544956u /* 'VITL' */
   #define PEER_VITALS_VERSION   1u
   /* Discovery: probe_peer_offbmp_hook(PEER_VITALS_LEAF_VA, PEER_VITALS_MAGIC, PEER_VITALS_VERSION)
    *   - Reads *(u64*)(appfw_base + 0x05AAE590ULL + 0xA8ULL) -> blk + 0x40 (e_avail)
    *   - Validates blk->magic == 0x4C544956u, blk->version == 1u, blk->base == appfw_base, blk->e_avail == 0x40u
    *   - Invokes ((peer_offbmp_fn_t)(blk + blk->e_hook))(dst_virt, bmp_w, bmp_h, rowpx, fmt, sm)
    *   - Note: vitals_render_offbitmap() returns 0 in Mode 0 (Off) with 0 pixel writes. */
   ```
4. **CT6 Runner & CLI (`c2_level_run.py`, `cinema_lab_run.py`, `hub_model.py`):**
   - Design name: `"cinema_vitals_c2_v1"` (Levels `36`, `37`, `38`; SHA-256 pins in Section 4 above).
   - CLI opt-out flag: `--no-cinema-vitals` (default-ON in Cinema Lab, matching `w31-look-forge-eco`'s `hub_model.py` toggle `cinema_vitals`).
   - Apply order: anywhere after `cinema_lab_c2_v1` (`L19`) and before `cinema_lab_label_c2_v1` (`L37`); Put-back order: reverse (`L38` before `cinema_lab_c2_v1` `L20`).
   - **Cross-Track Compatibility (`w31-look-forge-eco`):** `/mnt/sd/PRIVATE/CINEMALAB/THERMAL_LOG.CSV` emits the exact 10-column schema (`elapsed_s,temp_c,trend_dc_min,batt_mv,batt_pct,sd_free_mb,est_rec_min,roll_deg10,pitch_deg10,shield_active`) consumed directly by Studio Hub `v31.0`'s Doctor SVG Thermal Chart (`/api/doctor/thermal-chart`).
