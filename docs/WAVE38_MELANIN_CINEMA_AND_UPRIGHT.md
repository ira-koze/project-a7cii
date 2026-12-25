# Wave 38: Inclusive Skin-Tone / Melanin Cinema Science & Leica M11 Automatic Upright Perspective Metadata

Target hardware: **Sony ILCE-7CM2 (a7C II, Firmware Ver. `2.01`, ARMv8.0-A Cortex-A53)**  
Persistence boundary: **100% volatile RAM & non-destructive SD sidecar files — 0 NAND writes, 0 NVRAM writes**

---

## 1. Architecture & Safety Invariants

Both runtime modules (`melanin_tone_c2_v1` and the Wave 38 `xpan_stills_c2_v1` update) obey all Project a7C II Ver. `2.01` runtime safety contracts:

- **Zero Flash / NVRAM Writes:** No calls to Sony backup/NVRAM APIs and no `LICENSE_TYPE_*` tokens; camera returns to 100% stock on cold boot or Level 38 Put-Back.
- **ARMv8.0-A Freestanding PIC:** Pure integer C11 compiled with `-mcpu=cortex_a53-fp_armv8-neon -mgeneral-regs-only -mno-outline-atomics`. Verified by Capstone disassembly: `0` ADRP, `0` ARMv8.1 LSE atomics, `0` FP/SIMD registers, `0` `R_AARCH64_ABS64` / Section `1B` internal pointers, `DT_SONAME=libJit.so`, `<= 65,520 B` per `.so`.
- **UI-Thread Safety:** Lock-free `mltn_get()` / `xpan_get()` perform zero syscalls, zero DMM allocations, and zero DMA on UI poll/paint.
- **Read-Only DMA & Strict 0-NAND SD I/O:** PRC L1 live-view sampling uses `sen_dma_transfer(dir == 0)` strictly read-only with `/dev/mem` (`O_RDONLY|O_SYNC`) physical mapping and cooperative `scope_dmm_yield` (`DMYL`). XMP sidecar emission uses `libInfraFsys.so` validated strictly against `/dev/mmca` and `/dev/mmcb` mount masks (failing closed on any non-SD drive).

---

## 2. Module 1: `melanin_tone_c2_v1` (`--melanin-lab`)

### 2.1 Disjoint Ver. `2.01` Resource Allocation
- **Donor Leaf:** `didx = 0x002A`, `LEAF_VA = 0x05AE2770`, `sid = 0x051B` (unique owner, stock `en9 = 0`, native `stmv = 0x0101`, `scr = (0x02E1, 0x04B7)`).
- **Exclusive Rows (8):** `0x05ABE678..0x05ABEC37` (aliases `200..207`, sole-owned, all pointers `R_AARCH64_RELATIVE` in `PT_GNU_RELRO`, iconless `0xFFFFFFFF`, 0 collisions across all existing `expected_pb_*.h` headers).
- **Peer & Toast Integration:** `UX_SRC_MLTN = 47u` on the shared `UXMB` v1 toast bus; lock-free peer state block tagged `'MLTN'` (`0x4E544C4D`) at `H.data + 0x0200`.

### 2.2 Menu Modes (8 Rows)

| Row | Alias | Label | Pipeline | Purpose |
|---:|---:|---|---|---|
| 0 | 200 | `Off` | Volatile restore | Restores snapshotted stock `SEL_LUT`/`DISP_LUT`/slot-14 metadata, stops Spot worker, frees 48 KB IPSX buffer |
| 1 | 201 | `MST 1-10 False Color (Rec.709)` | 0 ms HW IPSX 3D MLUT | Inclusive exposure zones for Rec.709 monitoring & mixed-complexion two-shots |
| 2 | 202 | `MST 1-10 False Color (S-Log3)` | 0 ms HW IPSX 3D MLUT | Inclusive exposure zones calibrated for S-Log3 (41% mid-gray curve) |
| 3 | 203 | `LUT: Melanin Luminous 500T` | 0 ms HW IPSX 3D MLUT | Vision3 500T shadow-richness, LED green-olive suppression, golden-amber specular roll-off |
| 4 | 204 | `LUT: Deep Umber Portra` | 0 ms HW IPSX 3D MLUT | Warm golden-red undertone separation & sunlit contrast for `MST 6-10` portraits |
| 5 | 205 | `LUT: Mixed-Tone Balanced` | 0 ms HW IPSX 3D MLUT | Dual-slope DR balance for mixed-skin frames (`MST 1-3` + `MST 8-10` together) |
| 6 | 206 | `LUT: Studio Velvet (No-Ash)` | 0 ms HW IPSX 3D MLUT | Deep studio shadows with zero green/gray chalkiness & luminous cheekbone roll-off |
| 7 | 207 | `Sheen + Shadow Meter (Spot)` | RO PRC L1 DMA + `UXMB` | Live center-spot `IRE`, `MST` band, specular `p95` sheen, shadow `p05` floor, and `dEV` contrast spread |

### 2.3 Monk Skin Tone (`MST 1-10`) Exposure Band Calibration

| Band | Rec.709 (IRE) | S-Log3 (%) | False-Color Key (RGB8) | Cinematographic Role |
|---|---:|---:|---|---|
| Shadow Crush Risk | `< 18` | `< 24` | Deep Violet `(76, 18, 128)` | Warns before deep melanin texture falls into noise floor |
| Melanin Floor Guard | `18 - 22` | `24 - 28` | Indigo `(38, 66, 198)` | Last recoverable shadow boundary for `MST 9-10` |
| `MST 8-10` Deep Key | `22 - 38` | `28 - 40` | Amber / Bronze `(198, 122, 34)` | Ideal key exposure locus for deep melanin complexions |
| `MST 5-7` Mid-Deep Key | `38 - 50` | `40 - 48` | Warm Gold `(242, 194, 52)` | Ideal key exposure locus for medium-deep complexions |
| Specular Sheen Zone | `50 - 64` | `48 - 55` | Champagne / Pink `(244, 176, 192)` | Cheekbone & brow specular reflection control zone |
| `MST 1-4` Light Key | `64 - 74` | `55 - 62` | Pale Peach `(252, 224, 184)` | Simultaneous key target for fair skin in mixed two-shots |
| Neutral Context | `74 - 94` | `62 - 90` | Monochrome Luma | Keeps background luminance readable without clutter |
| Highlight Clip | `> 94` | `> 90` | Crimson `(236, 28, 36)` | Hard highlight clip alarm |

**Embed-LUT Recording Guard:** Before uploading either False Color mode (Rows 1 or 2) to the hardware MLUT pipeline, `melanin_tone_block.c` verifies `APPFW_EMBED_LUT_OFF` (`0x07E6E4C0`) == `1` (`OFF`). If Embed LUT is `ON` (`0`), the upload is refused with `MLTN_ERR_EMBED_GUARD` and a warning toast (`MELANIN · TURN OFF EMBED LUT FOR FC`) so false color is never accidentally baked into recorded video.

### 2.4 Pure-Integer Q28 Color Science & Hardware IPSX Upload
All 6 LUT modes are synthesized directly in fixed-point Q28 integer arithmetic (`melanin_tone_core.h`) into Sony's exact `48,128 B` (`0xBC00`) 20x20x20 8-bank Q13 hardware IPSX binary format (and verified via 33x33x33 tetrahedral compilation in unit tests):

1. **Scene Transform:** S-Log3 EOTF -> S-Gamut3.Cine-to-Linear-Rec.709 matrix with AMPAS C1 gamut compression.
2. **Filmic Shoulder & Soft Chroma Ceiling:** Luminance tone map `y_tm = y / (1 + y^p)^(1/p)` with a soft highlight chroma ceiling `y_tm + 0.70 * (1 - y_tm)` that prevents harsh single-channel red clipping on sunlit skin highlights while preserving strict neutral-ramp monotonicity.
3. **Anti-Green/Olive Shadow Neutralizer:** Targets LED/fluorescent excess green `g_exc = G - (0.54*R + 0.46*B)` across dark skin shadows (`0.01 < Y < 0.54`, full strength `0.04..0.35`) with smooth black-point fade so `(0,0,0)` maps to exact `(0,0,0)` (zero ashy black lift).
4. **Umber Preservation & Specular Sheen Roll-Off:** Smooth melanin hue-locus mask shifts deep undertones toward warm mahogany/umber (`18-32 deg` CIELAB locus) and applies headroom-safe golden-amber roll-off (`pr += k * (1 - pr)`) on bright skin speculars.
5. **Volatile Hardware Upload:** Uses Ver. `2.01` `appFw.so` MLUT DMM/IPC entrypoints (`0x03020F70`, `0x030210C8`, PID `0x4155` @ `0x034CFAC8`, `SetVfxMlutParam` @ `0x034C6418`, `SetBasePic` @ `0x034CFA48`, `SetApplyLut` @ `0x034CFA08`, `VideoSetDispLut` @ `0x034C6398`) into dedicated volatile User LUT slot `14` (`select_lut = 17`). Prior volatile `SEL_LUT`, `DISP_LUT`, and slot-14 metadata are snapshotted on first engage and restored bit-for-bit on `Off` and Level 38 Put-Back (`mltn_putback` @ `H+0x34`).

### 2.5 Row 7 Sheen + Shadow Spot Meter
Samples 8 horizontal stripes across the active PRC L1 YUV422 frame (`dir == 0` read-only across Bank 1 Linux DRAM `/dev/mem` and Banks 2/3 5G/8G CP DRAM, yielding cooperatively to `scope_osd` via `DMYL`), computes center-spot median (`p50`), specular highlight (`p95`), and frame shadow floor (`p05`) IRE along with linearized mixed-tone contrast spread (`dEV = log2(L_sheen / L_spot)`), and posts concise live telemetry to the `UXMB` toast bus and `'MLTN'` peer struct.

---

## 3. Module 2: Leica M11 Automatic Upright Perspective Metadata (`xpan_stills_c2_v1`)

### 3.1 Ver. `2.01` Live 2-Axis IMU & Optics Sampling
`xpan_stills_c2_v1` preserves 100% of its `struct data` (`+0x00..+0x0FFF`, exact 4096 B page), `UXMB@+0x38`, all 11 OffBitmap peer compositor hooks, and all 9 Wave 35 custom crop ratios.

Inside the off-stack 8 KB anonymous `struct xpan_xmp_ext` worker page, `xpan_xmp_worker_main()` samples prologue-verified Ver. `2.01` `appFw.so` telemetry:
- **Roll (`PRM 0x0F92`, whole degrees `[0..359]`):** getter `0x0287A598` -> RAM offset `0x07E82758` (verified in `appFw.so` `0x02668d94..0x02668da4`, normalized `[0..359]` -> `[-179..+180]` deg and scaled `* 10` to tenths)
- **Pitch (`PRM 0x0F93`, signed whole degrees `[-180..+180]`):** getter `0x0287A5C0` -> RAM offset `0x07E82778` (verified in `appFw.so` `0x02668e28`, scaled `* 10` to tenths)
- **IMU Invalid Flag (`PRM 0x02D1`):** getter `0x02861BFC` -> RAM offset `0x07E66A50` (`0` = valid; non-zero cleanly skips Upright emission)
- **35mm-Equivalent Focal Length:** getter `0x028805A8` -> RAM offset `0x07EAF728` (`0.1 mm` raw units normalized via `xpan_normalize_raw_telem()` `(raw + 5) / 10` for `[40..20000]`) + APS-C mode `0x07E6E9A8` (`f35 = apsc ? (f * 3 + 1) / 2 : f`, defaulting to `35 mm` on unchipped manual lenses)

On shutter release onset (`last_still_stat == 0 && st != 0`), the worker latches the exposure-moment pitch, roll, and focal length for up to 30 ticks (3.0 s) until the newly written `.ARW` finishes flushing to SD, preventing post-shot camera tilt from corrupting the recorded perspective metadata.

### 3.2 Pure-Integer Projective Perspective Math
1. **Horizon Leveling (`crs:PerspectiveRotate`):** Wraps roll into `(-180.0, +180.0]` deg, folds around the nearest 90 deg cardinal orientation (so vertical portrait shots level accurately relative to portrait vertical), negates the camera tilt, and clamps safely to `[-10.0, +10.0]` deg.
2. **Converging Verticals (`crs:PerspectiveVertical`):** Evaluates a Q12 pure-integer Maclaurin series `tan(x) = x + x^3/3 + 2x^5/15` over clamped pitch `[-45.0, +45.0]` deg and scales inversely with 35mm focal length (`f35` clamped `[12..200]` mm):
   ```text
   PerspectiveVertical = clamp(-round(tan(pitch) * 3600 / f35), -100, +100)
   ```
   Tilting upward at architecture (`pitch > 0`) yields a negative vertical correction (widening converging tops), with stronger correction at wide focal lengths (`16mm` > `24mm` > `35mm` > `50mm`).

### 3.3 Emitted Adobe Lightroom / Camera Raw XMP Tags
Written atomically (`XPAN_TMP.XMP` -> basename-only `Fsys_Rename`) alongside each captured `.ARW` strictly on `/dev/mmca` or `/dev/mmcb`:
- `xmlns:aux="http://ns.adobe.com/exif/1.0/aux/"`
- `crs:UprightVersion="151388160"`
- `crs:UprightTransformCount="6"`
- `crs:PerspectiveRotate="<deg>"` (signed tenths, clamped `[-10.0, +10.0]`)
- `crs:PerspectiveVertical="<int>"` (`-100..+100`)
- `crs:UprightFocalLength35mm="<mm>"`
- `exif:CameraElevationAngle="<pitch_deg>"`
- `aux:CameraPitchDeg="<pitch_deg>"`
- `aux:CameraRollDeg="<roll_deg>"`

---

## 4. Real-Tone Melanin SOOC Recipes & `.cube` Export (`tools/sooc_recipe_studio.py`)

Four scientifically calibrated `melanin_real_tone` recipes were added to `BUILTIN_RECIPES`, all with `fade = 0` and `shadow_lift = 0.0` (zero chalky black lift), validated DRO levels (`DRO_MODES`), anti-green shadow neutralization, headroom-safe golden-amber specular sheen, and full `33^3` `.cube` + `48,128 B` IPSX `.bin` export:

| Recipe ID | Creative Look | WB | WB Shift | DRO | Contrast / Hi / Sh / Clarity | Target Use |
|---|---|---|---|---|---|---|
| `melanin_luminous_500t` | `FL` (Roll B) | `5600K` | `A2 / M1` | `Lv2` | `+1 / -2 / +2 / -1` | Vision3 500T cinema look, LED olive-cast cleanup, golden specular sheen |
| `deep_umber_portra` | `PT` | `5800K` | `A3 / M1` | `Lv3` | `0 / -3 / +3 / -1` | Sunlit `MST 6-10` portrait separation with rich warm undertones |
| `mixed_tone_balanced` | `VV2` | `AWB Amb (5500K)` | `A1 / M1` | `Lv4` | `-1 / -4 / +4 / -1` | Mixed-complexion frames (`MST 1-3` + `MST 8-10` balanced simultaneously) |
| `studio_velvet_no_ash` | `IN` | `5400K` | `A1 / M2` | `Lv1` | `+2 / -2 / -1 / +1` | High-contrast studio portraits with deep neutral-velvet blacks |

### CLI Usage
```bash
python -B tools/sooc_recipe_studio.py list
python -B tools/sooc_recipe_studio.py build-pack \
  --out ./out_melanin_sooc \
  --recipes melanin_luminous_500t deep_umber_portra mixed_tone_balanced studio_velvet_no_ash \
  --lut-size 33
python -B tools/sooc_recipe_studio.py validate ./out_melanin_sooc
```

---

## 5. Verification Matrix

- **`melanin_tone_c2_v1`:**
  - Host x86_64 Zig Clang + Ubuntu WSL `gcc -O2 -Wall -Wextra -Werror` + WSL2 QEMU AArch64 (`cortex-a53`): `227/227` PASS (`0` failures).
  - Capstone PIC & ELF audit: `0` ADRP, `0` LSE, `0` FP/SIMD, `0` `R_AARCH64_ABS64`/Section `1B` ptrs, `0` NVRAM/NAND, lock-free `mltn_get()`, `3/3` RO `dir == 0` DMA.
  - Binary sizes: L36 `35,576 B`, L37 `37,168 B`, L38 `36,920 B` (`<= 65,520 B`), `DT_SONAME=libJit.so`.
  - `c2_level_run --selftest`: L36 `36/36`, L37 `36/36`, L38 `36/36` PASS.
  - Layer-1 QEMU Coexistence (`xpan_cp` + `mlut_ram` + `scope_osd` + `xpan_stills` + `melanin_tone`): `all_ok=True`, `menu_walker ok`, `live_leaf_leaks=0/962`, `didx=0x002a` `8/8` transitions & `8/8` runtime labels, clean L38/L17 Put-Back.
- **`xpan_stills_c2_v1` (with Leica M11 Upright XMP):**
  - Host x86_64 Zig Clang + Ubuntu WSL `gcc -O2 -Wall -Wextra -Werror` + WSL2 QEMU AArch64 (`cortex-a53`): `71,228/71,228` PASS (`0` failures, covering all 9 custom crops, 0-NAND `Fsys`, roll cardinal folding/clamping, focal-length projective vertical math, and Ver. `2.01` IMU getter prologues).
  - Capstone PIC & ELF audit: `50,400 B` (`114` funcs, `10,586` insns, `0` ADRP, `0` LSE, `0` FP/SIMD, `0` `R_AARCH64_ABS64`/RELATIVE across `875` relocs, `0` `svc` in `xpan_get`/`hud_get`, `0` NVRAM, `UXMB@+0x38` OK).
  - Binary sizes: L36 `63,112 B`, L37 `65,320 B`, L38 `64,800 B` (`<= 65,520 B`), `DT_SONAME=libJit.so`.
  - `c2_level_run --selftest`: L36 `36/36`, L37 `36/36`, L38 `36/36` PASS.
  - Cross-module collision audit: `0` overlaps across `147` peer `appFw.so` headers + full Layer-1 QEMU Coexistence PASS.
- **`tools/sooc_recipe_studio.py`:**
  - `tools/tests/test_sooc_recipe_studio.py`: `7/7` PASS (`0` regressions on all 8 existing recipes; full `33^3` `.cube` + `48,128 B` IPSX `.bin` + DRO + anti-green/sheen/mixed-tone proofs PASS).
- **Global Collision Audit (`tools/audit_all_collisions.py`):**
  - Verified with both staged `helper_pp` directories (`0` Section `1B` ptrs, `0` collisions across all profiles & headers).
