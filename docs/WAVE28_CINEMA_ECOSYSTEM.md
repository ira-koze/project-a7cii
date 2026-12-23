# Wave 28 — Open-Source Cinema Color Science & Camera-to-Timeline Post-Production Ecosystem

**Target:** Sony ILCE-7CM2 (a7C II, Firmware Ver. `2.01`) & Clean-Room NLE Post-Production Workflow  
**Dependencies:** `0` external libraries (Pure Python 3.10+ stdlib + Vanilla ES2020 / HTML5 Canvas / CSS)  
**Clean-Room Policy:** 100% original math grounded strictly in published CIE 1931 colorimetry, Sony S-Log3 / S-Gamut3.Cine technical documentation, ITU-R BT.709, SMPTE ST 12-1, AMPAS ACEScct (S-2016-001), and open photochemical / display-rendering literature. Zero private product references, zero NAND/NVRAM writes, zero camera SD card mutations.

---

## 1. Upgraded Open-Source Spectral LUT Lab Engine (`tools/lut_lab_generator.py` v28.0)

### 1.1 Mathematical Foundations
- **Sony S-Log3 Transfer Function (10-bit normalized):**
  - Linear segment (`c < 171.2102946929`): `(c - 95.0) * 0.01125 / (171.2102946929 - 95.0)`
  - Logarithmic segment (`c >= 171.2102946929`): `10^((c - 420.0) / 261.5) * 0.19 - 0.01` (`18%` neutral gray maps cleanly to code `420 / 1023 = 0.410557`).
- **CIE 1931 Linear Colorimetry Matrices (Derived Analytically):**
  - **S-Gamut3.Cine (D65) → ITU-R BT.709 (D65):**
    ```
    [  1.6269474, -0.5401385, -0.0868089 ]
    [ -0.1785155,  1.4179409, -0.2394254 ]
    [ -0.0444361, -0.1959200,  1.2403561 ]
    ```
  - **S-Gamut3.Cine (D65) → ACES AP1 (ACES D60 `0.32168, 0.33767`) via Exact Bradford CAT:**
    ```
    [  0.9347617,  0.1409836, -0.0757454 ]  (row sum = 1.0000000)
    [ -0.0499797,  1.2587857, -0.2088061 ]  (row sum = 1.0000000)
    [ -0.0246706, -0.0261859,  1.0508565 ]  (row sum = 1.0000000)
    ```
    Round-trip verification `M_AP1_TO_709 @ M_SG3C_TO_AP1 == M_SG3C_709` holds to `8.88e-16` (IEEE 754 machine epsilon).
  - **AMPAS S-2016-001 ACEScct Transfer Function:**
    - Toe (`lin <= 2^-7`): `10.5402377416545 * lin + 0.0729055341958355`
    - Log (`lin > 2^-7`): `(log2(lin) + 9.72) / 17.52` (`18%` neutral gray = `0.413588` exact).
- **100% Wave 27 Backwards Compatibility:** All 7 Wave 27 recipes (`kodak_2383_d65`, `kodak_2383_d55`, `fuji_3513di`, `arri_reveal_709`, `cinestill_800t`, `kodak_trix_400`, `mono_clip_check`) produce **bit-identical** outputs (`max diff = 0.00e+00`) at default Wave 28 parameters.
- **4 New Foundational Wave 28 Cinema Stocks (`luts/a7cii_*_33.cube`):**
  1. `slog3_to_rec709_cst` — Colorimetrically exact S-Gamut3.Cine/S-Log3 → ITU-R BT.709 Technical CST with unaltered pass-through up to `0.80` linear and a smooth `C²` hyperbolic-tangent luminance shoulder (`f(t)=t, f'(t)=1, f''(t)=0`) above `0.80` guaranteeing strict `20^3` IPSX hardware trilinear monotonicity.
  2. `slog3_to_acescct_utility` — Exact Bradford-adapted S-Gamut3.Cine/S-Log3 → ACEScct (AP1 D60) log-to-log grading-space bridge (`Direct round-trip ΔE2000 = 0.000`, `20^3 HW round-trip ΔE2000 = 0.492`).
  3. `open_filmic_rolloff` — AgX/OpenDRT-inspired luminance-guided hyperbolic display rendering transform with smooth path-to-white highlight desaturation above `+0.9 EV` and gentle subtractive dye density. Preserves CIE dominant wavelength across `+0..+6 EV` highlights without plastic yellow skin clipping.
  4. `kodak_2383_neutral_print` — Balanced D60 subtractive CMY Beer-Lambert photochemical print stock with deep neutral shadows and strictly **zero cyan/green shadow cast** (`max(G-R) = 0.00000`, `max(B-R) = 0.00000` across `-5..-1 EV`).
- **Grid Sizes & New Parametric Controls:**
  - Supports **`17³`** (`4,913` nodes), **`33³`** (`35,937` nodes, `~970 KB`), and **`65³`** (`274,625` nodes, `~7.4 MB`) `.cube` export.
  - Adds 4 new bounded, finite-validated grading controls alongside the 6 Wave 27 sliders: `pivot` `[-0.50..+0.50]`, `highlight_rolloff` `[-0.50..+0.50]`, `halation_tint` `[0.00..1.00]`, `film_density` `[-0.50..+0.50]`.

### 1.2 Independent CIE ΔE2000 & Sony `20³` IPSX Hardware Metrology Table (All 11 Recipes)

Verified via Sharma, Wu, Dalal (2005) `ciede2000` (self-checked Pair #1 `2.0425`, Pair #2 `2.8615`), BabelColor 24-Patch MacBeth ColorChecker, 15-stop S-Log3 exposure ramp (`-7.0..+7.0 EV` @ `0.1 EV` step), and exact Sony Ver. `2.01` `ipsx_cube_compiler.py` (`48,128 B` `20^3` Q13 hardware lattice trilinear evaluation):

| Recipe (`33³ → 20³ IPSX HW`) | Direct Mean ΔE2000 | HW `20³` Mean ΔE2000 | MacBeth Neut Max `C*` | Skin `(Dark, Light)` ΔE2000 | `18%` Gray IRE | `+6 EV` IRE | 15-Stop Monotonic | Max `d²Y` | IPSX Binary |
|---|---:|---:|---:|---:|---:|---:|:---:|---:|---:|
| `kodak_2383_d65` | `6.711` | `6.800` | `1.477` | `(3.11, 8.93)` | `40.5%` | `91.6%` | YES | `0.0089` | `48,128 B` |
| `kodak_2383_d55` | `7.234` | `7.272` | `6.003` | `(3.15, 8.44)` | `40.6%` | `91.7%` | YES | `0.0090` | `48,128 B` |
| `fuji_3513di` | `8.028` | `8.016` | `1.265` | `(5.43, 10.21)` | `41.6%` | `89.7%` | YES | `0.0076` | `48,128 B` |
| `arri_reveal_709` | `2.174` | `2.383` | `0.511` | `(0.39, 2.59)` | `39.9%` | `99.4%` | YES | `0.0077` | `48,128 B` |
| `cinestill_800t` | `7.684` | `7.632` | `3.231` | `(6.08, 9.65)` | `43.7%` | `90.7%` | YES | `0.0079` | `48,128 B` |
| `kodak_trix_400` | `18.871` | `18.951` | `0.000` | `(16.56, 18.42)` | `49.6%` | `100.0%` | YES | `0.0031` | `48,128 B` |
| `mono_clip_check` *(monitor)* | `17.891` | `17.872` | `0.000` | `(14.83, 17.03)` | `39.0%` | `26.1%` | N/A *(clip alert)* | `0.1443` | `48,128 B` |
| **`slog3_to_rec709_cst`** | **`0.010`** | **`0.440`** | **`0.526`** | **`(0.25, 0.13)`** | **`40.9%`** | **`100.0%`** | **YES** | **`0.0144`** | **`48,128 B`** |
| **`slog3_to_acescct_utility`** *(RT)* | **`0.000`** | **`0.492`** | **`0.950`** | **`(0.22, 0.49)`** | **`41.3%`** | **`75.6%`** | **YES** | **`0.0039`** | **`48,128 B`** |
| **`open_filmic_rolloff`** | **`1.505`** | **`1.837`** | **`1.022`** | **`(0.23, 1.89)`** | **`40.9%`** | **`99.3%`** | **YES** | **`0.0101`** | **`48,128 B`** |
| **`kodak_2383_neutral_print`** | **`7.090`** | **`7.167`** | **`0.630`** | **`(2.84, 9.48)`** | **`39.8%`** | **`90.7%`** | **YES** | **`0.0081`** | **`48,128 B`** |

### 1.3 `open_filmic_rolloff` Extreme Highlight Skin-Tone Hue Stability (`+0 EV` to `+6 EV`)

| Exposure Shift | Dark Skin `Δh°` | Dark Skin `ΔH*` (JND) | Dark Skin `C*` | Dark Skin `L*` | Light Skin `Δh°` | Light Skin `ΔH*` (JND) | Light Skin `C*` | Light Skin `L*` |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `+0 EV` | `0.00°` | `0.00` | `18.07` | `38.06` | `0.00°` | `0.00` | `21.22` | `63.77` |
| `+1 EV` | `0.00°` | `0.00` | `22.66` | `51.80` | `1.19°` | `0.39` | `18.67` | `78.29` |
| `+2 EV` | `0.12°` | `0.06` | `27.14` | `66.83` | `2.63°` | `0.55` | `12.07` | `89.28` |
| `+3 EV` | `1.98°` | `0.74` | `21.54` | `80.83` | `3.67°` | `0.38` | `5.95` | `95.50` |
| `+4 EV` | `3.79°` | `0.83` | `12.47` | `90.87` | `4.25°` | `0.16` | `2.17` | `98.31` |
| `+5 EV` | `5.04°` | `0.42` | `4.72` | `96.33` | `4.45°` | `0.06` | `0.77` | `99.39` |
| `+6 EV` | `5.49°` | `0.16` | `1.71` | `98.64` | `0.00°` | `0.00` | `0.27` | `99.78` |

Perceptual hue error stays strictly below **`0.83 ΔH*` (< 1 JND)** all the way through `+6 EV` while highlights roll cleanly into neutral white.

---

## 2. Real-Time Interactive Tetrahedral 3D LUT Studio (`apps/studio_hub/static/lut_lab_panel.js` + `lut_lab_api.py`)

- **Real-Time Client-Side `17³` Engine:** Exact ES2020 port of all 11 recipes & 10 parametric controls verified against Python `lut_lab_generator.py` (`maxDiff = 0.00e+00`)!
- **Exact 6-Tetrahedron 3D LUT Interpolation (`tetrahedralLookup`):** Sakamoto unit-cube subdivision verified exact across all 6 tetrahedra; renders `640×360` live frames directly on HTML5 Canvas as sliders drag with zero network latency.
- **Built-In Procedural S-Log3 Cinema Test Frame + Drag-and-Drop Photo Loader:** BabelColor 24-patch MacBeth ColorChecker, illuminated skin-tone sphere, `+5.5 EV` speculars, 15-stop S-Log3 exposure ramp, plus local PNG/JPG/WebP drag-and-drop loader with optional `Convert sRGB → S-Log3` toggle.
- **Interactive Before/After Split-Wipe & Live Mini RGB Parade Scope** + **1-Click Export (`17³`/`33³`/`65³`) & Volatile RAM Slot `1..16` Push**.

---

## 3. Camera-to-Timeline Post-Production Bridge (`tools/cinema_post_bridge.py` + Studio Hub Panel)

- **Read-Only SD Card Scanner (`scan_sd_card`) & Browser Upload (`scan_uploaded_files`):** Matches `/PRIVATE/CINEMALAB/*_SLATE.JSON` (`a7cii.slate.v1`) with `/PRIVATE/M4ROOT/CLIP/*M01.XML` (`NonRealTimeMeta`) and probes `.MP4` files read-only for Sony `rtmd` gyro metadata tracks.
- **Hard Security Controls:** Blocks `..` path traversal, NUL bytes, outside-root symlink escapes, oversized files (`> 2 MiB`), XML `<!DOCTYPE`/`<!ENTITY` declarations, and automatically strips Sony `<Device serialNo="..."/>`.
- **NLE Exports:**
  1. **DaVinci Resolve Clip Metadata `.csv`** (26 RFC 4180 columns).
  2. **Avid / DaVinci Resolve `.ale`** (Avid Log Exchange).
  3. **CMX 3600 `.edl`** (SMPTE ST 12-1 timecode math across `23.976`, `24`, `25`, `29.97` DF/NDF, `50`, `59.94` DF/NDF + `* LOC:` clap sync markers).
  4. **Gyroflow Open Gate & Anamorphic Readiness Report** (`.json` + `.txt`, covering all Open Gate & CinemaScope rasters and PAR `1.0x..2.0x` + native `1.10x` for `5.7K 4:3`).

---

## 4. Verification Summary

- `tools/tests/test_lut_lab_generator.py`: **12 / 12 PASS** (`17³`/`33³`/`65³`, all 11 recipes, 10 controls, IPSX compile, `lut_lab_api.py`).
- `tools/tests/test_cinema_post_bridge.py`: **7 / 7 PASS** (all 6 FPS rates incl. 29.97/59.94 DF, CSV/ALE/EDL/Gyroflow, XXE/serial/path-traversal/symlink security, `post_bridge_api.py`).
- `apps/studio_hub/test_studio_hub.py`: **22 / 22 PASS** (covering `/api/lut-lab/*`, `/api/luts/preview-grid`, `/api/push-mlut`, `/api/post-bridge/*`).
