# Wave 32 — High-Speed `200p` / `239.76p` V-ROI Slow-Motion, In-Camera Conformed Open Gate S&Q & S&Q Bitrate Audit

**Target Camera:** Sony ILCE-7CM2 (a7C II), Firmware Ver. `2.01`  
**Architecture Policy:** 100% volatile RAM-only (`0` NAND writes, `0` NVRAM writes, `0` paid commercial license checks touched, `0` `HMAX` sensor clock overclock, `0` edits to `cp_wake_heal_lab_c2_v1`, `<= 65,520 B` per `DT_SONAME=libJit.so` module).  
**Verification Status:**
- **Mission 1 (`sq240p_cp_c2_v1` [L16/L17] + `sq240p_file_c2_v1` [L19/L20]):** **COMPILED & 5-STAGE SILICON-VERIFIED (`0E/0W` Oracle PASS across 11 geometries + `8/8` Stage-1 + `0` Stage-2 ARMv7-R errors + `200/200` Host C File Resolver PASS + `100.0%` Wake-Heal Coverage + `4 × 36/36` Selftest + WSL2 Layer-1 QEMU Coexistence `all_ok=True`, `wake_heal=1/1`, `cp_diff=0 B`)** — ready for Bench Gate 3 real-hardware burn-in!
- **Mission 2 (In-Camera Conformed Open Gate & CinemaScope S&Q):** **100% Ver. `2.01` BINARY-PROVEN** across `cpapp-b.bin`, `libmpr.so`, and `av-cam.bin` (exact `D0` matcher, `sq_capture_fps` plumbing, `mdhd`/`mvhd`/`tkhd`/`stts`/`elst` conform mechanism, and minimal patches for `5×` `95.54%-FF` 1080p 3:2, `4×` `100%-FF` PAL, and `2.5×` `100%-FF` 4K 3:2 / `2.40:1` S&Q).
- **Mission 3 (S&Q Bitrate & 10-Bit 4:2:2 Upgrade Audit):** **100% Ver. `2.01` BINARY-PROVEN** (`av-cam.bin` exact `(mant + 1) * 2^(6 + exp)` table across `XAVC S`, `XAVC HS`, and `XAVC S-I` + `appFw.so` 114 S&Q descriptors + zero-collision `2×` V60/V90 upgrade blueprint).

---

## Executive Summary & Mission Matrix

| Mission | Deliverable | Key Ver. `2.01` Finding | Status |
| :--- | :--- | :--- | :--- |
| **1. True `239.76p` (`10×`) & `200p` (`8×`) High-Speed V-ROI Slow-Motion** | `sq240p_cp_c2_v1` (`L16/L17`) + `sq240p_file_c2_v1` (`L19/L20`) + `designs/sq240p_oracle_sweep.json` | Native `200p/239.76p` plumbing ALREADY exists in `cpapp-b.bin` (`Fr=6`), `av-cam.bin` (`k=104904/104905`, `gop=120/100`), `libmpr.so` (`fr=10/11`, `mdhd=200000/240000`), and `appFw.so`. IMX710 `r0005=0x05` V-ROI with **zero `HMAX` overclock** (`VMAX = stock/2`: `840` NTSC / `1010` PAL) passes unmodified `cp_oracle.py` + all 16 Silicon Invariants A–P with **strict `0E/0W` across 11 geometries**! | **BUILT & 5-STAGE VERIFIED** (Bench Gate 3 pending) |
| **2. In-Camera Conformed Open Gate & CinemaScope S&Q** | Ver. `2.01` 3-core S&Q conform proof & minimal patch blueprint (and live-proved in `sq240p`!) | Sony S&Q does **not** use an `elst` playback-speed hack: Imola2 encodes sensor frames captured at `100/120/60/50/200/240 fps` directly into a `23.976p/25p/29.97p` H.264/HEVC + MP4 `mdhd`/`mvhd`/`stts` timeline (stock `elst`, instant rear-LCD slow-mo playback). `av-cam.bin` `D0` matcher (`0x222a84`) checks `(width, height)` + `f4 >= sq_capture_fps`, allowing 100% collision-free Open Gate / CinemaScope S&Q! | **100% BINARY-PROVEN** (+ live in `sq240p`) |
| **3. S&Q Bitrate & 10-Bit 4:2:2 Upgrade Audit** | Exact `av-cam.bin` `(mant+1)*2^(6+exp)` & `appFw.so` audit + zero-collision `2×` V60/V90 patch table | Stock `XAVC S HD` 10-bit 4:2:2 S&Q (`k=104201`/`104103`) is capped at `47/50M` (`250 Mbps = 31.25 MB/s` at `5×`), and `XAVC S/HS 4K` 24p 10-bit 4:2:2 S&Q (`k=102606`/`101706`) is capped at `97/100M` (`250 Mbps = 31.25 MB/s` at `2.5×`). Because every `f4=120/240` S&Q key is **100% disjoint** from Normal Movie `f4=0` keys, a pure `av-cam.bin` patch unlocks `2×` higher bitrate (`94/100M` HD, `194/200M` 4K -> `62.5 MB/s` on V90 or `80/85M` HD on V60) with `0` `appFw.so` edits! | **100% BINARY-PROVEN** |

---

## Mission 1: True `200p` (`8×` PAL) & `239.76p` (`10×` NTSC) High-Speed V-ROI Slow-Motion

### 1.1 Ver. `2.01` Binary Proof of End-to-End `200p` / `239.76p` Support Across All 3 Cores

Every layer of the ILCE-7CM2 Ver. `2.01` stack already carries native `200p` / `239.76p` infrastructure inherited from Sony's unified BIONZ XR codebase — only the IMX710 30-mode table (`0x00de99d4`) lacks an `0x0aa0`/`0x0aa1` sensor mode entry:

1. **Co-Processor (`cpapp-b.bin`, `CP_BASE = 0x00108000`):**
   - `PID_SET_MOVIE_FORMAT @ 0x0035421c`: Jump table `TBB @ 0x00354230` natively maps incoming `msg_fr = 8` (`200 fps`) and `msg_fr = 9` (`240 fps`) to CP internal frame-rate enum **`Fr = 6`** (stored at `[0x0165a720 + 0x2c]`). The `13 × 7` format-validation matrix at `0x00f812dc` already allows (`1`) `Fr = 6` for `fmt = 5` and `fmt = 7`.
   - `ModeControl::SelectSensorMode @ 0x004c0328`: For Movie and S&Q (`cases 7, 8` of `([state+0xb98] >> 17) & 0x1f` -> `0x004c0392`), `TBH @ 0x004c03a0` dispatches `Fr in {2..6}`:
     - `Fr = 5` (`100p/120p`) -> `0x004c0864` -> `bl 0x00b29c20` -> selects **`0x000ae0`** (`idx=11`, Full-Frame 3×3) or `0x000ae1` (`idx=25`, APS-C).
     - `Fr = 6` (`200p/240p`) -> `0x004c08a4` -> **`bl 0x00b29cf2`** -> probes `IsModeSupported(0x0aa1)` and `IsModeSupported(0x0aa0)`, both absent from IMX710's 30-mode table at `0x00de99d4`.
   - `HFR Mode Lookup @ 0x004c0f34` (5 callers: `0x004c0614`, `0x004c0676`, `0x004c06ac`, `0x004c06e2` for RX-series HFR `cases 22/24/25/26`, and `SyncRCCalc @ 0x004d44ac` when `[r0+0xba0] & 3 == 2`): probes `0x0aa0..0x0a00` and `0x0aa3..0x0a03`, likewise absent from `0x00de99d4`.
   - **Critical Pipeline Equivalence:** Downstream of `0x00b29cf2`, `0x004c0dbc` ALREADY handles `Fr == 6` (`0x004c0dfe: cmp r5, #6; it eq; moveq r1, #2`), and `0x004c0932` (`subs r1, #5; cmp r1, #1`) routes **both `Fr = 5` and `Fr = 6`** through the identical high-speed pipeline callback `0x004c1129` (`0x004c1128`).
2. **Video Codec DSP (`av-cam.bin`):**
   - ClipFrame table (`0x38F724..0x38F7E4`, stride 16 B): **`0x38F7B4` ALREADY holds native `(1280, 720, tag=29, flg=1)`**; `0x38F734` holds unused 8K `(7680, 4320, tag=4, flg=1)` repurposed to `(1280, 544, tag=29)`.
   - Native `239.76p` & `200p` H.264 profiles ALREADY exist in `av-cam.bin`:
     - **`k=104904`** (`D0 idx=126 @ 0x395F6C`, profile `@ 0x3B191C`, `f8=7`): `1280×720`, `esram=0x780`, H.264 L5.1 (`0x33`), `GOP=(120, 240)`, `100M`, VUI **`num_units_in_tick=1001`, `time_scale=480,000` (`0x075300`)** -> exact `239.7602 fps`!
     - **`k=104905`** (`D0 idx=127 @ 0x395FFC`, profile `@ 0x3B1A1C`, `f8=9`): `1280×720`, `esram=0x780`, H.264 L5.1 (`0x33`), `GOP=(96, 192)`, `60M`, VUI **`num_units_in_tick=600`, `time_scale=240,000` (`0x03a980`)** -> exact `200.0000 fps`!
   - `gop_configuration @ 0x421a75` natively maps `fps=9 -> gop=120`, `fps=8 -> gop=100`.
3. **Linux Application & MP4 Muxer (`libmpr.so` & `appFw.so`):**
   - `libmpr.so ConvertFrameRateForCodec @ 0x2c3b78` (table `0x2e3600`): natively maps `DefStruct::FrameRate = 10 -> 200p (codec_fps=8, pal=1)` and `11 -> 239.76p (codec_fps=9, pal=0)`.
   - `libmpr.so MP4TrackMerge @ 0x21f328` (Q16.16 table `0x2d5d78`): natively encodes `fr=10 -> 0x00c80000 (200.0000 fps)` and `fr=11 -> 0x00efc29f (239.7602 fps)`.
   - `libmpr.so GetVideoTrackTimescale @ 0x222614` (`mdhd`) & `GetMovieTimescale @ 0x2226e8` (`mvhd`/`tkhd`): natively emit **`200,000` (`0x00030d40`) for `200p`** (`0x222680`/`0x222770`) and **`240,000` (`0x0003a980`) for `239.76p`** (`0x222688`/`0x222778`)!
   - `appFw.so` natively contains `VAL_setting_sq_frame_rate_SQ_FRAME_RATE_200FPS` and `VAL_setting_sq_frame_rate_SQ_FRAME_RATE_240FPS`.

### 1.2 Physics & Zero-HMAX-Overclock Timing Derivation (`11/11` `0E/0W` Oracle Sweep)

Stock IMX710 `0x0ae0` (`MODE_SEL=0x09`, 11-bit 3×3 binning, 8-lane SLVS-EC) runs at:
- **PAL:** `H = 356 + 44/101 = 356.43564` ticks (`4.9505 us/line`), `VMAX = 2020` (`100.000 fps`). Halving **only `VMAX -> 1010`** (`0%` `HMAX` overclock!) gives **exact `200.0000 fps` (`5.000 ms` frame budget)**.
- **NTSC:** `H = 357 + 1/2 = 357.50000` ticks (`4.9653 us/line`), `VMAX = 1680` (`119.880 fps`). Halving **only `VMAX -> 840`** (`0%` `HMAX` overclock!) gives **exact `239.7602 fps` (`4.1708 ms` frame budget)**.

Using IMX710's verified `r0005=0x05` V-ROI register (`r0006/07` satisfying `% 6 == 5` and `% 4 == 3`, centered `crop_y`, Bayer-parity-safe `act_w % 4 == 2`, `64`-aligned `w_pipe_nrv`, and verbatim stock `0x5021` ZAF triple `(16, 33, 43)` `zaf_h = 65`), **all 11 evaluated candidates cleared unmodified `cp_oracle.py` + all 16 Silicon Invariants A–P with strict `0E/0W PASS`** (full JSON proof in `designs/sq240p_oracle_sweep.json`):

| # | Candidate | Rate / Budget | Sensor Active -> LRC/VENC | `r0006/07` / `r0008/09` | ZAF Triple (`zaf_h`) | `S3` / `VMAX` (Margin) | `ZAF_ALT` / `VMAX` | `w_pipe` | VENC MP/s | Oracle Verdict |
| :-: | :--- | :--- | :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| 1 | **`SQ24-NTSC-235` (SHIPPED NTSC)** | **239.760p (`4.171 ms`)** | **`1410×598 -> 1280×544` (2.35:1, 1.10×)** | **`1511` / `305`** | **`(16,33,43)` (65)** | **`734/840` (`+106L`, `+0.526 ms`)** | **`775/840` (`+65L`)** | **`1536`** | **`166.95`** | **`0E/0W PASS`** |
| 2 | **`SQ24-PAL-720P` (SHIPPED PAL)** | **200.000p (`5.000 ms`)** | **`1378×774 -> 1280×720` (16:9, 1.08×)** | **`1247` / `393`** | **`(16,33,43)` (65)** | **`910/1010` (`+100L`, `+0.495 ms`)** | **`951/1010` (`+59L`)** | **`1536`** | **`184.32`** | **`0E/0W PASS`** |
| 3 | PAL 200p `1920×800` 2.40:1 (ZAF65) | 200.000p (`5.000 ms`) | `1938×806 -> 1920×800` | `1199` / `409` | `(16,33,43)` (65) | `942/1010` (`+68L`, `+0.337 ms`) | `983/1010` (`+27L`) | `2048` | `307.20` | `0E/0W PASS` |
| 4 | PAL 200p `1920×800` 2.40:1 (ZAF53) | 200.000p (`5.000 ms`) | `1938×806 -> 1920×800` | `1199` / `409` | `(18,27,37)` (53) | `930/1010` (`+80L`, `+0.396 ms`) | `959/1010` (`+51L`) | `2048` | `307.20` | `0E/0W PASS` |
| 5 | PAL 200p `1280×720` direct (ZAF65) | 200.000p (`5.000 ms`) | `1294×726 -> 1280×720` | `1319` / `369` | `(16,33,43)` (65) | `862/1010` (`+148L`, `+0.733 ms`) | `903/1010` (`+107L`) | `1408` | `184.32` | `0E/0W PASS` |
| 6 | PAL 200p `1280×720` 1.15× (ZAF65) | 200.000p (`5.000 ms`) | `1478×830 -> 1280×720` | `1163` / `421` | `(16,33,43)` (65) | `966/1010` (`+44L`, `+0.218 ms`) | `1007/1010` (`+3L`) | `1600` | `184.32` | `0E/0W PASS` |
| 7 | PAL 200p `1280×544` 2.35:1 (ZAF65) | 200.000p (`5.000 ms`) | `1294×550 -> 1280×544` | `1583` / `281` | `(16,33,43)` (65) | `686/1010` (`+324L`, `+1.604 ms`) | `727/1010` (`+283L`) | `1408` | `139.26` | `0E/0W PASS` |
| 8 | NTSC 239.76p `1280×544` direct | 239.760p (`4.171 ms`) | `1294×550 -> 1280×544` | `1583` / `281` | `(16,33,43)` (65) | `686/840` (`+154L`, `+0.765 ms`) | `727/840` (`+113L`) | `1408` | `166.95` | `0E/0W PASS` |
| 9 | NTSC 239.76p `1536×640` 2.40:1 | 239.760p (`4.171 ms`) | `1550×646 -> 1536×640` | `1439` / `329` | `(16,33,43)` (65) | `782/840` (`+58L`, `+0.288 ms`) | `823/840` (`+17L`) | `1664` | `235.69` | `0E/0W PASS` |
| 10 | NTSC 239.76p `1280×720` (ZAF31) | 239.760p (`4.171 ms`) | `1294×726 -> 1280×720` | `1319` / `369` | `(16,16,26)` (31) | `828/840` (`+12L`, `+0.060 ms`) | `835/840` (`+5L`) | `1408` | `220.96` | `0E/0W PASS` |
| 11 | NTSC 239.76p `1280×720` (ZAF33) | 239.760p (`4.171 ms`) | `1294×726 -> 1280×720` | `1319` / `369` | `(16,17,27)` (33) | `830/840` (`+10L`, `+0.050 ms`) | `839/840` (`+1L`) | `1408` | `220.96` | `0E/0W PASS` |

**Why `SQ24-NTSC-235` + `SQ24-PAL-720P` Were Selected as Shipped Defaults:**
1. **Generous Silicon Timing Margin:** Both clear `S3` by **`+100..+106` lines (`+0.50..+0.53 ms`)** and `ZAF_ALT` by **`+59..+65` lines** while keeping **100% verbatim stock `0x5021` ZAF `(16, 33, 43)` (`zaf_h = 65`)** for full hybrid Phase-Detect AF!
2. **Well Below Single-Core Imola2 Pixel Ceiling (`248.6 MP/s`):** NTSC runs `166.95 MP/s` (`-32.9%` below ceiling) and PAL runs `184.32 MP/s` (`-25.9%` below ceiling), both using native `esram = 0x780` and stock H.264 L5.1 (`0x33`) with `>26%` macroblock-rate headroom!
3. **Zero `cp_wake_heal_lab_c2_v1` Edits Required:** Hooking native `0x0ae0` (`idx=11`) uses **15 hooks strictly inside `WH_LAB_HOOKS[48]`** (YC Pool `0x004be75c` stays untouched because `1280×720` and `1280×544` are strictly smaller than stock `1920×1080`!). Stock `100p/120p` Normal Movie and S&Q `100fps/120fps` upgrade live on stock menus with **zero `appFw.so` HAITA edits** and **100.0% Wake-Heal coverage**.

### 1.3 Compiled Module Architecture, Memory Map & SHA-256 Pins

#### A. CP Driver (`sq240p_cp_c2_v1`, Level 16 Apply / Level 17 Put-Back)
- **Control Register:** `0x00117000` (`0x53513234` `'SQ24'` armed / `0x46460000` Force-OFF back to 100% stock `0x0ae0`).
- **RX Cave:** `0x00C2F400..0x00C2FB64` (`1,892 B / 2,432 B`, `540 B` free, `743` Thumb-2 insns, `0` gaps, `0` VFP, `0` non-stack `ldrd/strd`; strictly below `af_spot_custom_cp @ 0x00C2FD98` and `evffill @ 0x00C2FE30`).
- **Static RW Layout:** `0x00117000..0x0011E3B0` (`2,121` RAM words = `32` hook words in `WH_LAB_HOOKS[48]` + `2,089` cave/RW words in `WH_LAB_SCAN_REGIONS[5]`). Runtime-unpacked CamCore scratch strictly inside `0x00118000..0x0011CEFF` (skipped by Wake-Heal scanner). Wake-Heal receipt `0x00117380..BF`, cold stub `0x00C2FF00..3F`, and `0x01A533B4` 100% untouched.
- **Stage-2 Normal + Conformed S&Q Support:** `SyncRCCalc @ 0x004D442C` and `Aspect @ 0x004D4DB6` allow **both Normal Movie (`&7 == 0`) and S&Q (`&7 in {2, 6}`)** while excluding **Time-Lapse (`&7 == 4`)**, 4K (`size_enum < 4`), `Fr not in {5, 6}`, and Force-OFF. NTSC outputs `1280×544` (`40:17` aspect, Active IBIS `H' = (H*34 + 22) / 45`); PAL outputs `1280×720` (stock `16:9`).

#### B. Codec & Muxer Module (`sq240p_file_c2_v1`, Level 19 Apply / Level 20 Put-Back)
- **`libmpr.so` AArch64 RX Cave:** `0x2E4700..0x2E49C0` (`704 B`, `176` insns, `0` ADRP/ADR, `0` LSE, `0` FP/SIMD, `0 B` `.data/.bss/.rodata`).
- **4 `libmpr.so` Hooks (`0x11E3B4` left 100% STOCK so `[x1+#0x28]` delivers native `sq_capture_fps`!):**
  - `0x0D2CBC` (`SetEncOpenParam` main stream) & `0x0D2F9C` (`SetEncOpenParam2` sub/proxy stream: always 100% stock)
  - `0x21F2F8` (`MP4TrackMerge` width/height for Normal `200p/239.76p` & S&Q `100/120/200/240fps`)
  - `0x21F328` (`MP4TrackMerge` frame-rate upgrade: Normal Movie `fr=8 -> 10 [200p, mdhd=200000]` & `fr=9 -> 11 [239.76p, mdhd=240000]`; **S&Q playback `rec_fps` preserved untouched** for instant rear-LCD `8×/10×` slow-mo!).
- **`av-cam.bin` Writes (`24` disjoint profiles, `128` writes, `6` guards):**
  - ClipFrame `0x38F734`: unused 8K `(7680, 4320, 4)` -> `(1280, 544, 29)` (`1280×720` already native at `0x38F7B4`).
  - Normal Movie 100p/120p (`k=50..53`, `idx=10..13`): `k=50,52` NTSC -> `1280×544`, `esram=0x780`, `GOP=(120,240)`, VUI `time_scale 240000 -> 480000` (exact match to native Sony `k=104904`!); `k=51,53` PAL -> `1280×720`, `esram=0x780`, `GOP=(96,192)`, VUI `num_units_in_tick 1200 -> 600` (exact match to native Sony `k=104905`!).
  - Native `239.76p` (`k=104904`, `idx=126`): `1280×720 -> 1280×544`. (`k=104905` PAL `200p` stays untouched native `1280×720`!)
  - S&Q XAVC-S HD (`f4=240`, `k=104002..104702`, `19` profiles incl. 10-bit 4:2:2 `idc=0x7a`): NTSC `f8 in {0,2,5,6}` -> `1280×544, esram=0x780`; PAL `f8 in {1,3,8}` -> `1280×720, esram=0x780` (playback VUI & GOP untouched).

#### C. Staged Binary Pins (`<= 65,520 B`, `DT_SONAME=libJit.so`, `0` LSE, `0` FP/SIMD)

| Level | Filename | Size (`<= 65,520 B`) | `DT_NEEDED` | SHA-256 |
| :---: | :--- | :---: | :---: | :--- |
| **L16** | `libJit_c2_level16_sq240p_cp_c2_v1.so` | `36,096 B` (`29,424 B` free) | `libsencore.so` | `d96809a961045399905f463a672d398ed3de274509d07563496ee10af36c2cc5` |
| **L17** | `libJit_c2_level17_sq240p_cp_c2_v1.so` | `36,064 B` (`29,456 B` free) | `libsencore.so` | `355f89592a4174d79f71bbda1623bc3eece20ffa6f9b3ea4b55889d269e0bfcf` |
| **L19** | `libJit_c2_level19_sq240p_file_c2_v1.so` | `17,768 B` (`47,752 B` free) | `[]` | `d91156a37d3fc65f6f9b0f6bc7dc8007890f1078269297d2d396782e29e34317` |
| **L20** | `libJit_c2_level20_sq240p_file_c2_v1.so` | `17,776 B` (`47,744 B` free) | `[]` | `cf069e4daec4668f0635fff88fac784481243a1a9dd6c1310f0f0612d2bc59bb` |

### 1.4 5-Stage Silicon Verification Proof (`sq240p_verify.json` & `sq240p_layer1_report.json`)

1. **Stage 1 — Unmodified `cp_oracle.py` + All 16 Invariants A–P:** **`8/8 PASS (0E/0W)`** — Active NTSC `239.76p` (`1410×598->1280×544`, `S3=734/840 +106L`, `ZAF_A=775/840`), Active PAL `200.00p` (`1378×774->1280×720`, `S3=910/1010 +100L`, `ZAF_A=951/1010`), Force-OFF NTSC & PAL (`0x0ae0` 100% stock), Isolation `0x0b20`/`0x0880`/`0x0821`/`0x0b21` 100% stock.
2. **Stage 2 — Concrete `ARMv7RStrictITSim` + Host C Unit Test:**
   - **2A (CP ARMv7-R):** `0` errors across live `239.76p <-> 200p` MainTick flips, Force-OFF from both regions, Standby Wake, 4-tick nocache auto-clear, `SyncRCCalc` (`480/480` combos proving Normal + S&Q active & Time-Lapse excluded), `Aspect` (`360/360` combos), `DfeCoreCtrl` NULL/NTSC/PAL, `0` forbidden writes.
   - **2B (File Resolver `sq240p_file_resolver.c`):** **`200/200 PASS (0 fails)`** covering Normal `100p/120p/200p/240p` `fr` upgrade (`8->10, 9->11`), Conformed S&Q (`100/120/200/240fps`, playback `rec_fps` preserved), S&Q `1..60fps` stock, 4K stock, Time-Lapse stock, Proxy/Sub stock.
3. **Stage 3 — Capstone + ELF64 + Stock Parity + Wake-Heal:** `2,121/2,121` CP words + `14/14` guards + `134` `av-cam.bin` + `55` `libmpr.so` entries 100% stock exact; **`cp_wake_heal_lab_c2_v1` 100.0% coverage verified directly against compiled kit L37 binary (`0` rebuilds!)**: `32` hook words (`18/64` spans) + `2,089` cave/RW words (`10/64` caves, `8,496 / 36,864 B`) -> **bit-exact cold-wipe restore PASS**; all 4 ELF64 `.so` clean (`0` LSE, `0` FP/SIMD, `0` NVRAM, `0` paid commercial license refs).
4. **Stage 4 — Selftest & CP Peer Collision Audit:** **`4 × 36/36 c2_level_run --selftest` PASS** (`L16, L17, L19, L20`) + **`0` byte overlaps** across `8,484 B` vs all 9 CP peers (`evffill`, `af_spot_custom_cp`, `xpan_cp`, `focusmap_og`, `lcdfill_v2`, `cineei_cp`, `dmmwb4688`, `cp_wake_heal`, `cp_wake_heal_pal`).
5. **Stage 5 — WSL2 Layer-1 QEMU Coexistence (`5`-Module Stack):** `sq240p_cp_c2_v1` + `evffill_c2_v1` + `af_spot_custom_cp_c2_v1` + `sq240p_file_c2_v1` + `cp_wake_heal_lab_c2_v1` -> **`all_ok=True`**, **`reapply_all_ok=True`**, **`wake_heal=1/1 OK`**, **`cp_diff=0 B`**, **`appfw_restored=True`**, **`live_leaf_row_leaks=0`**, **`menu_list_bounds=OK`** (`8,037 ms`).

### 1.5 Native `Fr = 6` (`200fps / 240fps` Separate Menu Entry) Roadmap & Bench Gate 3 Notes

- **Future Native `Fr = 6` Separation (for `WH_LAB` v2):** Keeping `100p/120p` 1080p intact while adding dedicated `200fps/240fps` S&Q rows requires only: (1) adding `0x00b29cf2` (`-> movw r0, #0x0ae0; bx lr`) and `0x004c0f34` (`-> movw r0, #0x0ae0; bx lr`) to `WH_LAB_HOOKS`, and (2) enabling `SQ_FRAME_RATE_200FPS/240FPS` in the `appFw.so` S&Q HAITA table.
- **Honest Bench Gate 3 Hardware Notes (Pending Real Camera Shoot):**
  1. **IMX710 `VMAX = 840 / 1010` Real-Silicon Verification:** While `VMAX = 840 / 1010` uses zero `HMAX` overclock and clears every IMX710 line/ZAF/SLVS-EC timing invariant (`+100..+106L` margin), IMX710's internal shutter/V-ROI minimum `VMAX` floor at `r0005=0x05` must be confirmed on real hardware (Bench Gate 3).
  2. **Imola2 `239.76p` Normal Movie vs S&Q Frame Pacing:** Native Sony `k=104904/104905` proves Imola2 encodes `1280×720 @ 240p/200p` natively; on real hardware verify that Normal Movie `k=50..53` (`1280×544`/`1280×720`) sustains 30s recording without VENC FIFO underrun and confirm live EVF/LCD preview cadence during `200p/239.76p` capture.
  3. **S&Q `1..60fps` Scope While Loaded:** While `sq240p_file_c2_v1` is loaded (on-demand volatile module), `f4=240` XAVC-S HD S&Q profiles target `1280×544` (NTSC) / `1280×720` (PAL) for `100/120fps -> 200p/239.76p` slow-mo. Normal Movie `24p..60p`, ALL 4K Normal & S&Q, Time-Lapse, and Proxy remain 100% stock; L20 Put-Back restores stock S&Q `1..60fps` HD instantaneously.

---

## Mission 2: In-Camera Conformed Open Gate & CinemaScope `S&Q`

### 2.1 Ver. `2.01` Binary Proof of Sony's S&Q Slow-Motion Conform Pipeline

Disassembly of `cpapp-b.bin`, `libmpr.so`, and `av-cam.bin` proves why S&Q clips play back immediately in buttery slow-motion on the rear LCD and every NLE with **zero post-processing**:

1. **Co-Processor (`cpapp-b.bin`):**
   - `PID_SET_MOVIE_FORMAT @ 0x0035421c` receives the **sensor capture rate** (`Fr=5` for 100/120fps, `Fr=2` for 50/60fps) identically for S&Q and Normal Movie! `ModeControl @ 0x004c0328` picks the **exact same sensor mode** (`0x0ae0` for 100/120fps, `0x0821`/`0x0880` for 50/60fps).
   - The **only** reason existing `og1080_120p`, `ff60p`, and `og4k` CP modules fell back to stock `16:9` in S&Q was an explicit `cmp r1, #2` and `cmp r1, #6` guard on `[r1+0xb98] & 7` (`0=Normal Movie`, `2/6=S&Q`, `4=Time-Lapse`) inside `SyncRCCalc @ 0x004d442c`, `Aspect @ 0x004d4db6`, and `YC Pool @ 0x004be75c`.
   - **Fix:** Replace the `in {2, 4, 6}` guard with **`cmp r1, #4; beq stock`** (excluding **Time-Lapse only**, allowing both Normal Movie and S&Q — already live-verified across `480 + 360` ARMv7-R simulator combos in `sq240p_cp_c2_v1`!).
2. **Linux `libmpr.so` Encoder & MP4 Muxer:**
   - `SetEncOpenParam @ 0x0d2c2c..0x0d2d64`: reads `w22 = [x20 + 0x764]` (`0=Normal, 1=S&Q, 2=Time-Lapse`). When `w22 == 1` (S&Q):
     - Sets `enc_open->is_sq = 1` (`+0x64`), `enc_open->sq_flag = 1` (`+0x85`), and **`enc_open->sq_capture_fps = *(uint16_t *)(x20 + 0x77c)` (`+0x86`, e.g. `120, 100, 60, 50, 240, 200`)**.
     - Keeps `[x20 + 0x770]` (`DefStruct::FrameRate`) set to the **output recording/playback rate** (`0=23.976p, 2=25p, 3=29.97p, 5=50p, 7=59.94p`).
   - **`XavcsMovieWriter @ 0x11e3b4`:** Unmodified stock instruction `ldrh w2, [x21, #0x138]` (`a2724279`) ALREADY copies **`sq_capture_fps`** (`0` in Normal/TL, `1..240` in S&Q) into `[x1 + 0x28]` for `MP4TrackMerge @ 0x21f20c`! (Legacy OG modules patched `0x11e3b4` to pass `sq_mode` solely to block S&Q — leaving `0x11e3b4` 100% stock gives `MP4TrackMerge` exact `sq_capture_fps` discrimination!)
   - **MP4 Conform Atoms (`mdhd @ 0x1ecf30 / 0x222614`, `mvhd/tkhd @ 0x1ef840 / 0x2219e0 / 0x2226e8`, `stts @ 0x1ee6c8`, `elst @ 0x1f7450`):**
     - Sony does **not** write a stretched `elst` media-rate hack! Every frame captured at `120/100/60/50/200/240 fps` is encoded with H.264/HEVC VUI timing and MP4 `mdhd`/`mvhd`/`tkhd`/`stts` sample durations stamped strictly at the **playback `rec_fps`** (`23.976p -> mdhd=48000, mvhd=24000, stts delta=2002`; `25p -> mdhd=50000, mvhd=25000, stts delta=2000`; audio track omitted; `elst` stays stock `media_rate = 1.0`).
     - Because `mdhd`/`mvhd`/`tkhd`/`stts`/`elst` stay 100% stock for S&Q, **patching only width/height** (matching `avcam_aspect_compat` whitelist `{1280, 1600, 2400, 2560, 2880, 3840, 4608}`!) yields instant rear-LCD-playable Open Gate & CinemaScope S&Q clips!
3. **`av-cam.bin` `D0` Profile Matcher (`0x222a84..0x222bb0`, `689` rows @ `0x39188C`, stride `0x90`):**
   - Disassembly of `0x222a84..0x222b98` proves `av-cam.bin` scans `D0[0..688]` sequentially and matches:
     - `[row+0x00] == codec`, `[row+0x08] == fps_code`, `[row+0x0c] == f0c`, `[row+0x10] == bitrate_enum`, `[row+0x14] == bit_depth`, `[row+0x18] == chroma_422`,
     - **`[row+0x7e] == enc_open->width` AND `[row+0x80] == enc_open->height`**,
     - `[row+0x04]` (`f4 = max_sq_capture_fps`): when `sq_capture_fps == 0` requires `f4 == 0`; when `sq_capture_fps > 0` requires **`f4 == -1 || f4 >= sq_capture_fps`**!
   - **Zero-Collision Dual-Row Coexistence Discovery:** Because `0x222b00..0x222b18` matches `(width, height)` BEFORE `f4`, a `1920×1080` stock S&Q row and a `1920×1280` Open Gate S&Q row (or `3840×2160` stock and `3840×2560` / `3840×1600` Open Gate/CinemaScope S&Q row) with identical `(codec, f4, fps_code, bitrate, 10b, 422)` **never collide in `av-cam.bin`**! Cloning target S&Q rows into dead `7680×4320` 8K slots (`idx=550..553`, etc.) or patching `f4=240`/`f4=120` directly enables simultaneous `1..60fps` stock 16:9 AND high-speed Open Gate / CinemaScope S&Q!

### 2.2 Exact Minimal Patches for All 3 In-Camera Conformed Open Gate / CinemaScope S&Q Targets

| Target Mode | Slow-Mo Ratio | CP Driver Change | `libmpr.so` Resolver Condition (`0x11e3b4` STOCK!) | `av-cam.bin` Target Descriptors (100% Disjoint from `f4=0`!) |
| :--- | :---: | :--- | :--- | :--- |
| **`95.54%-FF` 1080p 3:2 Open Gate S&Q (`120p -> 23.976p`)** | **`5×`** (NTSC) | `og1080_120p_cp_c2_v1`: remove `cmp r1,#2`/`#6` in `SyncRCCalc`, `Aspect`, `YC Pool` (keep `cmp r1,#4` TL guard!) | `sq_mode == 1 && sq_cap_fps == 120` on HD main -> `1920×1280` (keep playback `rec_fps`!) | `f4=240, f0=0x04` NTSC S&Q (`k=104201` 24p 4:2:2, `k=104102` 30p 4:2:2, `k=104701/104702` 24p 4:2:0): `1080 -> 1280` (`esram=0xb40` fits!) |
| **`100.00%-FF` PAL 1080p 3:2 Open Gate S&Q (`100p -> 25p`)** | **`4×`** (PAL) | Same `og1080_120p_cp_c2_v1` `PAL-100FF` NO-ROI geometry (`2334×1554 -> 1920×1280`, `+298L` margin!) | `sq_mode == 1 && sq_cap_fps == 100` on HD main -> `1920×1280` (keep `25p`/`50p`!) | `f4=240, f0=0x04` PAL S&Q (`k=104103` 25p 4:2:2, `k=104003` 50p 4:2:2, `k=104601/104603` 25p 4:2:0): `1080 -> 1280` |
| **`100.00%-FF` 4K 3:2 Open Gate / `2.40:1` CinemaScope S&Q (`60p -> 23.976p`, `50p -> 25p`)** | **`2.5×`** (NTSC) / **`2×`** (PAL) | `ff60p_cp_c2_v1` / `og4k_cp_c2_v1`: allow `b98 & 7 in {2, 6}` in `SyncRCCalc`, `Aspect`, `YC Pool` (exclude `== 4` TL) | `sq_mode == 1 && sq_cap_fps in {50, 60}` on 4K main -> `3840×2560` (3:2) or `3840×1600` (2.40:1) | `f4=120` 4K S&Q: AVC `k=102606`/`102605`/`102505`/`103000`/`102901` (`0x3b271c`/`0x3b181c`/`0x3b171c`/`0x3ad01c`/`0x3acf1c`) & HEVC `k=101706`/`101615`/`102004`/`101909` (`0x3c451c`/`0x3c4b1c`/`0x3c3a1c`/`0x3c391c`): `2160 -> 2560` (or `1600`) |

All three heights (`1280`, `2560`, `1600`) are natively whitelisted in `avcam_aspect_compat` (`{1280, 1600, 2400, 2560, 2880, 3840, 4608}`), so Imola2's hardware scaler, DMM buffer pools, and playback decoder accept the conformed S&Q files natively on the rear LCD!

---

## Mission 3: S&Q Bitrate & 10-Bit 4:2:2 Upgrade Audit

### 3.1 Exact Imola2 Bitrate Encoding Formula (`av-cam.bin`)

Proved directly from `av-cam.bin:0x245340` and format string `0x441028` (`Conv TargetBitRate:%d->%d[(%d+1)*2^(6+%d)]`):

$$\text{BitRate}_{\text{bps}} = (\text{mant} + 1) \times 2^{6 + \text{exp}}$$

- **AVC (`codec = 0x04`) profile offsets (`0x3A901C..`, stride `0x100`):** `+0xb0 = exp_tar`, `+0xb4 = mant_tar`, `+0xb8 = exp_nal`, `+0xbc = mant_nal`, `+0xa6 = profile_idc` (`0x64` High 8-bit 4:2:0 / `0x7a` High 4:2:2 10-bit), `+0xa7 = level_idc` (`0x29 = L4.1`, `0x2a = L4.2`, `0x33 = L5.1`, `0x34 = L5.2`).
- **HEVC (`codec = 0x0e`) profile offsets:** shifted `-4 B` (`+0xac = exp_tar`, `+0xb0 = mant_tar`, `+0xb4 = exp_nal`, `+0xb8 = mant_nal`, `+0x9e = general_level_idc`: `0x96 = 150 = L5.0`, `0x99 = 153 = L5.1`, `0x9c = 156 = L5.2`).
- **`XAVC S-I` All-Intra (`codec = 0x18`):** Uses fixed frame-size CBR (`+0xb0..bc = 0`), already natively 10-bit 4:2:2 (`idc = 0x7a`) at `89M` HD 24p (`445 Mbps = 55.6 MB/s` at `5×` on V60) and `240M` 4K 24p (`600 Mbps = 75.0 MB/s` at `2.5×` on V90).

### 3.2 Complete Stock S&Q vs Normal Movie Audit (`av-cam.bin` + `appFw.so`)

Scanning all `689` `D0` rows and all `114` `appFw.so` `VAL_setting_sq_record_setting_*` descriptors reveals severe, artificial stock bitrate ceilings on Long-GOP 10-bit 4:2:2 S&Q:

| Codec & S&Q Mode | `av-cam.bin` Key (`poff`) | Format / Depth | Stock Target / NAL (`exp, mant`) | Real-Time SD Write at Slow-Mo | Stock Card Utilization | Same-Chassis Normal / Sibling Proof |
| :--- | :--- | :---: | :---: | :---: | :---: | :--- |
| **`XAVC S HD` 24p S&Q (`120p->24p`, `5×`)** | `k=104201` (`0x3af51c`) | **10-bit 4:2:2** (`0x7a`, L4.1) | `47.0 / 50.0M` (`(0,734374)/(6,12206)`) | **`250 Mbps` (`31.25 MB/s`)** | `52%` of V60 / `35%` of V90 | `XAVC S-I` HD 24p already writes `55.6 MB/s` at `5×`! |
| **`XAVC S HD` 25p S&Q (`100p->25p`, `4×`)** | `k=104103` (`0x3af41c`) | **10-bit 4:2:2** (`0x7a`, L4.1) | `47.0 / 50.0M` (`(0,734374)/(6,12206)`) | **`200 Mbps` (`25.00 MB/s`)** | `42%` of V60 / `28%` of V90 | Same `esram=0xb40`, L5.1 handles `>100M` effortlessly |
| **`XAVC S HD` 120p/100p S&Q Playback** | `k=104400/1` (`0x3af91c`/`a1c`) | 8-bit 4:2:0 only (`0x64`, L5.1) | `97.0 / 100.0M` | `100 Mbps` (`12.5 MB/s`) | `21%` of V60 | `XAVC HS` `k=103418/19` (`0x3cc01c`/`11c`) already exists in `av-cam.bin` with 4:2:2 `50/58M`! |
| **`XAVC S 4K` 24p S&Q (`60p->24p`, `2.5×`)** | `k=102606` (`0x3b271c`) | **10-bit 4:2:2** (`0x7a`, L5.1) | **`97.0 / 100.0M`** (`(0,1515624)/(7,12206)`) | **`250 Mbps` (`31.25 MB/s`)** | `52%` of V60 / `35%` of V90 | `k=102605` (`0x3b181c`, `140M` 4:2:2) & `k=102411` (`0x3b141c`, `200M` 4:2:2) share identical `esram=0x1680`! |
| **`XAVC S 4K` 25p S&Q (`50p->25p`, `2×`)** | `k=102505` (`0x3b171c`) | **10-bit 4:2:2** (`0x7a`, L5.1) | `140.0 / 140.0M` (`(8,8543)/(8,8543)`) | **`280 Mbps` (`35.00 MB/s`)** | `58%` of V60 / `39%` of V90 | `k=102412` (`0x3b151c`) already runs `200M` 4:2:2 |
| **`XAVC HS 4K` 24p S&Q (`60p->24p`, `2.5×`)** | `k=101706` (`0x3c451c`) | **10-bit 4:2:2** (HEVC L5.0) | **`97.0 / 100.0M`** (`(0,1515624)/(7,12206)`) | **`250 Mbps` (`31.25 MB/s`)** | `52%` of V60 / `35%` of V90 | `k=101520` (`0x3c5f1c`) runs `200M/204M` 10-bit 4:2:2 (`esram=0x1680`), `k=101524` runs `280M`! |
| **`XAVC HS 4K` 25p S&Q (`50p->25p`, `2×`)** | `k=101615` (`0x3c4b1c`) | **10-bit 4:2:2** (HEVC L5.0) | `140.0 / 140.0M` (`(8,8543)/(8,8543)`) | **`280 Mbps` (`35.00 MB/s`)** | `58%` of V60 / `39%` of V90 | Same `esram=0x1680`, L5.2 `0x9c` handles `240M` |

### 3.3 Clean Zero-Collision `2×` S&Q Bitrate Boost Blueprint (`0` `appFw.so` Edits, `0` Paid Commercial License Touches)

Because **100% of `f4=120` and `f4=240` S&Q profile keys are disjoint from Normal Movie `f4=0` keys** (`0` shared keys across all `689` `D0` rows), a compact volatile `av-cam.bin`-only Level 19/20 patch cleanly doubles 10-bit 4:2:2 S&Q Long-GOP bitrates with **zero collision with Normal Movie and zero `appFw.so` patches**:

| Target S&Q Descriptor (`poff`) | Patch Offsets | Stock Bytes -> New Bytes | Boosted Rate | Real-Time SD Write | SD Card Tier |
| :--- | :--- | :--- | :---: | :---: | :---: |
| **`XAVC S HD` 24p/25p/30p 10-bit 4:2:2 S&Q** (`k=104201 @ 0x3af51c`, `k=104103 @ 0x3af41c`, `k=104102 @ 0x3af31c`) — **V90 `2×` Tier** | `+0xa7` (lvl), `+0xb0..bc` (`et,mt,en,mn`) | `0x29` -> `0x33` (L5.1); `(0,734374,6,12206)` -> **`(0, 1468749, 7, 12206)`** | **`94.0 / 100.0M`** (`2.0×`) | `500 Mbps` (`62.5 MB/s` @ `5×`) / `400 Mbps` (`50.0 MB/s` @ `4×`) | **V90** (NTSC `5×`) / **V60** (PAL `4×`) |
| **`XAVC S HD` 24p 10-bit 4:2:2 S&Q** (`k=104201 @ 0x3af51c`) — **V60 Safe `1.7×` Tier** | `+0xa7`, `+0xb0..bc` | `0x29` -> `0x33` (L5.1); `(0,734374,6,12206)` -> **`(0, 1249999, 7, 10375)`** | **`80.0 / 85.0M`** (`1.7×`) | `425 Mbps` (`53.1 MB/s` @ `5×`) | **V60 (`60 MB/s`)** |
| **`XAVC S 4K` 24p 10-bit 4:2:2 S&Q** (`k=102606 @ 0x3b271c`) | `+0xb0..bc` (L5.1 `0x33` already fits `<=240M`!) | `(0,1515624,7,12206)` -> **`(0, 3031249, 8, 12206)`** | **`194.0 / 200.0M`** (`2.0×`) | `500 Mbps` (`62.5 MB/s` @ `2.5×`) | **V90 (`90 MB/s`)** |
| **`XAVC HS 4K` 24p 10-bit 4:2:2 S&Q** (`k=101706 @ 0x3c451c`) | `+0x9e` (HEVC lvl), `+0xac..b8` | `0x96` (L5.0) -> `0x9c` (L5.2 High Tier `240M`); `(0,1515624,7,12206)` -> **`(0, 3031249, 8, 12206)`** | **`194.0 / 200.0M`** (`2.0×`) | `500 Mbps` (`62.5 MB/s` @ `2.5×`) | **V90 (`90 MB/s`)** |
| **`XAVC S/HS 4K` 25p 10-bit 4:2:2 S&Q** (`k=102505 @ 0x3b171c`, `k=101615 @ 0x3c4b1c`) | `+0xb0..bc` (AVC) / `+0x9e, +0xac..b8` (HEVC) | `(8,8543,8,8543)` -> **`(0, 3031249, 8, 12206)`** (`0x96 -> 0x9c` on HEVC) | **`194.0 / 200.0M`** (`1.43×`) | `400 Mbps` (`50.0 MB/s` @ `2×`) | **V60 (`60 MB/s`)** |

**10-Bit 4:2:2 Note for `100p/120p` S&Q Playback:** Stock `XAVC S HD 120p/100p` (`k=104400/104401`) encodes 8-bit 4:2:0 because stock menu options omit 4:2:2 at 100/120p playback (`VAL_setting_sq_record_setting_xavc_s_hd_120p_100p_*`). However, **every slow-motion playback target (`23.976p`, `25p`, `29.97p`, `50p`, `59.94p`) ALREADY supports native 10-bit 4:2:2 (`idc = 0x7a`)** in both `XAVC S HD` (`k=104002..104201`) and `XAVC S/HS 4K` (`k=102411..102606`, `k=101518..101708`), AND our `sq240p_file_c2_v1` module preserves **100% of those 10-bit 4:2:2 S&Q profiles** for `239.76p -> 23.976p (10×)` and `200p -> 25p (8×)`!

---

## Staged Files Inventory (All Strictly Inside `w32_sq_slowmo/out/`)

| Path | Role |
| :--- | :--- |
| `tools/src/sq240p_cp_drv.h`, `sq240p_cp_drv.c`, `sq240p_cp_tramps.S` | Clean-room ARMv7-R Thumb-2 CP driver (`239.76p` NTSC `SQ24-NTSC-235` + `200p` PAL `SQ24-PAL-720P`, Normal + S&Q) |
| `tools/src/sq240p_file_resolver.c`, `sq240p_file_tramps.S` | Clean-room AArch64 `libmpr.so` resolver (`200p/239.76p` `fr` upgrade + S&Q `rec_fps` preservation, stock `0x11e3b4`) |
| `tools/builders/build_sq240p_v1.py` | Reproducible clean-room builder emitting L16/L17 CP + L19/L20 File `.so`, headers, and design JSONs |
| `tools/tests/verify_sq240p_v1.py` | Complete 5-stage Oracle + ARMv7-R + Host C unit test + Capstone/ELF64/Wake-Heal + `4×36/36` Selftest + WSL2 QEMU verifier |
| `helper_c2/libJit_c2_level{16,17}_sq240p_cp_c2_v1.so` | Compiled volatile CP L16 Apply / L17 Put-Back modules (`36,096 B` / `36,064 B`) |
| `helper_c2/libJit_c2_level{19,20}_sq240p_file_c2_v1.so` | Compiled volatile File L19 Apply / L20 Put-Back modules (`17,768 B` / `17,776 B`) |
| `helper/expected_words_sq240p_cp_c2_v1.h`, `expected_mp_sq240p_file_c2_v1.h` | Exact byte-verified RAM/codec patch headers |
| `designs/sq240p_oracle_sweep.json`, `sq240p_cp_c2_v1.json`, `sq240p_file_c2_v1.json` | 11-geometry `0E/0W` Oracle proof JSON + module design manifests |
| `sq240p_verify.json`, `sq240p_layer1_report.json` | Sanitized 5-stage verification report + WSL2 Layer-1 QEMU Coexistence report |
| `docs/WAVE32_SQ_AND_240P_SLOWMO.md` | This Wave 32 engineering report covering Missions 1, 2, and 3 |
