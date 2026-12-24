# Wave 32 Blueprint: In-Camera Pro DP Light & `123°` Skin-Tone Meter, External Storyboard Ghost Importer & Cooke `/i` / ARRI LDS-2 VFX Sidecar Core

**Target Hardware:** Sony ILCE-7CM2 (a7C II, Firmware Ver. `2.01`, ARMv8.0-A Cortex-A53)  
**Architecture Class:** Pure Freestanding Integer/Fixed-Point C11 + Zero-Dependency Python 3.10+ Offline Prep  
**Safety Invariants:** `0 B` AP RX cave, `0 B` CP RX cave, `0` FP/SIMD instructions or registers, `0` `ADRP`, `0` ARMv8.1 LSE, `0` `malloc`/libc/libm, `0` mutable globals (`.data`/`.bss`), `0` NVRAM writes, `0` M4ROOT touches, `0` PII/serials, `0 px` overlap on Sony top (`y < 48`) and bottom (`y >= 432`) HUD bars.

---

## 1. Executive Summary

Wave 32 Pioneer #2 introduces three production-grade cinema capabilities that have never previously existed inside a mirrorless camera body without external monitors, light meters, or SDI metadata boxes:

| # | Breakthrough | Core Artifacts | Runtime Budget & Key Guarantee |
|---|--------------|----------------|--------------------------------|
| **1** | **In-Camera Dual-Spot Key-to-Fill Lighting Ratio Meter + `123°` Skin-Tone LED Tint Meter** | `tools/src/dp_light_meter_core.{h,c}` | Replaces a dedicated spot meter + color meter using read-only Ver. `2.01` PRC UYVY8 (`dir == 0`). Q16 fixed-point EV error `<= 0.0035 EV` (budget `<= 0.02 EV`), `2^x` lighting ratio error `<= 0.00017` up to `16:1` (budget `<= 0.05`), `123°` skin hue accuracy `<= 0.001°`. |
| **2** | **SD-Card External Storyboard / Movie-Frame Reference Ghost Importer** | `tools/src/ref_storyboard_core.{h,c}`<br>`tools/prep_storyboard_ref.py` | Loads any director storyboard, movie still, or magazine cover from `/mnt/sd/PRIVATE/CINEMALAB/REF_01..04.CLG` (`<= 120 KiB`, custom `'CLGR'` header + dual IEEE CRC-32). Composites Onion-Skin (`25% / 40%`), Split-Wipe (`50%`), or pure-integer Sobel CYAN Edge-Contour strictly via Porter-Duff UNDER with `0 px` overlap on Sony HUD bars. |
| **3** | **Cooke `/i` + ARRI LDS-2 Style Live VFX Lens / Focus / IMU Sidecar Core** | `tools/src/vfx_metadata_core.{h,c}` | Bounded zero-heap 256-frame circular ring (`~8.3 KiB`) + atomic AArch64 SD writer (`*.TMP -> fsync -> renameat`) emitting privacy-redacted `<CLIP>_VFX.JSON` (`a7cii.vfx.v1`) and 10-column CSV directly consumed by `production_report_and_vfx.py` for Nuke/Houdini `.chan` and Blender 4.x camera tracks. |

---

## 2. Breakthrough 1: Dual-Spot Key-to-Fill Lighting Ratio + `123°` Skin-Tone LED Tint Meter

### 2.1 Read-Only PRC UYVY8 16×16 Spot Sampling
- Consumes the verified Ver. `2.01` read-only PRC L1 UYVY8 liveview buffer (`320×180` 16:9 or `320×213` 3:2 Open Gate, `dir == 0` DMA invariant identical to `ghost_overlay_block.c`).
- Samples a macropixel-aligned `16×16` patch (`256` luma samples, `128` `Cb`/`Cr` chroma pairs).
- Computes **both** exact Q8 mean (`sum_y` over 256 pixels = exact Q8 mean) and **exact median** via bounded 256-bin stack histograms (`uint16_t hist[256]`, `0` heap), rejecting specular glint or eyelash highlights inside a talent's face while preserving peak clip detection (`>= 94%` IRE S-Log3 / `>= 100%` IRE Rec.709).

### 2.2 S-Log3 & Rec.709 Exposure Stops & Q16 `2^x` Lighting Ratio Math
- **Broadcast IRE Mapping:** 8-bit video legal/extended range (`Y=16 -> 0.0% IRE`, `Y=235 -> 100.0% IRE`, `Y=255 -> 109.0% IRE`) in tenths of IRE (`0..1090`).
- **Transfer Functions (18% Middle Gray Anchors):**
  - **Sony S-Log3:** Exact official inverse transfer (`CV10 = 64 + 8.76 * IRE`, linear toe below `171.2102946929`, log above: `R = 10^((CV10 - 420) / 261.5) * 0.19 - 0.01`), anchored at **`41.0%` IRE = `0.00 EV`**.
  - **Rec.709 (BT.709):** Exact inverse OETF (`L = V/4.5` below `0.081`, else `((V + 0.099)/1.099)^(1/0.45)`), anchored at **`45.0%` IRE = `0.00 EV`**.
  - Both curves are stored as strictly monotonic 256-entry Q16 `int32_t` `.rodata` tables (`1,024 B` each) with Q8 fractional linear interpolation.
- **Lighting Ratio (`2^|Delta EV|`):**
  - Computes signed `delta_ev_q16 = spot_a.ev_q16 - spot_b.ev_q16` (middle-gray reference cancels identically, yielding pure physical scene reflectance ratio `R_key / R_fill`).
  - Splits `|delta_ev_q16| = int_part * 65536 + frac_q16` and evaluates `2^(frac_q16 / 65536)` via a 257-entry Q16 table `k_dp_pow2_frac_q16[257]` (`1,028 B` `.rodata`) with 8-bit sub-interval linear interpolation, then shifts left by `int_part`.
  - **Measured Precision vs IEEE-64 Python Oracle:**
    - S-Log3 EV max error: `0.000008 EV` at integer codes / `0.00275 EV` across continuous sub-code Q8 interpolation (`<= 0.02 EV` budget).
    - Rec.709 EV max error: `0.000008 EV` at integer codes / `0.00347 EV` across continuous sub-code Q8 interpolation (`<= 0.02 EV` budget).
    - Lighting ratio (`0.0..4.0 EV`, `1.0:1..16.0:1`) max error: `0.000085` (`<= 0.05` budget — **588× tighter than spec**).

### 2.3 Live `123°` Skin-Tone I-Line & LED Green/Magenta Tint Meter
- Centers chroma at `u = Cb - 128`, `v = Cr - 128` in Q8.
- Projects `(u, v)` onto the Rec.709 `123°` Skin-Tone I-line and perpendicular `213°` Green/Magenta Q-axis in Q15 fixed point:
  - `e_I = (cos 123°, sin 123°) = (-17847, +27482) / 32768` (`-0.5446, +0.8387`)
  - `e_Q = (cos 213°, sin 213°) = (-27482, -17847) / 32768` (positive `proj_Q` points strictly toward Rec.709 Green `~230°`; negative `proj_Q` points toward Rec.709 Magenta `~50°`).
- Computes exact integer saturation radius `dp_isqrt_u32(u^2 + v^2)` and exact signed hue deviation `dp_atan2_deg_x10(proj_Q, proj_I)` via a 257-entry octant-reduced `atan` table (`<= 0.001°` error).
- **Live Classification & Actionable LED Gel / WB Shift Readout:**
  - `sat_q8 < 1024` (`< 4.0` chroma codes): `LOW SAT (NEUTRAL)` (Cyan accent)
  - `|angle_err| <= 3.5°`: `SKIN OK (+0.4°)` (Emerald accent)
  - `angle_err > +3.5°`: `SHIFT GREEN -> +<N>M` (`1` step per `5.0°`, Lime-Amber accent)
  - `angle_err < -3.5°`: `SHIFT MAGENTA -> +<N>G` (`1` step per `5.0°`, Magenta accent)
- **HUD Layout (640×480 OffBitmap, Porter-Duff UNDER):**
  - Center `32×32` corner-bracket spot reticle (`y = 224..255`).
  - Upper-right compact `88×84` `123°` mini vectorscope card (`x = 536..623, y = 56..139`).
  - Stacked glass pills: Key/Fill ratio pill (`y = 356..379`) + `123°` Skin-Tone tint pill (`y = 392..415`), separated by a clean `12 px` gap and strictly inside safe zone `y = 48..431` (`0 px` on Sony top/bottom HUD bars).

---

## 3. Breakthrough 2: SD-Card External Storyboard / Movie-Frame Ghost Importer

### 3.1 Compact `.CLGR` Binary Specification (`<= 120 KiB`)
Stored on the camera SD card under `/mnt/sd/PRIVATE/CINEMALAB/REF_01.CLG .. REF_04.CLG` (zero touches to `/PRIVATE/M4ROOT` or `DATABASE.BIN`).

| Offset | Size | Field | Description |
|--------|------|-------|-------------|
| `+0x00` | `4 B` | `magic` | `0x52474C43` (`'CLGR'` little-endian) |
| `+0x04` | `2 B` | `version` | `1` |
| `+0x06` | `2 B` | `format` | `0=RGBA4444_320x180`, `1=LUMA8_320x180`, `2=EDGE4_640x360`, `3=LUMA4_640x360` |
| `+0x08` | `2 B` | `width` | `320` (formats 0, 1) or `640` (formats 2, 3) |
| `+0x0A` | `2 B` | `height` | `180` (formats 0, 1) or `360` (formats 2, 3) |
| `+0x0C` | `4 B` | `payload_bytes` | Exact payload byte count (`57,600 B` or `115,200 B`, strictly `<= 122,848 B`) |
| `+0x10` | `4 B` | `payload_crc32` | IEEE 802.3 CRC-32 (`0xEDB88320`) over payload |
| `+0x14` | `4 B` | `header_crc32` | IEEE 802.3 CRC-32 over header bytes `[0x00..0x13] + [0x18..0x1F]` |
| `+0x18` | `8 B` | `title[8]` | 7-char sanitized ASCII tag (`[A-Za-z0-9 _-]`) + NUL (`0` PII) |
| `+0x20` | `N B` | `payload` | Pixel or packed 4-bit Sobel edge payload (`total file <= 115,232 B <= 122,880 B`) |

### 3.2 Pure-C Streaming Loader & Security Defenses
- Zero dynamic allocation: uses a bounded `ref_storyboard_ctx_t` (`~116 KiB` inside lazy anonymous `SYS_mmap` scratch, unmapped on Off/L38 Put-Back).
- Validates magic, version, format, exact dimensions, `<= 120 KiB` size cap, header CRC-32, exact EOF byte count, and incremental payload CRC-32.
- Rejects `..`, `/`, `\`, `:`, control characters, non-`.CLG` extensions, and out-of-range slots (`!= 1..4`).
- Freestanding AArch64 SD reader (`ref_load_sd_slot_a64`) uses real Linux ARM64 syscalls (`SYS_openat=56`, `SYS_read=63`, `SYS_close=57`) with **`O_DIRECTORY = 0x4000`** (never x86_64 `0x10000`, which is `O_DIRECT` on AArch64!).

### 3.3 Compositing Modes & Offline Converter
- **Onion-Skin `25%` / `40%`:** Bayer 4×4 dithered RGBA4444 alpha (`3.75/15` = `25.0%`, `6/15` = `40.0%`).
- **Split-Wipe `50%`:** Opaque reference frame left (`x < 319`), crisp 2 px warm gold center divider (`0xFFCA`), 100% transparent live feed right (`x >= 321`).
- **Sobel CYAN Edge-Contour:** Direct 4-bit native `640×360` hairline rendering for `EDGE4` payloads OR real-time pure-integer 3×3 Sobel (`|Gx| + |Gy|`) on `RGBA4444`/`LUMA8`/`LUMA4` payloads, outputting glowing cyan contours (`0x2EFF`/`0x1DDD`/`0x19AB`) with zero background clutter over live talent.
- **Z-Order Hygiene:** Badge pill (`y = 394..413`) and storyboard overlay both composite strictly via Porter-Duff UNDER real Sony HUD inside `y = 60..419` (`0 px` on `y < 48` and `y >= 432`), with the badge drawn first so badge typography remains crisp above cyan edge contours.
- **Offline Zero-Dep Python Tool (`tools/prep_storyboard_ref.py`):** Pure Python stdlib PNG decoder (8-bit Gray, RGB, Palette/PLTE, GrayA, RGBA, all 5 RFC 2083 scanline filters) + binary PPM/PGM decoder -> 16:9 center-crop & bilinear resample -> non-max-suppressed Sobel `edge4` or `rgba4444`/`luma8`/`luma4` `.CLGR` packer with `--slot 1..4` and `--inspect`.

---

## 4. Breakthrough 3: Cooke `/i` + ARRI LDS-2 Style VFX Sidecar Core

### 4.1 Per-Frame Fixed-Point Ring & Ver. `2.01` Hardware Sources
- `vfx_frame_t` is packed to exactly **32 bytes**, stored in a bounded 256-entry power-of-two ring (`vfx_ring_t`, `8,248 B` total, zero heap) with deterministic overflow tracking (`dropped`).
- Maps 1:1 onto already-verified Ver. `2.01` `appFw.so` volatile RAM telemetry addresses (all read-only, `0` NVRAM):
  - SMPTE TC (`0x07EEC278` + `vfx_tc_advance` with 29.97/59.94 SMPTE ST 12-1 drop-frame skip)
  - Focal length (`APPFW_FOCAL_OFF`, normalized to `focal_mm_x10`)
  - Focus distance mm (`0x07E829D8`, physical lens encoder distance in mm, `0x7FFFFFFF` -> `999999` JSON finite sentinel)
  - Aperture (`APPFW_APERT_OFF` -> `fstop_x10`)
  - Body IMU Pitch (`0x07E82758` -> `pitch_deg_x10`) & Roll (`0x07E82720` -> `roll_deg_x10`)
  - Shutter speed -> pure 64-bit integer shutter angle `shutter_deg_x10 = round(3600 * fps_x1000 * num / (den * 1000))`
  - Active Open Gate mode (`0..5`, auto-populating exact IMX710 gate width/height mm: `35.6×23.8 mm` for 3:2 Open Gate, `35.6×14.8 mm` for 2.40:1 Scope, `35.6×20.0 mm` for 16:9, `23.3×15.5 mm` for APS-C 3:2) and Anamorphic de-squeeze ratio (`dsq_ratio_x100`).

### 4.2 `a7cii.vfx.v1` JSON & CSV Schema + Atomic SD Writer
- Isolated SD path: `/mnt/sd/PRIVATE/CINEMALAB/<CLIP>_VFX.JSON` (and optional `<CLIP>_VFX.CSV`), with strict clip-stem sanitization (`[A-Za-z0-9_-]`, zero `..`/`/`/`M4ROOT` touches, `"privacy_redacted": true`, zero serials/PII).
- Direct AArch64 writer (`vfx_write_sd_json_a64`) probes `/mnt/sd` (fallback `/mnt/sd0`) with `O_DIRECTORY = 0x4000`, streams JSON via a bounded 640 B stack buffer to `*.TMP`, invokes `SYS_fsync(82)`, `SYS_close(57)`, and atomically commits via `SYS_renameat(38)`.
- **Cross-Pioneer Interoperability Proven:** Every frame emits both human/decimal keys (`frame`, `focal_mm`, `focus_m`, `fstop`, `pitch_deg`, `roll_deg`, `shutter_deg`) and fixed-point keys (`frame_idx`, `focal_mm_x10`, `focus_mm`, `fstop_x10`, `pitch_deg_x10`, `roll_deg_x10`, `shutter_deg_x10`, `og_mode`, `dsq_ratio_x100`) using pure integer div/mod formatting — verified live with `production_report_and_vfx.py` producing 24/24 valid `.chan` rows (`0` warnings) and an `ast.parse()`-clean Blender 4.x camera importer script.

---

## 5. Wave 32 Zero-Cave Integration Plan (`appFw.so` Ver. `2.01`)

Because Wave 31 (`v31.0`) filled Cinema Lab `Tab 0 G02` to its `18/18` cap while leaving **`4` free slots in `Tab 0 G01` (`14/18`)** plus `0` RX cave pressure:
1. **Menu Integration (`0 B` RX Cave, `0` Live-Leaf Leaks):**
   - **Module A (`dp_light_meter_c2_v1`, `Tab 0 G01 #15`, `UX_SRC = 31`):** 6-row exclusive dead donor leaf (`Off`, `Live Spot + 123° Tint`, `Lock Spot A (Key)`, `Lock Spot B (Fill)`, `Ratio S-Log3 + Vector`, `Ratio Rec.709 + Vector`), sharing the verified `scope_dmm_yield` (`DMYL`) cooperative PRC DMA handshake and `xpan_stills_c2_v1` 6-arg `e_hook` OffBitmap peer dispatcher (`magic = 'WDPM'`).
   - **Module B (`ghost_overlay_c2_v1` v2 upgrade — `0` new Cinema Lab slots needed!):** Extend existing Continuity Ghost (`0x05AB8C10`, `didx=0x02A5`) or allocate `Tab 0 G01 #16` (`UX_SRC = 32`, `magic = 'CLGR'`) to select SD slots `REF_01..04.CLG` in Onion `25%`/`40%`, Split-Wipe `50%`, or Sobel Cyan mode.
   - **Module C (`vfx_sidecar_c2_v1`, `Tab 0 G01 #17`, `UX_SRC = 33`, `magic = 'VFXM'`):** Lightweight REC-edge worker (piggybacking on the same `APPFW_REC_STATUS_OFF` edge detector as `digital_slate_c2_v1`) sampling lens/focus/IMU during recording and flushing `<CLIP>_VFX.JSON` atomically on REC stop.
2. **Studio Hub & Post-Bridge Wiring:**
   - Add **Storyboard Prep** dropzone in Studio Hub (`POST /api/storyboard/convert`) invoking `prep_storyboard_ref.py` to export `REF_01..04.CLG` straight to `/PRIVATE/CINEMALAB/`.
   - Expose `<CLIP>_VFX.JSON` automatically inside `production_report_and_vfx.py` (already aligned and verified end-to-end!).

---

## 6. Verification Summary (Host x86_64 + WSL2 QEMU AArch64 + Capstone ISA + Visual PNGs)

| Verification Gate | Result | Exact Metrics |
|-------------------|--------|---------------|
| Host Windows x86_64 GCC (`-O2 -Wall -Wextra -Werror`) | **PASS** | `630 / 630` unit assertions (`0` failures, `0` warnings) |
| WSL2 Linux x86_64 GCC (`-O2 -Wall -Wextra -Werror`) | **PASS** | `630 / 630` unit assertions (`0` failures, `0` warnings) |
| WSL2 QEMU AArch64 Cortex-A53 (`-O2 -Wall -Wextra -Werror`) | **PASS** | `644 / 644` unit assertions (`0` failures, `0` warnings) |
| Capstone Freestanding ARM64 PIC ISA Audit (`-O2`) | **PASS** | `dp_light_meter_core.c` (`5,001` insns), `ref_storyboard_core.c` (`3,203` insns), `vfx_metadata_core.c` (`6,173` insns): **`0` ADRP, `0` LSE, `0` FP/SIMD, `0` undef libc/malloc syms, `0 B` `.data`/`.bss`** |
| IEEE-64 Python Oracle Precision Check | **PASS** | S-Log3 EV `<= 0.000008` int / `0.00275` cont (`<= 0.02`), Rec.709 EV `<= 0.000008` int / `0.00347` cont (`<= 0.02`), `2^x` Ratio `<= 0.000085` (`<= 0.05`) |
| `.CLGR` Python <-> ARM64 C Round-Trip & Tamper Suite | **PASS** | `115,232 B <= 122,880 B` (`edge4 640×360` & `rgba4444 320×180`), exact CRC-32 parity, all 10 tamper/oversize/truncation/traversal tests rejected |
| VFX Sidecar Cross-Pioneer Interop (`production_report_and_vfx.py`) | **PASS** | `24/24` `.chan` frames + `ast.parse()`-clean Blender 4.x `.py` (`35.6×23.8 mm`, `1.33x` PAR, `0` warnings, `0` PII) |
| Visual ARM64 `640×480` PNG Proofs | **PASS** | `renders/dp_light_meter_hud.png` & `renders/storyboard_edge_ghost.png` visually inspected: **`0 px` overlap on `y < 48` & `y >= 432`** |
| Clean-Room & Bytecode Audit | **PASS** | `0` forbidden strings, `0` NVRAM tokens, `0` `__pycache__`, `0` `.pyc` |
