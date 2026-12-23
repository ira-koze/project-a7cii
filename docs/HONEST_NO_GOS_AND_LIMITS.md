# Honest Binary No-Gos, Hardware Limits & Exclusion Policy

Every entry below was independently audited against unpacked Sony **ILCE-7CM2 (a7C II, Ver. `2.01`)** firmware (`appFw.so`, `cpapp-b.bin`, `libmpr.so`, `av-cam.bin`) via disassembly and cross-reference analysis. We document negative findings with the same rigor as working features so researchers do not waste hours chasing compiled-out stubs, cosmetic traps, or silicon ceilings.

---

## 1. Summary Table — Confirmed No-Gos & Hardware Limits

| Feature / Target | Verdict | Root-Cause Category | Exact Ver. `2.01` Binary / Silicon Proof |
| --- | --- | --- | --- |
| **`Spot: XS` / `Spot: XL` & Custom Cinema AF** (`MID 0x1fb/1fc/5a4`) | **RECLAIMED IN WAVE 24 (`af_spot_custom_c2_v1`)** | Stock table `0x165cf50` bypassed cleanly via 5 CP hooks + AP reticle | Stock `appFw` rows remain a cosmetic trap (`0x165cf50` stores only `L`/`M`, `appFw` aborts on `>=3`). Wave 24 bypasses the broken stock UI completely, routing real AF window scaling via BOOT RAM `0x00115840` across all 5 CP AF consumers (`0x003a26f6`/`0x009a72ee`/`0x009a7330`/`0x009a2b1a`/`0x009fad92`) + synchronized AP reticle scaling (`0x01655f00`, `24/24` ARMv7-R Oracle + `44/44` QEMU PASS, `0x0165cf50` untouched). |
| **Pixel Shift Multi Shooting** (`MID 0x130`) | **SOLVED IN WAVE 21.3 (`pixel_shift_c2_v1`)** | Stock live CP (`TRINITY` `PID 0x40ee`) | Earlier audit searched for `PixelShift`/`PID 0x4036` (`STILL_LOCK`). Re-audit proved CP codename is **`TRINITY`** (`PID 0x40ee`, `0xd94160 flg=1`, `cap_mode=0x17`, `CaptureManager 0x476f60..0x477140`, IBIS stepping `0x876e4c..0x8b8c6c` — 100% live in stock 2.01, `0` `LICENSE_TYPE_*`). Unlocked RAM-only with fail-closed Zero-NVRAM guard (`10/10` Backup hash maps + `20/20` RB-trees). |
| **Pre-Capture (`TIMESHIFT`)** (`MID 0x119..11b`) | **RECLAIMED IN WAVE 24 (`precap_timeshift_c2_v1`)** | Stock IPC stripped; live CP `TimeshiftQueueController` reclaimed | Stock `appFw` IPC senders (`0x352d56c/584/644`) and CP `PID 0x4172/4173` remain compiled-out stubs, **but** Wave 23–24 proved Sony's 500-node `TimeshiftQueueController` is live in CP RAM. `precap_timeshift_c2_v1` drives `[0x01a53495]` (`0x11` S1 / `0x21` AF-ON) and `[0x01a53497]` (`30/50/100` → `0.3s/0.5s/1.0s`) directly via coherent CP DMA (`0 B` RX cave, `0` NVRAM, `35/35` QEMU + `3/3` Oracle PASS). |
| **Composite RAW NR / CompRAW HDR** (`MID 0x133/135/137/138`) | **HARD NO-GO** | Compiled out on both CPUs | `appFw` `0x3440e48 -> 0x34d0f88 -> 0x352d704` (`str wzr, [x1]; ret`); `0` `COMPRAW` handlers in `cpapp-b.bin`. |
| **Step Crop Shooting** (`MID 0x0b1`, 35/50/70mm) | **HARD NO-GO** | Compiled out in `appFw` | `appFw` `0x346e1a4 -> 0x34d11c8 -> 0x352d754` (`str wzr, [x1]; ret`); 2nd callee only dispatches stock `PID_SET_EZOOM_ON` (`0x400f`). |
| **16-bit HDMI RAW Output** (`MID 0x44a/44b`) | **HARD NO-GO** | Compiled out on both CPUs | `PID 0x4092` absent from `cpapp-b.bin`; `appFw` `0x3487f3c` calls `0x352d5a4` & `0x352d5b4` (`str wzr, [x1]; ret`). |
| **`1080p 3:2` @ `120p` NTSC** (`0x0ae0`) | **HARD SILICON LIMIT** | IMX710 readout ceiling | `1722` rows at absolute 11-bit floor `H=356` (`72 MHz`) takes **`8.515 ms` (`117.4 fps` max)** vs `8.342 ms` frame (`119.88p`). |
| **Product Showcase Set** (`MID 0x197`) | **NO-GO** | Compiled-out IPC stub | Sequence `0x311cb98` (`0x352d794` `mov w19, #-0x7fffffff`) → vtable `0x5b42340` `exec 0x3449a3c` → `0x34cbd88` → **`0x352bdd8: str wzr, [x1]; ret`**. |
| **Finder/Monitor `Auto:1` / `Auto:2`** (`MID 0x40e`) | **RECLAIMED IN WAVE 24 (`evf_auto_debounce_c2_v1`)** | Stock jump table no-op; live AP proximity & hinge hooks reclaimed | Stock jump table `0x48b1f48` aliases `Auto`/`Auto:1`/`Auto:2` to `0x2670f2c`. Wave 24 intercepts the live eye-sensor and LCD-hinge handlers (`0x25fbaf4`/`0x268cd88`/`0x268cf14`, 148 B cave `0x01655e00`) to deliver real `Auto:1` (LCD-Open Lock) and `Auto:2` (500 ms anti-chest debounce; `36/36` QEMU cave-exec PASS). |
| **S&Q Motion `3:2` Open Gate** | **NO-GO (`16:9` Auto-Safe in Wave 3)** | `set_movie_format_sq` `Fr = 0` + `f4 != 0` | `set_movie_format_sq` (`0x3454e68`) sends `Fr = 0` (`60p/50p` 16:9 sensor class) and `av-cam.bin` S&Q descriptors carry `f4 = 120/240` (stock `16:9`). Wave 3 modules auto-guard S&Q & Time-Lapse back to clean stock `16:9`. |
| **Native Stock Waveform / False Color Menus** | **ABSENT IN STOCK UI (SOLVED IN WAVE 6)** | No stock UI widget | Zero stock UI screens — **solved in Wave 6** via custom Level 37 Live Hardware Cinema Scopes OSD (`scope_osd_c2_v1`, [`WAVE6_LIVE_SCOPE_OSD.md`](WAVE6_LIVE_SCOPE_OSD.md)) plus zero-patch 60fps `.cube` Display LUTs in [`luts/`](../luts/). |
| **Paid Commercial Licenses (`LICENSE_TYPE_*`)** | **STRICTLY EXCLUDED** | Policy / Legal | These Sony commercial upgrade licenses ( `LICENSE_TYPE_GRIDLINE`, `LICENSE_TYPE_AUTHENTICITY`, B2B/B2C/MPEG HD) are strictly excluded from research & tooling. |

---

## 2. Detailed Binary Proofs

### A. `Spot: XS` / `Spot: XL` & `Custom Focus Area (1..3)`

1. **`Spot: XS` / `Spot: XL` — Cosmetic OSD Trap:**
   - Although `appFw.so` retains hidden menu rows (`MID 0x1fb` `0x5abaa64`/`0x5abac24`, `MID 0x1fc` rows 6/10/21/25, `MID 0x5a4` rows 7/11/22/26) and 6 OSD box dimensions (`0x251c34c` / `0x48c1088`: `S=19×19, M=34×30, L=49×41, XS=14×16, XL=79×64`), both `set_af_area_i` (`0x3529a4c` → `0x3529b90`/`0x3529ca0`) and `set_af_area_with_cmp_i` (`0x3540874` → `0x3540a00`/`0x3540b08`) abort via `bl 0x35aa4b4` on `SpotSize >= 3`.
   - Crucially, inside `cpapp-b.bin`, `GetSpotSize` (`0x99c688`) → `GetAdjustedSpotSize` (`0x99ca02`) feeds AF box table `0x165cf50` (`0x994ca0`/`0x994dcc`), which stores **only two base W×H pairs**: `L` (`+0x30/+0x32` = `0x27/0x2c` + cal) and `M` (`+0x34/+0x36` = `0x17/0x1f` + cal), deriving `S = M >> 1`. Every AF window consumer collapses `3`/`4` (`XL`/`XS`) onto `M` or `L`:
     - `0x9a29b2`: `0 -> M>>1, 2 -> L, else -> M`
     - `0x3a1eae`: `0 -> half, 2 -> L, else -> M`
     - `0x9fad10` (caller `0x9db7f0`): `0 -> S, 1 -> M, else -> L`
   - Unlocking the menus would draw fake XS/XL rectangles on the LCD while autofocus silently focuses on a Medium or Large box.

2. **`Custom Focus Area (1..3)` (`mode = 0x0d`):**
   - `cpapp-b.bin` stores `CustomW/H` (`+0x778/+0x77a` in `[0x0165a720]`) via `PID 0x4022` (`0x8daaa4`), but `GetCustomW` (`0x99c782`) and `GetCustomH` (`0x99c792`) have **6 callers each** total: 1 telemetry copy (`0x3ab998/a0`) and 5 change-detector packers (`0x3b0b1a`, `0x9d06b6`, `0x9d1780`, `0x9d1828`, `0x9d3ff8`) — **zero AF DSP consumers**. `0x3a7248` (`mode == 0x0d`) calls `0x99aaa6`, which reads static bounds from `0xa037b6()` and ignores `CustomW/H`.
   - `appFw.so` `0x3529a4c` (`0x3529d00`) and `0x3540874` (`0x3540b78`) abort on `mode == 5`, never populate PID payload `+0x1c/+0x1e`, and ship no Custom W×H resize screen.

### B. Compiled-Out Tier-2 Features (`Pixel Shift`, `Pre-Capture`, `Comp RAW NR`, `Step Crop`, `16-bit HDMI RAW`)

Cross-referencing `appFw.so`'s 360-entry `PID_SET_*` table (`0x5850650`), its `118` compiled-out `str wzr, [x1]; ret` IPC stubs (`0x352d360..`), and `cpapp-b.bin`'s 348-entry Cetus PID table (`0x10faba0..0x10fc6d0`) closes all five features definitively:

- **Pixel Shift (`MID 0x130` — RECLASSIFIED -> SOLVED IN WAVE 21.3):** Earlier analysis missed Sony's internal CP codename **`TRINITY`** because it checked `PID 0x4036`/`0x4040` (generic `STILL_LOCK` / `CHECK_RELEASE_ERROR`). Full tracing of `appFw.so:0x3470870 -> 0x34cf988 -> 0x3538160` proved Pixel Shift sends **`PID 0x40ee` (`PID_SET_TRINITY_MODE`)**, which is `flg = 0x00000001` (ENABLED) at `cpapp-b.bin:0xd94160` (`0x10fab8c[219] -> 0x359e89`), with full `cap_mode = 0x17` capture & IBIS stepping (`0x476f60..0x477140`, `0x876e4c..0x8b8c6c`) already live in stock Ver. `2.01` and **zero** `LICENSE_TYPE_*` checks. Wave 21.3 (`pixel_shift_c2_v1`) unlocks `MID 0x130` + all 18 interval sub-rows in RAM while neutralizing all 5 Pixel Shift NVRAM entries (`0x5db/5dc/5dd/8a8/8a9`) in BOTH Backup hash maps (`0x8838b08`/`0x8854a40`) and all 4 Backup RB-trees (`0x88d9260/298/2d8/338`) so NVRAM is never written even on power-down!
- **Pre-Capture (`MID 0x119..0x11b`, `0x1a7`):** `appFw.so` IPC senders `0x352d56c` (`cmd 0x12c`), `0x352d584` (`cmd 0x12d`), and `0x352d644` (`cmd 0x12e`) are `str wzr, [x1]; ret`; `cpapp-b.bin` `PID 0x4172/0x4173` (`0x8daa9c`/`0x8daaa0`) are `movs r0, #1; bx lr`. Even flipping `[0x01a5317c] = 1` in `cpapp` RAM cannot make `Pre-Capture = On` stick because the next coprocessor status sync overwrites `0x2867cd4` back to `0`.
- **Composite RAW NR (`MID 0x133/135`) & CompRAW HDR (`MID 0x137/138`):** `sequence_set_compraw::exec` (`0x3440e48`) → `0x34d0f88` → **`0x352d704: str wzr, [x1]; ret`**; `0` `COMPRAW` / `HDR_SHOOT` handlers in `cpapp-b.bin`.
- **Step Crop Shooting (`MID 0x0b1`):** `sequence_set_step_crop::exec` (`0x346e1a4`) → `0x34d11c8` → **`0x352d754: str wzr, [x1]; ret`**; its second callee `0x34cd5c8` only dispatches stock `PID_SET_EZOOM_ON` (`0x400f`, Clear Image / Digital Zoom).
- **16-bit HDMI RAW Output (`MID 0x44a/44b`):** `PID 0x4092` (`PID_SET_RAW_EXTERNAL_OUTPUT`) is missing from `cpapp-b.bin`; `sequence_start_movie_recording_raw_only` (`0x3487f3c`) calls **`0x352d5a4`** and **`0x352d5b4`**, both `str wzr, [x1]; ret`.

### C. `Product Showcase Set` (`MID 0x197`) & `Finder/Monitor Auto:1 / Auto:2` (`MID 0x40e`)

- **Product Showcase (`MID 0x197`, leaf `0x5a3b738`):** The sequence constructor (`0x311cb98`) allocates a negative sentinel handle via `0x352d794` (`mov w19, #-0x7fffffff` / `[0x5ef3fe0]` init `0x80000000`), and its vtable (`0x5b42340`) `exec` method (`0x3449a3c`) invokes `0x34cbd88` (`cmd 0x1f`) → **`0x352bdd8: str wzr, [x1]; ret`** (with `0x34cbdc8` `cmd 0x20` → **`0x352bde0: ret`**). The IPC backend was compiled out.
- **Finder/Monitor `Auto:1` / `Auto:2` (`MID 0x40e`, leaf `0x5a04de0`):** Disassembling `0x2670efc..0x2670f28` reveals a byte jump table at `0x48b1f48` (`bytes[0..7] = [0, 0, 0, 46, 46, 46, 79, 114]`). Enum values `0` (`Auto`), `1` (`Auto:1`), and `2` (`Auto:2`) all compute target `0x2670f2c + (0 << 2) = 0x2670f2c` — identical execution path.

### D. Hardware & Silicon Ceilings

- **`1080p 3:2` @ `119.88p` NTSC (`0x0ae0`):** On IMX710 (`72 MHz` INCK), the 3:2 binned `2334×1558` readout (`win[6]` `0x5020`, 11-bit `col 3`) requires `XVS_end = 160 + 1558 + 4 = 1722` rows. At the absolute 11-bit silicon floor `HMAX = 356`, readout takes **`8.515 ms` (`117.4 fps` max)**, overflowing `119.88p`'s `8.342 ms` (`V = 1680`) frame window by `35..42` rows (`0.173..0.208 ms`). *(By contrast, `59.94p`, `50p`, and `100p PAL` all fit within budget and are now built & Oracle-verified in Wave 24 as `--lab-og1080-hfr` — see [`WAVE24_FRONTIER_AND_SILICON.md`](WAVE24_FRONTIER_AND_SILICON.md)!)*
- **`4K 3:2` @ `29.97p` NTSC (`0x0880`):** Stock `0x0880` NTSC runs `H_avg = 500.5, V = 4800` (`33.367 ms`), so `4876` full-height rows (`33.895 ms`) overflows by `-76` rows (`-0.528 ms`). *(Tightening `0xdea154[9]` to `H = 490+2/7, V = 2450×2 = 4900` stays inside IMX710's `0xa100` `H=488` rating with `+24` rows margin, but requires dedicated thermal/TG validation and is not enabled in the stable suite.)*
- **Other Physical / Compiled-Out Ceilings:**
  - `XAVC HS 8K` (`IMX710` is `7008×4672 < 7680×4320`), `S&Q 240fps/200fps` (max `120fps` FHD), `e-Shutter > 1/8000s` (IMX710 ceiling), `Finder Frame Rate: Higher 240Hz` (EVF maxes at `120Hz`), `e-Front Curtain Off` (body lacks full-mechanical front curtain), `REC Lamp` (no physical tally LED), `Fan Control` (passively cooled chassis), `FTPES/SFTP` & `IPsec` (`0` glue in `appFw.so`), `AF Tracking for Speed Change` / `Stills Log` / `Fixed-Var FPS` / `4K AoV Priority` (`0` `cpapp` handlers).

### E. Waveform / False Color OSD Architecture vs Display LUT

- **Stock Firmware Absence:** `VIDEO_SIGNAL_MONITOR_WAVEFORM` and `VIDEO_SIGNAL_MONITOR_VECTOR` appear only as 5 remote-API enum strings in `appFw.so` with zero UI widgets; `FALSE_COLOR` has **0 hits** across all Ver. `2.01` binaries (`cpapp`'s `WFM` string refers to `GENLOCK_WFM`).
- **Wave 6–8 Live Hardware Cinema Scopes OSD (`scope_osd_c2_v1`):** Using our zero-write Level 31 hardware probe (`scope_probe_c2_v1`, [`WAVEFORM_OSD_WAVE5.md`](WAVEFORM_OSD_WAVE5.md)), Wave 6–8 calibrated and deployed a live Level 37 anonymous-`mmap` OSD module (`scope_osd_c2_v1`, [`WAVE6_LIVE_SCOPE_OSD.md`](WAVE6_LIVE_SCOPE_OSD.md)) rendering real-time **Waveform (IRE)**, **Vectorscope**, **Luma Histogram**, and **False Color** directly onto `libObj.so` `OffBitmap` (`640×480` 16-bit `RGBA4444` `fmt=1` / 32-bit `ABGR8888` `fmt=2`, lock-free atomic CAS UI wakeup) with zero `appFw.so` RX cave usage.
- **Zero-Patch Display LUT Alternative:** For 100% stock firmware or 60fps full-screen LUT monitoring, [`luts/a7cii_FalseColor_SLOG3.cube`](../luts/a7cii_FalseColor_SLOG3.cube) and [`luts/a7cii_FalseColor_REC709.cube`](../luts/a7cii_FalseColor_REC709.cube) remain ready for Sony's native **Display LUT** pipeline (see [`luts/README.md`](../luts/README.md)).

---

## 3. Strict Exclusion Policy — Commercial Paid Licenses (`LICENSE_TYPE_*`)

These Sony commercial paid upgrade licenses and cryptographic authenticity mechanisms are **strictly excluded** from this project — we never bypass, patch, or unlock any `LICENSE_TYPE_*` check:
- `LICENSE_TYPE_GRIDLINE` (Custom Grid Line paid license)
- `LICENSE_TYPE_AUTHENTICITY` / `LICENSE_TYPE_DIGITAL_SIGNATURE_*` (Camera Authenticity / C2PA)
- `LICENSE_TYPE_B2B` / `LICENSE_TYPE_B2C` / `LICENSE_TYPE_GAIA` / `LICENSE_TYPE_MPEG_HD` (Volume Photography / Broadcast licenses)
