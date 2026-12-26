# Wave 42 Track 2 (`w42-silicon-impossibles`) — Ver. 2.01 Binary Forensics & Hardware Ceiling Report

**Target Hardware:** Sony ILCE-7CM2 (a7C II), Firmware Ver. `2.01`  
**Analyzed Binaries (SHA-256 Verified):**
- `cpapp-b.bin` (`CP_BASE = 0x00108000`, `18,090,880 B`, end VA `0x01248B80`, SHA-256 `f5a477588698ef965748903b8959a39ce4f59ffd4aee4d4234ef1670f56a1428`)
- `appFw.so` (`2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b`)
- `libObj.so` (`c0897d72a40bf0a161fa7f89e9a34eef4d19e0506c7817a5c11a6f53897cdbbc`)
- `libsencore.so` (`3362d4b6e03dc517b04f1eb04d4199ff16d33f6e8f1bfddce657a375778d79e7`)
- `bonobo.bin` (`172,144 B`, proprietary Sony CXD90057 Bonobo BIS DSP bytecode)
- `CX89700_ALLLANG.bin` (Ver. `2.01` factory BK4 default parameter bank)

**Policy:** 100% honest, instruction-level binary forensics — ship **only** what silicon safely permits (`0` NVRAM, `0` hardware-damage risk, `0` collisions), and prove every hard calibration/silicon/UI wall to the exact instruction.

---

## Executive Summary

| Target | Feature / Ceiling | Ver. 2.01 Forensic Verdict | Status & Artifact |
| :--- | :--- | :--- | :--- |
| **Target A** | Physical 1-px / 0.5-px IBIS Piezo Pixel Shift (`pixel_shift_c2_v1`) | **PROVEN FACTORY CALIBRATION & DSP BARRIER.** Native 4/16-shot PSMS engine (`0x00aa8830..0x00aa8940`) is compiled into `cpapp-b.bin`, but `BKID 0x000f0025 +0x70..+0x72` (`Y_L/Y_R/X` 3-coil Hall gains) is `00 00 00` on a7C II (sole writer `0x0013d104..0x0013d314` is Sony's factory jig). Live Cartesian Mode 1 override (`0x01A09F2C`) has proven scale `0.183105 um/LSB` (`28 LSB = 1.0 px`, `14 LSB = 0.5 px`), but axis polarity vs Imaging Edge Desktop Bayer phase and `bonobo.bin` `Mode 1 + PSMS(4)` DSP response are unverified statically. | **Left `pixel_shift_c2_v1` unmodified (fail-safe).** Complete Bonobo `0x39` packet & Mode 1/2 proof documented below. |
| **Target B** | `> 1/8000 s` Electronic Shutter Overclock (`1/12800 s`, `1/16000 s`, `1/32000 s`) | **BREAKTHROUGH — `1/12800 s` (`0x1DAA`, `77.01 us`) IS 100% SILICON-SAFE IN BOTH 14-BIT & 12-BIT STILLS!** IMX710 hardware `SHR0` floors: 14-bit Still (`0x00a000`, `HMAX=1042`) = **`68.944 us` (`1/14,504 s`)**, 12-bit Cont (`0x00a100`, `HMAX=488`) = **`34.306 us` (`1/29,150 s`)**. `1/12800 s` has `+11.7%` 14-bit headroom; `1/16000 s` (`61.04 us`) violates 14-bit floor (and `C_Imager::SetExposure @ 0x0039b1d8` logs without clamping!); `1/32000 s` (`30.52 us`) is a **hard IMX710 silicon wall** in ALL still modes. | **BUILT & VERIFIED in `motion_lab_c2_v1` Row 3 (`"E-Shut 1/12800 (14b)"`).** Pure volatile CP RAM (`0 B` CP cave, `0` I-cache flush, `0` NVRAM), RO Mechanical `1/4000 s` guards, `NATV` pill `"E-SHUT 1/12800"`, guaranteed Off/L38 rollback. |
| **Target C** | Live Focus Magnifier / Punch-In During Movie Recording (`REC == 1`) | **MAJOR CP DISCOVERY — CP ALREADY SUPPORTS DISPLAY-ONLY MONITOR FOCUS MAG DURING ACTIVE MOVIE REC!** CP state `0x09` (Movie REC) explicitly registers `PID 0x3019` (`0x00d98318 -> 0x008dcee9 -> [2, 0x65, 0x09]`). Transition `0x09 -> 0x65` (`0x00ed9cde`) locks Imager (`0x0109`) & Video Encoder (`0x0d09`) untouched and switches ONLY Display Scaler Subsystem 2 to `0x4e` (`SendVDF_SetMonitorFocusMag @ 0x001b9e9c`). Block is AP-side `appFw.so` HAITA (`0x604` / `CAUTION 0x2c5 @ 0x023e4848`); `PID 0x301a` pan is absent in Movie, and S&Q `0x6e/0x6f` cleanly rejects `0x3019` with `0` assert. | **Complete Ver. 2.01 binary proof & safe integration blueprint documented below** (no blind shared-HAITA patch outside module ownership). |

---

## Target A — True Physical 1-Pixel / Half-Pixel IBIS Piezo Pixel Shift (`cpapp-b.bin` & `bonobo.bin`)

### A.1 Hardware Backend Selection (`CXD90057` Bonobo BIS DSP vs External SPI MCU)
- `BKID 0x000f0001` (loaded into CP BSS at `0x01A0850C`, `256 B`) holds `u16[0] = 0x0066` in Ver. `2.01` `CX89700_ALLLANG.bin`.
- `(0x0066 & 7) == 6` selects the **CXD90057 Integrated Bonobo BIS DSP** (`bonobo.bin`, `172,144 B` proprietary non-ARM bytecode), bypassing the legacy External SPI Servo MCU path (`0x00a6cbe6: b.w #0xaa5c08`).

### A.2 Exact 40-Byte Bonobo `0x39` Servo Command Packet (`0x0171a7f0`)
Disassembly of `0x00418dac..0x00418e0a` proves the servo target structure at **`0x01A05E40`** is serialized into the 40-byte Bonobo SPI command packet **`0x0171a7f0`** as follows:

| Packet Offset | Source in CP RAM | Size | Meaning |
| :--- | :--- | :---: | :--- |
| `+0x00` | Immediate `0x39` | `u8` | Bonobo BIS servo target command opcode |
| `+0x03` | `*(u8*)(0x01A05E40 + 0x0C)` | `u8` | Coordinate space: **`1`** = Calibrated Cartesian `(X, Y, Roll)`, **`2`** = Raw 3-coil actuator `(ch0 Y_L, ch1 Y_R, ch2 X)` |
| `+0x04` | `*(i32*)(0x01A05E40 + 0x00)` | `i32` | `Target0` (Q16 fixed-point: `X<<16` in Mode 1, `ch0 Y_L` in Mode 2) |
| `+0x08` | `*(i32*)(0x01A05E40 + 0x04)` | `i32` | `Target1` (Q16 fixed-point: `Y<<16` in Mode 1, `ch1 Y_R` in Mode 2) |
| `+0x0C` | `*(i32*)(0x01A05E40 + 0x08)` | `i32` | `Target2` (Q16 fixed-point: `Roll<<16` in Mode 1, `ch2 X` in Mode 2) |
| `+0x10` | `*(u8*)0x01B1AFF5` | `u8` | Sub-control flags |
| `+0x11` | `*(u8*)0x01B1AFF6` | `u8` | BIS DSP operating mode (`1`/`2` = SteadyShot IS, **`4`** = PSMS when `pkt[+0x6F] == 1` @ `0x00aa8682`, `6` = Centering) |

### A.3 Native Sony 4/16-Shot PSMS Engine in `cpapp-b.bin` (`0x00aa8830..0x00aa8940`)
Sony's complete 4-shot and 16-shot Pixel Shift Multi Shooting (`PSMS`) coordinate generator **is compiled into ILCE-7CM2 Ver. `2.01` `cpapp-b.bin`**:
- Reads shot index `idx = *(u8*)(0x0171AB20 + 0x0C)` (`0..15`), generates the exact `(dy, dx) in {0, 1, 2, 3}` half-pixel scan grid, and writes **Mode 2 (raw 3-coil actuator space)** to `0x01A05E40`:
  ```text
  Target0 (ch0 Y_L) = ((int8_t)*(0x01A0962C + 0x70) * dy) << 13
  Target1 (ch1 Y_R) = ((int8_t)*(0x01A0962C + 0x71) * dy) << 13
  Target2 (ch2 X)   = ((int8_t)*(0x01A0962C + 0x72) * dx) << 13
  Mode              = 2   (raw 3-coil space)
  ```
- Note the `3-coil` mechanical architecture: the sensor stage uses **two independent vertical coils (`Y_L` & `Y_R`)** plus one horizontal coil (`X`). Equal vertical translation without unintended Roll/tilt requires per-unit matched `Y_L` and `Y_R` Hall gain constants.

### A.4 Smoking-Gun Barrier A1 — Missing Per-Unit Factory 3-Coil Hall Calibration (`0x0013d104..0x0013d314`)
- Exhaustive `movw`/`movt` reference scanning across all `18.09 MB` of `cpapp-b.bin` proves **`0x0013d104..0x0013d314`** is the **sole writer** of `0x01A0962C + 0x70..+0x72` (`BKID 0x000f0025`).
- Disassembly of `0x0013d104..0x0013d314` reveals Sony's factory PSMS calibration jig routine:
  - Drives each coil individually (`ch0 = Y_L`, `ch1 = Y_R`, `ch2 = X`) to `-step` and `+step`.
  - Averages `r8` Hall sensor displacement samples (using `d3 = 0.0625 = 1/16` for `ch0`/`ch1` and `d6 = 0.03125 = 1/32` dual-sensor average for `ch2`, `d7 = 4.0`, clamped to `256.0`).
  - Stores `round((pitch * 2 * step * 4.0) / (avg_pos - avg_neg))` into `u8[0x01A0962C + 0x70..+0x72]`.
- In Ver. `2.01` `CX89700_ALLLANG.bin`, **`BKID 0x000f0025 + 0x70..+0x73 == 00 00 00 00`**. ILCE-7CM2 bodies skip Sony's factory PSMS 3-coil calibration station on the assembly line.
- **Hardware Risk:** Injecting a guessed synthetic scalar into `Mode 2` (`0x01A0962C + 0x70..+0x72`) risks mismatched `Y_L` vs `Y_R` coil gain -> induced sensor Roll/tilt or piezo servo instability/runaway.

### A.5 Proven Calibrated Alternative & Barrier A2 — Live Cartesian Mode 1 Override (`0x01A09F2C`, `BKID 0x000f0028`)
Forensics also uncovered Sony's live calibrated **Cartesian Mode 1** target override path:
- Every cyclic IBIS servo tick (`0x00ab03f4 -> 0x00ab4390`), CP reads **`0x01A09F2C + 0x10`** (mode `1..5`) and **`+0x0A / +0x0C / +0x0E`** (`s16` Cartesian `X`, `Y`, `Roll`), copies them to `[0x0171AA38 + 0x8A/8C/8E]`, and `0x00aa8736 -> 0x00aa8798` writes `X<<16`, `Y<<16`, `Roll<<16`, `Mode = 1` into `0x01A05E40` (the exact factory-calibrated Cartesian coordinate space used by normal SteadyShot at `0x00aa87d6`!).
- The exact **Mode 1 physical calibration constant** is proven by two independent instructions in `cpapp-b.bin`:
  - `0x00ab15be: movs r3, #0xb7` (`183 = (6000 / 32768) * 1000` -> **`0.18310547 um/LSB`**)
  - `0x00aaeda8: movw r1, #0x1555` (`5461 = round((32768 / 6000) * 1000)` -> **`5.461333 LSB/um`**; Roll constant `0x15133077` = `+/- 6.0 deg` full scale).
- For the ILCE-7CM2 **IMX710** sensor (`5.14 um` pixel pitch):
  - **1.0 pixel (`5.14 um`) = `28.071 LSB`** (`28 LSB = 5.127 um`, `-0.25%` error)
  - **0.5 pixel (`2.57 um`) = `14.036 LSB`** (`14 LSB = 2.563 um`, `-0.25%` error)
- **Why we DO NOT ship blind Mode 1 injection without optical bench validation:**
  1. Axis sign/polarity (`+183` vs `-183` at `0x00ab15be`/`0x00ab15d6`) and X/Y sensor-to-Bayer phase mapping cannot be guaranteed statically against Imaging Edge Desktop's expected `(0,0) -> (0,+1) -> (+1,+1) -> (+1,0)` reconstruction order without an optical target chart.
  2. `bonobo.bin` (`172 KB` opaque non-ARM DSP bytecode) behavior when simultaneously fed `pkt40[+0x03] = 1` (Mode 1) and `pkt40[+0x11] = 4` (PSMS state at `0x00aa8682`) cannot be statically proven fault-free.
  3. Frame-synchronous stepping in `Shortest` interval requires a CP executable cave (`0x00C2FF80..0x00C2FFBF`) plus live verification that `CapMgr` sets `[r4, #0x78] = 1` on a7C II.
- **Decision:** Leave `pixel_shift_c2_v1` unmodified and 100% hardware-safe.

---

## Target B — `> 1/8000 s` Electronic Shutter Overclock (`cpapp-b.bin`, `appFw.so` & `motion_lab_c2_v1`)

### B.1 Exact APEX `Tv` Exposure Formula (`cpapp-b.bin:0x008c9b06`)
Disassembly of `0x008c9b06` establishes the exact Ver. `2.01` shutter-time conversion:
```text
T_exp (us) = 1,000,000 * 2^((0x1000 - Tv) / 256)
```

### B.2 IMX710 Silicon `HMAX` / `SHR0` Hardware Floor Audit (`0x00131490..0x001315ea` & `0x0039b14c`)
Disassembly of the IMX710 drive-mode descriptor table (`0x00131490..0x001315ea`) and `C_Imager::SetExposure` (`0x0039b14c`) proves the exact hardware minimum integration time (`T_exp_min`) for every IMX710 readout mode:

| IMX710 Mode ID | Readout Description | `HMAX` (clocks) | Hardware `T_exp_min` | Max Safe Speed |
| :--- | :--- | :---: | :---: | :---: |
| **`0x00a000`** | **14-bit 33 MP Still** (Single / Lossless RAW) | `1042` | **`68.944 us`** | **`1/14,504 s`** |
| **`0x00a100`** | **12-bit 33 MP Continuous Still** (Hi / Hi+) | `488` | **`34.306 us`** | **`1/29,150 s`** |
| `0x000821` / `0x000ae0` | 11-bit Video Readout (Movie only) | — | `25.361 us` | `1/39,430 s` |

**Critical Silicon Safety Finding (`C_Imager::SetExposure @ 0x0039b1d8..0x0039b238`):**  
`C_Imager::SetExposure` validates `min_shr <= shr <= (VMAX - margin)` and prints `"IMG:Invalid SetExposure Error!!"` on violation, **but DOES NOT clamp or abort** — it proceeds to write the out-of-range `shr` directly to IMX710 SPI registers (`0x011f8328` / `0x011f832c`)!

Evaluating every candidate speed against the verified IMX710 floors:

| APEX `Tv` | Nominal Speed | Exact `T_exp` | vs 14-bit Floor (`68.944 us`) | vs 12-bit Floor (`34.306 us`) | Silicon Verdict |
| :---: | :---: | :---: | :---: | :---: | :--- |
| `0x1C00` | `1/4000 s` | `244.14 us` | `+254.1%` | `+611.7%` | **Mechanical Shutter Ceiling — NEVER TOUCHED!** |
| `0x1D00` | `1/8000 s` | `122.07 us` | `+77.1%` | `+255.8%` | Stock Electronic Shutter Ceiling |
| `0x1D55` | `1/10000 s` | `96.95 us` | `+40.6%` | `+182.6%` | **100% SAFE** in 14-bit & 12-bit |
| **`0x1DAA`** | **`1/12800 s`** | **`77.01 us`** | **`+11.7%` MARGIN** | **`+124.5%` MARGIN** | **TRUE UNIVERSAL 14-BIT & 12-BIT SILICON CEILING — SHIPPED!** |
| `0x1E00` | `1/16000 s` | `61.04 us` | **-11.5% (VIOLATES!)** | `+77.9%` | **UNSAFE in 14-bit Single!** Deliberately excluded to prevent un-clamped `SHR0` error. |
| `0x1F00` | `1/32000 s` | `30.52 us` | **-55.7% (VIOLATES!)** | **-11.0% (VIOLATES!)** | **HARD IMX710 SILICON WALL IN ALL STILL MODES!** |

### B.3 Native Firmware Table Readiness (`cpapp-b.bin` & `appFw.so`)
Both processors **already** include native display/denominator entries past `1/8000 s`:
- `cpapp-b.bin:0x00d91f34` (shutter denominator table x10): `[39]=80000` (`1/8000`), `[40]=100000` (`1/10000`), **`[41]=128000` (`1/12800`)**, `[42]=160000` (`1/16000`), `[45]=320000` (`1/32000`).
- `appFw.so:0x04b84510` (UI shutter table): `[77]=1/8000 (0x1f40)`, `[78]=1/10000 (0x2710)`, `[79]=1/12000 (0x2ee0)`, **`[80]=1/12800 (0x3200)`**, `[81]=1/16000 (0x3e80)`, `[85]=1/32000 (0x7d00)` .. `[90]=1/80000`.

### B.4 Exact Volatile CP RAM BK4 Ceiling Slots (`0 B` CP Cave, `0` I-Cache Flush, `0` NVRAM)
CP populates two BK4 blocks into volatile DRAM BSS at boot (`0x00d90350` & `0x00d90380`). Zero peer headers across the entire repository touch `0x01AA4B00..0x01AA4F00`:

| CP RAM VA | BK4 Source | 64B Line | Stock | Armed (`1/12800 s`) | Role & Reader Proof |
| :--- | :--- | :--- | :---: | :---: | :--- |
| **`0x01AA4B4A`** | `0x02a6000c +0x00` | `0x01AA4B40` | `0x1D00` | **`0x1DAA`** | E-Shutter TvMax (read at `0x0032ddaa`, `0x0032d57a`, `0x0089f20a` ONLY when `0x008a36fa() != 0`) |
| **`0x01AA4BE2`** | `0x02a6000c +0x98` | `0x01AA4BC0` | `0x1D00` | **`0x1DAA`** | E-Shutter TvMax in `0x008cbbbe(r0==1)` (`0x0031e6e0`, `0x0031e93c`, `0x00898cda`) |
| `0x01AA4BEA` | `0x02a6000c +0xA0` | `0x01AA4BC0` | `0x1C00` | **READ-ONLY GUARD** | Var-Shutter Mechanical Max (`1/4000 s`) — NEVER WRITTEN, verified `== 0x1C00` before & after! |
| **`0x01AA4BEC`** | `0x02a6000c +0xA2` | `0x01AA4BC0` | `0x1CF8` | **`0x1DA2`** | Var-Shutter / Anti-Flicker E-Shutter Max (`0x008a0a7a`, preserves exact `-8` stock margin) |
| `0x01AA4C02` | `0x02a6000c +0xB8` | `0x01AA4C00` | `0x1C00` | **READ-ONLY GUARD** | Mechanical Shutter TvMax (`1/4000 s`) — separate cache line, NEVER WRITTEN, verified `== 0x1C00`! |
| `0x01AA4DFE` | `0x02a60010 +0x14` | `0x01AA4DC0` | `0x0800` | **READ-ONLY GUARD** | AE 30 s slow-end floor guard — NEVER WRITTEN, verified `== 0x0800`! |
| **`0x01AA4E00`** | `0x02a60010 +0x16` | `0x01AA4E00` | `0x1D00` | **`0x1DAA`** | AE exposure ceiling (`0x0031e414`) |

### B.5 Implementation & Verification in `motion_lab_c2_v1`
- **Menu Slot:** Row 3 (`alias 3380`, exclusive donor leaf `0x05AF3EA8`, `didx=0x044b`, `grp=1086`, `sid=0x0808`) -> **`"E-Shut 1/12800 (14b)"`** (preserving Row 0 `Off`, Row 1 `Smooth Refl 8f (3EV)`, Row 2 `Smooth Refl 16f (4EV)`, Row 4 `Holy-Grail Sunset`, Row 5 `Holy-Grail Sunrise`, Row 6 `Focus HyperTL`).
- **Fail-Closed Safety Architecture (`motion_lab_core.h` & `motion_lab_block.c`):**
  1. Runs strictly on `motion_worker_main` (zero UI-thread DMA stalls).
  2. Refuses fail-closed if `RecStatus != 0` OR if `appFw.so` base / `APPFW_REC_STATUS_FN @ 0x0285C1E0` prologue check fails (`ml_rec_status_or_fail_closed` returns `1u` on mismatch).
  3. Ephemeral 4,096 B `libsencore.so` DMA (`LIBSC_ALLOC/FREE/CCACHE/XFER` prologue-guarded) with `scope_dmm_yield` (`DMYL`) cooperative handshake; always unmaps `/dev/mem`, frees DMM handle, and releases `DMYL` on every exit path.
  4. Hard address whitelist `ml_eshut_write_allowed(va, len)` permits ONLY `len == 2` at `{0x01AA4B4A, 0x01AA4BE2, 0x01AA4BEC, 0x01AA4E00}`.
  5. Pre-flight + post-write readback verifies all 3 read-only guards (`0x1C00`, `0x1C00`, `0x0800`) and all 4 target slots, automatically rolling back on any verification mismatch.
  6. Publishes `NATV` corner pill **`"E-SHUT 1/12800"`** (`UX_SRC_MOTION = 24u`, `NATV_ACCENT_CYAN`) + toast `"E-SHUT 1/12800 * 14B SAFE"`.
  7. Selecting Row 0 (`Off`) OR running **Level 38 put-back** restores all 4 CP RAM slots back to exact stock (`0x1D00 / 0x1D00 / 0x1CF8 / 0x1D00`) and clears the `NATV` corner pill before `worker_state` transitions to `ML_WORKER_STOPPED`.

**Rebuilt `motion_lab_c2_v1` Artifacts & Audit Results:**
- **PIC Block:** `31,088 B` (`7,176` AArch64 insns, `0 ADRP`, `0 LSE`, `0 FP-arith`, `0 NVRAM`, `0 R_AARCH64_ABS64/RELATIVE` across `352` relocs, `0` internal string pointers, `0` B AP/CP RX cave, all 7 NEON int SIMD ops verified: `rshrn, uadalp, uaddlp, uaddw, uaddw2, umaxv, uminv`, `e_hook = 0x4d38`).
- **Level 36 (`libJit_c2_level36_motion_lab_c2_v1.so`):** `40,904 B` (`<= 65,520 B`), SHA-256 `89d74fac2b185f9107a0629e2359a6ad0b93ea0b4cb8e39c23e9ecf166cdc947` — `c2_level_run --selftest` **36/36 PASS**
- **Level 37 (`libJit_c2_level37_motion_lab_c2_v1.so`):** `42,512 B` (`<= 65,520 B`), SHA-256 `d321cc88581fe3bfe26b6b16bdc9e842083e02a0652d80511368bbc9b114a4a4` — `c2_level_run --selftest` **36/36 PASS**
- **Level 38 (`libJit_c2_level38_motion_lab_c2_v1.so`):** `42,360 B` (`<= 65,520 B`), SHA-256 `a35500e063a4ebb005fc73ef2eeb0771d63b365f131fc4041fc9df0e7e1f8e07` — `c2_level_run --selftest` **36/36 PASS**
- **Unit & Integration Suites:**
  - Host x86_64 (Zig CC `-O2 -Wall -Wextra -Werror`): **5,566 / 5,566 assertions PASS**
  - Ubuntu WSL GCC 13.3.0 (`-O2 -Wall -Wextra -Werror`): **5,569 / 5,569 assertions PASS**
  - WSL2 QEMU AArch64 Cortex-A53 (`AArch64-NEON-SIMD`): **5,569 / 5,569 assertions PASS**
  - Solo Layer-1 QEMU Smoke + Menu Walker (`all_ok: true`, `1425` leaves, `5867` rows, `0` leaks, `0` CP diffs on L38 put-back, `69` CP headers verified `0` conflicts)
  - Collision Audits: `0` overlaps across `391` peer `appFw.so` headers + full `audit_all_collisions.py` **PASS** (ALL 73 MODE PROFILES (53 MP + 37 CP + 60 L37 PB modules; 61 expected_pb_*.h PIC-ptr clean): 0 collisions, 0 guard clashes, 0 .rela.dyn overlaps)
  - macOS Mach-O Portability (`test_macos_macho_compile.py --static-only`): **PASS** (All macOS Apple Silicon Mach-O HOST_TEST static gates passed)
  - Telemetry Decoder (`dump_wave10_telemetry.py --selftest`): **PASS**
  - Repo `.pyc` Count: **`0`**

---

## Target C — Live Focus Magnifier / Punch-In During Movie Recording (`appFw.so` & `cpapp-b.bin`)

### C.1 AP-Side (`appFw.so`) IPC & HAITA Inhibition Gate
- Triggering Focus Magnifier invokes `sequence_set_focus_magnification_mode::run()` (`0x034cf148 -> 0x0353a8e8`), which transmits **CP IPC `PID 0x3019`** (`0x90030001`). Panning the magnified ROI transmits **`PID 0x301a`** (`0x03544b60`).
- `appFw.so` locks out Focus Magnifier during Movie Recording purely at the AP UI / HAITA layer:
  - Parameter IDs: `PRM_focus_magnification_mode` (`0x603`), `PRM_HAITA_focus_magnification_mode_still_image_shooting_status_exposure_mode_still_movie_sq` (`0x604`), `PRM_launch_focus_magnifier` (`0xb14`).
  - Caution handler: `CAUTION_ID_dlg_rec035_focus_mag` (`0x2c5` @ `0x023e4848`, calling `0x01b6b344` and indexing caution strings `0x0200a550`, `0x0200a749`, `0x0200a74b`, `0x0200a74c`).

### C.2 Groundbreaking CP Proof — Independent Display-Only Monitor Focus Magnifier ALREADY Exists in Movie REC (`0x09 -> 0x65`)!
Disassembly of CP's mode state machine **`s_path_selector` (`0x004b295e -> 0x00b1f418 / 0x00b1f45c`)** and its 320-entry `(cur_state, pid)` dispatch table **`0x00d97468..0x00d98868`** (current state at `*(u32*)0x01a52ad4`) proves the CP display pipeline **is already architecturally decoupled from the video encoder during recording**:

| CP State (`*(u32*)0x01a52ad4`) | Meaning | `PID 0x3019` (Mag Toggle) | `PID 0x301a` (ROI Pan) | Transition Opcodes (`0x00d96410..0x00d97370`) |
| :---: | :--- | :--- | :--- | :--- |
| **`0x02`** | Stills LiveView | **YES** (`0x00d976d8 -> 0x008dcead -> [2, 0x1c, 0x02]`) | **YES** (`0x00d976e8 -> 0x008dcef3 -> [2, 0x10, 0x02]`) | `0x02 -> 0x1c` (`0x00ed9508`, 12 ops): reconfigures Subsystems 1, 2 (`0x43`), 3, 4, 6, 0xB |
| **`0x08`** | Movie Standby (`0x02 + PID 0x3000`) | **YES** (`0x00d98308 -> 0x008dcedf -> [2, 0x64, 0x08]`) | **NO** | `0x08 -> 0x64` (`0x00ed9cba`, 9 ops): Subsystems 1 (`0x16`), 2 (`0x4f`), 3 (`0x0b`), 4 (`0x0f`), 6 (`0x11`), 0xB (`0x11`) |
| **`0x09`** | **Movie REC Active** (`0x08 + PID 0x3001 -> 0x4c -> 0x4d -> 0x4e -> 0x09`) | **YES!! (`0x00d98318 -> 0x008dcee9 -> [2, 0x65, 0x09]`)** | **NO** | **`0x09 -> 0x65` (`0x00ed9cde`, 7 ops):** `0x0109, 0x024e, 0x0310, 0x0d09, 0x8007, 0x0308, 0x8004` <br> **`0x65 -> 0x09` (`0x00ed9cec`, 5 ops):** `0x0109, 0x0209, 0x0308, 0x0d09, 0x8007` |
| `0x6e` / `0x6f` | S&Q / HFR Recording | **NO** (clean rejection) | **NO** | `s_path_selector` (`0x004b2976 -> 0x004b298c`) logs `"FW: Error! s_path_selector Can't Exec cur_state[%d] req[%d]"` and returns `0` — **ZERO assert/crash!** |

**Subsystem Opcode Breakdown of `0x09 -> 0x65` (`0x00ed9cde`):**
- `0x0109`: Subsystem 1 (Imager / Capture Pipeline) — **stays in state `0x09` (100% UNINTERRUPTED!)**
- `0x0d09`: Subsystem `0xD` (Video Encoder / Codec) — **stays in state `0x09` (100% UNINTERRUPTED — zero recorded frame crop or glitch!)**
- **`0x024e`**: Subsystem 2 (EVF / LCD VDF Display Scaler) — switches **ONLY** the viewfinder/LCD monitor path to state `0x4e` (`MonitorFocusMag`), driven by `SequenceAsync_SetMonitorExtenderFocus @ 0x001b3ba8 -> SendVDF_SetMonitorFocusMag @ 0x001b9e9c + SendVEF_SetEffectMonitorFocusMag @ 0x001bae98` (completely independent of Stills `SendVDF_SetFocusMag @ 0x001b9cf0`).
- Returning via `0x65 -> 0x09` (`0x00ed9cec`) restores `0x0209` cleanly while keeping `0x0109` and `0x0d09` locked.

### C.3 Why Target C Is Documented as a Verified Blueprint (Rather Than Blindly Patched Today)
1. **Shared HAITA Ownership Boundary:** Unlocking native button/screen flow requires patching `appFw.so`'s shared HAITA inhibition evaluator (`PRM 0x604` / `CAUTION 0x2c5 @ 0x023e4848`), which sits outside `motion_lab_c2_v1`'s exclusive donor leaf and requires coordination with `menu_icons_ux` / ScreenManager hooks.
2. **ScreenManager Stack Desync Risk:** Calling `0x034cf148` directly from a background worker while `REC == 1` without relaxing `PRM 0x604` risks desynchronizing `appFw.so`'s active ScreenManager stack (`SID 15..20 / 0x343`) if the user presses `MOVIE STOP` while magnified.
3. **Verified Hardware Scope Limitations:**
   - Center/preset Monitor Focus Mag (`PID 0x3019 -> 0x024e`) is natively wired for **normal Movie REC (`0x09`)** ONLY.
   - Interactive ROI panning (`PID 0x301a`) is **not registered** in CP states `0x08` or `0x09` (Stills `0x02` only).
   - S&Q / HFR recording states (`0x6e`/`0x6f`) omit `PID 0x3019` (clean error log, `0` assert).
4. **Safe Future Dedicated-Module Blueprint (`rec_mag_c2_v1`):**
   - Intercept `PRM_HAITA_focus_magnification_mode_*` (`0x604`) / `CAUTION_ID_dlg_rec035_focus_mag` (`0x2c5 @ 0x023e4848`) ONLY when `RecStatus == 1` AND `MovieMode != S&Q` (verified via CP state `0x01a52ad4 == 0x09` or AP S&Q getter), so native Focus Magnifier button presses route through `appFw.so`'s own `sequence_set_focus_magnification_mode` (`PID 0x3019 -> CP 0x09->0x65`), auto-exiting `0x65 -> 0x09` cleanly on `MOVIE STOP` with full ScreenManager coherence and L38 rollback!
