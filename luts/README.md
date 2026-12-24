# 60fps Zero-Patch Spectral Print Film & False Color Display LUTs (`.cube`)

These standard 33×33×33 `.cube` 3D LUTs run natively on the Sony **ILCE-7CM2 (a7C II)** through Sony's built-in **User LUT / Display LUT** pipeline — **requiring zero firmware or RAM patches** and running at full 60fps hardware latency on both the rear LCD and EVF. They can also be pushed directly into the 16-slot volatile RAM MLUT pool via `tools/push_mlut_cube.py` or Cinema Lab Studio Hub.

> Because `Display LUT` applies only to monitoring (never baked into the recorded file when `Embed LUT File = Off` and `Log Shooting` is enabled), you can toggle instant cinema print looks or False Color exposure checking on and off with a single button press while recording clean 10-bit S-Log3 footage.

## Included LUT Files (`19 × 33³` `.cube`)

| File | Grid Size | Domain | Target Profile | Purpose |
| --- | --- | --- | --- | --- |
| [`a7cii_kodak_2383_d65.cube`](a7cii_kodak_2383_d65.cube) | `33×33×33` | `0.0..1.0` | **S-Log3 / S-Gamut3.Cine** | Wave 27 colorimetric Kodak 2383 D65 cinema print emulation (calibrated skin + cyan/amber split). |
| [`a7cii_kodak_2383_d55.cube`](a7cii_kodak_2383_d55.cube) | `33×33×33` | `0.0..1.0` | **S-Log3 / S-Gamut3.Cine** | Wave 27 warm-whitepoint Kodak 2383 D55 theatrical print curve. |
| [`a7cii_fuji_3513di.cube`](a7cii_fuji_3513di.cube) | `33×33×33` | `0.0..1.0` | **S-Log3 / S-Gamut3.Cine** | Wave 27 Fujifilm 3513DI print emulation (emerald foliage, clean cool highlights). |
| [`a7cii_arri_reveal_709.cube`](a7cii_arri_reveal_709.cube) | `33×33×33` | `0.0..1.0` | **S-Log3 / S-Gamut3.Cine** | Wave 27 neutral cinema Rec.709 monitoring transform with gentle highlight roll-off. |
| [`a7cii_cinestill_800t.cube`](a7cii_cinestill_800t.cube) | `33×33×33` | `0.0..1.0` | **S-Log3 / S-Gamut3.Cine** | Wave 27 tungsten 800T night look with rich teal shadows and warm speculars. |
| [`a7cii_kodak_trix_400.cube`](a7cii_kodak_trix_400.cube) | `33×33×33` | `0.0..1.0` | **S-Log3 / S-Gamut3.Cine** | Wave 27 classic monochrome Tri-X 400 tonal response (strict neutral `R=G=B`). |
| [`a7cii_mono_clip_check.cube`](a7cii_mono_clip_check.cube) | `33×33×33` | `0.0..1.0` | **S-Log3 / S-Gamut3.Cine** | Wave 27 monochrome contrast monitoring with vivid red highlight & blue shadow clip alerts. |
| [`a7cii_FalseColor_SLOG3.cube`](a7cii_FalseColor_SLOG3.cube) | `33×33×33` | `0.0..1.0` | **S-Log3 / S-Gamut3.Cine** | Stop-calibrated False Color matched to Sony's S-Log3 curve (`41% IRE = 18%` middle grey, `52% IRE = +1 EV` skin, `94% IRE =` highlight clip). |
| [`a7cii_FalseColor_REC709.cube`](a7cii_FalseColor_REC709.cube) | `33×33×33` | `0.0..1.0` | **Rec.709 / Standard / S-Cinetone** | ARRI-style Rec.709 IRE exposure bands (`38–42%` middle grey, `52–56%` skin tone, `97–100%` clip). |
| [`a7cii_slog3_to_rec709_cst_33.cube`](a7cii_slog3_to_rec709_cst_33.cube) | `33×33×33` | `0.0..1.0` | **S-Log3 / S-Gamut3.Cine** | Exact S-Log3 / S-Gamut3.Cine → Rec.709 colorimetric CST with smooth highlight knee. |
| [`a7cii_slog3_to_acescct_utility_33.cube`](a7cii_slog3_to_acescct_utility_33.cube) | `33×33×33` | `0.0..1.0` | **S-Log3 / S-Gamut3.Cine** | S-Log3 / S-Gamut3.Cine → ACEScct grading-space utility transform. |
| [`a7cii_open_filmic_rolloff_33.cube`](a7cii_open_filmic_rolloff_33.cube) | `33×33×33` | `0.0..1.0` | **S-Log3 / S-Gamut3.Cine** | Open Filmic perceptual highlight roll-off protecting skin hue into `+5 EV`. |
| [`a7cii_kodak_2383_neutral_print_33.cube`](a7cii_kodak_2383_neutral_print_33.cube) | `33×33×33` | `0.0..1.0` | **S-Log3 / S-Gamut3.Cine** | Balanced D60 Kodak 2383 Neutral Print reference stock. |
| [`a7cii_Mono_25A_Red_SLOG3.cube`](a7cii_Mono_25A_Red_SLOG3.cube) | `33×33×33` | `0.0..1.0` | **S-Log3 / S-Gamut3.Cine** | **Wave 32** Kodak Wratten `#25A` Red optical B&W filter — dramatic dark skies, luminous skin, strict `R=G=B`. |
| [`a7cii_Mono_21_Orange_SLOG3.cube`](a7cii_Mono_21_Orange_SLOG3.cube) | `33×33×33` | `0.0..1.0` | **S-Log3 / S-Gamut3.Cine** | **Wave 32** Kodak Wratten `#21` Orange optical B&W filter — crisp street/architectural haze cut. |
| [`a7cii_Mono_8_Yellow_SLOG3.cube`](a7cii_Mono_8_Yellow_SLOG3.cube) | `33×33×33` | `0.0..1.0` | **S-Log3 / S-Gamut3.Cine** | **Wave 32** Kodak Wratten `#8` Yellow optical B&W filter — classic orthochromatic tonal separation. |
| [`a7cii_Mono_11_Green_SLOG3.cube`](a7cii_Mono_11_Green_SLOG3.cube) | `33×33×33` | `0.0..1.0` | **S-Log3 / S-Gamut3.Cine** | **Wave 32** Kodak Wratten `#11` Green optical B&W filter — rich foliage and flattering outdoor portraits. |
| [`a7cii_ZoneSystem_IX_SLOG3.cube`](a7cii_ZoneSystem_IX_SLOG3.cube) | `33×33×33` | `0.0..1.0` | **S-Log3 / S-Gamut3.Cine** | **Wave 32** Ansel Adams Zone System `I–X` quantized 1-stop B&W exposure monitor LUT (`Zone V = 18%` grey). |
| [`a7cii_RAW_Headroom_SLOG3.cube`](a7cii_RAW_Headroom_SLOG3.cube) | `33×33×33` | `0.0..1.0` | **S-Log3 / S-Gamut3.Cine** | **Wave 32** 14-Bit RAW Headroom ETTR monitor LUT highlighting true sensor clip vs. S-Log3 roll-off. |

## Color Scale Reference

### `a7cii_FalseColor_SLOG3.cube` (S-Log3 Stop-Mapped)

| Color | Hex | S-Log3 IRE Range | Exposure Meaning |
| --- | --- | --- | --- |
| **Purple** | `#5B0080` | `< 10%` | Black crush (`< -3.5 EV`) |
| **Deep Blue** | `#0028C8` | `10% – 20%` | Deep shadow (`~ -3 EV`) |
| **Cyan** | `#00A8E8` | `20% – 30%` | Shadow (`~ -2 EV`) |
| **Monochrome** | Neutral luma | `30% – 38%` | Lower midtone (`-1 EV`) |
| **Green** | `#22C55E` | `38% – 44%` | **18% Middle Grey (`41% IRE`)** |
| **Monochrome** | Neutral luma | `44% – 49%` | Midtone |
| **Pink** | `#F472B6` | `49% – 55%` | **Skin Tone / `+1 EV` (`52% IRE`)** |
| **Monochrome** | Neutral luma | `55% – 82%` | Upper midtones / bright highlights |
| **Yellow** | `#FACC15` | `82% – 92%` | Highlight roll-off warning |
| **Red** | `#EF2020` | `92% – 100%` | **S-Log3 Sensor Clip (`>= 94% IRE`)** |

### `a7cii_FalseColor_REC709.cube` (ARRI-Style Rec.709 IRE)

| Color | Hex | Rec.709 IRE Range | Exposure Meaning |
| --- | --- | --- | --- |
| **Purple** | `#6B0099` | `< 2.5%` | Black clip |
| **Blue** | `#0033DD` | `2.5% – 10%` | Deep shadow |
| **Cyan** | `#00B8E6` | `10% – 20%` | Shadow |
| **Monochrome** | Neutral luma | `20% – 38%` | Lower midtone |
| **Green** | `#22C55E` | `38% – 42%` | **18% Middle Grey** |
| **Monochrome** | Neutral luma | `42% – 52%` | Midtone |
| **Pink** | `#F472B6` | `52% – 56%` | **Skin Tone** |
| **Monochrome** | Neutral luma | `56% – 90%` | Bright midtones / highlights |
| **Yellow** | `#FACC15` | `90% – 97%` | Highlight warning |
| **Red** | `#EF2020` | `97% – 100%` | **White Clip** |

## Installation on Camera (Works on 100% Stock Ver. 2.01)

1. Format an SD card in-camera (or locate the existing `PRIVATE` folder on your card).
2. Copy both `.cube` files to:
   ```text
   <SD_CARD>/PRIVATE/SONY/PRO/LUT/a7cii_FalseColor_SLOG3.cube
   <SD_CARD>/PRIVATE/SONY/PRO/LUT/a7cii_FalseColor_REC709.cube
   ```
3. On the a7C II, open:
   **`MENU -> Exposure/Color -> Color/Tone -> Manage User LUTs`**
   and import each `.cube` file into a User LUT slot (e.g., `User1` for your monitoring Rec.709 LUT, `User2` for `a7cii_FalseColor_SLOG3`).
4. Enable monitoring-only LUT display:
   - **`MENU -> Shooting -> Image Quality/Rec -> Log Shooting Setting -> Log Shooting`**: `On (Flexible ISO)` *(or `Cine EI` / `Cine EI Quick` when running the RAM suite)*
   - **`Display LUT`**: `On`
   - **`Embed LUT File`**: `Off` *(if unlocked via `fx3_pack_c2_v2`)* — keeps your recorded clips pure S-Log3 with no baked LUT.
5. **1-Button False Color Toggle:** Assign **`Select LUT`** and/or **`Display LUT Switch`** to a Movie Custom Key (`MENU -> Setup -> Operation Customize -> Custom Key/Dial Set. (Movie)`) so you can flip instantaneously between your normal Rec.709 look and False Color during any take.

## Relationship to Hardware `MLUT_FCD` & Live Waveform Research

These `.cube` files were generated from the exact same stop-mapping model implemented in [`tools/src/waveform_fc_core.c`](../tools/src/waveform_fc_core.c). For details on Sony's BIONZ XR `MLUT_FCD` hardware block and why stock firmware does not ship native Waveform or False Color UI menus, see [`docs/HONEST_NO_GOS_AND_LIMITS.md`](../docs/HONEST_NO_GOS_AND_LIMITS.md#e-waveform--false-color-osd-architecture-vs-display-lut).
