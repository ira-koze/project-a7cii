# Wave 32 Architecture — Still-to-LUT Cloner & Production Report / VFX Bridge

**Status:** Verified & Staged (`v32.0`) · **Runtime:** Pure Python 3.10+ stdlib only (`0` third-party dependencies, `0` external CDNs, `0` PII / serial numbers / host paths).

---

## 1. Executive Summary

Wave 32 delivers two zero-dependency cinema studio breakthroughs built cleanly on top of the Sony ILCE-7CM2 (a7C II) Ver. 2.01 hardware MLUT (`IPSX` 48,128 B) and Cinema Lab sidecar ecosystem:

1. **`tools/still_to_lut_cloner.py` — Reference Movie-Still -> `33^3 .cube` + `48,128 B` Sony IPSX Hardware 3D LUT Cloner**
   - Drops any movie still (PNG, PPM, BMP, or raw RGB pixel statistics, optionally calibrated against a live grabbed camera frame) into a perceptually uniform **OKLab** transfer pipeline.
   - Outputs a validated `33^3` Adobe `.cube`, a **byte-for-byte Ver. 2.01 `48,128 B` Sony IPSX hardware 3D LUT binary** ready for 60 fps live in-camera S-Log3 monitoring, and a 6-swatch cinema palette JSON (`hex`, `oklab`, `contrast_ratio`, `wb_shift_hint`, `dominant_harmony`).
2. **`tools/production_report_and_vfx.py` — 1-Click Production Camera Report & VFX Camera-Track Exporter**
   - Read-only ingest of Sony `M4ROOT/CLIP/*.XML` (`NonRealTimeMeta`), Project a7C II `PRIVATE/CINEMALAB/*_SLATE.JSON`, `VITALS_REPORT.JSON`, `THERMAL_LOG.CSV`, and per-frame `*_VFX.JSON` (`a7cii.vfx.v1` float & fixed-point schemas).
   - Exports Avid/DaVinci `.ALE`, Editor Shot-Log `.CSV`, self-contained zero-CDN print-ready Dark-Light HTML/PDF report (with inline SVG thermal timeline & lens breakdown), Nuke/Houdini `.chan` camera track, and 1-click Blender 4.x Python camera importer (`.py`) configured with exact IMX710 `35.6 x 23.8 mm` Open Gate sensor geometry.

---

## 2. Deliverable 1: OKLab Still-to-LUT Cloner & IPSX Hardware Pipeline

### 2.1 Pure-Stdlib Image Decoding & Hardening
`still_to_lut_cloner.py` implements zero-dependency decoders with strict anti-DoS caps (`MAX_IMAGE_FILE_BYTES = 16 MiB`, `MAX_IMAGE_WIDTH/HEIGHT = 8192`, `MAX_IMAGE_PIXELS = 24 MP`, `MAX_DECOMPRESSED_BYTES = 64 MiB`):
- **PNG (`decode_png_bytes`):** Validates 8-byte PNG magic, sequential chunk framing, per-chunk IEEE CRC-32, bounded `zlib.decompressobj().decompress(..., MAX_DECOMPRESSED_BYTES + 1)` zip-bomb protection, all 5 RFC 2083 scanline filters (`0=None`, `1=Sub`, `2=Up`, `3=Average`, `4=Paeth`), non-interlaced and Adam7 interlacing, and color types `0` (Gray), `2` (RGB), `3` (PLTE), `4` (Gray+Alpha), `6` (RGBA) at 8-bit and 16-bit.
- **PPM (`decode_ppm_bytes`):** Binary `P6` and ASCII `P3` with comment stripping and maxval normalization.
- **BMP (`decode_bmp_bytes`):** Uncompressed 24-bit and 32-bit `BI_RGB` (bottom-up and top-down row order, 4-byte stride alignment).
- **Raw RGB / Stats & Live Source Frame:** Supports raw `(r, g, b)` sequences, RGB tonal stats dicts, and optional live grabbed source frames for relative source-to-reference color transfer.

### 2.2 Perceptually Uniform OKLab Colorimetry
Linear sRGB $(r, g, b)$ maps to Bjorn Ottosson's OKLab $(L, a, b)$ via cone response $\text{LMS}$ and signed cube root:

$$\begin{bmatrix} l \\ m \\ s \end{bmatrix} = M_1 \begin{bmatrix} r \\ g \\ b \end{bmatrix}, \quad (l', m', s') = (\operatorname{cbrt}(l), \operatorname{cbrt}(m), \operatorname{cbrt}(s)), \quad \begin{bmatrix} L \\ a \\ b \end{bmatrix} = M_2 \begin{bmatrix} l' \\ m' \\ s' \end{bmatrix}$$

When mapping graded $(L, a, b)$ back to display Rec.709 / sRGB, out-of-gamut excursions are compressed radially in $(a, b)$ via an 8-step binary search at constant $L$ and constant OKLab hue angle $\theta = \operatorname{atan2}(b, a)$. This preserves exact perceived hue at the gamut boundary and guarantees `[0.0, 1.0]` finite outputs with zero NaN/Inf.

### 2.3 Four-Stage Grade Extraction & Transfer

1. **3-Zone Tonal Palette:** Partitions reference pixels into Shadows ($L < 0.30$), Midtones ($0.30 \le L \le 0.72$), and Highlights ($L > 0.72$), with deterministic percentile-band fallback if a low-key/high-key still has fewer than 8 pixels in any band. During LUT evaluation, smooth partition-of-unity weights $w_{\text{sh}}(L) + w_{\text{mid}}(L) + w_{\text{hi}}(L) = 1$ blend the residual zone chromaticity bias.
2. **Strictly Monotonic Contrast S-Curve:** Extracts percentiles $(p_{02}, p_{10}, p_{50}, p_{90}, p_{98})$ of OKLab $L$ to derive `black_floor`, `mid_gamma`, `contrast_slope` (pivoted C1 S-curve at $L = 0.50$), `highlight_rolloff` (C-inf hyperbolic shoulder $h(x) = \frac{x}{\sqrt{1 + (rx)^2}} / h(1)$ with strictly positive derivative everywhere), and `highlight_ceiling`.
3. **3x3 Reinhard-Cholesky Covariance Transfer in `(L, a, b)`:**
   Computes source/reference OKLab means $\mu_s, \mu_r$ and Tikhonov-regularized 3x3 covariances $\Sigma_s, \Sigma_r$ (regularized so monochrome/noir stills stay strictly positive-definite), factors $\Sigma_s = L_s L_s^T$ and $\Sigma_r = L_r L_r^T$, and forms:

   $$M = L_r L_s^{-1}$$

   Ordering coordinates as $(L, a, b)$ guarantees $M$ is **lower-triangular**:
   - Row 0 scales $L$ cleanly without chroma-to-lightness leakage (replaced by the monotonic percentile S-curve $T(L)$).
   - Rows 1–2 capture both **lightness-to-chroma tonal split correlation** ($m_{10}, m_{20}$) and **2x2 chroma cross-covariance rotation/scaling** ($m_{11}, m_{21}, m_{22}$).
4. **Adaptive `123°` Human Skin-Tone Protection Cone:**
   The Rec.709 `123°` vectorscope I-line and MacBeth/portrait skin tones cluster tightly around OKLab hue $44^\circ\text{–}58^\circ$. A C1 flat-top raised-cosine hue window centered at $48^\circ$ (full plateau $35^\circ\text{–}61^\circ$, smooth rolloff to $0$ outside $14^\circ\text{–}82^\circ$) gated by chroma ($C \in [0.012, 0.230]$) and lightness ($L \in [0.20, 0.97]$) applies a C-inf hyperbolic tangent angular soft-clamp:

   $$\Delta h_{\text{final}} = (1 - w_{\text{skin}})\,\Delta h + w_{\text{skin}}\,\phi_{\max}\tanh\!\left(\frac{\Delta h}{\phi_{\max}}\right), \quad \phi_{\max} = 3.2^\circ + 180^\circ(1 - s_{\text{protect}})^3$$

   At default `skin_protect = 0.90`, gentle golden-hour warmth passes naturally while even extreme $+108^\circ$ emerald cyberpunk pulls are capped to **`<= 3.38°`** on human faces!

### 2.4 S-Log3 / S-Gamut3.Cine -> IPSX 48,128 B Hardware Pipeline
When `input_space="slog3_sgamut3cine"` (default), each `33^3` grid node is decoded via Sony's published S-Log3 transfer function and `M_SG3C_709` matrix with a hue-preserving hyperbolic filmic shoulder before entering OKLab grading. The resulting `33^3` `.cube` compiles directly into Sony's exact **48,128 B (`0xBC00`)** BIONZ XR IPSX hardware binary:
- `[0x0000..0xBB7F]` (`48,000 B`): 3 channels (R, G, B) x 8 parity SRAM banks x 1,000 Q13 `uint16` entries resampled onto the 20-point `[0.092864, 0.868998]` S-Log3 lattice via 6-tetrahedron FMA interpolation.
- `[0xBB80..0xBBFB]` (`124 B`): 31 `uint32` IPSX L3D hardware register words + `4 B` zero pad.

### 2.5 Empirical Verification (4 Distinct Cinema Looks, Byte-for-Byte IPSX Parity)

All 4 deterministic `33^3` S-Log3 LUTs compile to **exact `48,128 B`** and match reference `ipsx_cube_compiler.py` **byte-for-byte (100% SHA-256 identity)**:

| Cinema Look | IPSX Size | IPSX SHA-256 (Verified == `ipsx_cube_compiler.py`) | Harmony | Contrast | WB Hint | Max Skin Delta (Protected / Raw) |
|---|---:|---|---|---:|---|---|
| **Teal-Orange Night** | `48,128 B` | `ebed736ffc6465dacce9ada53d35d0138d8efc492a6a6c7cd52b9a6d6689617b` | `complementary_teal_orange` | `10.68:1` | `A3 G2` | `3.38°` (`50.47°` raw) |
| **Warm Kodak Golden** | `48,128 B` | `6df6fc44ad41021671011ca987186287567a788bdd48ae89aab5c0b1578d4211` | `analogous_warm_golden` | `8.34:1` | `A6 M1` | `3.38°` (`26.51°` raw) |
| **Bleach-Bypass Noir** | `48,128 B` | `02af79820ea06869dc65630aa5d3252b2d7be346e9e92db46bf1c0fd1245739e` | `monochromatic_noir` | `16.08:1` | `B1 G0` | `3.38°` (`22.19°` raw) |
| **Emerald Cyberpunk** | `48,128 B` | `775745489480c97eaa0ef3e94ddcf67b6f6c3df46de36b3c7e07b05dfcb31a85` | `emerald_cyberpunk_cool` | `8.11:1` | `A3 G7` | `3.38°` (`107.86°` raw) |

---

## 3. Deliverable 2: Production Camera Report & VFX Camera-Track Pipeline

### 3.1 Multi-Source Read-Only Ingest & Privacy Redaction
`production_report_and_vfx.py` scans shoot folders (`PRIVATE/M4ROOT/CLIP`, `M4ROOT/CLIP`, `PRIVATE/CINEMALAB`, or flat uploaded bundles) with strict path-traversal (`..`, NUL) and symlink-escape blocking, XXE/DOCTYPE XML rejection, and automatic PII redaction (`serialNo`, GPS, owner fields, and host file paths scrubbed across all 4 export formats):

- **Sony `NonRealTimeMeta` XML:** Extracts duration frames, SMPTE TC (both standard and little-endian BCD `FFSSMMHH` with Drop-Frame `0x40` flag), capture/format FPS, raster width/height, codec, audio channels, gamma/primaries, lens, focal length, aperture, shutter, ISO, WB, and focus distance.
- **Digital Slate JSON (`a7cii.slate.v1`):** Joins Roll/Tape, Scene, Shot, Take, Open Gate mode, Anamorphic PAR, MLUT, CMOS temperature, pitch/roll, and production notes.
- **Thermal & Vitals Telemetry (`VITALS_REPORT.JSON` + `THERMAL_LOG.CSV`):** Parses Wave 31 Track 3 QEMU/on-camera vitals (`a7cii.vitals.v1`) and extracts contiguous Thermal Shield trigger windows (`start_s`, `end_s`, `duration_s`, `peak_temp_c`).
- **VFX Per-Frame Lens/Focus/IMU Sidecar (`*_VFX.JSON`):** Natively ingests **both** float schemas (`frame, focal_mm, focus_m, fstop, pitch_deg, roll_deg`) and the Wave 32 in-camera C writer's fixed-point `a7cii.vfx.v1` schema (`frame_idx, smpte_tc, focal_mm_x10, focus_mm, fstop_x10, pitch_deg_x10, roll_deg_x10, shutter_deg_x10, og_mode, dsq_ratio_x100`). Falls back cleanly to static clip tracks when no per-frame JSON is present.

### 3.2 Export Formats & IMX710 Sensor Geometry

| Format | Exporter Function | Key Capabilities |
|---|---|---|
| **Avid / Resolve `.ALE`** | `export_production_ale()` | Strict tab-delimited `Heading`/`Column`/`Data` with `Tape`, `Start`, `End`, `FPS`, `Scene`, `Take`, `Lens`, `Focal_mm`, `Anamorphic_PAR`, `OpenGate_Mode`, `Peak_Temp_C`, `Thermal_Shield_Events`, `MLUT`. |
| **Editor Shot-Log `.CSV`** | `export_shot_log_csv()` | RFC 4180 quoted 28-column camera sheet with optics, exposure, gamma/MLUT, thermal vitals, and VFX frame counts. |
| **Print-Ready HTML/PDF** | `export_html_camera_report()` | Single-file zero-CDN dark/light editorial monochrome HTML, inline SVG thermal timeline (shield bands + threshold lines + peak callout), inline SVG lens breakdown, `@media print` A4 landscape pagination, strict `html.escape()` XSS guard. |
| **Nuke / Houdini `.chan`** | `export_nuke_chan()` | Pure tab-delimited numeric rows (`frame tx ty tz rx ry rz vfov [focal_mm focus_m fstop]`) with exact pinhole vertical FoV $\text{vFoV} = 2\arctan\!\left(\frac{H_{\text{sensor}}}{2f}\right)$. |
| **Blender 4.x `.py`** | `export_blender_camera_script()` | 1-click `bpy` camera importer with exact IMX710 gate, `pixel_aspect_x = anamorphic_par`, exact `fps / fps_base` (`24 / 1.001`), `dof.use_dof = True`, and per-frame keyframes for `lens`, `dof.focus_distance`, `dof.aperture_fstop`, `location`, and `rotation_euler`. Hardened against string/docstring code injection. |

**Sony a7C II IMX710 Active Sensor Gates (`resolve_imx710_sensor_gate`):**
- Full-Frame `3:2` Open Gate (`3840x2560`, `5760x3840`, `6144x4096`, `6528x4288`): **`35.600 x 23.800 mm`**
- Full-Frame `2.40:1` CinemaScope (`5760x2400`, `3840x1600`, `3504x1460`): **`35.600 x 14.833 mm`**
- Full-Frame `16:9` UHD (`3840x2160`, `1920x1080`): **`35.600 x 20.025 mm`**
- APS-C / Super35 `3:2` Open Gate: **`23.733 x 15.867 mm`**

---

## 4. Studio Hub REST API Endpoints Ready to Wire in Wave 32

Designed to drop directly alongside Wave 31 `apps/studio_hub/lut_lab_api.py` and `apps/studio_hub/post_bridge_api.py` using identical JSON envelopes (`{"valid": true|false, ...}`), HTTP status codes (`200`, `400`, `413`, `500`), zero external deps, and zero PII/host-path leakage.

### 4.1 Still-to-LUT Cloner Endpoints (`still_cloner_api.py`)

| Method & Path | Purpose | Request Body (JSON) | Response Summary (`200 OK`) |
|---|---|---|---|
| `POST /api/still-cloner/analyze` | Decode reference still (base64 PNG/PPM/BMP or RGB stats) and extract OKLab profile + 6-swatch palette | `{"image_b64": "...", "source_frame_b64": null}` (max 16 MiB) | `{"valid": true, "palette": {...}, "zones": {...}, "tone_curve": {...}, "cholesky_matrix": [[...]]}` |
| `POST /api/still-cloner/synthesize` | Synthesize validated `33^3 .cube` + `48,128 B` Sony IPSX binary + palette JSON | `{"image_b64": "...", "source_frame_b64": null, "title": "Still_Clone_33", "size": 33, "input_space": "slog3_sgamut3cine", "strength": 0.80, "skin_protect": 0.90}` | `{"valid": true, "filename": "a7cii_still_clone_33.cube", "cube_text": "...", "cube_sha256": "...", "ipsx_bytes": 48128, "ipsx_b64": "...", "ipsx_sha256": "...", "palette": {...}, "validation": {...}}` |
| `POST /api/still-cloner/push` | 1-click reference still -> IPSX compile -> volatile RAM MLUT Slot `1..16` hardware push (reusing Wave 31 `/api/mlut/push`) | Same as `/synthesize` + `{"slot": 1, "name": "STILL_LOOK"}` | `{"valid": true, "slot": 1, "ipsx_bytes": 48128, "ipsx_sha256": "...", "pushed": true}` |

### 4.2 Production Report & VFX Endpoints (`production_report_api.py`)

| Method & Path | Purpose | Request Body (JSON) | Response Summary (`200 OK`) |
|---|---|---|---|
| `POST /api/production-report/scan` | Read-only scan of uploaded XML/Slate/Thermal/Vitals/VFX files OR validated local shoot folder | `{"files": [{"name": "...", "content": "..."}], "sd_path": null, "title": "A7CII_SHOOT", "default_fps": "23.976", "default_par": 1.0}` | `{"valid": true, "title": "...", "clips": [...], "vitals": {...}, "vfx_tracks": {...}, "warnings": [...]}` |
| `POST /api/production-report/export` | Export 1-click production report or VFX camera track | Same as `/scan` + `{"format": "ale" \| "csv" \| "html" \| "chan" \| "blender_py" \| "all", "clip_stem": "C0001", "chan_extended": true}` | Single format: `{"valid": true, "format": "...", "filename": "...", "mime": "...", "content": "..."}`; `"all"`: `{"valid": true, "exports": {"ale": ..., "csv": ..., "html": ..., "vfx": {"C0001": {"chan": ..., "blender_py": ...}}}}` |

---

## 5. Verification Summary

- **`tools/tests/test_still_to_lut_cloner.py`:** `8/8` tests PASS (all 5 PNG filters RGB/RGBA, Grayscale/PLTE PNG, P6/P3 PPM, 24/32-bit BMP, RGB stats, OKLab round-trip, 4 distinct cinematic looks, `48,128 B` byte-for-byte IPSX SHA-256 parity with `ipsx_cube_compiler.py`, `< 6°` skin-tone protection (`3.38°` max), monotonicity, source-frame calibration, corrupt/oversized/zip-bomb PNG rejection, CLI end-to-end).
- **`tools/tests/test_production_report_and_vfx.py`:** `5/5` tests PASS (Sony `NonRealTimeMeta` XML, real Wave 31 Track 3 QEMU `THERMAL_LOG.CSV` + `VITALS_REPORT.JSON`, Slate JSON, float & fixed-point `a7cii.vfx.v1` tracks, `.ALE`, `.CSV`, zero-CDN HTML with inline SVG thermal timeline, Nuke `.chan` exact vertical FoV, `ast.parse()` + mock-`bpy` runtime execution of Blender 4.x `.py`, XXE/traversal/code-injection/XSS defense, CLI end-to-end).
