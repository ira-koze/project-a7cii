# Wave 32 — Hardware Cinema Control (`hw_cinema_ctrl_c2_v1`)

**Target:** Sony ILCE-7CM2 (a7C II, Firmware Ver. `2.01`, ARMv8.0-A Cortex-A53)  
**Architecture:** Standalone Level `36 / 37 / 38` (`pb_block`, magic `0x43574843` `'CHWC'`), Cinema Lab **Tab 0 G01 #15** (`14 -> 15 <= 18`), `UX_SRC_HWCTRL = 31u`  
**Footprint & Safety:** `0 B` AP RX cave, `0 B` CP RX cave, `0` CP patches, `0` `libObj.so` vtable hooks, `0` NVRAM writes, `0` NAND writes, `0` paid-license touches, `0%` brick risk (100% volatile RAM + live cross-core IPC; full hardware restore on disable or Level 38 teardown).

---

## 1. Four Ver. `2.01` Zero-CP-Patch Hardware Controls

Every virtual address, wire packet layout, and CP handler below was verified directly against live Sony ILCE-7CM2 Ver. `2.01` `appFw.so`, `libObj.so`, and `cpapp-b.bin`:

### 1.1 Real Physical Front REC Tally Lamp (FX3-Style Front LED)
- **Hardware Path:** `libObj.so:0x000CA684` (100% stateless UIPC sender used by `CInfraIndctrReso::cmdSetAFLigh @ 0x000CA85C`) -> UIPC destination **`0x90B80904`** (`cpapp-b.bin:0x00870B2C` `CAM_AFLED_UIPC_RCV`) -> Front Self-Timer / AF-Illuminator LED (`physID = 5`).
- **Collision-Free Arbiter Slot:** Uses isolated **`slot = 2`** (`0x01AA416C`) inside CP's 3-slot arbiter (`MAX(slot[0], slot[1], slot[2])`), leaving AF-assist slots `0` and `1` untouched:
  - **ON:** `{ 0x02, 0x00, 0x03, 0x00 }` -> CP `LUT[3] = 35` -> PMIC reg `0x02` (**`4.4%`** of max AF-assist current with built-in CP thermal derating at `0x00870D5E`).
  - **OFF:** `{ 0x02, 0x00, 0x02, 0x00 }` -> CP `LUT[2] = 0` -> LED OFF.
- **Modes:** `Off`, `Steady` (solid ON while `rec_stat ∈ {1, 2}`), `Pulse` (`1 Hz`: `500 ms` ON / `500 ms` OFF), plus safe one-shot `150 ms` `Tally Pulse Test` when idle.
- **Mandatory Safety Invariant:** Turns OFF immediately on `rec_stat` idle (`0`/`3`/`4`), Playback (`sysmode == 4`), menu-safe idle, and strictly on Level 38 teardown (leaving `slot = 2` OFF cleanly).

### 1.2 Auto Bokeh-Safe Hybrid Shutter (`<= 1/800 s` EFCS <-> `>= 1/1000 s` Pure e-Shutter)
- **Problem Solved:** Mitigates ILCE-7CM2's physically absent mechanical front shutter curtain blade in pure software so fast `f/1.2–f/1.4` primes avoid EFCS bokeh chopping and top-edge shading at high shutter speeds.
- **Hardware Path:** `appFw.so:0x035358B8` (12-byte volatile Cetus TX on channel `0x90030001`, `{ 0x05, 0x00, 0xCE, 0x40, 0, 0, 0, 0, val, 0, 0, 0 }`) -> **`PID_SET_SHUTTER_TYPE` (`0x40CE`)** -> `cpapp-b.bin:0x003596CC` (`[0x0165A720 + 0x384]`) -> `0x001B02F0` live frame-boundary switch (`0 = EFCS`, `1 = Pure Electronic Shutter`, zero NVRAM writes).
- **Hysteresis & Safety Guards:** Active strictly in STILLS mode (`sysmode == 2 && !rec_active`); monitors live shutter speed (`appFw.so:0x028636AC -> 0x07E685F0`) using pure 64-bit integer cross-multiplication with a 1/3-stop deadband (`<= 1/800 s` -> EFCS, `>= 1/1000 s` -> Pure e-Shutter, `1/801..1/999 s` holds state). Monitors `PRM_auto_strobe_status` (`0x0286A1DC -> 0x07E70F80`) and `PRM_flash_work_on_s2` (`0x0286F9A4 -> 0x07E76E30`) to force EFCS whenever flash is active. Restores user's baseline shutter type cleanly on mode switch, disable, or Level 38 teardown.

### 1.3 Thermal Shield v2 — Proactive LCD Backlight Dim (`PID 0x404D`)
- **Hardware Path:** `appFw.so:0x035358B8` -> **`PID_SET_AUTO_BACKLIGHT_MODE` (`0x404D`)** -> `cpapp-b.bin:0x0035524C` (`[0x0165A720 + 0x335]`; `0 = DIM`, `1 = NORMAL` stock CP default).
- **Sensor Fusion & Hysteresis:** Fuses Linux `/sys/class/thermal/thermal_zone0..3/temp` (polled at 1 Hz) with Ver. `2.01` `appFw.so` CMOS thermistor (`0x0287AE30 -> 0x07E82E90`), Board thermistor (`0x0287AE58 -> 0x07E82EB0`), and Sony thermal warning bits (`0x07E73728`, `0x07E5DF90`).
  - Auto-engages LCD dim at **`>= 48.0 °C`** (toast: `THERMAL LCD DIM · 48C`) and releases cleanly at **`<= 45.0 °C`** (toast: `THERMAL LCD CLEAR · 45C`).
  - Also supports manual **`Stealth LCD: Dim`** toggle for tripod / external HDMI monitor shoots.
  - **Menu-Safe Auto-Undim:** Reads Ver. `2.01` `ScreenManager` (`0x075B1BB0`, guarded via `0x01E4BA34` / `0x01E4BD4C`) and temporarily restores normal brightness whenever Menu, Fn, or Playback is open; strictly restores `PID 0x404D = 1` on disable or Level 38 teardown.

### 1.4 Force 120 Hz EVF Lock (`PID 0x40D4` + `PID 0x40B8`)
- **Hardware Path:** `appFw.so:0x035358B8` -> **`PID_SET_STILL_HI_SPEED_EE_FRAME_RATE_MODE` (`0x40D4`)** (`cpapp-b.bin:0x00358910 -> [0x0165A720 + 0x168]`) paired with **`PID_SET_EE_FRAME_RATE_MODE_BY_EVF` (`0x40B8`)** (`cpapp-b.bin:0x003589C8 -> [0x0165A720 + 0x170]`), sending `1 = 120 Hz High` and re-asserting across Stills <-> Movie switches.
- **Clean Restore:** Captures live `PRM_setting_finder_framerate` (`0x028666A4 -> 0x07E6D4A0`) prior to locking and restores the user's original `60 Hz / 120 Hz` setting on disable or Level 38 teardown.

---

## 2. Exclusive Ver. `2.01` Dead Donor Leaf & 8-Row Menu UX

Zero collisions across `160` scanned peer `appFw.so` headers (kit, test, and all Wave 31 / Wave 32 tracks) and strictly disjoint from all Wave 31 leaves (`0x05AAEA10`, `0x05AAE590`, `0x05AA76F0`, `0x05A9EA48`, `0x059C1A50`, `0x05AC0618`, `0x05AB8C10`):

- **Donor Leaf:** `0x05A19C10` (`didx = 0x0174`, `grp = 369 < 1425`, `sid = 0x060B`, `en9 = 0 -> 1`, `scr20 = 0x02E1`, `scr24 = 0x00F0 -> 0x04B7`, `stmv = (1, 1)`, `in_tab = 0`, `ev_pairs = 0`).
- **Sole Parent Container:** `cid = 0x0173` @ `0x05A5A658` (`vis4c = 0`, `vis4e = 0` — 100% dead).
- **Exact Reloc References:** `[0x051C2DB0, 0x05A5A6D0]` (only master table & dead parent container).
- **8 Contiguous Native Iconless Rows:** `0x05A63628..0x05A63B30` (`aliases = [1281..1288]`, native `grp = 369` -> `0` RB-tree rebinds, `0` `clab_rel_ptrs`, `0` live-leaf leaks).
- **Menu Title:** `"Cinema HW Control"` (Tab 0 G01 #15 of 18).

| Row | Alias | Dynamic Menu Label | Action & UXMB Toast (`UX_SRC_HWCTRL = 31`) |
|---:|---:|---|---|
| `0` | `1281` | `Front Tally: Off` / `Steady` / `Pulse` | Cycles Front REC Tally mode (`Off -> Steady -> 1Hz Pulse -> Off`) |
| `1` | `1282` | `Bokeh Shutter: Off` / `Bokeh: Auto >1/1000` | Toggles Auto Bokeh-Safe Hybrid Shutter (`<= 1/800` EFCS <-> `>= 1/1000` Elec) |
| `2` | `1283` | `Thermal Dim: Off` / `Thermal Dim: 48C` | Toggles Thermal Shield v2 Auto LCD Backlight Dim (`48.0 °C` / `45.0 °C`) |
| `3` | `1284` | `Stealth LCD: Off` / `Stealth LCD: Dim` | Toggles manual Stealth LCD Backlight Dim (auto-undims in Menu/Playback) |
| `4` | `1285` | `Force 120Hz EVF: Off` / `Force 120Hz EVF: On` | Toggles Force 120 Hz EVF Lock (`PID 0x40D4` + `0x40B8`) |
| `5` | `1286` | `Cinema Preset: All On` | Arms Front Tally (Steady) + Bokeh Hybrid + Thermal 48C Dim + Force 120Hz EVF |
| `6` | `1287` | `Tally Pulse Test` | Fires a safe `150 ms` `slot = 2` Front LED blink when idle (skipped if REC) |
| `7` | `1288` | `All Controls: Off` | Immediately disarms all 4 hardware controls and restores baseline HW state |

---

## 3. Built Artifacts & SHA-256 Pin Table

- **PIC Block (`pb_block`):** `9,664 B` (`1,988` AArch64 insns, `0` ADRP, `0` LSE, `0` FP-arith, `0` FP/SIMD regs, `0` NVRAM, lock-free `hwctrl_get()`, `teardown = 0x84`), SHA-256: `c7a1c25aa1b9f746fad78a04ce48e95c512b6a0c9ac78b3ca8add37c480c7f4f`.
- **Header (`expected_pb_hw_cinema_ctrl_c2_v1.h`, byte-identical in `helper_pp/` and `helper/`):** `s0 = 3`, `ds = 59`, `ptr = 21`, `block = 9,664 B`.

| Level | Artifact | Size (`<= 65,520 B`) | `DT_SONAME` | Strict M11 Banner & ISA Audit | SHA-256 |
|---:|---|---:|---|---|---|
| **36** | `libJit_c2_level36_hw_cinema_ctrl_c2_v1.so` | `20,752 B` | `libJit.so` | M11 OK, `0` `pwrite64`, `0` FP/SIMD, `0` LSE | `28eae9506553a1a7e7d77bf103f816c60a3d91e8791c7a3ce42ad7e57de6a44a` |
| **37** | `libJit_c2_level37_hw_cinema_ctrl_c2_v1.so` | `22,360 B` | `libJit.so` | M11 OK, `0` FP/SIMD, `0` LSE, `0 B` RX cave | `a1c0a49cf1676f19991cf8a73d01982c7faea50974ffd10b1cfc7018d6dc1455` |
| **38** | `libJit_c2_level38_hw_cinema_ctrl_c2_v1.so` | `22,392 B` | `libJit.so` | M11 OK, `0` FP/SIMD, `0` LSE, sync HW teardown | `f213ce993404dfd126ec8237df75d19c2e7dbfdc27b1a16608ad869ad1a14c63` |

---

## 4. Verification Summary

| Verification Gate | Result | Details |
|---|---|---|
| **Host x86_64 C Unit Tests** | **PASS** | `235 / 235` assertions (`-O2 -Wall -Wextra -Werror`) |
| **WSL2 QEMU AArch64 Unit Tests** | **PASS** | `235 / 235` assertions (`cortex_a53` static musl, `-O2 -Wall -Wextra -Werror`) |
| **Independent Outside Verifier** | **PASS** | `verify_hw_cinema_ctrl.py` (`235 / 235` QEMU A64, ELF/M11/Capstone/mirror/SHA256) |
| **Capstone PIC & Loader ISA Audit** | **PASS** | `0` ADRP, `0` LSE, `0` FP/SIMD regs, `0` `pwrite64` in L36, lock-free `get()`, `0` NVRAM |
| **Cross-Module Collision & Anti-Leak** | **PASS** | `0` overlaps across `160` peer `appFw.so` headers; `0` stock mismatches; `0` live-leaf leaks |
| **`c2_level_run --selftest`** | **PASS** | `3 × 36 / 36` PASS (Levels `36`, `37`, `38`) |
| **WSL2 Layer-1 QEMU Coexistence** | **PASS** | 12-module stack (`cinema_lab`, `xpan_cp`, `scope_osd`, `frame_guides`, `xpan_stills`, `digital_slate`, `ghost_overlay`, `pro_audio_lab`, `cinema_vitals`, `session_snap`, `hw_cinema_ctrl`, `cinema_lab_label`): `all_ok = True`, `12/12` apply + reapply + L36 + L38 put-back, `12/12` `pb_callbacks` (`0x05a19c10` / `0x0174`: `8/8` transitions, `8/8` runtime row labels, `leaf_title_runtime = True`), `menu_walker.ok = True` (`1,425` leaves, `5,836` rows, `0` errs), `menu_list_bounds.ok = True` (`max_tab0 = 18`, `0` errs), `live_leaf_row_leaks.ok = True` (`0` leaks), `putback_clean`: `12/12`, `appfw_restored = True`, `cp_diff = 0 B` |
