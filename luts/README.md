# 60fps Zero-Patch False Color Display LUTs (`.cube`)

These standard 33×33×33 `.cube` 3D LUTs run natively on the Sony **ILCE-7CM2 (a7C II)** through Sony's built-in **User LUT / Display LUT** pipeline — **requiring zero firmware or RAM patches** and running at full 60fps hardware latency on both the rear LCD and EVF.

> Because `Display LUT` applies only to monitoring (never baked into the recorded file when `Embed LUT File = Off` and `Log Shooting` is enabled), you can toggle instant False Color exposure checking on and off with a single button press while recording clean 10-bit S-Log3 footage.

## Included LUT Files

| File | Grid Size | Domain | Target Profile | Purpose |
| --- | --- | --- | --- | --- |
| [`a7cii_FalseColor_SLOG3.cube`](a7cii_FalseColor_SLOG3.cube) | `33×33×33` | `0.0..1.0` | **S-Log3 / S-Gamut3.Cine** | Stop-calibrated False Color matched to Sony's S-Log3 curve (`41% IRE = 18%` middle grey, `52% IRE = +1 EV` skin, `94% IRE =` highlight clip). |
| [`a7cii_FalseColor_REC709.cube`](a7cii_FalseColor_REC709.cube) | `33×33×33` | `0.0..1.0` | **Rec.709 / Standard / S-Cinetone** | ARRI-style Rec.709 IRE exposure bands (`38–42%` middle grey, `52–56%` skin tone, `97–100%` clip). |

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
