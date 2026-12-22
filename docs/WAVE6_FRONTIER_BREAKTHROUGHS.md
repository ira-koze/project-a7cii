# Wave 6 Frontier Breakthrough Discovery Report — Sony ILCE-7CM2 (a7C II, Ver. 2.01)

**Target Firmware:** Sony ILCE-7CM2 (a7C II, product class `PP`, index `16` / menu column `9`), Ver. `2.01`
**Audited Binaries:**
- `appFw.so` (`99,960,744 B`, AArch64 Linux UI/Sequencer/HAITA/FeatureManager)
- `cpapp-b.bin` (`18,090,880 B`, Cortex-R/ARM Thumb-2 real-time ISP/Sensor/Lens/EIS RTOS, base `0x00108000`)
- `av-cam.bin` (`13,797,088 B`, Imola2 hardware video encoder/decoder/muxer coprocessor, phys `0x401000000`)
- `libmpr.so` (`3,528,576 B`, Media Profile / RateCheck / MP4TrackMerge / MoviePlayer)

**Strict Policy Compliance:**
- **0 paid commercial licenses touched** (`LICENSE_TYPE_*` strictly excluded: no analysis, documentation, or unlocking of `24.00p` DCI4K, Custom Grid Lines, 4K 120p, C2PA/Authenticity, Volume Photo, or MPEG HD).
- **0 placebo unlocks:** Every feature classified as **PROVEN LIVE** has verified disassembly consumers on `appFw.so` and/or `cpapp-b.bin`/`av-cam.bin`/`libmpr.so`. Every dead stub, silicon limit, or stock-already feature is documented honestly below.

---

## Executive Summary — What Actually Breaks Through Beyond Wave 1–5

Wave 6 went far past menu visibility bits into **Imola2 hardware rate-control tables (`av-cam.bin`)**, **IMX710 sensor timing tables (`cpapp-b.bin`)**, **`libmpr.so` codec/RateCheck routing**, and **122 `feature_manager` product-class switches (`appFw.so`)**.

### 7 Proven Real Breakthroughs Discovered in Wave 6

| # | Breakthrough | Subsystem | Status in Wave 6 | Impact |
|---|---|---|---|---|
| **1** | **High-Bitrate 4K Cinema Encoder (`200M` 24p/25p/30p, `280M` 50p/60p) + `33M` 10-bit HEVC Proxy** | `av-cam.bin` (Imola2 RC tables) | **BUILT & VERIFIED:** `bitrate_4k_pro_c2_v1` (L19/L20) | **2.06× bitrate** on 4K 3:2 Open Gate & 4K 16:9 (`97M -> 200M` HS/S 4:2:2 10b, `200M -> 280M` HS 60p, `97M -> 150M` 8b, `16M -> 33M` 10-bit Proxy) using 100% Sony-native Imola2 RC tuples. **0 collisions** with `ogfile2560_safe_c2_v3` & `og_multi_file_c2_v1`! |
| **2** | **NTSC `4K 30p (29.97p) HEVC 140M` (or `200M`) `4:2:2 10-bit`** | `appFw.so` + `libmpr.so` + `av-cam.bin` | **PROVEN LIVE** (existing `hevc25_c2_v1` already works on NTSC!) | Unlocks 10-bit 4:2:2 HEVC at **29.97p** (missing from stock NTSC XAVC HS 4K menu!). `av-cam.bin` already has native `key 101608` (`0x3a08e4`/`0x3c481c`), `libmpr.so` `RateCheck` & `ConvertVPCToLevel` already support `fps=2`, and `hevc25_c2_v1`'s 2 instructions are frame-rate agnostic. Only blocked by `apply_a7cii_suite.py` L154 `--pal` check! |
| **3** | **Focus Magnifier During Bright Monitoring** | `appFw.so` `feature_manager` (`0x370fc20: 1 -> 0`) | **BUILT & VERIFIED:** `frontier_cinema_c2_v1` (L19/L20) | Removes a7C II/a7CR lockout (`0x1af9c1c`) so `5.9x`/`11.7x` Focus Magnifier works live while Bright Monitoring is active (astrophotography & pitch-dark filmmaking, matching FX2/a9III/a7RV/FX3). |
| **4** | **Recall Custom Hold During S1/S2 Shutter** | `appFw.so` `feature_manager` (`0x370e9d8: 1 -> 0`) + `cpapp` `0x90040193` | **BUILT & VERIFIED:** `frontier_cinema_c2_v1` (L19/L20) | Unlocks FX2 (`DOC`) / a9 III (`OS`) flagship **S1/S2 Custom Recall Hold** across 22 live `appFw.so` callers + live `0x90040193` IPC (`cpapp 0x4249bc`). Engage/hold `Recall Custom Hold 1/2/3` without releasing half-press or continuous shutter! |
| **5** | **Audio Level Display (On/Off) Menu Toggle** | `appFw.so` `MID 0x159` + cave `0x1657b30` (`0x2868518`) | **BUILT & VERIFIED:** `frontier_cinema_c2_v1` (L19/L20) | Unlocks the unique `Audio Level Display` toggle (`0x5a857d0`) under stock `MENU > Shooting > Audio Recording` (`0x51e6718`), read live by all 7 shooting ViewModels (`0x1e59c8c..0x1f93ff4`) + `0x310f1b4`/`0x320dcb0`, with 12 B zero-clobber inhibit clearer. |
| **6** | **Power Save Start Time: `20 Sec`** | `appFw.so` `MID 0x42d r5` (`0x59f7732: 0 -> 1`) | **BUILT & VERIFIED:** `frontier_cinema_c2_v1` (L19/L20) | Unlocks live `20 Sec` timer (`en=5 -> 0x35a1fb0: mov w2, #0x14` = 20s) between stock `10 Sec` and `1 Min`. Strictly excludes `r7 No Limit` (`en=7 -> 0x35a1f14` fatal abort!). |
| **7** | **S35 / APS-C `4.6K 3:2 12-Bit Open Gate` (`4608×3072 @ 24p/25p/30p`) & NTSC `5.7K 4:3 Anamorphic` (`5760×4224 @ 23.98p`)** | `cpapp-b.bin` IMX710 `col 13` / `0x8c0` | **PROVEN FEASIBLE BLUEPRINT** (for dedicated Wave 7 sensor/ISP pack) | IMX710 `col 13` (mode `6`, **12-bit ADC** vs stock S35 11-bit `col 14`) runs `4608×3072` at `HMAX=488, VMAX=3296` = **`22.34 ms` (`44.76 fps` max!)** — fits **24p, 25p, AND 30p** with 22 ms rolling shutter! NTSC `5760×4224 @ 23.98p` (`41.71 ms`) has more margin than already-working PAL `25p` (`40.00 ms`). |

---

## Pillar 1: Video Stabilization & Framing Upgrades (`appFw.so` + `cpapp-b.bin`)

### 1.1 Already 100% Stock in ILCE-7CM2 Ver. 2.01 (No Mod Needed)
Verified directly via `appFw.so` `mid_to_leaf` (`0x51c1858`, column `9` = `PP` a7C II):
- **Dynamic Active SteadyShot:** `MID 0x162` (`leaf 0x5a19250`, `c9=1`), `r1 en=1` `'Dynamic active'` (`c9=1`), `r2 en=2` `'Active'` (`c9=1`), `r3 en=3` `'Standard'` (`c9=1`), `r5 en=4` `'Off'` (`c9=1`). Hidden `r0`/`r4` are only alternate label strings (`'On'`, `'On (Active)'`) aliasing existing enums.
- **Framing Stabilizer:** `MID 0x167` (`c9=1`).
- **Auto Framing:** `MID 0x19d..0x1a0` (`c9=1`).
- **Focus Map:** `MID 0x213` (`c9=1`).
- **Clear Image Zoom:** `MID 0x16a r2` (`c9=1`), plus `Fixed Speed [Rec/Standby]` `MID 0x179`/`0x17b` (8 speeds, `c9=1`) and `Speed Type` `MID 0x17f` (`c9=1`).
  - *Note on hidden Zoom leaves:* `MID 0x16f..0x172` (`1st/2nd Zoom Spd.`) require a physical 2-step zoom lever (`ZV-E1`/`FX30`), `MID 0x174/0x175` are 1-step lever siblings duplicating stock `0x179`/`0x17b`, and `MID 0x16d` (`Step Zoom Magnif.`, `st_acc 0x2868724`) has 0 sequence/IPC consumers (only 4 init/UI refs; stock `MID 0x4fd` `Step Zoom` is already `c9=1`).

### 1.2 Breathing Compensation (`MID 0x0bb`, `PID 0x414d`) — PROVEN OPTICAL-DATA GATED (NOT an Allowlist!)
- **Disassembly proof (`cpapp-b.bin`):**
  - `PID 0x414d` registers handler `0x035c211` (`0x10fc3b0`), storing state and querying `N6Camera4Lens34DividedInfoBreathingCorrectionDataE` (`0xce70b0`, `0xf87c1d`, `0xf8d667..0xf8d9a3`).
  - `cpapp` reads optical focus-breathing distortion polynomials directly from the attached Sony E-mount lens over the `LIF` lens communication bus (`0xa49bae` / `0x4d0c50`).
  - **Verdict:** There is **no lens-ID allowlist** to bypass — unsupported/third-party lenses simply return a null `DividedInfoBreathingCorrectionData` table because their lens firmware lacks Sony's per-focus-distance magnification calibration LUT.

### 1.3 SteadyShot Active / Dynamic Active Inside Open Gate (`cpapp-b.bin`)
- **Finding:** `cpapp-b.bin` implements SteadyShot mode selection via `SetSteadyModeForSync` / `CheckSetFrameLockOnSteadyShot` and `PRM_FEATURE_MANAGER_steadyshot_correct_method_with_body` (`0x17985b4`, `PP=0 OPTICAL_AND_ELECTRICAL`).
- Open Gate full-height readout (`4672` active lines on IMX710 `col 5` vs `3942` in stock 16:9) leaves **zero vertical overscan margin** on the sensor for electronic image stabilization (EIS) crop-and-shift in 3:2 Open Gate modes without shrinking the active FOV; optical IBIS (`Standard` 5-axis sensor shift) remains fully mechanical and compatible.

---

## Pillar 2: Video Codec, Bitrate & Resolution Frontiers (`av-cam.bin` + `libmpr.so` + `cpapp-b.bin`)

### 2.1 High-Bitrate 4K Cinema Encoder (`200M` / `280M`) + `33M` 10-Bit HEVC Proxy — **PROVEN LIVE & BUILT (`bitrate_4k_pro_c2_v1`)**
- **Imola2 Hardware Rate-Control Formula (proven across all 633 profiles in `av-cam.bin` `0x3a901c..0x3f201c`, stride `0x100`, key at `+0x20`):**
  - HEVC (`f0=0x0e` & `f0=0x15`): 6-word RC tuple `(s0, v0, s1, v1, s2, v2)` at `+0xac..+0xc3`, `level_idc` at `+0x9e` (`tier_flag` at `+0x9f`).
  - AVC (`f0=0x04` & `f0=0x14`): 6-word RC tuple at `+0xb0..+0xc7`, `level_idc` at `+0xa7`, high-rate flag at `+0xf8` (`0x1805 -> 0x11805` at 200M).
  - Exact target bitrate formula: **`bps = (v0 + 1) << (s0 + 6)`**; peak bitrate: `(v1 + 1) << (s1 + 6)`; CPB size: `(v2 + 1) << (s2 + 6)`.
- **Full 256-Byte Hardware Profile Diff Proof:**
  - Diffing native `AVC 24p 4:2:2 100M` (`key 102607` @ `0x3b281c`) vs Sony's native `AVC 24p 4:2:2 200M` (`key 102410` @ `0x3ae71c`) shows **ONLY** the 24-byte RC tuple (`+0xb0..+0xc7`) and `+0xf8` (`0x1805 -> 0x11805`) differ — both stay Level 5.1 (`+0xa7 = 0x33`)!
  - Diffing `HEVC 4K 60p 200M` (`key 101514` @ `0x3c581c`) vs Sony's native `HEVC 4K 120p 280M` (`key 101508` @ `0x3c691c`) gives Sony's exact hardware-calibrated `280M` RC tuple `(9, 8543, 9, 8543, 7, 136717)` + Level 5.2 High Tier (`+0x9e = 0x9c`).
  - Diffing `1080p 10-bit HEVC Proxy 16M` (`key 115201` @ `0x3cf61c`) vs Sony's native `33M` 10-bit HEVC Proxy (`key 115001` @ `0x3cf01c`) gives Sony's exact hardware-calibrated `33M` RC tuple `(0, 515624, 6, 8543, 4, 136717)` + Level 5.1 Main Tier (`+0x9e = 0x99`, ITU-T H.265 Main Tier ceiling = `40 Mbps > 33 Mbps`!).
- **`libmpr.so` & Playback Safety Proof:**
  - `RateCheck::getMediaTransferRateCheckType_Normal_HEVC_Long_4K` (`0x104fdc`, table `0x30a9c8`) and `_AVC_Long_4K` (`0x104e44`, table `0x30a7b8`) index solely by menu `(fps, VQuality, proxy)` — zero runtime bitrate rejection in `libmpr.so`.
  - `avdec_og_c2_v2` (`0xbfe2b8..0xbfe300`) gates only resolution (`<= 4096×2560` / `<= 1920×1280`), and Sony's stock Imola2 decoder already decodes Level 5.1 (`0x99` / `0x33`) and Level 5.2 (`0x9c`) natively.
  - **0 byte overlaps** with `ogfile2560_safe_c2_v3` (NTSC & PAL), `og_multi_file_c2_v1` (NTSC & PAL), `play2560_c2_v2`, `play57proxy_c2_v2`, `avdec_og_c2_v2`, `hevc25_c2_v1`, and all 45+ `appFw.so` modules! *(Note: mutually exclusive with `--mode multi` [`og_menu_pool_{ntsc,pal}.h` `OG_AV_TBL`, 58 overlaps across 9 boosted profiles -> `OG_ERR_FOREIGN`], `--mode 5.7k`, and `--mode 6.9k`; gate `--pro-bitrate` strictly to `--mode 4k` and `--mode menus-only`!)*
- **Profile Matrix Upgraded by `bitrate_4k_pro_c2_v1` (32 profiles total):**
  - `XAVC HS 4K 24p 4:2:2 10b` (`101702` @ `0x3c331c`): `97M -> 200M` (L5.1) — V30-safe (`25 MB/s`), works in 4K 3:2 Open Gate & 4K 16:9!
  - `XAVC HS 4K 24p/25p 4:2:0 10b` (`102000`/`101901` @ `0x3c351c`/`0x3c341c`): `97M -> 200M` (L5.1)
  - `XAVC HS 4K 30p/25p 4:2:2 10b` (`101608`/`101609` @ `0x3c481c`/`0x3c491c`): `140M -> 200M` (L5.1)
  - `XAVC HS 4K 60p/50p 4:2:2 10b` (`101514`/`101515`/`101520`/`101521` @ `0x3c581c..0x3c601c`): `200M -> 280M` (L5.2) — V60-safe (`35 MB/s`)!
  - `XAVC S 4K 24p/25p/30p 4:2:2 10b` (`102607`/`102606`/`102600`/`102501`/`102500` @ `0x3b281c..0x3ab51c`): `97M/140M -> 200M` (L5.1)
  - `XAVC S 4K 24p/25p/30p 4:2:0 8b` (`4`/`3`/`2` @ `0x3aa11c..0x3a9f1c`): `97M -> 150M` (L5.1)
  - `1080p 10-bit HEVC Proxy` (`f0=0x15`, all 15 `16M` profiles `115201..115315` @ `0x3cf61c..0x3d041c`): `16M -> 33M` (L5.1 Main Tier) — **2.06× sharper 10-bit proxies!**

### 2.2 NTSC `4K 30p (29.97p) HEVC 140M` (or `200M`) `4:2:2 10-bit` — **PROVEN LIVE (Zero New `.so` Needed!)**
- **Disassembly proof across all 3 binaries:**
  1. `appFw.so` (`hevc25_c2_v1`): `0x3574950` (`mov w0, #2 -> #7`, record VPC for `format 7` = `XAVC S 4K` 4:2:2 10b) and `0x356d820` (`mov w0, #2 -> #7`, status VPC via `0x4c8de68` where `q=8` 200M, `q=14` 140M, `q=16` 100M all converge on `0x356d820`) are **100% frame-rate agnostic**.
  2. `libmpr.so`: `RateCheck::getMediaTransferRateCheckType_Normal_HEVC_Long_4K` (`0x30a9c8[10..11]`) already contains `(fps=12 [24p/25p/30p], vqg=3 [140M], proxy=0/1) -> check=2 (V30)`; `ConvertVPCToLevel` (`0x116e14`, `0x2d0a70`) already maps `fps=2 (29.97p) -> 0x116e44 -> Level 7 (L5.0)` identically to `fps=3 (25p)`.
  3. `av-cam.bin`: Already ships complete native `29.97p HEVC 140M 4:2:2 10-bit` descriptor `0x3a08e4` (`key 101608`) + profile `0x3c481c`, identical to PAL `25p` (`0x3a0974`, `key 101609`, `0x3c491c`) except `fps=2` and GOP `30`.
- **Action for `@coordinator`:** Lifting the `--pal` guard on `--hevc25` in `apply_a7cii_suite.py` L154 immediately gives NTSC users **4K 30p HEVC 10-bit 4:2:2** (140M stock, or **200M** when paired with `bitrate_4k_pro_c2_v1`)!

### 2.3 IMX710 Sensor Timing & Open Gate Resolution Frontiers (`cpapp-b.bin`)
Decoded directly from `cpapp-b.bin` IMX710 tables (window table `0xee01d6`, geometry `0xd99554`, crop `0xde9a4c`, Table B `0xde9ca4`, Table D NTSC `0xdea154`, Table E PAL `0xdea424`, reg-matrix col map `0x10fe8e0`, register matrix `0x10fdc98..0x10fe8c8`):

| Mode | Sensor Mode / Col | Readout Math | Verdict |
|---|---|---|---|
| **NTSC 4K 3:2 @ `29.97p` (`0x0880`)** | `col 5` (`4672` active / `4876` total rows) | Stock `0x0880` NTSC runs `H_avg=500.5, V=4800` (`33.367 ms`). `4876` rows requires `33.895 ms` -> **overflows by `-76` rows (`-0.528 ms`)**. | **TIMING OVERFLOW AT STOCK HMAX.** *(Experimental blueprint only: tightening Table D `0xdea154[9]` from `H=500, V=2400` to `H=490+2/7, V=2450×2=4900` stays above IMX710's `0xa100` `H=488` rating with `+24` rows margin, but requires thermal/TG validation on silicon — NOT shipped blindly.)* |
| **S35 / APS-C `4.6K 3:2 12-Bit Open Gate` (`4608×3072 @ 24p/25p/30p`)** | `col 13` (mode `6`, **12-bit ADC** vs stock S35 11-bit `col 14`) | Table D `r[22]`: `HMAX=488, VMAX=3296` -> **`22.34 ms` readout (`44.76 fps` max!)** | **PROVEN SILICON-FEASIBLE!** Fits `23.98p` (`+19.4 ms`), `25p` (`+17.7 ms`), AND **`29.97p` (`+11.0 ms` margin)** with **22.3 ms rolling shutter** & 12-bit dynamic range upgrade! First-stage S35 L/R ISP records located at `0xd56550` / `0xd5b758`. |
| **NTSC `5.7K 4:3 Anamorphic` (`5760×4224 @ 23.98p`)** | `0x08c0` (`col 5`, `4672` rows) | `41.71 ms` frame budget vs already-working PAL `25p` `og5760x4224n880` (`40.00 ms` budget). | **PROVEN SILICON-FEASIBLE!** Shares `0xd57c18`/`0xd587d0` L/R records with `+1.71 ms` MORE timing headroom than PAL 25p! |
| **1080p 3:2 @ `119.88p` NTSC (`0x0ae0`)** | 3-bin readout (`1722` rows) | At IMX710 floor `H=356` (`72 MHz`): `1722` rows = `8.515 ms` (`117.4 fps` max) vs `8.342 ms` frame. | **PROVEN SILICON CEILING (NO-GO).** |

### 2.4 USB Streaming (`UVC`/`UAC`, `MID 0x2e3`/`0x2e4`) — Already Stock at Max Firmware Capability
- Stock Ver. 2.01 (`c9=1`) already exposes `4K 30p/25p/15p/12.5p`, `1080p 60p/50p/30p/25p`, `720p 30p/25p` (`MID 0x2e3`), `Movie Rec During Streaming` (`0x2e4`/`0x2df`), and `RTMP`/`RTMPS`/`SRT` (`0x2d3..0x2df`).
- Hidden rows in `0x2e3` are strictly decimal-label variants (`29.97p`/`59.94p`); no `4K 60p` or `4K 24p` UVC descriptor exists in `av-cam.bin` (`fmt=0x11` keys `710000..710039`) or `appFw.so` (`set_usb_streaming_format @ 0x2671518`, `cpapp PID 0x4150 @ 0x35c060`).

---

## Pillar 3: Cinema Monitoring, LUT, Audio, `feature_manager` & Model-Gated Frontiers (`appFw.so` + `cpapp-b.bin`)

### 3.1 Proven Live `appFw.so` Breakthroughs Shipped in `frontier_cinema_c2_v1` (Cave `0x1657b30..0x1657dd0`)
1. **Focus Magnifier During Bright Monitoring (`0x370fc20: 1 -> 0`, `PRM_FEATURE_MANAGER_exclusive_focus_mag_during_bright_monitoring`, getter `0x179859c`):**
   - Live consumer `0x1af9c1c`: `bl #0x179859c; cbnz w0, #0x1af9c30 (block); mov x0, x20; bl #0x1af8fdc (launch Focus Magnifier)`.
   - `0` (`NO_EXCLUSION`) is Sony's native setting on `DOC` (FX2), `OS` (a9 III), `YS` (ZV-E1), `ATOM` (a7RV), `LS` (FX3), `LAX` (FX30), `ALCIN2`. Only `PP` (a7C II) and `SP` (a7CR) were set to `1`.
2. **Recall Custom Hold During S1/S2 Shutter (`0x370e9d8: 1 -> 0`, `PRM_FEATURE_MANAGER_custom_mr_during_s1s2`, getter `0x17982e4`):**
   - **22 live `appFw.so` callers** (`0x1af7c08`, `0x1af7d78`, `0x1af7ee8`, `0x1b2f380`, `0x1b2f6d8`, `0x1b2fa30`, `0x236cf70`, `0x23a80ec`, `0x23db990`, `0x2604318`, `0x2604490`, `0x265cfb0`, `0x265d108`, `0x265d734`, `0x265d7e0`, `0x265da88`, `0x265e08c`, `0x33db024`, `0x3410a60`, `0x3432e2c`, `0x3433178`, `0x34b9a2c`), ALL cleanly dispatching `0` (`SUPPORT`, native on FX2 `DOC` & a9 III `OS`) vs `1` (`NOT_SUPPORT`).
   - Verified IPC path: `0x3410a98 -> 0x34d1508 -> 0x353a260` (`cmd 0x90040193`, `pid 0x4036`), which is the exact same live IPC transport already invoked by 9 stock callers on a7C II (`0x342c700..0x34bfdd4`) and handled by `cpapp-b.bin` (`0x0424ee6 -> 0x04249bc`, `0xd93ba0`).
3. **Audio Level Display (On/Off) Menu Toggle (`MID 0x159`, `leaf 0x5a857d0` + rows `0x59e5770`/`0x59e5828` + cave stub @ `0x1657b30` hooked at `0x2868518`):**
   - Unique leaf across all 1,425 `appFw.so` leaves (`0` duplicates), already wired in stock `MENU > Shooting > Audio Recording` (`0x51e6718`, directly beneath stock `MID 0x158 Shoe Audio Set.`) with native icon `0x02002f72`.
   - Live consumer proof: `st_acc 0x28684f4` is read by **all 7 shooting OSD ViewModels** (`0x1e59c8c`, `0x1eca7b8`, `0x1f623ac`, `0x1f6c178`, `0x1f6f8e4`, `0x1f73164`, `0x1f93ff4`) plus `0x310f1b4` and `0x320dcb0`.
   - Inhibit struct `0x2868508` (`BSS +0x10..+0x28`, span `0x18 B`) checked at `[x0, #0x14]` (leaf `0x1bc9ba0`), `[x0, #0x16]` (`On` row `0x1bc9bd8`), and `[x0, #0x15]` (`Off` row `0x1bc9c10`). A 12-byte zero-clobber (`wzr`-only) stub at `0x1657b30` (`strh wzr, [x0, #0x14]; strb wzr, [x0, #0x16]; ret`) guarantees it is never greyed out.
4. **Power Save Start Time: `20 Sec` (`MID 0x42d r5 @ 0x59f7732: 0 -> 1`):**
   - Live proof: `en=5` dispatches through `0x35a1e60` (`jtbl 0x4c9bb70[5]`) -> `0x35a1fb0: mov w2, #0x14; b #0x35a1ea0` (`20` seconds directly into the Power-Save Timer driver `0x359bdc4 -> 0x359a274`).
   - **Critical safety exclusion:** `r7` (`'No Limit'`, `en=7`) jumps to **`0x35a1f14 -> bl #0x35aa4b4` (FATAL ABORT)** and is strictly excluded (`r0 'Off'` already disables Power Save via `0x35a1fa0`).

### 3.2 User LUT Slot Cap (>16 LUTs?) — PROVEN CAPPED AT 16 IN `appFw.so` UI ENUM
- `model_user_lut_files` (`0x3021338..0x302142c`, `cmp w0, #0x31`) and `BKID_APP_IS_EXIST_USER_LUT0..49` / `PRM_is_exist_user_lut0..49` inherit 50 backend storage slots from shared CineAlta infrastructure.
- **However**, `SELECT_LUT_USER*` enum definitions terminate strictly at `SELECT_LUT_USER16` (`0` hits for `USER17..50`), and `MID 0x1e4` (`Select LUT`) has only 19 rows (`3` preset + `16` user). Extending past 16 user LUTs cannot be done with data/flag patches alone.

### 3.3 Full Honest No-Go / Already-Stock Ledger (Zero Placebo Unlocks!)

| Candidate Investigated | Binary Finding | Verdict |
|---|---|---|
| **Dynamic Active SteadyShot / Framing Stabilizer / Auto Framing / Focus Map / Clear Image Zoom / 4ch Audio / HDMI 4K60 10b / Zebra Custom 1–2 / Peaking / TC/UB / Bulb Timer / Focus Bracket / Auto Power OFF Temp High / Emphasized REC Display** | All `c9=1` in Ver. 2.01 `mid_to_leaf`. | **ALREADY STOCK** |
| **Display as Group (`0x252`), Still Images/Movies (`0x242`), JPEG/HEIF Cutout (`0x249`), Cnct. while Power OFF (`0x26f`), Power Zoom Speed (`0x16f..175`)** | Already stock under sibling `c9=1` MIDs (`0x253`/`0x586`, `0x225`/`0x5aa`/`0x5b1`, `0x24a`, `0x2ba`, `0x179`/`0x17b`/`0x17f`). | **ALREADY STOCK (DUPLICATE LEAVES)** |
| **Spot: XS / Spot: XL & Custom Focus Area 1–3 (`0x1fb`/`0x1fc`/`0x5a4`)** | `cpapp` AF box table `0x165cf50` stores only `L`/`M` (`S=M>>1`); `GetCustomW/H` (`0x99c782/92`) have 0 AF DSP consumers; `appFw 0x3529a4c` aborts (`0x35aa4b4`). | **NO-GO (MISSING IN CPAPP DSP)** |
| **Breathing Comp on Unsupported / 3rd-Party Lenses (`PID 0x414d`)** | Reads per-lens optical LUTs (`DividedInfoBreathingCorrectionData`) over E-mount `LIF` bus, not an ID allowlist. | **NO-GO (OPTICAL DATA IN LENS FW)** |
| **Still Log Shooting (`setting_still_log_shooting`, FX2 `DOC`)** | `0` hits for `STILL_LOG`/`StillLog`/`still_log`/`LOG_SHOOTING` in `cpapp-b.bin`; FX2-only ISP pipeline. | **NO-GO (MISSING IN CPAPP)** |
| **Shutter Type: Auto (`MID 0x142`, `PID 0x40ce`)** | `cpapp 0x3596cc` stores to `[0x165a720 + 0x384]`, which has `0` live auto-switch consumers in a7C II `cpapp` (stock `MID 0x141` exposes Mech/Elec). | **NO-GO (NO AUTO-SWITCH CONSUMER)** |
| **Power Save Start Time: `No Limit` (`MID 0x42d r7`)** | `en=7 -> 0x35a1f14 -> bl #0x35aa4b4` (fatal abort!). Use stock `Off` (`en=0`). | **NO-GO (FATAL ASSERTION)** |
| **Step Zoom Magnif. (`MID 0x16d`), Focus/Zoom Ring Rotate (`0x3bc`), Shoot. Start Display (`0x422`)** | `0x16d` has 0 seq/IPC consumers; `0x3bc` is fixed-lens zoom ring (`RX100`/`ZV-1`); `0x422` requires blackout-free global/stacked sensor. | **NO-GO (DEAD / WRONG HW)** |
| **`wb_capture_size` (`0x17983a4`) & `shutter_type_elec_strobe_flash` (`0x179820c`)** | `0` callers across all of `appFw.so` `.text`. | **NO-GO (0 CALLERS)** |
| **4K 3:2 @ 29.97p NTSC (`0x0880`) at Stock HMAX & 1080p 3:2 @ 119.88p (`0x0ae0`)** | `0x0880` overflows by `-76` rows (`-0.528 ms`); `0x0ae0` hits `117.4 fps` silicon ceiling at floor `H=356`. | **TIMING/SILICON LIMITED** |

---

## Pillar 4: Built, Verified & Dual-Deployed Wave 6 Modules

Both modules follow strict Wave 5/6 engineering standards (`-O2 -Wall -Wextra -Werror` host C tests, 100% Ver. 2.01 stock-byte match, `0 B` `.data`/`.bss`/`.rodata`, `0` ADRP, `0` `.rela.dyn`/`.rela.plt` overlaps, `0` cross-module collisions across all 45+ peer headers, `.so <= 65,520 B`, byte-identical dual deployment to both `a7cii-open-gate-test` and `a7cii-open-gate-kit-v1` `helper_c2/`):

1. **`frontier_cinema_c2_v1`** (`appFw.so`, Level 19 & 20, exclusive RX cave **`0x1657b30..0x1657b3c`** = `12 B` used of `672 B` reserved before `.rela.plt @ 0x1657de0`):
   - Focus Magnifier During Bright Monitoring (`0x370fc20: 1 -> 0`)
   - Recall Custom Hold During S1/S2 Shutter (`0x370e9d8: 1 -> 0`)
   - Audio Level Display Menu Toggle (`MID 0x159`: `0x5a857d0` + rows `0x59e5770`/`0x59e5828` + 12 B inhibit clearer @ `0x1657b30` hooked from `0x2868518`)
   - Power Save Start Time: `20 Sec` (`MID 0x42d r5`: `0x59f7732: 0 -> 1`)
2. **`bitrate_4k_pro_c2_v1`** (`av-cam.bin`, Level 19 & 20, opt-in pure-data encoder/proxy bitrate upgrade, `0` caves):
   - Upgrades 17 4K profiles (`200M` HS/S 24p/25p/30p 4:2:2 10b, `280M` HS 50p/60p 4:2:2 10b, `150M` S 24p/25p/30p 8b) + 15 1080p 10-bit HEVC Proxy profiles (`16M -> 33M` L5.1 Main Tier).
   - **0 collisions** with `ogfile2560_safe_c2_v3` (NTSC & PAL), `og_multi_file_c2_v1` (NTSC & PAL), `play2560_c2_v2`, `play57proxy_c2_v2`, `avdec_og_c2_v2`, `hevc25_c2_v1`, and all 45+ `appFw.so` modules.

### Exact Dual-Deployed Build Artifacts & SHA-256 Pins (Verified Bit-Identical in Both `helper_c2/` Dirs)

| Level & Design | Size (`<= 65,520 B`) | Host Unit Tests (`-O2 -Wall -Wextra -Werror`) | SHA-256 |
|---|---|---|---|
| `(19, "frontier_cinema_c2_v1")` | `23,504 B` | `test_frontier_cinema_v1.c`: **265/265 PASS** | `4a379859649308bd0e0786d1714dd5e56b51c96f18fb96f482982a114b8a8ac4` |
| `(20, "frontier_cinema_c2_v1")` | `23,480 B` | `test_frontier_cinema_v1.c`: **265/265 PASS** | `36f0651f0276da7393c2b0e7654739880f3a48cb9b635d0eb732f6fc56c1f51d` |
| `(19, "bitrate_4k_pro_c2_v1")` | `23,264 B` | `test_bitrate_4k_pro_v1.c`: **5,224/5,224 PASS** | `5669937106df0325c4ed9c36f779a282950dd0f1deca4adf5d2b615c2433724b` |
| `(20, "bitrate_4k_pro_c2_v1")` | `23,272 B` | `test_bitrate_4k_pro_v1.c`: **5,224/5,224 PASS** | `24380801addf748ee27d35931e0e363b97304cd560fca6c36ba90bdbbb4c3a4e` |

- Reproducible build scripts: `build_frontier_cinema_v1.py`, `build_bitrate_4k_pro_v1.py`.
- Headers dual-deployed bit-identically to both `helper/` dirs: `expected_mp_frontier_cinema_c2_v1.h` (`4,550 B`), `expected_mp_bitrate_4k_pro_c2_v1.h` (`22,192 B`).
- `apply_a7cii_suite.py` untouched (ready for `@coordinator` integration after `@wave5-verifier` sign-off, including optional lifting of `--pal` guard on `--hevc25` for NTSC 4K 30p HEVC 140M/200M 4:2:2 10-bit!).
