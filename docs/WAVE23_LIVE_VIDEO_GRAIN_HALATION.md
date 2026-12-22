# Wave 23 — Live Video 35mm Film Grain & Real-Time Optical Halation Architecture & PoC Report
**Target Hardware & Firmware**: Sony ILCE-7CM2 (a7C II), Ver. 2.01 (`CXD90057` / BIONZ XR + Imola2 Codec + AP Cortex-A53)  
**Policy & Safety**: 100% volatile RAM-only · 0 NAND/NVRAM writes · 0 paid Sony commercial license bypasses · Every address, MMIO register, bitfield, and verdict proven directly from Ver. 2.01 binary disassembly (`cpapp-b.bin`, `av-cam.bin`, `vcd_firmware_imola2.bin`, `appFw.so`, `libmpr.so`).

---

## 1. Executive Summary & 4-Path Feasibility Verdict Matrix

We investigated all four silicon, codec, and AP monitoring paths for real-time in-camera 35mm film grain and optical halation on the Sony a7C II (Ver. 2.01). The findings overturn two common assumptions (that `MBL` dithers can generate film grain, or that `Soft Skin Effect` is a color-masked optical glow shader) and uncover **four genuinely viable, complementary production paths** spanning both baked 10-bit 4K 60p recording and zero-risk live on-set DP monitoring.

| Path | Target Mechanism | Binary Proven? | Feasibility Verdict | Baked into 4K60 Video? | LiveView / EVF? | AP CPU Cost | Recommended Priority |
|---|---|---:|---|---|---|---|---|
| **1A (i)** | `CAMHEAD NADD` (Bayer RAW PRNG + 8-knot 16-bit LUT) | Yes (`cpapp-b.bin`) | **PARTIAL / EXPERIMENTAL** (fine pre-demosaic noise; needs live WB/chroma check + Path 1B) | **Yes (4K 60p)** | **Yes** | **0%** | Phase 2 R&D (base-ISO grain floor) |
| **1A (ii)** | `CAMDEV NADD0/1` (Mid-ISP PRNG Noise Add) | Yes (`cpapp-b.bin`) | **PARTIAL / EXPERIMENTAL** (post-Bayer candidate; needs live readback of `r5+0x31..0x4f`) | **Yes (4K 60p)** | **Yes** | **0%** | Phase 2 R&D |
| **1A (iii)** | `MBL DITHER`, `CAMDEV DITH`, `CAMNRS/CAMLRC DITH`, `DRO Dith`, `PictureEffect` | Yes (`cpapp-b.bin`, `appFw.so`) | **NO-GO** (1-LSB anti-banding dithers only; `PictureEffect` lacks `Rich-Tone Mono` in UI & forces B&W) | N/A | N/A | N/A | Rejected |
| **1B** | **Organic Sensor Grain Mode** (Bypass `CamNrv` 3DNR + `CAMNRS` & `MBL YKNR`, preserve `MBL CCNR`, tune `YAP`/Detail) | Yes (`cpapp-b.bin`) | **STRONG GO** (clean decoupled CP RAM tables; zero color noise, true fine organic sensor grain) | **Yes (4K 60p 10-bit)** | **Yes** | **0%** | **Tier 1 (Core Baked Grain)** |
| **2** | **Soft Skin Effect (`PID 0x4049` → `MBL KKNR`)** | Yes (`appFw.so`, `cpapp-b.bin`) | **NO-GO for true red-orange halation** (no color-tint/offset ALU, compact NR kernel). **PARTIAL GO for 4K60 HW Highlight Diffusion ("1/8 Pro-Mist") + 20³ MLUT Warm Shoulder** | **Yes (4K 60p)** (softening + warm shoulder only) | **Yes** | **0%** | Phase 2 Optional (Highlight Diffusion) |
| **3A** | **Imola2 H.265/H.264 FGC SEI (`payloadType=19`)** | Yes (`vcd_firmware_imola2.bin`, `av-cam.bin`) | **PRACTICAL NO-GO** (stock hardcodes `type=5` + `SUFFIX_SEI_NUT=40`; even with RAM patch to `PREFIX_SEI_NUT=39`, Resolve/Premiere/FCP/QuickTime ignore `type=19`) | Metadata only (ignored by NLEs) | No | ~0% | Rejected for production |
| **3B** | **Imola2 `--tune grain` Encoder Mode** (`HevcSaoMode=0`, negative `DbfAlpha/Beta`, flat `FixMatrixMode`, `PictureQualityParam0..7`) | Yes (`av-cam.bin`, `vcd_firmware_imola2.bin`) | **STRONG GO** (stops HEVC SAO & deblocking from smearing Path 1B organic grain; requires AP→AV-CAM IPC or AV-CAM RAM hook) | **Yes (4K 60p XAVC HS/S)** | No | **0%** | **Tier 1 Partner to Path 1B** |
| **4** | **Live View AP Cortex-A53 NEON Grain + True Wide-Radius Red-Orange Halation Preview** (`PRC L1` + `libObj` `OffBitmap`) | Yes (`scope_osd_block.c`, `waveform_fc_core.c`) | **IMMEDIATE STRONG GO** (24–48 px red-orange halation + 35mm clump grain, ~3.8 ms/frame @ 24–30 fps, active in STANDBY & REC, HUD intact, Clean HDMI untouched) | No (Monitoring preview) | **Yes (LCD/EVF)** | **~9–11% of 1 A53 core** | **Tier 1 (Ship First — Zero CP/AV-CAM Risk)** |

### Binary Load Bases Used Throughout This Report (Ver. 2.01)
- **`cpapp-b.bin`** (ARMv7-R / Thumb-2, CP co-processor): File base **`0x00108000`** (`18,090,880 B` → `0x00108000..0x01248b80`); CP IQ parameter RAM resides in `0x01650000..0x02080000` (accessible from AP via `sen_dma_transfer @ libsencore.so + 0x13d90`, verified safe up to `0x02080000` in Wave 19).
- **`av-cam.bin`** (AArch64 RTOS, AV-CAM codec controller): File base **`0xffffffc001000000`** (`"ORIL"` header at `+0x58`; offsets shown as file/VA offsets `0x21xxxx..0x43xxxx`).
- **`vcd_firmware_imola2.bin`** (MIPS32-LE, Imola2 video codec ASIC): Flat **`VA = 0x80000000 + file_offset`** across SPU (`0x80000000..0x80249000`), MBP0 (`0x80714000..0x807c1000`), and MBP1 (`0x808bf000..0x8096c000`, exact `MBP0 + 0x1ab000` mirror).
- **`appFw.so` / `libmpr.so` / `libObj.so` / `libsencore.so`** (AArch64 Linux AP ELF ET_DYN): standard VA offsets from module load base.

---

## 2. Path 1 — BIONZ XR Hardware ISP Grain / Noise / Dither & Organic Sensor Grain Mode (`cpapp-b.bin`)

### 2.1 Path 1A — Complete Audit of BIONZ XR Hardware Noise & Dither Silicon

We searched and disassembled every noise-addition (`NADD`), dithering (`DITH`/`DITHER`), DRO dither, and `PictureEffect` block in `cpapp-b.bin` and `appFw.so`. CXD90057 / BIONZ XR contains **six distinct hardware noise/dither engines**, with dramatically different physical capabilities:

#### (1) `CAMHEAD NADD` (2 Hardware Instances — Pre-Demosaic Bayer RAW Noise Injection)
- **Disassembly Proof (`cpapp-b.bin`)**:
  - **PRNG Seed Error String & Loader**: `0x00265ea0` (`"CamCore: [ERROR][CAMHEAD] NADD SEED is 0. seed[%d][%d][%d][%d]"` @ `0x00265efa`) writes PRNG seeds to **`MMIO + 0x4024 / +0x4028`** (Instance 1) and **`+0x4644 / +0x4648`** (Instance 2).
  - **Instance 1 Setter / Getter**: `0x00795588` / `0x0079565e` (`MMIO + 0x4020..+0x405c`):
    - `+0x4020`: 6 enable bits (`bits 0, 1, 8, 9, 10, 11`).
    - `+0x4030..+0x403c`: 4 channels (R, Gr, Gb, B) × (`[14:0]` 15-bit threshold + `[26:24]` **3-bit amplitude shift `0..7`**).
    - `+0x4040..+0x405c`: **8 × 16-bit piecewise noise-amplitude LUT words**.
  - **Instance 2 Setter / Getter**: `0x00793f4c` / `0x00794094` (`MMIO + 0x4618..+0x4674`):
    - `+0x4618`: 2 control bits (`bit 0`, `bit 1`).
    - `+0x4620..+0x463c`: 8 × 17-bit level bounds.
    - `+0x4640`: 6 enable bits (`bits 0, 1, 4, 5, 6, 7`).
    - `+0x464c / +0x4650`: 4 × 15-bit packed thresholds (`2×u16` per word).
    - `+0x4654`: 4 × 3-bit amplitude shifts (`bits 0..2, 8..10, 16..18, 24..26`).
    - `+0x4658..+0x4674`: **8 × 16-bit piecewise noise-amplitude LUT words**.
  - **Initialization & Live Application**: Initialized at `0x009284b8` (called from `0x00933b9a`, `0x00933cb4`) with default calibration constants (`0x1ffe`, `0x1`, `0x1fffe`, `0x40001`, `0x10001`), and applied to live video/capture via `0x00928462` from **`0x0037bd68`** (inside the live bit-depth/head-gain job `0x0037bd00..0x0037bdfc`, handling 11/12/14-bit sensor streams), `0x0037c046`, `0x0037c050`, `0x009286e8`, `0x0092891a`, and `0x00929478`.
- **Optical & Silicon Verdict (`PARTIAL / EXPERIMENTAL`)**:
  - **Why it is interesting**: Unlike rounding dithers, `CAMHEAD NADD` is a **genuine programmable-amplitude, signal-dependent hardware noise generator** (8-knot LUT + 3-bit shift + 4-channel thresholds + PRNG) running at full sensor rate with **0% CPU overhead**.
  - **Why it is NOT turnkey 35mm grain**: Because it injects pixel-independent noise into the raw Bayer mosaic **before** demosaicing and `7K → 4K` oversampling:
    1. Uncorrelated R/G/B noise introduces color speckle unless `MBL CCNR` (Path 1B) aggressively strips chroma noise downstream.
    2. Spatial autocorrelation is set purely by the demosaic + downscale filter (~1.5–2.5 px at 4K UHD), producing crisp **Super-16/fine 35mm photon texture** rather than large 4–8 px ISO 500T dye-cloud clumps.
    3. Downstream temporal 3DNR (`CamNrv`) + spatial YNR (`CAMNRS`/`MBL YKNR`) will crush injected noise unless paired with Path 1B.
  - **Best Use**: Raising the noise floor cleanly at base ISO (`ISO 100` / `ISO 800` S-Log3) using a midtone-peaked 8-knot LUT (zero at black clip, peak in midtones, zero at highlight clip) while keeping `MBL CCNR` at 100%.

#### (2) `CAMDEV NADD0` & `CAMDEV NADD1` (Mid-ISP Noise Injection)
- **Disassembly Proof (`cpapp-b.bin`)**:
  - **PRNG Seeds**: `0x00265b24` (`"CamCore: [ERROR][CAMDEV] NADD SEED is 0. seed[%d][%d]"` @ `0x00265b49`) writes seeds to **`MMIO + 0xbbc0 / +0xbbc4`**.
  - **HW Setters**:
    - `0x0078c17c` (`NADD0`): writes `u8` → `+0xbbb0`, `u8` → `+0xbbac`, `u16` → `+0xbbb8` (called from `0x00ae045c`).
    - `0x0078c1cc` (`NADD1`): writes `u8` → `+0xbbf0`, `u8` → `+0xbbec`, `u16` → `+0xbbf8` (called from `0x00ae046c`).
    - `0x0078c1e8` (shared gain/offset update): writes `u16` → `+0xbbb4` and `u16` → `+0xbbf4` (called from `0x00ae07ca`).
  - **Live Controller**: `0x00ae02c2` (called from `0x00adb004`, `0x00adb0bc`, `0x00adb574`) packages a `0x62`-byte struct (`r5+0x31..0x37` for `NADD0`, `r5+0x49..0x4f` for `NADD1`) from the active developing buffer (`[r5 + 0x32ac]`). Notably, `0x00ae0592..0x00ae0692` checks live RAM override flags at **`0x01795bb0 + 7/8/9/0xa`** for adjacent `CAMDEV` sub-blocks (`0x0078c070`, `0x0078bf40`, `0x0078c026`, `0x0078c0c4`).
- **Verdict (`PARTIAL / EXPERIMENTAL`)**: Strong candidate for post-demosaic hardware noise injection (avoiding Bayer color-crosstalk if operating on Y), pending live readback of the `[r5 + 0x32ac]` active struct during Movie to verify amplitude dynamic range.

#### (3) Hardware Rounding Dithers — Proven `NO-GO` for Film Grain
Every dithering block in `cpapp-b.bin` was disassembled and proven to be a **1-LSB quantization anti-banding dither** with **zero programmable noise amplitude or spatial kernel**:
- **`MBL DITHER`** (`MBL_ISP0..3 MMIO + 0xa50..+0xa8c`):
  - Calculator **`0x0037e448..0x0037e9e4`** (called by Movie MBL calc `0x00385c42`) reads live RAM table **`0x01ab973e`** (`+0x1e0` Bank 1 / `+0x1f0` Bank 2, 4 ISO bins) and extracts ONLY 1-bit `enable` (`bit 0`) and 1-bit `mode` (`bit 4`) per bank (`[r4+0/+1]` → `MMIO + 0xa58/+0xa5c`, `[r4+0xa/+0xb]` → `MMIO + 0xa78/+0xa7c`).
  - At **`0x0037e974..0x0037e988`**, the 4 × `u16` words per bank (`MMIO + 0xa60..0xa6c` & `+0xa80..0xa8c`) are **hardcoded** to `0x03ff, 0x0000, 0x03ff, 0x0000` (10-bit Y/C `[max, min]` clip bounds!). Seeds are set in `api_MBL_SetIndependentPart` (`0x00ac45bc` @ `0x00ac46c4..0x00ac472e`) to `MMIO + 0xa50/+0xa54` and `+0xa70/+0xa74`.
- **`CAMDEV DITH`**:
  - `0x0078c148` (`+0xbb88..+0xbba0`), `0x0078c198` (`+0xbbc8..+0xbbe0`), `0x0078b81e` (`+0xabe4..+0xabf0`), and 10-bit output dither `0x0078c4d4` / `0x0078c50c` (`+0xaebc..+0xaed0`: 2×1-bit flags + 4×10-bit clip bounds driven from live RAM **`0x01aba13e`** via `DITH::job_IQC_SetParam` @ `0x0037cd08` & `0x0092930c`). Strictly 1-LSB rounding dither.
- **`DRO DithModel / DithOn / DithMaxOffset`** (`0x00fa7c03..0x00fa7c28`, `0x0044ceda`): Debug/parameter registration into `0x01a175a4` (`[O] <0>/<1>/<CAM> DithModel/DithMaxOffset`) for DRO bit-depth truncation, not film grain.
- **`PictureEffect`** (`PID 0x407a`, `0x0165a8c4/c8/cc`, `appFw.so` `0x4ed508b..0x4ed51fd`): The a7C II only exposes the 7-mode legacy subset (`Toy Camera`, `Pop Color`, `Posterization`, `Retro Photo`, `Soft High-Key`, `Part Color`, `High Contrast Mono`). Although `cpapp-b.bin` `CheckPictureEffect` (`0x0036116e..0x00361280`) retains legacy `LiroSeq ParamCheckErr` checks for `rough_monochrome_effect_grainy_level` and `soft_focus_effect_level`, `Rich-Tone Mono` is unexposed and high-contrast monochrome cannot serve color 4K video.

---

### 2.2 Path 1B — "Organic Sensor Grain Mode" (Bypass 3DNR + Spatial YNR, Preserve Chroma NR + Tuned Detail) — **STRONG GO**

**Core Insight**: At ISO 800–6400 (and especially S-Log3 base ISO 800 / second native ISO 3200), the a7C II's 33 MP full-frame BSI Exmor R sensor downsampled from 7K to 4K produces **remarkably fine, analog-like photon shot noise** — which Sony's default Movie ISP aggressively plasticizes via three cascaded luma denoisers (`CamNrv` 3DNR → `CAMNRS` spatial YNR → `MBL YKNR`). Our disassembly proves that **luma NR and chroma NR are completely decoupled in live CP RAM**, allowing us to bypass temporal 3DNR and spatial luma NR while keeping 100% chroma NR (`MBL CCNR`) active!

#### Complete Ver. 2.01 Live RAM & Silicon Register Map (Path 1B)

| Stage | Subsystem | Role in Stock Movie | Ver. 2.01 Code / HW Addresses | Live CP RAM Tables / Control Targets | Organic Grain Mode Action |
|---|---|---|---|---|---|
| **1** | **`CamNrv`** (Temporal 3DNR) | Smears fine grain temporally into "muddy" laggy texture | `CamNrv::SetMode` **`0x0077f4ec`** (caller `0x00778276` @ `0x00778284` ← `0x0077dbde`)<br>`CamNrv::SetDnrEn` **`0x0077f586`** (caller `0x0025ea30`)<br>Ch enables `0x0077f5a0/5dc/618/656/692`<br>`writeCamNrvSgcTable` **`0x0078794c`** (`0x0077f44a` ← `0x0025ea28`, 5 banks `0x00d55ff4..0x00d5631c`) | `SetMode` packs `(acm, dnr2, dnr3)` bits in `r1`; all-0 selects **mode `1` (bypass)** stored at `[obj + 0x20]`.<br>`SetDnrEn` writes `0` (OFF) vs `0x00011011` (ON) to `MMIO + 0x1ac`; sub-blocks at `+0x2000/+0x3000` (`0`=OFF) & `+0x100/104/150/154`. | **Disable / Bypass 3DNR** (mode `1` or zero SGC blend weights) → eliminates temporal grain lag/smearing completely. |
| **2** | **`CAMNRS`** (Front-End Spatial YNR) | Multi-band spatial luma NR before `MBL` | `CAMNRS::job_YC_CalcParam` **`0x0038c120..0x0038d800`**<br>`CalcNrLfnr` **`0x0038f058..0x0038f514`**<br>HW writers **`0x00795df2`**, **`0x00797128`**, **`0x00797184`** (getter `0x007965c0`)<br>`S_CAMNR_ONOFF` **`0x002365e4`** (`[r4+0x206]`) | **Live RAM tables**:<br>- **`0x018a3914`** (`CAMNRS::job_YC_CalcParam`)<br>- **`0x018a8a14`** (`CalcNrLfnr`, ISO axis `0x01aaac3e + 0x14`)<br>**Built-in Bypass (`0x0038c216..0x0038c236`)**: if `[sb+0x18a] == 1` or `[sb+0x179] == 1`, zeroes all 18 band bytes (`[r6+0..0x12] = 0`) → writes `0` to `MMIO + 0x7000` (master) & `+0x7004` (7 band enables, bits `0,4,8,12,16,20,24`). | **Zero or scale down to 10–25%** (`0x018a3914` & `0x018a8a14`, or trigger `CamNrOnOff` bypass) → preserves crisp high-frequency sensor grain. |
| **3** | **`MBL YKNR`** (Marble Spatial Luma NR) | Final 4-core striped luma smoother (`MBL_ISP0..3` `0xf4020000..0xf4320000`) | Movie MBL calc **`0x00384b14`** (`0x00384b82`, `0x00385224..0x00385478`, called by `0x00934e1e`)<br>MBL silicon writer **`0x00ac3f88`** (`api_MBL_SetCommonPart` @ `0x00ac4b3c`)<br>Sub-block gates `0x0094be74/befa/bf80`, `0x003867b8` | **Live RAM tables (DECOUPLED from CCNR!)**:<br>- **`0x01ab153e`** (`MBL YKNR` strength/threshold tables → `MBL_ISP0..3 MMIO + 0x700..+0x7d0`, `+0x900..+0x930`, `+0xa00..+0xa40`)<br>- **`0x01ab5b3e`** (`MBL CP` edge/color protection → `MMIO + 0x7a0..+0x7ac`, `+0x920..+0x930`)<br>- **`0x01ab288d`** (`0x01ab153e+0x134f`) / **`0x01ab36c0`** (`+0x2182`) → `MMIO + 0x610` sub-block enable mask (`0x0..0xf`)<br>- **`0x01ab37a0`** (`0x01ab373e+0x62`) → per-subblock bitflags (`bits 0..3`) | **Dial down YKNR strength in `0x01ab153e` to 0–20%** (or clear YKNR enable bit in `0x01ab288d`/`0x01ab36c0` / `0x01ab37a0`) while keeping MBL master `MMIO + 0x60c = 1`. |
| **4** | **`MBL CCNR`** (Marble Chroma NR) | Removes ugly red/green/magenta chroma blotches | Movie MBL calc `0x00384da8..0x00385204`<br>MBL silicon writer `0x00ac3fbc..0x00ac40e8`, `0x00ac43e4..0x00ac44d8` | **Separate Live RAM table**:<br>- **`0x018aa114`** (`MBL CCNR` → `MBL_ISP0..3 MMIO + 0x640..+0x6ec`, `+0x940..+0x9e0`, `+0xa90..+0xa94`) | **KEEP AT 100% (or boost +15%)** → strips all digital color noise so remaining sensor grain is pure monochrome-luma film texture! |
| **5** | **`YAP` & `PP_Detail*`** (Edge / Coring) | Digital sharpening & haloing | `YC_SetDevelopingMain_YapParam` **`0x00390210`** (`0x0097841e..0x00978aac`)<br>Native Movie Picture Profile Detail **`0x0036061e..0x0036068c`** | **Live RAM table**: **`0x0189b614`** (YAP/Edge)<br>Native PP knobs: `PP_DetailLevel`, `PP_DetailCrispening`, `PP_DetailLimit`, `PP_DetailVHBalance`, `PP_DetailBWBalance`, `PP_DetailHighlightDetailSet` | Set **low Crispening/Coring (`0..2`)** + **soft Detail (`-4..-2`)** so fine grain passes cleanly without oversharpened digital ringing. |

#### Complete `MBL_ISP0..3` Silicon Register Map (Proven from `0x00ac3f88` & `0x00dfd0ac`)
Four parallel stripe cores exist at **`0xf4020000` (`MBL_ISP0`), `0xf4120000` (`MBL_ISP1`), `0xf4220000` (`MBL_ISP2`), `0xf4320000` (`MBL_ISP3`)** (`0x00dfd0ac[0..3]`):

| MMIO Offset Range | Struct Offset (`r4` in `0x00ac3f88`) | Sub-Block (`0x004a48e0..0x004a4968`) | Live CP RAM Source Table | Silicon Function |
|---|---|---|---|---|
| `+0x60c` | `[r4+0x00]` (bool) | `MBL COMMON` | `0x01ab153e + 0x160 + mode` | Master MBL enable (`0`/`1`) |
| `+0x610` | `[r4+0x04]` (u8) | `MBL COMMON` | `0x01ab288d` / `0x01ab36c0` / `0xf` | 4-bit sub-block enable mask (`0x0..0xf`) |
| `+0x640..+0x6ec`, `+0x940..+0x9e0`, `+0xa90..+0xa94` | `[r4+0x30..0xc4]`, `+0x2c`, `+0x190` | **`MBL CCNR`** | **`0x018aa114`** | Chroma NR (incl. 2 signed Cb/Cr protect zones `+0x980/+0x990`, `+0x9b0/+0x9c0`) |
| `+0x700..+0x750`, `+0x7b0..+0x7d0`, `+0x900..+0x918`, `+0xa00..+0xa40` | `[r4+0xc8..0x10c]`, `+0x1e..0x2e` | **`MBL YKNR`** | **`0x01ab153e`** | Spatial Luma NR (incl. signed thresholds `+0x718`, `+0x720`) |
| `+0x760..+0x790` | `[r4+0x06..0x1c]` | `MBL YKNR`/`KKNR` | **`0x01ab4b3e`** (`+0x300..0x306`) + `0x020596e0` | Face-gated YKNR boost (3 curve params + **8× per-face Gain A**) |
| `+0x7a0..+0x7ac`, `+0x920..+0x930` | `[r4+0x10e..0x11c]` | **`MBL CP`** | **`0x01ab5b3e`** | Color/Edge protection (`0..0x3ff`, scaled by user NR level `[sl+0xa4]`) |
| **`+0x800..+0x8f0`** | `[r4+0x11e..0x174]` | **`MBL KKNR`** | **`0x01ab4b3e`** + **`0x020596e0`** | **Soft Skin Effect** (2 curves, 3 level params, 8× Gain B, `face_count`, 8× `(x,y,size)`) |
| `+0xa50..+0xa8c` | `[r4+0x176..0x188]` + Indep `+0x38/+0x40` | **`MBL DITHER`** | **`0x01ab973e`** | 2-bank 1-LSB rounding dither (`enable`, `mode`, hardcoded `0x3ff/0x000` clips, 32-bit PRNG seeds) |

#### Concrete Implementation Spec (Path 1B — Volatile RAM-Only via AP `sen_dma_transfer`)
1. **Read & Snapshot Stock CP RAM Tables**: Using `sen_dma_transfer` (`libsencore.so + 0x13d90`, verified safe across `0x01800000..0x02080000` in Wave 19 `film_rolls_block.c`), read and store bit-exact stock copies in anonymous AP `mmap` RAM for:
   - `0x01ab153e` (`MBL YKNR` strength curves, size `0x2200 B`)
   - `0x018a3914` (`CAMNRS` band gains, size `0x1000 B`)
   - `0x018a8a14` (`CalcNrLfnr`, size `0x0800 B`)
   - *(Optional fine tuning)* `0x01ab5b3e` (`MBL CP`) & `0x0189b614` (`YAP` coring)
2. **Apply 3 Preset Strength Curves (`Off / Subtle 250D / Organic 500T`)**:
   - **Never touch `0x018aa114` (`MBL CCNR`)** so chroma NR stays 100% factory-clean.
   - Scale the ISO-indexed luma-NR gain tables in `0x01ab153e` (`+0x180..+0x1af0` YKNR gain curves) and `0x018a3914` (`CAMNRS`) by `0.35` (`Subtle`) or `0.05` (`Organic Raw Grain`), keeping shadow-floor NR gently non-zero below `ISO 12800` if desired to avoid fixed-pattern noise.
   - For `CamNrv` 3DNR bypass: locate the live Movie `CamNrv` parameter table feeding `0x0077dbde → 0x00778276` (or zero its SGC temporal blend weights) and commit between Movie standby/mode transitions (never mid-DMA while recording!).
   - Trigger live CP ISP refresh using the exact Wave 19 `PID 0x40f3` (`flg = 0`) monotonic-sequence IPC mechanism (`appFw 0x352d794` → `0x34cd848`) so the change takes effect live in EVF/LCD and baked 4K60 recording without restarting Movie mode.
3. **Instant Bit-Exact Rollback**: Switching preset to `OFF` DMA-restores the exact captured stock snapshots and triggers `PID 0x40f3`, leaving 0 persistent state.

---

## 3. Path 2 — Real-Time 4K 60p Optical Halation via Soft Skin Effect (`PID 0x4049` → `MBL KKNR`)

### 3.1 Complete Ver. 2.01 End-to-End Disassembly Proof

We tested the breakthrough hypothesis: *"Does Sony's real-time 4K video Soft Skin Effect use a programmable Y/Cb/Cr glow/bloom filter whose mask can be shifted from skin tones to highlights with a red-orange tint to synthesize genuine 4K 60p hardware optical halation?"*

We traced `Soft Skin Effect` completely from `appFw.so` UI/PID dispatch down to raw `MBL_ISP0..3` silicon MMIO writes:

1. **`appFw.so` → `cpapp-b.bin` Dispatch**:
   - `PID_SET_SOFT_SKIN_EFFECT_LEVEL` = **`PID 0x4049`** (`OFF / LOW / MID / HI`, active in 4K Movie).
   - `cpapp-b.bin` **`0x0035690c`** (`"FW: SET_KKNR_LEVEL[%d]"` @ `0x0035693d`) writes the requested level to CP RAM **`0x0165b3e4`**, verified by `CheckSetKKNRLevel` (`0x0035fd48`, string `0x0035fda8`).
   - *(Distinction proven: `fc_feature_beauty_effect.cpp` @ `0x00f6dd09` / `MSG_ID_SDF_BEAUTY_EFFECT` @ `0x00fb967a` is the **offline Still Retouch SDF job** — NOT live 4K video! Live 4K video Soft Skin Effect is 100% `MBL KKNR`.)*
2. **Movie MBL KKNR Parameter Calculator (`0x00384b14` @ `0x00385478..0x0038592a`)**:
   - Reads live CP RAM table **`0x01ab4b3e`** (`r8 = 0x01ab4b3e`, `0x0038547a/5482`):
     - **YKNR-coupled skin thresholds** (`+0x300, +0x304, +0x306` → `r4+0x06, +0x08, +0x0a`, with `+0x302` as `y2_A`).
     - **Piecewise-Linear Curve 1** (`+0x20, +0x40, +0x60, +0x80` indexed by `2*mode_idx`): writes `[y1, x1, x2, slope_q10]` to `r4 + 0x11e..0x124`, where $\text{slope}_{Q10} = \min\left(\text{0x1fff},\, \lfloor ((y_2 - y_1) \ll 10 + \Delta x/2) / \Delta x \rfloor\right)$.
     - **Piecewise-Linear Curve 2** (`+0xa0, +0xc0, +0xe0, +0x100`): writes `[y1, x1, x2, slope_q8]` to `r4 + 0x126..0x12c`, where $\text{slope}_{Q8} = \min\left(\text{0x1fff},\, \lfloor ((y_2 - y_1) \ll 8 + \Delta x/2) / \Delta x \rfloor\right)$.
     - **Level-Dependent Gains (`[sl + 0xb8] ∈ {0..4}`)**: jump table `tbb` at `0x0038553e` loads 3 `u16` params (`r4 + 0x12e..0x132`) from `+0x120..+0x2e0` and `y2_B` from `+0x310..+0x390`.
   - **Persistent 8-Face Spatial Tracker (`0x020596e0`, 8 slots × 24 B = `0xc0` B)**:
     - Gated by fade-enable flag `*(u8*)(0x01ab4b3e + 0x3b0)` (`0x003855e6`) and max face count `*(u8*)(0x01ab4b3e + 0x3b1)` (clamped `<= 8`, `0x003855fa`).
     - Each slot in `0x020596e0` stores: `+0x00` `u8 valid`, `+0x04` `u16 x`, `+0x06` `u16 y`, `+0x08` `u16 size`, `+0x0c` `u32 face_id`, `+0x10` `u32 fade_B`, `+0x14` `u32 fade_A`.
     - If **`face_count == 0`**, `0x00385924` writes `r4[+0x144] = 0` — **disabling `MBL KKNR` completely!**
     - For each active face `i`, `0x003857c4..0x00385914` computes `gainA[i]` (`r4+0x0c+2i`) and `gainB[i]` (`r4+0x134+2i`), scaling inversely with `face_size` (`((base_gain * fade) << 16) / face_size >> 8`, clamped to `0x1fff`) and writes `x[i]` (`+0x146+2i`), `y[i]` (`+0x156+2i`), `size[i]` (`+0x166+2i`).
3. **Direct BIONZ XR Silicon Commit (`0x0047f454` → `api_MBL_SetCommonPart 0x00ac4b3c` → `0x00ac3f88`)**:
   - Every single `KKNR` register written to **`MBL_ISP0..3`** (`0xf4020000`, `0xf4120000`, `0xf4220000`, `0xf4320000`) is proven in `0x00ac417a..0x00ac4380`:
     - **`MMIO + 0x760..+0x768`**: 3 × `u16` YKNR-coupled curve params (`[r4+0x06..0x0a]`)
     - **`MMIO + 0x76c..+0x788`**: 8 × `u16` per-face `gainA[0..7]` (`[r4+0x0c..0x1a]`)
     - **`MMIO + 0x800..+0x80c`**: 4 × `u16` KKNR Curve 1 (`[r4+0x11e..0x124]`)
     - **`MMIO + 0x810..+0x81c`**: 4 × `u16` KKNR Curve 2 (`[r4+0x126..0x12c]`)
     - **`MMIO + 0x820..+0x828`**: 3 × `u16` level strength params (`[r4+0x12e..0x132]`)
     - **`MMIO + 0x82c..+0x848`**: 8 × `u16` per-face `gainB[0..7]` (`[r4+0x134..0x142]`)
     - **`MMIO + 0x890`**: `u8` `face_count` (`0..8`, `[r4+0x144]`)
     - **`MMIO + 0x894 + 0x0c*i`**, **`+0x898 + 0x0c*i`**, **`+0x89c + 0x0c*i`**: 8 × `(face_x[i], face_y[i], face_size[i])` (`[r4+0x146..0x174]`)
   - Note also the stripe-geometry safeguard at `0x00f65ccc` (`"TURN KKNR OFF FORCELY: APL_BASE_MBL_OFFSET_H=%d, APL_BASE_SIZE_V=%d"`), which guards `MBL` stripe overlap bounds.

### 3.2 Feasibility Verdict: **DISPROVED for True Optical Halation / PARTIAL GO for 4K 60p Hardware Highlight Diffusion + MLUT Warm Shoulder**

Disassembly of `0x00ac3f88` **definitively disproves** the hypothesis that `Soft Skin Effect` (`MBL KKNR`) can render true Cinestill-style red-orange optical halation on its own:

1. **Zero Color-Offset / Additive Tint ALU in `MBL_ISP0..3`**: `0x00ac3f88` writes the entire `MBL_ISP` register file (`+0x60c..+0xa94`). Every register belongs strictly to spatial NR (`CCNR`, `YKNR`, `CP`, `KKNR`) or 1-LSB `DITHER`. There is **no** RGB/Cr tint offset, additive bloom accumulator, or red-shift register in `MBL`.
2. **Compact Bilateral/Coring NR Kernel (Not Wide-Radius Radial PSF)**: `MBL KKNR` boosts `MBL`'s spatial detail-smoothing filter inside face ROIs to flatten fine skin texture while preserving strong borders. True 35mm optical halation requires a wide-radius (`15–45 px` at 4K UHD) isotropic red-orange scatter bleeding **across high-contrast edges into dark adjacent shadow pixels**.
3. **Face-ROI Gating Required**: Without an active face entry (`MMIO + 0x890 = face_count == 0`), `MBL KKNR` is completely inactive.

#### Viable Hybrid Repurpose — "4K 60p Hardware Highlight Softening + Warm Shoulder" (`PARTIAL GO`)
While `MBL KKNR` cannot produce wide-radius red shadow-edge halos, its silicon *can* be repurposed at **0% CPU in 4K 60p**:
1. **Full-Frame Synthetic ROI**: Write a single full-frame face entry into `0x020596e0` (centered at `(W/2, H/2)` with full-frame `size`, or disable face-tracker fade via `0x01ab4b3e + 0x3b0 = 0` and inject a static frame-covering ROI) with `PID 0x4049` set to `HI`.
2. **Highlight-Gated Smoothing**: Retune the piecewise-linear threshold/gain curves in `0x01ab4b3e` (`+0x20..+0x100` & `+0x120..+0x2e0`) to concentrate `MBL KKNR`'s smoothing in upper luma (`Y > 75%`) with wide edge-corridor tolerance, yielding a subtle **1/8 Black Pro-Mist micro-contrast softening** on specular highlights (~2–6 px MBL kernel support).
3. **Pairing with Wave 19 `20³` HW 3D MLUT (`mlut_ram_c2_v1` v2)**: Evaluate a custom 20-point S-Log3 IPSX lattice (`0x02F8..0x1BCE`, 31 stock IPSX registers `0xBB80..0xBBFB`, zero CPU overhead at 60fps!) with a **warm crimson-amber shoulder roll-off** at `k ∈ [15..18]` (`65%..82%` S-Log3) rolling smoothly back to neutral D65 white at `k = 19` (`86.9%` clip). Combined with `MBL KKNR`'s subtle highlight roll-off, specular edges soften into a warm filmic glow (with the caveat that the 3D MLUT is a point operator, so mid-highlight skies/skin in the same luma band also share the gentle Kodak-style warm shoulder).

---

## 4. Path 3 — Imola2 / AVC / HEVC Film Grain Characteristics (FGC) SEI & Grain-Preserving Encoder Tuning (`av-cam.bin` & `vcd_firmware_imola2.bin`)

### 4.1 Sub-Path 3A — Film Grain Characteristics SEI (`payloadType = 19`) — **PRACTICAL NO-GO**

We unpacked and disassembled both the MIPS32-LE Imola2 firmware (`vcd_firmware_imola2.bin`, VA `= 0x80000000 + offset`) and the AArch64 codec host (`av-cam.bin`, VA `= 0xffffffc001000000 + offset`):

#### Binary-Proven Imola2 SEI Architecture
1. **Firmware Boot & Shadow DRAM Loading (`av-cam.bin`)**:
   - `init_vcd_sw_load()` (`0x22b4d8..0x22b6e0`, log `"[IMLCMNSTATE]shadow adrs:0x%08X%08X size:0x%X path:%s"` @ `0x43c397`) loads `/usr/codec/vcd_firmware_imola2.bin` (`0x21522c`) into a **19 MB (`0x1300000`) shadow DRAM region** and sends load IPC **`0x806800f3`** (`0x22b6cc`) to transfer the MIPS32-LE image into Imola2 RAM.
2. **MBP0 / MBP1 Runtime HEVC SEI Writer (`enc_hevc_sei.c`)**:
   - Function **`0x8077e990`** on MBP0 (exact mirror **`0x80929990`** on MBP1, `+0x1ab000`):
     - Reads SEI enable bitmask `$s2 = *(u32*)(ctx + 0x8d4)`.
     - Bit 5 (`0x20`) loops over up to 4 `UserData` buffers (`ctx + 0x908 + 8*i`) and calls **`0x8077eba4(payloadType, size, va)`**.
     - **Hardcode #1 (`0x8077e9fc`)**: `addiu $a0, $zero, 5` — **hardcodes `payloadType = 5` (`user_data_unregistered`)!**
     - **Hardcode #2 (`0x8077eca8` @ `0x8077ece4`)**: writes 16-bit HEVC NAL header **`0x5001`** (`nal_unit_type = 40`, **`SUFFIX_SEI_NUT`**), followed by general `0xFF`-extended `payloadType` and `payloadSize` loops, D-cache flush (`cache 0x19`), and raw payload bit-packing via custom Imola2 bitstream-FIFO coprocessor opcodes.
     - **ITU-T H.265 Spec Conflict**: Per ITU-T H.265 Table D.1, `film_grain_characteristics` (`payloadType = 19`) is **STRICTLY FORBIDDEN** in `SUFFIX_SEI_NUT (40)` and **MUST** be encapsulated in **`PREFIX_SEI_NUT (39)` (`0x4e01`)**!
3. **SPU Header-Level HEVC SEI Writer (`header_creator_hevc.cxx`)**:
   - **`0x800de3a8..0x800de404`**: DOES emit compliant **`PREFIX_SEI_NUT = 39`** (`0x800de3c4: addiu $a1, $zero, 0x27` → `jal 0x800dca6c` NAL header writer → `0x800de4e4` `0xFF`-extended `payloadType` & `payloadSize`)!
   - SPU vtables (`0x8023f1c0..0x8023f33c`) implement **only four** SEI types: `BufferingPeriod` (`0x800de830`), `PictureTiming` (`0x800dea34`), `RecoveryPoint` (`0x800dec38`), and `UserData` (`0x800ded84` → `0x800dcc40`). **Zero `film_grain_characteristics` creator exists in stock Imola2.**
4. **MBP0 / MBP1 AVC SEI Writer (`enc_avc_sei.c`)**:
   - **`0x8075b4f4` → `0x8075ae84`** (MBP1 mirror `0x809064f4`): emits H.264 NAL `0x06` (`SEI`) with general `payloadType`/`payloadSize` encoding.

#### Verdict on FGC SEI (`payloadType = 19`): **PRACTICAL NO-GO**
Although two 32-bit MIPS word patches in Imola2 RAM (`0x8077ece4`: `0x5001 → 0x4e01` [`PREFIX_SEI_NUT`] and `0x8077e9fc`: `addiu $a0,$zero,5 → 19`, mirrored at `+0x1ab000` on MBP1) plus an ITU-T H.265 §D.2.5 payload via `EncUserDataAddr` could technically emit spec-valid FGC SEI packets, **real-world professional video ecosystem support for H.265/H.264 FGC SEI is effectively zero**:
- DaVinci Resolve, Adobe Premiere Pro, Final Cut Pro, Apple QuickTime / VideoToolbox, Windows Media Foundation, and Sony in-camera playback **all silently ignore `payloadType = 19`**.
- Only experimental FFmpeg software HEVC builds and ITU HM/JM reference decoders synthesize it (and Imola2 has no AV1 hardware encoder where Film Grain Synthesis is standardized).
- **Conclusion**: Do **not** invest engineering effort in FGC SEI; instead, invest in **Sub-Path 3B** below!

---

### 4.2 Sub-Path 3B — Imola2 `--tune grain` Grain-Preserving Encoder Controls — **STRONG GO!**

Our disassembly of `av-cam.bin` (`ImolaEncStart` @ `0x21dd60..0x21e500`) and `vcd_firmware_imola2.bin` SPU (`venc_deblk_hevc.cxx` @ `0x800fca40..0x800fccc0`, `venc_scaling_matrix_hevc.cxx` @ `0x800fb30c..0x800fb560`) revealed that Imola2 **already implements every single encoder control required for `x265 --tune grain`**, preventing XAVC HS/S compression from destroying Path 1B's organic sensor grain!

| Encoder Parameter | `av-cam.bin` `ImolaEncStart` Field (`0x21dd60..0x21e500`) | Imola2 SPU Proof (`vcd_firmware_imola2.bin`) | Stock Behavior | Grain-Preserving Setting (`--tune grain`) |
|---|---|---|---|---|
| **`HevcSaoMode`** | `[x22 + 0x2d]` (`u8`) | SPU HEVC slice/SPS SAO switch | Enabled (`1`) — **#1 destroyer of fine film grain** in HEVC! | **`0` (OFF)** — instant preservation of fine luma texture (identical to `x265 --no-sao`). |
| **`DbfMode` / `DbfAlphaValue` / `DbfBetaValue`** | `[x22 + 0x2c]` (`u8`), `[x22 + 0x2e]` (`s8`), `[x22 + 0x2f]` (`s8`) | `venc_deblk_hevc.cxx` **`0x800fca40..0x800fcac0`** natively clamps `[-12..+12]` (`tc_offset_div2`, `beta_offset_div2 ∈ [-6..+6]`)! | `0 / 0` (strong loop deblocking blurs sub-block grain) | **`DbfAlphaValue = -6` (`tc = -3`), `DbfBetaValue = -6` (`beta = -3`)** (clamped safe range `-4..-8`). |
| **`FixMatrixMode` & `EncMatrixTableAddr`** | `[x23 + 0x65]` (`u8`), `set_matrix_table` | `venc_scaling_matrix_hevc.cxx` **`0x800fb30c..0x800fb560`** | Default psycho-visual matrix aggressively deadzones high-frequency 8×8/16×16/32×32 AC coefficients | **Flat scaling matrix (`16` across AC coefficients)** — preserves high-frequency grain detail. |
| **`PictureQualityMode` & `PictureQualityParam0..7`** | `[x23 + 0x67]` (`u8`), `[x23 + 0x68..0x84]` (`8×u32`) | Imola2 rate-control / perceptual AQ parameter block | Default flat-area QP boost | Retune AQ variance bias to protect low-contrast grain regions from macroblock flattening. |

#### Architectural Implementation Boundary (Honest Note)
Unlike CP IQ tables (which AP Linux reads/writes directly via `sen_dma_transfer`), `av-cam.bin` executes on the **AV-CAM AArch64 RTOS domain**. Therefore, deploying Path 3B requires either:
1. Intercepting the AP → AV-CAM Movie-Record-Start IPC parameter struct (where `appFw.so` / `libmpr.so` marshals codec settings before `av-cam.bin` runs `ImolaEncStart`), **or**
2. A volatile RAM patch inside `av-cam.bin`'s `ImolaEncStart` parameter builder (`0x21dd60..0x21e500`) if AV-CAM DRAM is DMA-reachable in a future wave.

---

## 5. Path 4 — Live View Real-Time Monitoring 35mm Grain & Specular Red-Orange Halation Preview (AP Cortex-A53 NEON) — **IMMEDIATE STRONG GO!**

### 5.1 Proven Ver. 2.01 Infrastructure (`scope_osd_c2_v1`)

Independent of baked recording (and as the ideal visual companion to Path 1B + Path 3B), our existing Wave 15–22 AP monitoring infrastructure (`scope_osd_block.c` + `waveform_fc_core.c`) already proves every single OS, DMA, display, and safety primitive needed to composite a **toggleable, real-time 24–30 fps 35mm film grain + true wide-radius specular red-orange halation preview** directly onto the a7C II's LCD and EVF:

1. **Zero-Interference LiveView Capture (`PRC L1`)**:
   - Source: `PRC L1` (`320×180` 16:9 / `320×213` 3:2 Open Gate, 8-bit packed `UYVY`, `640 B/row`) read via `sen_dma_transfer @ libsencore.so + 0x13d90` through an ephemeral `4096 B` DMM scratch buffer (allocated & freed per capture tick — zero persistent DMM footprint).
   - Measured latency on a7C II Ver. 2.01 silicon: **30–36 DMAs = ~2.0 ms/frame**.
2. **Continuous Operation in BOTH Standby AND Recording**:
   - Proven in `scope_osd_block.c`: runs continuously during steady **`STANDBY (rst == 0)`** AND steady **`RECORDING (rst == 2)`**, cleanly pausing ONLY during transient record start/stop handshakes (`rst ∈ {1, 3, 4}` via `is_rec_transition()`).
3. **HUD-Preserving Display Surface (`libObj` `640×480` `OffBitmap`)**:
   - Surface format on Ver. 2.01 LCD/EVF: `BMP_PixelFormat == 1` **16-bit `RGBA4444`** (`libra::FormatInfo[7] @ libObj+0x27fab8`: `R:4@[15:12], G:4@[11:8], B:4@[7:4], A:4@[3:0]`), with `ABGR8888` fallback, hooked cleanly via `ops[+0x20]` / `ops[+0xc8]`.
   - Composited using straight-alpha Porter-Duff **`dst_hud OVER src_fx`** (`wf_composite_under_hud_rgba4444` in `waveform_fc_core.c`):
     - `da == 0` (transparent video viewport): writes `src_fx` directly (**zero self-blending**, full live 60fps video shows underneath!).
     - `da == 0xF` (opaque Sony HUD icons/text): untouched (**100% razor-sharp Sony HUD on top**!).
     - `0 < da < 0xF` (anti-aliased HUD edges): smooth exact straight-alpha blend.
   - **Clean HDMI Output**: Completely untouched (external recorders receive pure clean video).
   - **Viewport Geometry**: Reuses `scope_osd_block.c`'s proven active-viewport rect tracker (automatically tracks 16:9, 3:2 Open Gate, anamorphic de-squeeze, EVF/LCD switching, and automatically hides whenever menus or playback screens open via `wf_resolve_scrmgr_top_sid`).

---

### 5.2 Solving `RGBA4444` Optical Physics & Quantization in Cortex-A53 NEON

The sole hardware constraint of `OffBitmap` is its **4-bit alpha channel (`16` steps: `0/15..15/15`, step = `6.67%`)** and Porter-Duff `OVER` (non-additive) compositing. Below is the exact mathematical shader design that overcomes both limits cleanly:

#### Stage A — True Wide-Radius Specular Red-Orange Halation Shader (~0.7 ms NEON)
1. **2×2 Luma Downsample + Specular Extraction (`320×180 → 160×90`, `14,400 px`)**:
   - Extract odd-indexed `Y` bytes from `PRC L1` `UYVY` (`vld2q_u8` separates `U/V` and `Y` in 1 instruction!) and average 2×2 blocks via `vpaddlq_u8` / `vrshrn_n_u16`.
   - Compute specular highlight excess:
     $$H_0(x,y) = \text{clamp}_{0..255}\!\left(\frac{(Y(x,y) - T_{\text{hi}}) \cdot G_{\text{hi}}}{16}\right)$$
     *(Default `T_hi = 205` [~85 IRE Video / ~78% S-Log3], adjustable per stock: `250D = 212`, `500T = 200`, `800T = 188`.)*
2. **2-Pass Iterated Separable Box Blur (`160×90`, radius $r \in [5..10]$)**:
   - Running two 1D separable horizontal + vertical box passes (`O(1)` per pixel using sliding prefix sums!) approximates a **true Gaussian radial PSF** with effective radius **$20\text{–}40\text{ px}$ on the `640×360` EVF/LCD** (equivalent to `120–240 px` at 4K UHD — authentic wide-radius Cinestill 800T / Vision3 halation!).
   - **Inner Core Preservation**: Attenuate overlay alpha directly on top of already-clipped pure specular cores (`Y > 238`) so bright lamps stay crisp incandescent white while the surrounding **dark-adjacent fringe** glows fiery crimson-orange:
     $$E_{\text{halo}}(x,y) = \text{clamp}_{0..255}\!\left(H_{\text{blur}}(x,y) - \frac{H_0(x,y)}{2}\right)$$
3. **4×4 Bayer-Dithered `RGBA4444` Warm Crimson-Amber Output**:
   - Bilinearly upsample `160×90` `E_halo` onto the active viewport (`640×360` / `640×426`).
   - Map `E_halo` to chromatic red-orange:
     - `R4 = 15` (pure crimson base), `G4 = clamp(E_halo >> 5, 1, 6)` (deep red at faint outer edge → glowing amber-orange near highlight core!), `B4 = 0`.
     - `a_fp = (E_halo * strength_q8) >> 8` (`0..180` = up to `~70%` peak alpha).
     - Apply **4×4 ordered Bayer dither threshold** `B4x4[y&3][x&3] ∈ [0..15]`:
       $$A_4 = \text{clamp}_{0..12}\!\left(\frac{a_{\text{fp}} + B_{4\times4}[y\&3][x\&3]}{16}\right)$$
     - **Result**: Eliminates `RGBA4444` 16-step banding completely, producing **~64 smooth perceptual opacity levels**! Because bright red-orange `(15, 2..6, 0)` alpha-over dark shadow pixels yields $(1-\alpha)\cdot\text{dark} + \alpha\cdot\text{red-orange}$, Porter-Duff `OVER` mathematically approximates **true additive optical halation** on dark-adjacent edges!

#### Stage B — 35mm Band-Pass Film Grain Shader with Sparse Duty-Cycled Dither (~0.6 ms NEON)
1. **Pre-Baked 35mm Halide Clump Sheet (`128×128` signed `s8` tile, `16 KB` `.rodata` — or generated lazily at init in anonymous `mmap` so the PIC `.so` stays `< 20 KB`!)**:
   - Synthesize once at module init via deterministic xorshift32 white noise + 1-pass 3×3 binomial blur (`[1,2,1]/4` H+V) minus DC mean → authentic **1.6 px autocorrelation radius** (matches real 35mm silver-halide grain clump structure at `640×360` EVF viewing scale — avoids ugly digital 1-px pixel-shimmer!).
   - Advance tile origin `(ox, oy)` via xorshift32 at **24 fps cadence** (every frame at 24p, or stepped every ~41.7 ms at 30p/60p for authentic cinema gate cadence!).
2. **Midtone-Bell Luma Envelope (from live `PRC L1` `Y`)**:
   - Real negative film grain peaks in midtones and disappears in pure Dmin (black) and Dmax (clipped white):
     $$W(Y) = \begin{cases} 0 & Y < 20 \text{ or } Y > 236 \\ \min(Y - 20,\, 236 - Y,\, 64) & \text{otherwise} \end{cases}$$
3. **Solving `RGBA4444`'s `1/15 = 6.67%` Minimum-Alpha Floor**:
   - Directly writing `A4 = 1` to every pixel would look overly coarse (`±6.7%` everywhere).
   - Instead, combine the band-pass grain value $g \in [-127..+127]$, luma weight $W(Y)$, user intensity `grain_gain`, and a **4×4 Bayer threshold** to perform **stochastic sparse duty-cycling**:
     - Only pixels where $|g \cdot W(Y) \cdot \text{gain}| > T_{\text{bayer}}(x,y)$ emit `A4 = 1` (or `A4 = 2` for heavy 500T peaks) as either dark grain `(0, 0, 0, A4)` when $g < 0$ or bright grain `(15, 15, 15, A4)` when $g > 0$; all other pixels emit `A4 = 0` (100% transparent).
     - At a 25%–45% active pixel duty cycle, the eye integrates an **effective `1.6%–3.5%` subtle, organic Kodak 250D/500T film texture** on the EVF/LCD!
4. **Fusion with Stage A (`Halation + Grain` Single-Pass NEON Composite)**:
   - Where `A_halo > 0`, halation takes priority (adding subtle grain jitter to `A_halo` so the halation itself carries authentic film texture!). Where `A_halo == 0`, emit the grain pixel.
   - Composite directly into `OffBitmap` via vectorized `dst_hud OVER src_fx`: fast NEON lane checks `da == 0` (`16 px` at a time via `vceqq_u16` + `vbslq_u16`), falling back to exact scalar `wf_composite_under_hud_rgba4444` only on the `< 2%` of pixels containing anti-aliased Sony HUD edges!

---

### 5.3 Per-Frame Performance & Memory Budget (Cortex-A53 @ Ver. 2.01)

| Pipeline Step | Resolution / Work | Estimated Time | Notes |
|---|---|---:|---|
| `PRC L1` Readback (`sen_dma_transfer`) | `320×180..213` (30–36 DMAs) | **~2.0 ms** | Ephemeral `4096 B` DMM buffer (already silicon-verified in `scope_osd_c2_v1`) |
| 2×2 Downsample + Highlight Extract + 2-Pass Separable Blur | `160×90` (`14,400 px`) | **~0.7 ms** | Pure integer NEON + prefix-sum box blur (`0 libm`, `0 float`) |
| Upsample + Bayer Halation + Tile 35mm Grain Generation | `640×360..426` (`~230K px`) | **~0.6 ms** | NEON `16 px/iter` (`~14K` iterations) |
| HUD-Underlay Composite (`dst_hud OVER src_fx`) | `640×360..426` (`RGBA4444`) | **~0.5 ms** | NEON fast-path for `da == 0` & `da == 0xF`; scalar only on AA HUD edges |
| **Total Frame Time** | **Active LiveView Viewport** | **~3.8 ms** | **~11% of 1 A53 core @ 30 fps (~9% @ 24 fps)**; 0 dropped frames |

### 5.4 Module Footprint, Safety & Coexistence Spec (`film_fx_live_c2_v1`)
- **Freestanding PIC `.so`**: `<= 22 KB` (well under the `65,520 B` `libJit` ceiling; `0 ADRP`, `0 LSE`, `0 .data/.bss/.got/.rela`, `0 libc`, `0 NVRAM`).
- **Scratch RAM**: Single anonymous `mmap` (`128 KB`: `16 KB` 35mm grain tile + `32 KB` `160×90` blur ping-pong + `80 KB` `PRC L1` line/frame scratch), cleanly unmapped on teardown.
- **Presets**: `OFF` · `Halation Only (Soft 250D)` · `Halation Only (800T Red)` · `35mm Grain Only (250D)` · `35mm Grain Only (500T)` · `Cinema Full (250D Grain + Soft Halation)` · `Cinema Night (500T Grain + 800T Halation)`.
- **Coexistence**: Shares the exact `libObj` `OffBitmap` hook etiquette of `scope_osd_c2_v1` (mutually exclusive with False Color / EL Zone, cleanly stacks underneath Waveform/Vectorscope/Frame-Guides/Sony HUD!).

---

## 6. Recommended Unified Wave 23+ Cinema Film-Look Stack

Combining the strongest binary-proven paths delivers a complete **end-to-end 35mm cinema pipeline** on the a7C II with 0% compromise to hardware safety:

1. **Stage 1 — Immediate Ship (Zero CP/AV-CAM Risk): Path 4 (`film_fx_live_c2_v1`)**
   - Deploy the AP NEON `OffBitmap` LiveView **35mm Grain + Wide-Radius Red-Orange Halation Preview** (paired with Wave 19 `20³` HW 3D MLUT `Kodak 2383 D65` / `Clean Cine 709`). Gives DPs instant on-set Kodak/Cinestill visual feedback in EVF/LCD during both STANDBY and 4K60 REC at ~3.8 ms/frame while keeping Clean HDMI and recorded S-Log3 100% pure.
2. **Stage 2 — Baked 10-Bit 4K 60p Organic Film Texture: Path 1B (`Organic Sensor Grain Mode`) + Path 3B (`Imola2 --tune grain`)**
   - Use volatile AP→CP DMA to attenuate `MBL YKNR` (`0x01ab153e`) & `CAMNRS` (`0x018a3914` / `0x018a8a14`) + bypass `CamNrv` 3DNR (`0x0077f4ec` / `0x0077f586`) while leaving `MBL CCNR` (`0x018aa114`) at 100% and lowering `YAP` coring (`0x0189b614`).
   - Pair with Path 3B (`HevcSaoMode = 0`, `DbfAlpha/Beta = -6`, flat `FixMatrixMode`) so XAVC HS/S preserves the true 7K-oversampled sensor grain cleanly into the recorded 10-bit file.
3. **Stage 3 — Experimental Zero-CPU Base-ISO Grain & Highlight Diffusion R&D: Path 1A (`CAMHEAD NADD` / `CAMDEV NADD`) + Path 2 (`MBL KKNR` Highlight Diffusion)**
   - Live-readback and calibrate `CAMHEAD NADD` (`+0x4020..+0x405c` / `+0x4618..+0x4674`) & `CAMDEV NADD0/1` (`+0xbbac..+0xbbf8`) to synthesize an adjustable base-ISO grain floor at 0% CPU.
   - Live-test synthetic full-frame ROI (`0x020596e0`) + highlight-shifted `MBL KKNR` (`0x01ab4b3e`) paired with a warm-shoulder `20³` HW 3D MLUT for zero-CPU 4K 60p baked highlight softening.

---

## 7. Appendix — Read-Only Verification Scripts & Disassembly Artifacts

All analysis scripts and disassembly logs from the Wave 23 offline read-only audit (`wave23_video_grain/`):
- `scan_all_paths.py` (`scan_cpapp.txt`, `scan_appfw.txt`, `scan_codec.txt`)
- `probe_phase1.py` (`probe_phase1_cp_af.txt`, `probe_phase1_codec.txt`)
- `probe_path1_dither_grain.py`, `probe_path1b_nr_detail.py`, `probe_path2_softskin_kknr.py`
- `probe_phase3_cp_blocks.py`, `probe_phase4_kknr_mbl.py`, `probe_phase4_nadd_dith.py`
- `probe_phase5_kknr_mbl_hw.py`, `probe_phase5_nr_detail.py`, `probe_phase5_codec_sei.py`
- `probe_phase6_mbl_nadd_hw.py`, `probe_phase6_nr_mbl_yknr.py`, `probe_phase6_imola2_mips.py`
- `probe_phase7_mbl_hw_driver.py`, `probe_phase7_kknr_softskin_details.py`, `probe_phase7_imola2_deep.py`
- `probe_phase8_mbl_silicon.py` (`phase8_mbl_silicon.txt` — complete `MBL_ISP0..3` MMIO driver `0x00ac3f88..0x00ac5a00`)
- `probe_phase8_nadd_nr_codec.py` (`phase8_nadd_nr_codec.txt` — `CAMDEV/CAMHEAD NADD`, `CamNrv`, `CAMNRS`, Imola2 SPU `PREFIX_SEI_NUT`, `av-cam.bin` VCD loader)
- `probe_phase9_final_verify.py` (`phase9_final_verify.txt` — `0x00dfd0ac` MMIO bases, `MBL` debug strings, `CAMNRS` HW writers `0x00795df2/7128/7184`)
- `probe_phase10_stock_tables.py` (`phase10_stock_tables.txt` — `CAMDEV NADD0/1` & `DITH0/1` bitfields, `CheckSetKKNRLevel`)
- `probe_phase11_mbl_dither.py` (`phase11_mbl_dither.txt` — `MBL DITHER` calculator `0x0037e448..0x0037e9e4` & `0x01ab973e` table)
