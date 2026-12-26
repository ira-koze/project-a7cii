[Project a7C II](../README.md) / [Guides](../docs/README.md)

# Monitoring LUTs

These 19 color lookup tables work with Sony’s **Manage User LUTs** feature. You can preview a look or check exposure without loading Cinema Lab tools. Each file is a 33 × 33 × 33 `.cube`.

## Pick a starting point

| For this image | Start with |
| --- | --- |
| S-Log3 footage that looks flat | [S-Log3 to Rec.709](a7cii_slog3_to_rec709_cst_33.cube) |
| A film print preview | [Neutral 2383](a7cii_kodak_2383_neutral_print_33.cube) |
| Checking exposure on a log signal | [S-Log3 false color](a7cii_FalseColor_SLOG3.cube) |
| Checking exposure on a Rec.709 signal | [Rec.709 false color](a7cii_FalseColor_REC709.cube) |

## Load a LUT

1. Select a linked file and use GitHub’s **Download raw file** action. Keep the `.cube` extension.
2. Back up the card. Copy the file to `PRIVATE/SONY/PRO/LUT/` on an existing camera-formatted SD card.
3. On the camera, go to **Exposure/Color → Color/Tone → Manage User LUTs**. Import into an available user slot.
4. Match the LUT to the input profile. For S-Log3 monitoring, check Log Shooting and turn **Display LUT** on. For monitoring only, keep **Embed LUT File** off if available.
5. Record and review a short clip. To compare quickly, assign **Display LUT Switch** to a custom key.

## Full collection

All entries below expect S-Log3 / S-Gamut3.Cine unless marked Rec.709.

<details>
<summary>Film and color (8)</summary>

- [Kodak 2383 · D65](a7cii_kodak_2383_d65_33.cube)
- [Kodak 2383 · D55](a7cii_kodak_2383_d55_33.cube)
- [Fuji 3513DI](a7cii_fuji_3513di_33.cube)
- [ARRI-style 709](a7cii_arri_reveal_709_33.cube)
- [CineStill 800T](a7cii_cinestill_800t_33.cube)
- [Tri-X 400](a7cii_kodak_trix_400_33.cube)
- [Open filmic roll-off](a7cii_open_filmic_rolloff_33.cube)
- [Neutral print 2383](a7cii_kodak_2383_neutral_print_33.cube)

</details>

<details>
<summary>Exposure and utility (7)</summary>

- [Monochrome clip check](a7cii_mono_clip_check_33.cube)
- [False color · S-Log3](a7cii_FalseColor_SLOG3.cube)
- [False color · Rec.709](a7cii_FalseColor_REC709.cube)
- [S-Log3 to Rec.709](a7cii_slog3_to_rec709_cst_33.cube)
- [S-Log3 to ACEScct](a7cii_slog3_to_acescct_utility_33.cube)
- [Zone System I–X](a7cii_ZoneSystem_IX_SLOG3.cube)
- [RAW headroom](a7cii_RAW_Headroom_SLOG3.cube)

</details>

<details>
<summary>Monochrome filters (4)</summary>

- [Red 25A](a7cii_Mono_25A_Red_SLOG3.cube)
- [Orange 21](a7cii_Mono_21_Orange_SLOG3.cube)
- [Yellow 8](a7cii_Mono_8_Yellow_SLOG3.cube)
- [Green 11](a7cii_Mono_11_Green_SLOG3.cube)

</details>

<details>
<summary>Read the S-Log3 and Rec.709 color scales</summary>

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

</details>

[Display research](../docs/WAVE27_COLOR_SCIENCE.md) · [Black and white filters](../docs/WAVE32_STILL_TO_LUT_AND_VFX_BRIDGE.md) · [Exposure tools](../docs/FIELD_GUIDE.md)
