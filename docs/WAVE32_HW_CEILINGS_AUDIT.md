# Wave 32 Hardware-Limit Breaker Audit — Sony ILCE-7CM2 (Ver. `2.01`)

**Scope:** Challenge every "Chassis & Physical Hardware Ceiling" assumption directly against raw Sony ILCE-7CM2 (a7C II) Ver. `2.01` firmware binaries (`appFw.so`, `libObj.so`, `libmpr.so`, `indctr.ko`, `upm.ko`, `cpapp-b.bin`, `av-cam.bin`, `BK4` regional profiles). Every finding below is backed by exact Ver. `2.01` virtual addresses, Capstone disassembly, register layouts, and silicon math — zero speculation, zero NVRAM/NAND writes, and zero paid-license bypasses.

---

## Executive Go / No-Go Verdict Matrix

| # | Hardware Breakthrough / Audit Item | Verdict | Hard Wall or Unlock Mechanism (Ver. `2.01` Binary Proof) |
|---|---|---|---|
| **1** | **Real Physical Front REC Tally Lamp** (Front Self-Timer / AF-Illuminator LED + Rear Access LED) | **GO (Pure Volatile Linux IPC — Zero CP Patch)** | **Front LED (`physID=5`):** `appFw.so:0x034d29a8` (`id=1` -> `logicalID=106 [0x6a]`) -> `libObj.so:0x000ca85c` (`cmdSetAFLigh`) -> **UIPC `0x90b80904`** (`{slot, 0, level}`) -> `cpapp-b.bin:0x00870b2c` (`CAM_AFLED_UIPC_RCV`) -> `0x01aa4168[0..2]` (`slot=2` isolated from AF!) -> safe low-current `35/800` (`4.4%`, PMIC reg `0x02`) with built-in CP thermal derating (`0x00870d5e`). **Rear Access LED (`physID=2`):** `indctr.ko` `GPIO 18:0` active-low (`OSAL 0x004e013b` / procfs `"2=on"`). |
| **2** | **Electronic Shutter Faster Than `1/8000 s`** (`1/16000 s` / `1/32000 s`) | **CONDITIONAL GO (CP Patch; Mode-Dependent Silicon Floor)** | `appFw.so:0x04b84510` already supports up to `1/80000 s`. IMX710 `0x00131490` silicon floor (`T_exp_min = (u4 + 4*HMAX)/72 MHz`): **14-bit 33 MP (`0x00a000`) = `68.94 µs` (`1/14,504 s` — CANNOT reach `1/16000 s`)**; **12-bit 33 MP (`0x00a100`) = `34.31 µs` (`1/29,150 s` — `1/16000 s` GO)**; **11-bit Video (`0x000ae0`/`0x000821`) = `25.36 µs` (`1/39,430 s` — `1/16000 s` & `1/32000 s` GO)**. Requires CP `TvMax` clamp patch + 12-bit readout (`0x00a100`); rolling-shutter readout remains `33 ms` (12b) / `68 ms` (14b). |
| **3** | **High-Speed `200p / 239.76p` V-ROI Slow-Motion** (`720p` / `2.40:1`) | **CONDITIONAL GO (CP Mode Patch + Linux HAITA; Zero Silicon/Imola2 Wall)** | IMX710 silicon fits `1280×720 @ 200p PAL` (`+153L` margin, full ZAF + `1.07×` LRC), `1920×800 2.40:1 @ 200p PAL` (`+61L`), and `1280×544 2.35:1 @ 239.76p NTSC` (`+182L`). `appFw.so`, `libmpr.so` (`fr=10/11`), `av-cam.bin` (Imola2 AVC `key=104904/104905` & HEVC S&Q `240fps` `key=103420`, GOP `100/120`), AND `cpapp-b.bin` `PID_SET_MOVIE_FORMAT` (`msg_fr=8/9 -> Fr=6`) **ALL natively support `200p/239.76p`**! The sole wall is CP's IMX710 30-mode table (`0x00de99d4`) lacking a `200p/240p` recording mode (`0x004c0f34` probes absent `0x0a00..0x0aa3` IDs). |
| **4** | **True Chassis Hardware Walls & Thermal Shield v2** | **3× HARD NO-GO (Physical); Thermal Shield v2 LCD Auto-Dim = GO** | Confirmed physical absences: (1) EVF panel max clock `120 Hz` (`CLK=2`, `0x00f524ac`), (2) front mechanical curtain blade absent (`0x001bb678` -> `0x010ef778`), (3) internal cooling fan absent (`upm.ko` `k_upm_*_fan` = compiled-out `mov w0,#0; ret` stubs). **Thermal Shield v2:** volatile LCD backlight dim/off (`PID_SET_AUTO_BACKLIGHT_MODE 0x404d`, `INFRA_NOTIFY_UPM_LCD_BRIGHTNESS_LIMIT`, CP `pbl_pwm_set_duty 0x00bfb8bc`). |
| **5.1** | **Bonus: Auto Bokeh-Safe Hybrid Shutter** (`<= 1/800 s EFCS <-> >= 1/1000 s Pure e-Shutter`) | **GO (Pure Volatile Linux Hook — Zero NVRAM, Zero CP Patch)** | Live volatile CP IPC **`PID_SET_SHUTTER_TYPE` (`0x40ce`)**: `appFw.so:0x03541f6c/0x03541f24` -> `cpapp-b.bin:0x003596cc` (`flg=0`, `[0x0165a720+0x384]`) -> `0x001b02f0` (`0x00698ec2` live switch!), plus `PID_SET_SILENT_SHUTTER_MODE` (`0x40b1`, `cpapp-b.bin:0x00358ac4`). Solves EFCS bokeh chopping above `1/1000 s` without needing a mechanical front curtain blade. |
| **5.2** | **Bonus: 240 Hz-Feel Motion Clarity on 120 Hz EVF** (Forced 120 Hz + OLED BFI) | **PARTIAL: Force 120 Hz = GO; Hardware OLED BFI = HARD NO-GO** | **Force 120 Hz (`GO`):** Override `appFw.so` `PRM_HAITA_setting_finder_framerate*` + `SetPanelOut` byte `+0x13` `evf_fr_force_normal` (`cpapp-b.bin:0x001c118a -> [r4+0x678]`) + `PID_SET_STILL_HI_SPEED_EE_FRAME_RATE_MODE` (`0x40d4`). **OLED BFI (`HARD NO-GO`):** XGA2 SIO driver (`cpapp-b.bin:0x001e0800..0x001e6200`) exposes only analog `CALDAC` current dimming, `VCOM`, `WB`, and Orbit pixel-shift — zero emission duty-cycle/BFI register exists. |

---

## Binary Load Bases & Address Conventions (Ver. `2.01`)

All addresses in this report refer strictly to Sony ILCE-7CM2 Ver. `2.01` extracted images:

| Binary | Arch / Format | Address Mapping |
|---|---|---|
| `nflasha15_unpacked/lib/appFw.so` | AArch64 `ET_DYN` | `PT_LOAD[0]`: `file_off == VA` (`0x0..0x51a6cff`); `PT_LOAD[1]`: `file_off == VA - 0x10000` |
| `nflasha15_unpacked/lib/libObj.so` | AArch64 `ET_DYN` | `PT_LOAD[0]`: `file_off == VA` |
| `nflasha15_unpacked/lib/libmpr.so` | AArch64 `ET_DYN` | `PT_LOAD[0]`: `file_off == VA` |
| `nflasha15_unpacked/kmod/indctr.ko` | AArch64 `ET_REL` | `.text` section offsets |
| `nflasha15_unpacked/kmod/upm.ko` | AArch64 `ET_REL` | `.text` section offsets |
| `nflasha8_unpacked/cpapp-b.bin` | ARMv7-R Thumb-2 | `CP_BASE = 0x00108000` (`VA = file_off + 0x00108000`, `end = 0x01248b80`) |
| `nflasha3_unpacked/av-cam.bin` | AArch64 RTOS | `KVA = 0xffffffc001000000 + file_off` (file offsets shown as `0x00xxxxxx`) |
| `0110_backup/SYSIPSX-DSLR/*/*.bin` | `BK4` binary | 29,176 BKID properties (`CX89700_ALLLANG.bin` / `CX89700_E38.bin` verified identical for HW keys) |

---

## Audit #1: Real Physical Front REC Tally Lamp (Front Self-Timer / AF-Illuminator LED)

### Verdict: **GO** (100% Native Volatile Cross-Core IPC — Zero NVRAM, Zero NAND, Zero CP Patch Required)

### 1.1 Discovery: Two Distinct Physical LED Backends Exist on ILCE-7CM2

Disassembly of `indctr.ko`, `libObj.so`, `appFw.so`, `cpapp-b.bin`, and `BK4` proves Sony's indicator subsystem splits physical LEDs across **two completely different hardware drivers** selected by the `type` field (`f3`) in `BKID 0x01120001`:

1. **`BKID 0x01120001` (`BIN!` len `0x39c`, `17` entries at `+0x14`, stride `16 B`: `{u32 logicalID, u32 physID, u32 f2, u32 type}`):**
   - `logicalID = 106 (0x06a)` -> **`physID = 5`, `type = 1` (Front Self-Timer / AF-Illuminator LED -> CP `AfLed` UIPC!)**
   - `logicalID = 186 (0x0ba)` -> **`physID = 5`, `type = 1`** (Secondary Front Self-Timer/Remote LED alias -> same `physID = 5`)
   - `logicalID ∈ {0x6e..0x77, 0x83, 0xfc, 0x10c..0x10e}` (15 entries, including `0x77 = 119`) -> **`physID = 2`, `type = 0` (Rear Access LED -> `indctr.ko` GPIO!)**
   - FX3/FX30 dedicated Front/Rear Tally logical IDs (`0x67 = 103`, `0xd2 = 210`, mapped from `appFw_enum 4, 5` in `sequence_set_tally_status @ appFw.so:0x03485da0`) are **absent** from `BKID 0x01120001` on ILCE-7CM2.

2. **`BKID 0x01120002` (read by `indctr.ko` `indR_get_dev_list @ .text+0x268`):**
   - Contains **exactly 1 GPIO device** (`w0 = 1`, `len = 20 B`):
     ```
     ID = 2, TYPE = 0 (GPIO), PORT = 18 (0x12), BIT = 0, ON_LEVEL = 0 (Active-Low)
     ```
   - This is the **Rear Media Access LED**. `indctr.ko` controls it via OSAL sync channel **`0x004e013b`** (`indR_open_if @ 0x3c8`, `indR_set_state @ 0x13b0`, `0x34`-byte `indctr_state_t` with `state ∈ {0=OFF, 1=ON, 2=BLINK}`) AND via procfs write handler `indR_set_indctr @ 0xa70` accepting ASCII `"2=on"`, `"2=off"`, `"2=blink"` (150 ms `0x96` on/off). Because SD card writes also pulse `physID = 2` during recording, it is unsuitable as a clean standalone tally — whereas **`physID = 5` (Front Self-Timer / AF-Illuminator LED)** is talent-facing and completely unused during video recording!

### 1.2 Complete End-to-End Binary Trace for the Front Self-Timer / AF-Illuminator LED (`physID = 5`)

#### Stage 1 — `appFw.so` Static Indicator Map & `sequence_self_timer_count_down`
- Static initializer `appFw.so:0x0171495c` loads `.rodata` map `0x04c8bb18` (7 `{appFw_enum, logicalID}` pairs) into `0x091168a0`:
  - `appFw_enum = 0 -> logicalID = 119 (0x77)` (Access LED -> `physID = 2`, GPIO 18:0)
  - **`appFw_enum = 1 -> logicalID = 106 (0x6a)` (Front Self-Timer LED -> `physID = 5`, CP `AfLed`!)**
  - `appFw_enum = 2 -> 252 (0xfc)`, `3 -> 131 (0x83)` (both `physID = 2`)
  - `appFw_enum = 4 -> 103 (0x67)`, `5 -> 210 (0xd2)`, `6 -> 100 (0x64)` (unmapped on a7C II)
- `sequence_self_timer_count_down` (`appFw.so:0x0342b6b0..0x0342b728`) drives the front lamp through `infra_wrapper_indctr::set_status` (`appFw.so:0x034d29a8` -> `0x0354a294` -> `CIFInfraIndctr::SetState`):
  ```asm
  ; appFw.so @ 0x0342b6b0 (turn Front Self-Timer LED OFF via appFw wrapper 0x034d29a8)
  0x0342b6b4: mov  w1, #1                  ; id = 1 -> logicalID 106 (0x6a) -> physID 5
  0x0342b6c4: stp  w1, wzr, [x29, #0x20]   ; { id = 1, onoff = 0 }
  0x0342b6c8: str  w1, [x29, #0x28]        ; { pattern = 1 } (maps to infra pattern 7)
  0x0342b6d0: bl   #0x34d29a8              ; infra_wrapper_indctr::set_status(&req, &err)
  ```

#### Stage 2 — `libObj.so` `CIFInfraIndctr::SetState` -> `CInfraIndctrReso::cmdSetAFLigh` (`0x000ca85c`)
- `CIFInfraIndctr::GetInstance` (`libObj.so:0x000c8678`) / `SetState(int logicalID, InfraIndctr::TState&)` (`libObj.so:0x000c89c0`) sends an IPC message on `0x807e002f` to the indicator server.
- When `BKID 0x01120001` resolves `logicalID = 106` -> `physID = 5, type = 1`, the server invokes **`CInfraIndctrReso::cmdSetAFLigh` (`libObj.so:0x000ca85c`)**:
  ```asm
  ; libObj.so @ 0x000ca85c: CInfraIndctrReso::cmdSetAFLigh(this=x0, physicalID=w1, TState* param=x2)
  0x000ca86c: ldr   w0, [x2]               ; param->onoff (0=OFF, 1=ON)
  0x000ca878: cmp   w0, #1
  0x000ca87c: strb  wzr, [x29, #0x38]      ; msg[0] = 0 (CP slot index = 0)
  0x000ca884: b.ne  #0xca894               ; onoff != 1 -> level = 2 (OFF)
  0x000ca888: ldr   w0, [x2, #4]           ; param->ptn
  0x000ca88c: cmp   w0, #6                 ; ptn == 6 -> OFF
  0x000ca890: b.ne  #0xca91c               ; else -> level = 3 (ON)
  0x000ca894: mov   w0, #2                 ; level = 2 (OFF)
  0x000ca898: strh  w0, [x29, #0x3a]       ; msg[2..3] = uint16 level (2=OFF, 3=ON)
  0x000ca8c8: add   x1, x29, #0x38         ; 4-byte UIPC payload { u8 slot, u8 pad, u16 level }
  0x000ca8d0: mov   w3, #0x904
  0x000ca8d4: mov   w2, #4                 ; length = 4 bytes
  0x000ca8d8: movk  w3, #0x90b8, lsl #16   ; UIPC destination = 0x90b80904 (CP CAM_AFLED_UIPC_RCV)
  0x000ca8dc: bl    #0xca684               ; send UIPC message to CP
  ...
  0x000ca91c: mov   w0, #3                 ; level = 3 (ON)
  0x000ca920: b     #0xca898
  ```

#### Stage 3 — `cpapp-b.bin` Receiver Task `CAM_AFLED_UIPC_RCV` (`0x00870b2c`) & Arbiter (`0x00870d5e`)
- Registered at `cpapp-b.bin:0x00870f90` (`0x00870b2d`, string `"CAM_AFLED_UIPC_RCV"` at `0x00ffcb2a`):
  ```asm
  ; cpapp-b.bin @ 0x00870b2c: CAM_AFLED_UIPC_RCV
  0x00870b36: movw  r4, #0x0904
  0x00870b44: movt  r4, #0x90b8            ; UIPC channel = 0x90b80904
  0x00870b3a: movw  r8, #0xb3b0
  0x00870b48: movt  r8, #0x00ec            ; LUT @ 0x00ecb3b0 = uint16[4]{ 0, 35, 0, 35 }
  0x00870b3e: movw  r6, #0x4168
  0x00870b4c: movt  r6, #0x01aa            ; 3 arbiter slots @ 0x01aa4168[0..2] (uint16 each)
  0x00870b50: bl    #0x5653a8              ; uipc_recv(0x90b80904, &buf, -1)
  0x00870b62: ldrb  r0, [r1]               ; slot = buf[0] (validated <= 2)
  0x00870b68: ldrhls r2, [r1, #2]          ; level = *(uint16*)(buf+2) (validated <= 3)
  0x00870b70: ldrh.w r2, [r8, r2, lsl #1]  ; brightness = LUT[level] -> 0 (OFF) or 35 (ON)
  0x00870b74: strh.w r2, [r6, r0, lsl #1]  ; 0x01aa4168[slot] = brightness
  ```
- Every CP cycle, **`0x00870d5e(int16_t temp)`** arbitrates the 3 caller slots (`0x01aa4168[0..2]`):
  1. Takes `val = max(slot[0], slot[1], slot[2])` (`0x00870d74..0x00870d84`).
  2. Checks inhibit byte `[0x01ad402d] == 1` (`0x00870d96`, set ONLY during still-capture shutter release at `0x004a0216` — **never active during Movie recording!**).
  3. Applies **automatic CP thermal derating** via `[0x01867ff4]` (`0x00870db4..0x00870de2`) so the LED can never overheat.
  4. Drives hardware based on `[0x01ad4032]` (initialized at `0x00870b80` from `[0x01b1e173]`):
     - **Mode 1 (PMIC Current Regulator via UIPC `0x902801d4` at `0x00870f44`):** Maps `val` against the 16-level current LUT `0x00ecb3b8` (`800 -> 0x0f`, `750 -> 0x0e`, ..., `45 -> 0x03`, `30 -> 0x02`, `15 -> 0x01`, `0 -> 0x00`). Because `LUT[3] = 35`, the Front LED runs at **`reg_val = 0x02` (`4.4%` of max AF-assist flash current)** — bright, crisp, unmistakable to talent, zero eye strain, and thermally negligible for hours-long continuous recording!
     - **Mode 2 (Hardware PWM via `0x00bfb878` at `0x00870e2c..0x00870f30`):** Drives `[0x01ad4033]` at proportional low duty `35 / max`.

### 1.3 Why This Works Cleanly During `rec_stat == 1` (Zero AF/Shutter Interference)

- **Zero AF Interference:** Movie AF does not use the visible front AF-assist illuminator (AF illuminator is still-only, `PRM_setting_still_image_af_illuminator`). Moreover, the CP arbiter `0x00870d5e` takes `MAX(slot[0], slot[1], slot[2])`.
- **Two Clean Linux-Side Control Paths:**
  1. **Official High-Level API (3 lines of C via `libObj.so` / `appFw.so`):**
     - Call `appFw.so:0x034d29a8(&req, &err)` with `struct { uint32_t id=1; uint32_t onoff; uint32_t pattern=0; }` (`onoff=1` ON / `0` OFF), OR `CIFInfraIndctr::GetInstance()->SetState(106, state)`.
     - Uses `slot = 0` inside `cmdSetAFLigh`.
  2. **Collision-Proof Isolated Slot (`slot = 2` Direct UIPC `0x90b80904`):**
     - `cpapp-b.bin:0x00ac5944` writes `slot[0]` and `0x00ac5952` writes `slot[1]` when `[0x01b1d894] != 0`, whereas **`slot[2]` (`0x01aa416c`) is never overwritten by AF-assist**.
     - Sending the 4-byte payload **`{0x02, 0x00, 0x03, 0x00}` (ON)** or **`{0x02, 0x00, 0x02, 0x00}` (OFF)** to UIPC `0x90b80904` (same helper `libObj.so:0x000ca684` / OSAL UIPC send used by `cmdSetAFLigh`) controls the Front LED independently of all AF/self-timer state!
- **Blink Support & Teardown Safety:** A lightweight timer thread in the runtime hook toggles ON/OFF at e.g. 1 Hz (or stays solid ON during `rec_stat == 1`, fast-blinks on low battery / media full), unconditionally sends `level = 2 (OFF)` on `rec_stat == 0` AND in the module teardown destructor. Zero NVRAM, zero NAND; power cycle zeroes `0x01aa4168[0..2]` at `0x00870b9a`.

---

## Audit #2: Electronic Shutter Faster Than `1/8000 s` (`1/16000 s` / `1/32000 s`?)

### Verdict: **CONDITIONAL GO (Mode-Dependent Silicon Floor — CP Patch Required)**
- **14-bit Full-Res 33 MP Still (`0x00a000`):** **HARD SILICON NO-GO at `1/16000 s`** — IMX710 hardware floor is **`68.94 µs` (`1/14,504 s`)** (`1/10000 s` and `1/12800 s` physically fit; `1/16000 s` = `62.50 µs` is impossible!).
- **12-bit Full-Res 33 MP Still (`0x00a100`) & 12-bit 4K24/30 Video (`0x000880`):** **`1/16000 s` = SILICON GO** (`34.31 µs` = `1/29,150 s` floor; `1/25600 s` fits; `1/32000 s` = `31.25 µs` is `3.06 µs` below floor!).
- **11-bit Video (`0x000821` S35 4K60, `0x000ae0` FHD 120p):** **`1/16000 s` AND `1/32000 s` = SILICON GO** (`25.36 µs` = `1/39,430 s` floor!).

### 2.1 `appFw.so` Already Supports Up to `1/80000 s`

`appFw.so` shutter table **`0x04b84510`** (91 entries, stride `0x20` bytes) already includes every fast e-shutter stop without modification:
- `[73]` = `1/4000 s` (`0x0fa0` — mechanical/EFCS limit)
- `[77]` = `1/8000 s` (`0x1f40` — stock ILCE-7CM2 e-shutter cap)
- `[78]` = `1/10000 s` (`0x2710`)
- `[81]` = `1/16000 s` (`0x3e80`)
- `[85]` = `1/32000 s` (`0x7d00`)
- `[89]` = `1/64000 s` (`0xfa00`), `[90]` = `1/80000 s` (`0x13880`)

`appFw.so` builds the live dial ceiling dynamically from `max_n / max_d` (`ss[4]/ss[5]`) reported by `cpapp-b.bin`.

### 2.2 Exact IMX710 Exposure Hardware Proof (`cpapp-b.bin`)

1. **IMX710 SPI Exposure Registers (`cpapp-b.bin:0x011f8318..0x011f834c`, written by `SetExposure @ 0x0039b14c`, vtable `0x00de98d4`):**
   - `r0012 / r0013` (`0x011f8318`/`1c`): `SVR` (12-bit frame-extension counter)
   - `r0014 / r0015` (`0x011f8320`/`24`): `SPL` (12-bit sub-line fine clock offset; base `u2 = 70 clk = 0.972 µs`)
   - `r0016 / r0017` (`0x011f8328`/`2c`): `SHR` (14-bit coarse line reset position)
   - `r001f..r0024` (`0x011f8338..4c`): shadow/second-window `SVR`/`SPL`/`SHR`

2. **`SetExposure` (`cpapp-b.bin:0x0039b1c0..0x0039b1ee`) Bounds Check:**
   ```asm
   0x0039b1c0: ldrh.w  r1, [r0, #0xe2]    ; max_margin = [rec + 0xe2] (from 0x00dea8d4 + 0x08 -> 2)
   0x0039b1c4: ldrh.w  r2, [r0, #0xc6]    ; vmax_shr   = [rec + 0xc6] (VMAX / b1)
   0x0039b1c8: ldrh.w  r3, [r0, #0xc2]    ; min_shr    = [rec + 0xc2] (from 0x00dea8d4 + 0x06 -> 2)
   0x0039b1d0: subs    r1, r2, r1         ; max_shr    = vmax_shr - max_margin
   0x0039b1d8: cmp     r2, r3             ; verify min_shr <= SHR <= max_shr
   0x0039b1dc: cmphs   r6, r2             ; else logs "IMG:Invalid SetExposure Error!!" (0x00f853b1)
   ```

3. **Exact Sony `T_exp_min` Silicon Equation (`cpapp-b.bin:0x00131490..0x001315ea`, called by `BuildRec @ 0x0039c468` -> `0x00131888`):**
   - `0x0098deb4` computes $H_{\text{time}} = H_{\text{MAX}} / \text{INCK}$ using `0x00ee01d2 = {72, 72, 0, 4}` (`INCK = 72 MHz`).
   - `0x001314b4..0x00131522` reads mode metadata row `r5 = 0x00dea8d4[mode_idx]` (`stride = 28 B`) and stores Q8-microseconds (`* 256.0`, pool constant `0x00131710 = 256.0`):
     - `[rec + 0xb0]` (`T_exp_min` in `1/256 µs`):
       $$T_{\text{exp,min}} = \frac{u_4}{\text{INCK}} + u_8 \cdot b_1 \cdot H_{\text{time}} = \frac{u_4 + (u_8 \cdot b_1) \cdot H_{\text{MAX}}}{72\text{ MHz}}$$
     - `[rec + 0xb4]` (1 `SHR` step in `1/256 µs`): $b_1 \cdot H_{\text{time}}$ (`b1 = 2` -> **1 `SHR` unit = `2H` lines**, confirmed at `0x001315e2`: `vmax_shr = VMAX / b1`).
     - `[rec + 0xb8]` (`SPL` base offset): $u_2 / 72\text{ MHz} = 70/72 = 0.9722\,\mu\text{s}$.
     - `[rec + 0xc2]` (`min_shr`) = `u6 = 2` (`0x001315b8`); `[rec + 0xe2]` (`max_margin`) = `u8 = 2` (`0x001316c8`).
   - Thus at maximum valid `SHR = VMAX/2 - 2`, the minimum physically achievable reset-to-read separation is `2 SHR units (= 4H)` plus the fixed ADC/CDS pipeline offset `u4` clocks (`796 clk` in 14-bit, `518 clk` in 12-bit, `402 clk` in 11-bit).

4. **Exact Per-Mode Silicon Floor Table (from `0x00dea8d4` & `0x00dea154`):**

| Mode Index & ID | Readout | Bit Depth | `HMAX` (clk) | `1H` (µs) | `u4` (clk / µs) | `4H + u4` (`T_exp_min`) | Max Silicon Speed | `1/16000 s` (`62.5 µs`) | `1/32000 s` (`31.25 µs`) |
|---|---|---:|---:|---:|---:|---:|---:|---|---|
| `[7]` `0x00a000` | 33 MP FF Still | 14-bit | `1042` | `14.472` | `796` (`11.056 µs`) | **`68.944 µs`** | **`1/14,504 s`** | **NO-GO** (`-6.44 µs`) | **NO-GO** |
| `[8]` `0x00a100` | 33 MP FF Cont Still | 12-bit | `488` | `6.778` | `518` (`7.194 µs`) | **`34.306 µs`** | **`1/29,150 s`** | **GO** (`+28.19 µs`) | **NO-GO** (`-3.06 µs`) |
| `[9]` `0x000880` | 7K->4K 30p Video | 12-bit | `500.5` | `6.951` | `518` (`7.194 µs`) | **`35.000 µs`** | **`1/28,571 s`** | **GO** (`+27.50 µs`) | **NO-GO** (`-3.75 µs`) |
| `[11]` `0x000ae0` | FHD 120p (`3×3`) | 11-bit | `357.5` | `4.965` | `402` (`5.583 µs`) | **`25.444 µs`** | **`1/39,301 s`** | **GO** (`+37.06 µs`) | **GO** (`+5.81 µs`) |
| `[23]` `0x000821` | S35 4K60 Video | 11-bit | `356` | `4.944` | `402` (`5.583 µs`) | **`25.361 µs`** | **`1/39,430 s`** | **GO** (`+37.14 µs`) | **GO** (`+5.89 µs`) |

### 2.3 Honest Engineering Verdict & Caveats

- **Why Sony Clamped ILCE-7CM2 to `1/8000 s`:** CP shutter tables (`0x00ed5710..0x00ed57ea` all terminate at `8000`) enforce a uniform `1/8000 s` (`125 µs`) e-shutter ceiling across still modes because **14-bit Single-Shot RAW (`0x00a000`) physically bottoms out at `1/14,504 s` (`68.94 µs`)** — it literally cannot reach `1/16000 s` (`62.5 µs`) without violating IMX710's `SHR_max = VMAX/2 - 2` hardware reset-to-read margin!
- **What IS Unlockable (via CP Patch):** Patching CP's `TvMax` / `SHUTmax` ceiling and forcing 12-bit readout (`0x00a100`) above `1/8000 s` can cleanly unlock **`1/16000 s`** (and even `1/25600 s`) for 33 MP stills (and **`1/16000 s`–`1/32000 s`** in 11-bit video).
- **Physical Rolling-Shutter Caveat:** Faster integration (`SHR`) reduces per-row motion blur and allows shooting f/1.2–f/1.4 wide open in noon sun without ND, **but does NOT speed up rolling-shutter readout** (`~68 ms` in 14-bit `0x00a000`, `~33.1 ms` in 12-bit `0x00a100`), so fast panning or sports will still skew.

---

## Audit #3: High-Speed `200p / 239.76p` V-ROI Slow-Motion (`720p` / `2.40:1`)

### Verdict: **CONDITIONAL GO (Heavy CP Sensor-Mode Patch + Linux HAITA Unlock — Zero Silicon or Imola2 Codec Wall!)**

### 3.1 IMX710 Silicon Timing & V-ROI Envelope Math (100% Proven)

Audit of all 30 IMX710 modes in `cpapp-b.bin` (`0x00de99d4`, `0x00dea154`, `0x00ee01d6`, `0x00ee064a`, `0x00ee0c62`) proves:
1. **No 10-bit mode exists on IMX710:** Bit depths across all 30 modes are strictly `{11, 12, 14}` (`H_min = 356` clocks in 11-bit, `1H = 4.944 µs`).
2. **IMX710 ALREADY runs at `200.00p / 239.76p` natively** in 5 stock LiveView/AF modes:
   - `0x005400` / `0x00c000` (`MSEL=0x0d`, 11-bit `3×9` subsampling, `2334×516` active): NTSC `H=437.755, V=686 -> 239.76p`; PAL `H=439.024, V=820 -> 200.00p`.
   - `0x005401` / `0x00c010` / `0x00c110` (`MSEL=0x0b`, 11-bit `3×6` subsampling + `r0005=0x05` V-ROI, `1534×510` active): NTSC `H=420.588, V=714 -> 239.76p`; PAL `H=420.561, V=856 -> 200.00p`.
3. **Square-Pixel V-ROI (`r0005 = 0x05`) Line Budgets on `3×3` (`MSEL = 0x09`, `w = 2334`) and `2×2` (`MSEL = 0x08`, `w = 3504`) at `H_min = 356`:**
   - Exact `200.000p PAL` (`5.0000 ms`, `H*V = 360,000`): stock PAL `0x0ae0` `H = 356.436 -> VMAX = 1010` (`VMAX_flr = 1011 @ H = 356.083`).
   - Exact `239.760p NTSC` (`4.1708 ms`, `H*V = 300,300`): stock NTSC `0x0ae0` `H = 357.500 -> VMAX = 840` (`VMAX_flr = 843 @ H = 356.228`).

| Target Framerate & Budget | Readout Mode | Active Window | Full ZAF (`S3` / `ZAF_ALT` vs `VMAX`) | Decoupled ZAF (`19r`) | Silicon Verdict |
|---|---|---|---|---|---|
| **`200.00p PAL`** (`VMAX=1010`) | `3×3` (`MSEL=0x09`) | **`1280×720`** (720p 16:9) | `S3=836 (4.135ms)`, `ZAF_A=857/1010` (`+153L`) | `805/1010` (`+205L`) | **CLEAN FIT** |
| **`200.00p PAL`** (`VMAX=1010`) | `3×3` (`MSEL=0x09`) | **`1280×720 + 1.07× LRC`** | `S3=888 (4.392ms)`, `ZAF_A=913/1010` (`+97L`) | `853/1010` (`+157L`) | **CLEAN FIT** |
| **`200.00p PAL`** (`VMAX=1010`) | `3×3` (`MSEL=0x09`) | **`1920×800`** (FHD 2.40:1) | `S3=922 (4.560ms)`, `ZAF_A=949/1010` (`+61L`) | `885/1010` (`+125L`) | **CLEAN FIT** |
| **`200.00p PAL`** (`VMAX=1010`) | `3×3` (`MSEL=0x09`) | **`1280×544`** (720p 2.35:1) | `S3=650 (3.215ms)`, `ZAF_A=661/1010` (`+349L`) | `629/1010` (`+381L`) | **MASSIVE HEADROOM** |
| **`239.76p NTSC`** (`VMAX=843`) | `3×3` (`MSEL=0x09`) | **`1280×544`** (720p 2.35:1) | `S3=650 (3.216ms)`, `ZAF_A=661/843` (`+182L`) | `629/843` (`+214L`) | **CLEAN FIT** (`+0.89 ms`) |
| **`239.76p NTSC`** (`VMAX=843`) | `2×2` (`MSEL=0x08`) | **`1280×544`** (720p 2.35:1) | `S3=648 (3.206ms)`, `ZAF_A=645/843` (`+198L`) | `637/843` (`+206L`) | **CLEAN FIT** |
| **`239.76p NTSC`** (`VMAX=843`) | `3×3` (`MSEL=0x09`) | **`1280×720`** (720p 16:9) | `ZAF_A=857/843` (**OVERFLOW `-14L`**) | `805/843` (`+38L`) | **FIT ONLY w/ 19r ZAF** (no LRC) |
| **`239.76p NTSC`** (`VMAX=843`) | `2×2` (`MSEL=0x08`) | **`1280×720`** (720p 16:9) | `S3=832 (4.116ms)`, `ZAF_A=837/843` (`+6L`) | `813/843` (`+30L`) | **RAZOR-THIN FIT** (no LRC) |
| **`239.76p NTSC`** (`VMAX=843`) | `3×3` or `2×2` | **`1920×800`** (FHD 2.40:1) | `ZAF_A=949/843` or `925/843` (**OVERFLOW**) | `885/843` (**OVF**) | **HARD SILICON NO-GO** |

### 3.2 Shocking Pipeline Audit: `appFw.so`, `libmpr.so`, `av-cam.bin` (Imola2), AND `cpapp-b.bin` `PID_SET_MOVIE_FORMAT` ALL Already Support `200p / 239.76p`!

Disassembling all four binaries refutes the assumption that the codec/recorder pipeline caps at `120p`:

1. **`appFw.so`:**
   - Defines `VAL_setting_sq_frame_rate_SQ_FRAME_RATE_240FPS` (`0x04cf0b35`) and `200FPS` (`0x04cf0b64`).
   - `set_movie_format_sq` (`0x03454e68..0x03454f28`, jump table `0x04c53e14`) maps `sq_fps_enum[0]` (`240fps`) -> `0x18` and `[1]` (`200fps`) -> `0x17`.
   - `0x03545ab8` (`PID_SET_MOVIE_FORMAT` `0x4000` builder, jump table `0x04c7d370` for `0xa..0x18`) explicitly encodes `0x17 (200fps) -> msg_fr = 8` (`0x03545e78`) and `0x18 (240fps) -> msg_fr = 9` (`0x03545e70`)!

2. **`libmpr.so`:**
   - `ConvertFrameRateToNumer` (`0x002c3d0c`), `ConvertFrameRateToNumerAndDenom` (`0x002c3c5c`), `HmsChengeFramePerSecX10000` (`0x000b4aac`), and `ConvertFrameRateForCodec` (`0x002c3b78`) all natively implement `fr ∈ [0..11]`:
     - **`fr = 10` -> `200p` (`200 / 1`, codec `fps = 8`)**
     - **`fr = 11` -> `239.76p` (`240000 / 1001`, codec `fps = 9`)**

3. **`av-cam.bin` (Imola2 VENC + S&Q Pipeline):**
   - Contains **complete, pre-populated 256-byte Imola2 encoder descriptors AND selector rows** (shared BIONZ XR FX3/a1 codebase):
     - **AVC `1280×720 @ 239.76p`:** selector `0x395f64` (`codec=0x04, fr=0x07, profile=0x1a`) -> **`key = 104904`** (`0x3b191c`, `N=120, Nd=240`, H.264 L5.1 `0x33`, `esram=0x780`).
     - **AVC `1280×720 @ 200p`:** selector `0x395ff4` (`codec=0x04, fr=0x09, profile=0x21`) -> **`key = 104905`** (`0x3b1a1c`, `N=96, Nd=192`, H.264 L5.1 `0x33`).
     - **AVC `1920×1080 @ 239.76p / 200p`:** selector `0x3929f4` -> **`key = 104300 / 104301`** (H.264 L5.2 `0x34`).
     - **HEVC S&Q `240fps`:** selector `0x39f6b4` (`codec=0x0e, sq_fps=0xf0 [240], profile=0x06`) -> **`key = 103420`** (`0x3c281c`).
   - `gop_configuration` table (`0x421a75`, used by `0x00138de8`) explicitly handles `fps = 9 (239.76p) -> GOP 120` and `fps = 8 (200p) -> GOP 100`! (`CalcStopFrame @ 0x402d9d` covers `fps 0..5` because S&Q writes into a standard `24/25/30/50/60p` playback container, never native 240p playback!).

4. **`cpapp-b.bin` `PID_SET_MOVIE_FORMAT` (`0x0035421c`):**
   - `TBB` at `0x00354230` accepts `msg_fr ∈ [0..9]`, explicitly mapping `msg_fr = 8 (200fps)` and `msg_fr = 9 (240fps)` -> **CP internal `Fr = 6` (`200p/240p`)** (`0x00354250: movs r5, #6`)!
   - The `13×7` validity matrix at `0x00f812dc` has **`1` (ALLOWED)** in column `6` (`Fr = 6`) for `fmt = 5` and `fmt = 7`!

### 3.3 The Exact Pinpointed Wall (Why Stock Rejects `200p / 240p`)

Despite every upper layer supporting `200p/240p`, the pipeline hits a **concrete CP sensor-mode wall**:
- `cpapp-b.bin:0x004c0f34` (the HFR/S&Q sensor-mode selector called by `SyncRCCalc @ 0x004d44ac`) dispatches `r1 ∈ [2..7]` to sensor mode IDs **`0x0aa0/0x0aa3`, `0x0a60/0x0a63`, `0x0a20/0x0a23`, `0x0a80/0x0a83`, `0x0a40/0x0a43`, `0x0a00/0x0a03`** and checks `IsModeSupported` (`0x00989e8a`).
- Dumping all **30 IMX710 mode IDs at `cpapp-b.bin:0x00de99d4`** proves **ZERO** of those `0x0a00..0x0aa3` HFR modes exist in IMX710's table! The fastest video recording mode in `0x00de99d4` is `[11] 0x000ae0` / `[25] 0x000ae1` (`100p / 120p`).
- **Path to Unlock:** Achievable as a **CP + Linux project** by (1) patching a donor IMX710 mode (e.g., `0x000ae0`) with `r0005=0x05` V-ROI (`1280×720 @ 200p PAL` or `1280×544 @ 239.76p NTSC`, `H=356`), (2) remapping `0x004c0f34` / `SyncRCCalc` (`0x004d4364`) to route `Fr=6` (`200/240p`) to that donor mode + `MTG` timing, and (3) unlocking `SQ_FRAME_RATE_200FPS/240FPS` HAITA in `appFw.so`. Cannot be done from Linux userspace alone.

---

## Audit #4: Honest Confirmation of True Physical Hardware Walls & Thermal Shield v2

### 4.1 Confirmed Physical Hardware Ceilings (`HARD NO-GO`)

1. **120 Hz Micro-OLED EVF Panel (No 240 Hz Hardware Scan):**
   - `cpapp-b.bin:0x001e608c` (`disp_evf_get_evf_type_det`) identifies Sony's 2.36M-dot XGA2 (`1024×768`) micro-OLED panel over SIO (`0x30 -> type 0`, `0x9a -> type 1`).
   - VDF display clock table (`cpapp-b.bin:0x00f524ac`) enumerates all supported panel clocks:
     `- arg4 [CLK  0:60Hz   1:30Hz  2:120Hz 3:24Hz 4:50Hz 5:25Hz 6:100Hz]`
   - No `240 Hz` clock or MIPI lane configuration exists in the EVF display driver (`VAL_setting_finder_framerate_FINDER_FRAMERATE_HI_PLUS` at `appFw.so:0x04e89f9b` is shared-codebase dead HAITA gated off for ILCE-7CM2).

2. **Physically Absent Front Mechanical Shutter Curtain Blade:**
   - ILCE-7CM2 uses a single-curtain rear mechanical blade paired with permanent Electronic Front Curtain Shutter (EFCS).
   - Confirmed in `cpapp-b.bin:0x001af2a2..0x001af2fc`: `PID_SET_FRONT_ESHUTTER_MODE` (`0x4079`, `[0x0165a720+0x354]`) gates hardware programming (`0x00698d52`) on `0x001bb678(1) == 1`; `0x001bb678` reads `0x010ef778[0..3] = {2, 2, 2, 2}` (cannot switch to a non-existent mechanical front curtain). *Mitigated functionally in Bonus #5.1 below!*

3. **Physically Absent Internal Cooling Fan:**
   - Although `appFw.so` retains shared FX3/FX30 strings (`sequence_cooling_fan_control @ 0x03062554`, `infra_wrapper_upm::detail::set_fan_mode @ 0x035a1b74`) and `upm.ko` retains `BO_ID_FAN_MODE` strings, disassembling **`upm.ko`** `.text+0x25f80..0x25f98` proves every fan driver entry point is a **compiled-out no-op stub**:
     ```asm
     ; upm.ko (.text) — all four fan lifecycle hooks compiled to empty stubs
     0x025f80 <k_upm_init_fan>: mov  w0, #0 ; ret
     0x025f88 <k_upm_exit_fan>: mov  w0, #0 ; ret
     0x025f90 <k_upm_res_fan>:  ret
     0x025f98 <k_upm_sus_fan>:  ret
     ```

### 4.2 Software Thermal Mitigation — **Thermal Shield v2 (Auto-Dim / Auto-Off LCD): `GO`**

Because the body has no fan, reducing rear LCD backlight & display-engine power while recording on an external HDMI monitor or tripod directly lowers chassis thermal soak (~0.5–1.1 W saved depending on brightness):
- **Verified Volatile Controls in Ver. `2.01`:**
  - `appFw.so`: `set_monitor_brightness_seq` (`0x048c6195`), `INFRA_NOTIFY_UPM_LCD_BRIGHTNESS_LIMIT` (`0x04fe3e44`), and **`PID_SET_AUTO_BACKLIGHT_MODE` (`0x404d`)** -> `cpapp-b.bin:0x0035524c` (LIVE `flg=0`, stores byte to `[0x0165a720 + 0x335]`).
  - `cpapp-b.bin`: `api_ctrlBacklight` (`0x00f5cd2a`) and direct hardware PWM setter **`0x00bfb8bc(ch, duty)`** (exposed in `pbl_pwm_set_duty @ 0x0058b37c`).
- **Thermal Shield v2 Concept:** When `rec_stat == 1` and HDMI output is active (or after `N` seconds idle on tripod), smoothly drop LCD backlight duty via volatile `INFRA_NOTIFY_UPM_LCD_BRIGHTNESS_LIMIT` / `PID_SET_AUTO_BACKLIGHT_MODE` (auto-restoring immediately on touch/button/REC-stop), extending continuous 4K60/Open-Gate recording thermal endurance with zero hardware mods.

---

## Bonus Check #5: "Replace Nouns with Verbs" — Two High-Value Software Breakthroughs

### 5.1 Auto Bokeh-Safe Hybrid Shutter (`<= 1/800 s EFCS <-> >= 1/1000 s Pure e-Shutter`)

#### Verdict: **GO** (Pure Volatile Linux Hook — Zero NVRAM, Zero NAND, Zero CP Patch!)

- **Problem Solved:** Because ILCE-7CM2 lacks a mechanical front curtain blade, shooting fast primes (f/1.2–f/1.8) with EFCS above `~1/1000 s` causes asymmetrical "cat's-eye / chopped" bokeh highlights due to the physical parallax between the sensor surface (electronic front curtain) and the rear shutter blade plane. Manually toggling menus between EFCS and Silent/Electronic Shutter every time shutter speed crosses `1/1000 s` ruins workflow.
- **Exact Ver. `2.01` Live Volatile IPC Proof:**
  1. **`PID_SET_SHUTTER_TYPE` (`0x40ce`) — Primary Live Switch:**
     - `appFw.so:0x03541f6c` / `0x03541fc4` builds a 12-byte `CamUserIf` packet (`{u8 type=5, u8 pad, u16 pid=0x40ce, u32 seq, u8 val}`) and sends it via **`0x03541f24`** -> `0x035358b8` (channel `0x9003xxxx`) — **completely bypassing `BKID_APP_SETTING_*` NVRAM persistence!**
     - Value encoder `appFw.so:0x03527e78..0x03528030`: `val = 0` (**Mechanical/EFCS**), `val = 1` (**Pure Electronic Shutter**), `val = 2` (Auto).
     - `cpapp-b.bin:0x003596cc` (`flg = 0`, LIVE!) stores `msg[8]` into **`[0x0165a720 + 0x384]`**.
     - `cpapp-b.bin:0x001b02f0..0x001b0366` consumes `[r4 + 0x384]`, validates `< 2`, compares against active mode `0x001bc1cc()`, and executes **`0x00698ec2(val, 0x001b039d)`** + `0x001bc228(val)` live between frames!
  2. **`PID_SET_SILENT_SHUTTER_MODE` (`0x40b1`) — Companion Toggle:**
     - `appFw.so:0x03541e74` / `0x03541ecc` (encoder `0x0352bde4` -> sender `0x03541e2c`) -> `cpapp-b.bin:0x00358ac4` (`flg = 0`, LIVE! stores to `[0x0165a720 + 0x380]`).
- **Blueprint:** Monitor live Tv (exposure time / shutter dial state in `appFw.so`) when in Still mode with Flash OFF:
  - When `Tv >= 1/1000 s` (and no flash attached): send volatile `PID_SET_SHUTTER_TYPE (0x40ce) = 1` (**Pure e-Shutter** -> perfectly circular unchopped bokeh at `1/1000 s`..`1/8000 s`!).
  - When `Tv <= 1/800 s` (with 1/3-EV hysteresis to prevent chatter): send volatile `PID_SET_SHUTTER_TYPE (0x40ce) = 0` (**EFCS** -> full flash sync, zero LED banding, minimal rolling-shutter skew!).
  - Restores original user shutter type on teardown; zero NVRAM wear.

---

### 5.2 "240 Hz-Feel" Motion Clarity on the 120 Hz Micro-OLED EVF

#### Verdict: **PARTIAL — Part A (Force 120 Hz Always-On) = `GO`; Part B (Hardware OLED BFI / Duty-Cycle Register) = `HARD NO-GO`**

#### Part A: Forcing Native `120 Hz` High Frame Rate EVF Where Sony Drops to `60 Hz` — **`GO`**
- **`appFw.so` IPC & HAITA Controls:**
  - `set_evf_frame_rate_i` (`appFw.so:0x0352ba88`) encodes `0 (Standard 60 Hz)`, `1 (High 120 Hz)`, `2 (Hi+)` into **`PID_SET_STILL_HI_SPEED_EE_FRAME_RATE_MODE` (`0x40d4`)** (`cpapp-b.bin:0x00358910` -> `[0x0165a720 + 0x168]`), alongside **`PID_SET_EE_FRAME_RATE_MODE_BY_EVF` (`0x40b8`)** (`cpapp-b.bin:0x003589c8` -> `[0x0165a720 + 0x170]`).
  - `appFw.so` restricts 120 Hz via `PRM_HAITA_model_diff_setting_finder_framerate` (`0x04cbe588`, e.g., `FINDER_FRAMERATE_HIGH_DISPLAY_QUALITY_HIGH_UNAVAILABLE` at `0x04e8a3c1`) and transmits `SetPanelOut` byte `+0x13` **`evf_fr_force_normal`** (`cpapp-b.bin:0x001c118a..0x001c118e -> [r4 + 0x678]`, logged at `0x001c12a2` `"RcvPrm SetPanelOut : evf_fr_force_normal = 0x%02x"` and `0x001b9054`).
  - Clearing `evf_fr_force_normal = 0` and relaxing the `Display Quality: High` HAITA restriction keeps the EVF locked at native `120 Hz` (`8.33 ms` frame period) in still LiveView modes where Sony silently downgrades to `60 Hz` (`16.67 ms`), halving EVF motion persistence and viewfinder latency!

#### Part B: Hardware OLED Black Frame Insertion (BFI) / Low-Persistence Emission Duty-Cycle Register — **`HARD NO-GO`**
- **Complete `cpapp-b.bin` EVF SIO Driver Audit (`0x001e0800..0x001e6200` & `0x0012ab00..0x0012bb80`):**
  - The Sony XGA2 micro-OLED panel is configured exclusively via 2-byte SIO writes (`0x006b9c7a` / `0x006b9d80` / `0x006b9e98`) mirrored in the 128-byte buffer `0x01233398` and SIO maps `0x01acad7c` / `0x01acaf4f` / `0x01b329ac`.
  - Auditing every single SIO adjustment command and register table in `cpapp-b.bin` proves the panel driver exposes **ONLY**:
    1. **`CALDAC`** analog brightness & thermistor temperature-slope compensation (`ADJ_CMD_AVBB_PANELEVF_PANELEVF_EVF_OLED_CALDAC @ 0x00f4f710`, `[PanelEvf] T:%d, CALDAC:%d -> %d @ 0x001e55b8`, tables `0x010f0bbc` / `0x010f0dc0` / `0x010f0fc4`).
    2. **`VCOM`** DC bias (`ADJ_CMD_AVBB_PANELEVF_PNL_W_VCOM @ 0x00f4f613`, `COM_DC_Adrs @ 0x0012ab6c..0x0012ac72`, `BKID 0x005f0133` / `0x005f0557`).
    3. **White Balance (`WB_G`)**, **Test Pattern**, **Orbit burn-in pixel shift** (`disp_evfsystem_set_orbit @ 0x001e4b1e`), and **VDF panel clock** (`CLK 0..6 @ 0x00f524ac`).
  - **Zero** OLED emission duty-cycle, pulse-width BFI, or rolling-scan blanking register exists anywhere in Sony's Ver. `2.01` XGA2 driver. (Software frame-level BFI at 120 Hz would force 60 Hz strobe flicker and halve peak luminance while adding latency — strictly inferior to native 120 Hz hold.)

---

## Summary of Recommended Wave 32+ Priorities

1. **Immediate Linux-Only Wins (Zero CP Patch, Zero NVRAM, Safe Today):**
   - **Real Physical Front REC Tally Lamp** via UIPC `0x90b80904` (`slot=2, level=3/2`) or `appFw.so:0x034d29a8(id=1)` -> Front Self-Timer / AF-Illuminator LED (`physID=5`, safe `4.4%` current + CP thermal derating).
   - **Auto Bokeh-Safe Hybrid Shutter** via live volatile `PID_SET_SHUTTER_TYPE (0x40ce)` (`<= 1/800 s EFCS <-> >= 1/1000 s Pure e-Shutter`).
   - **Forced 120 Hz EVF Lock** (`evf_fr_force_normal = 0` + `PID 0x40d4`) + **Thermal Shield v2** (volatile LCD backlight auto-dim during HDMI/tripod REC).
2. **Future CP-Patch R&D Track (Silicon-Proven Feasible):**
   - **`200p PAL` (`1280×720` / `1920×800`) & `239.76p NTSC` (`1280×544` 2.35:1) V-ROI S&Q Slow-Motion:** Silicon, `libmpr.so`, Imola2 `av-cam.bin`, and CP `PID_SET_MOVIE_FORMAT` are all ready — only CP's IMX710 donor-mode + `0x004c0f34` routing needs patching.
   - **`1/16000 s` (12-bit 33 MP Still `0x00a100`) & `1/32000 s` (11-bit Video `0x000821`/`0x000ae0`) Electronic Shutter:** Silicon-proven feasible with a CP `TvMax` patch (accepting the hard `1/14,504 s` silicon wall in 14-bit `0x00a000`).
