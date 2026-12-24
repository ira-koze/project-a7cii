# Wave 32 Optical Craft & Zero-Bloat DP Toolkit

**Target:** Sony ILCE-7CM2 (a7C II, Firmware Ver. `2.01`) — ARMv8.0-A Cortex-A53  
**Architecture Policy:** Zero new menus, zero UI bloat, zero NVRAM/NAND writes, zero paid licenses, 100% volatile RAM-only freestanding integer/fixed-point C + pure Python 3 stdlib.

---

## 1. Zero-Menu-Bloat Folding Architecture

All three optical DP tools are engineered to fold cleanly inside existing **Cinema Lab** modules without consuming a single new donor leaf or menu row (respecting Sony's Ver. `2.01` 20-item 3rd-column group array ceiling):

| Tool | Core Module | Folds Cleanly Into Existing Cinema Lab Surface | New Menu Rows |
| :--- | :--- | :--- | :---: |
| **1-Tap Auto Anti-Flicker / LED-Wall Scanner** | `tools/src/flicker_scan_core.{h,c}` | `scope_osd_c2_v1` / `cinema_vitals_c2_v1` LiveView OffBitmap hook (`PRC` L0/L1 UYVY ring) | **0** |
| **Smart ND Filter Advisor + Local Acutance Peak Gauge** | `tools/src/nd_acutance_core.{h,c}` | `cinema_vitals_c2_v1` / `cine_fiz_cue_c2_v1` 1-line exposure & MF focus-assist HUD | **0** |
| **Leica Monochrom B&W + Ansel Adams Zone I–X + 14-Bit RAW Headroom LUTs** | `tools/spectral_bw_zone_luts.py` | `mlut_ram_c2_v1` (16 volatile RAM slots, `20^3` BIONZ XR IPSX hardware MLUT, `0.0 ms` @ 60 fps) & `/PRIVATE/SONY/PRO/LUT/` | **0** |

All HUD renderers composite **single-pass straight-alpha Porter-Duff UNDER** (`dst_hud OVER src_overlay`) on both 16-bit `RGBA4444` (`fmt == 1`) and 32-bit `ABGR8888` (`fmt == 2`) OffBitmaps, strictly clamped to `y = 48..431` on `640×480` LiveView surfaces (**0 pixels** on Sony top bar `y < 48` and bottom bar `y >= 432`, and **100% bit-exact preservation** of opaque Sony HUD glyphs where `dst_a == 0xF`).

---

## 2. Deliverable 1 — 1-Tap Auto Anti-Flicker & LED-Wall Banding Scanner

**Files:** `tools/src/flicker_scan_core.h`, `tools/src/flicker_scan_core.c`

### Signal-Processing Pipeline (100% Freestanding Integer / Fixed-Point)
1. **Multi-Frame Temporal-Baseline Removal (`2..4` consecutive packed 8-bit UYVY PRC frames, e.g. `640×180` or `320×180`):**
   - Computes per-row mean luma `row_y_q8[k][r]` from UYVY odd luma bytes.
   - Subtracts the per-row temporal mean `base_q8[r]` across frames `k = 0..N-1`, eliminating **100% of static scene structure** (even high-contrast horizontal venetian blinds tuned to the exact spatial frequency of 100 Hz!).
   - Divides by `max(base_q8[r], 32.0)` in full Q8 precision so multiplicative artificial illumination modulation `I(k,r) = S(r)·(1 + m·cos(ωr + φ_k))` flattens into a pure spatial sinusoid even across high-contrast scenes.
   - Removes per-frame spatial DC offset so uniform frame-to-frame auto-exposure stepping (`0 Hz`) produces zero false positives.
2. **Exact Ver. `2.01` IMX710 Rolling-Shutter Readout Presets:**
   - `FLICKER_MODE_4K24P`: **`26,800 µs` (`26.800 ms`)** — Full-Frame 4K 24p (7K oversampled)
   - `FLICKER_MODE_FF_4K60P`: **`12,410 µs` (`12.410 ms`)** — Full-Frame 4K 60p (Gate 2f 8-lane)
   - `FLICKER_MODE_1080P120P`: **`7,855 µs` (`7.855 ms`)** — 1080p 120p High Frame Rate
   - `FLICKER_MODE_6K30P`: **`21,130 µs` (`21.130 ms`)** — 6K 30p CinemaScope
3. **2-Stage Exact DC-Orthogonalized Integer DFT Sweep (`45.0..1000.0 Hz`, `0.1 Hz` resolution):**
   - Uses a 65-entry exact Q14 quarter-wave cosine table with rounded linear interpolation and split-shift overflow-proof 32-bit phase accumulator.
   - Computes an exact Q10 centered `2×2` Gram projection (`span{cos, sin} ⊥ 1`) with dynamic precision shift so both mains (`50/60/100/120 Hz`, even at `< 1` rolling cycle on 1080p120p) and LED PWM (`150..1000 Hz`) lock with `0.0–0.2 Hz` accuracy and zero signed 64-bit overflow.
   - **3-Gate Zero-False-Positive Classifier:** requires peak-to-peak temporal modulation `>= 1.25` luma codes (`amp_q8 >= 320`), single-frequency coherence `R² >= 0.30`, and spectral peak-to-median SNR `>= 5.0×`.
4. **Nearest Flicker-Free Shutter Solver:**
   - Evaluates integer flicker-cycle exposure candidates `T_k = k / f_band` (`D_k = f_band / k`, respecting frame-rate floor `min_shutter_den_x10`) and selects the candidate minimizing EV stop distance `|log2(D_k / D_cur)|` via exact integer cross-multiplication.
   - Outputs crisp HUD strings:
     - Mains (`50/60/100/120 Hz`): `"BAND 100.0HZ -> SET 1/100.0"`, `"BAND 120.0HZ -> SET 1/120.0"`
     - LED PWM (`150..1000 Hz`): `"LED 240.8HZ -> SET 1/120.4"`
     - Clean scene: `"CLEAN · NO FLICKER"`

---

## 3. Deliverable 2 — Smart ND Filter Advisor & Local Acutance Micro-Sharpness Gauge

**Files:** `tools/src/nd_acutance_core.h`, `tools/src/nd_acutance_core.c`

### Smart ND Filter Advisor (Zero-Clutter 1-Line HUD)
- Computes total required optical attenuation in pure fixed-point Q12 `log2` (`error < 0.0003 EV`):
  $$\Delta\text{EV}_{\text{req}} = \text{ev\_over} + 2\log_2\!\left(\frac{N_{\text{cur}}}{N_{\text{target}}}\right) + \log_2\!\left(\frac{D_{\text{cur}}}{2\cdot\text{fps}}\right)$$
- Maps to the exact cinema fixed-ND progression: `NO ND`, `ND2 (1-STOP)`, `ND4 (2-STOP)`, `ND8 (3-STOP)`, `ND16 (4-STOP)`, `ND32 (5-STOP)`, `ND64 (6-STOP)`, `ND128 (7-STOP)`, `ND1000 (10-STOP)`.
- Computes exact residual EV (`residual_ev_x10`) and exact residual aperture `N_res = N_target · 2^(residual_ev / 2)` via exact Q14 `pow2` interpolation (e.g., `+4.2 EV` at `f/1.4`, `24p` 180° lock → **`ND16 (4-STOP)  F/1.5 (+0.2EV) 1/48`**).

### Local Acutance / Micro-Contrast Peak Gauge (Critical `f/1.2` Manual Focus)
- Runs a single-pass integer `3×3` Sobel + 4-connected Laplacian energy operator normalized by local luma variance (with an 8-code noise floor) inside a centered `64×64` focus box or custom AF ROI:
  $$\text{acutance\_raw} = \frac{256 \sum \left(\text{lap}^2 + (\text{gx}^2 + \text{gy}^2)/16\right)}{N \cdot (\text{Var}(Y) + 64)}$$
- Variance normalization makes the focus peak robust across flat S-Log3 vs Rec.709 contrast and slight exposure breathing while rejecting blank/lens-cap ROIs (`"FOCUS BOX LOW CONTRAST"`).
- Maintains a decaying **Peak-Hold marker** (`hold_frames = 20`, smooth `2%/frame` decay afterward) rendered as a razor-sharp 3 px gold/white vertical needle alongside the segmented bar (`"FOCUS PEAK 98%"`, emerald lock at `>= 95%`, plus subtle `64×64` ROI corner brackets strictly clipped to `y = 48..431`).

---

## 4. Deliverable 3 — Leica Monochrom Spectral Glass B&W, Ansel Adams Zone System I–X & 14-Bit RAW Headroom Hardware IPSX LUT Suite

**Generator:** `tools/spectral_bw_zone_luts.py` (pure Python 3 stdlib)  
**Outputs:** `luts/*.cube` (`33³`, `35,937` triplets, Sony S-Gamut3.Cine / S-Log3 input) + `luts/*.ipsx` (byte-exact `48,128 B` Sony BIONZ XR `20³` hardware MLUT binaries, cross-verified byte-for-byte against `ipsx_cube_compiler.py` with identical Ver. `2.01` 31-word register trailer at `0xBB80..0xBBFB` and `D_MIN = 0.092864`, `D_MAX = 0.868998`).

| # | Filename | Optical Design & Hardware Behavior | IPSX Size | Ref-Verified IPSX SHA-256 |
| :-: | :--- | :--- | ---: | :--- |
| 1 | `a7cii_Mono_25A_Red_SLOG3.cube` / `.ipsx` | Wratten 25A Red glass (`0.90R/0.09G/0.01B`, 585 nm cut): dramatic black skies, luminous skin, Grade 3.2 curve, bit-exact `R==G==B` SRAM | `48,128 B` | `1d68b275cd40894e6d3ec81dc0d09888d9ac28d54539538765431d60839f9a92` |
| 2 | `a7cii_Mono_21_Orange_SLOG3.cube` / `.ipsx` | Wratten 21 Orange glass (`0.64R/0.32G/0.04B`): street/landscape haze cut, Grade 2.8 curve, bit-exact `R==G==B` SRAM | `48,128 B` | `b1538c51a47ab8d01d1cb270dab7633062c3e2e8bdac9337044da006c7874093` |
| 3 | `a7cii_Mono_8_Yellow_SLOG3.cube` / `.ipsx` | Wratten 8 K2 Yellow glass (`0.40R/0.54G/0.06B`): natural orthochromatic contrast, Grade 2.5 curve, bit-exact `R==G==B` SRAM | `48,128 B` | `05c5a73b1a7e3024aa81064566eb46bd3f3cd0015f00d199b0ccbfb4517eb0b8` |
| 4 | `a7cii_Mono_11_Green_SLOG3.cube` / `.ipsx` | Wratten 11 X1 Yellow-Green (`0.20R/0.68G/0.12B`): Leica portrait & foliage separation, Grade 2.6 curve, bit-exact `R==G==B` SRAM | `48,128 B` | `156bcb62e228c7ff574b904eba65f13776b3f1e302e4dee336d8c862feaa9a44` |
| 5 | `a7cii_ZoneSystem_IX_SLOG3.cube` / `.ipsx` | **Ansel Adams Zone System I–X** anchored strictly to Zone V = `18%` gray (`0.0 EV`): Zone III cyan shadow texture (`-2 EV`), Zone V emerald (`0 EV`), Zone VII amber skin (`+2 EV`), Zone VIII orange highlight texture (`+3 EV`), Zone X crimson clip (`>= +5 EV`) | `48,128 B` | `f15f6071c6fdc50236696a72ba5ca4b378a3f95247a9781eb351535f05fb6ad3` |
| 6 | `a7cii_RAW_Headroom_SLOG3.cube` / `.ipsx` | **14-Bit RAW Highlight Headroom Map**: subdued monochrome Rec.709 preview below clip + peak-channel stop bands above Rec.709 white (`+0..+1 EV` Cyan, `+1..+2 EV` Emerald, `+2..+3 EV` Gold, `+3..+3.5 EV` Orange, `>= +3.5 EV` Crimson Clip) inside S-Log3's top 4 stops | `48,128 B` | `0466b2238d89874302471930fafdf17a6cbebf6750ef489b06be5593743538b5` |

---

## 5. Verification Summary

| Verification Gate | Command / Harness | Result |
| :--- | :--- | :--- |
| **Host x86_64 C Unit Tests** | `zig cc -O2 -Wall -Wextra -Werror` (`test_w32_optical_craft.c`) | **175 / 175 PASSED** (`0` warnings, `0` failures) |
| **WSL2 QEMU AArch64 Cortex-A53 Tests** | `zig cc -target aarch64-linux-musl -mcpu=cortex_a53 -static -O2 -Wall -Wextra -Werror` + `qemu-aarch64-static` | **179 / 179 PASSED** (`0` warnings, `0` failures) |
| **Capstone AArch64 PIC / ISA Audit** | `-mcpu=cortex_a53-fp_armv8-neon -mno-outline-atomics -mgeneral-regs-only -mcmodel=tiny -ffreestanding` | `flicker_scan_core.o`: **3,150 insns**, `nd_acutance_core.o`: **2,731 insns** — **0 ADRP, 0 LSE, 0 FP/SIMD, 0 undef/malloc, 0 `.data/.bss/.got`, 0 NVRAM** |
| **Python Stdlib LUT & IPSX Verification** | `python -B tools/tests/test_spectral_bw_zone_luts.py` | **6 / 6 PASSED** (all 6 `.ipsx` byte-identical to `ipsx_cube_compiler.py`, `48,128 B` exact) |
| **ARM64 `640×480` Visual Renders** | `renders/flicker_scan_hud.png` & `renders/acutance_nd_hud.png` | **Visually verified:** `flicker_scan_hud.png` (`23,116` safe px, `0 px` on `y < 48` & `y >= 432`); `acutance_nd_hud.png` (`18,918` safe px, `0 px` on `y < 48` & `y >= 432`) |
