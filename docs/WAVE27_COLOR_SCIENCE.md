# Wave 27 — Spectral Print-Film & Cinema Monitoring 20³ Hardware IPSX Engine (`mlut_ram_c2_v1` v4)

**Target Camera & Firmware:** Sony ILCE-7CM2 (a7C II) Ver. 2.01  
**Module:** `mlut_ram_c2_v1` v4 (`0` NAND/NVRAM writes, `0` `/usr/data/lut` writes, `0` `cpapp` writes, `0` float / `0` FP/SIMD / `0` `libm`, `0` ADRP, `0` LSE)  
**Hardware Execution:** BIONZ XR 20³ Hardware 3D IPSX Pipeline (**0.0 ms CPU overhead at 60 fps**, zero USB required for all 11 procedural cinema & monitoring LUTs)

---

## 1. Executive Summary

Wave 27 elevates Project a7C II's volatile-RAM Hardware 3D MLUT engine (`mlut_ram_c2_v1`) from v3 to **v4**, expanding zero-USB procedural cinema color science from 5 to **11 fixed-point Q28/Q30 hardware-evaluated 20³ S-Log3/S-Gamut3.Cine → Rec.709 IPSX LUTs** while preserving **100% binary and ABI compatibility** with:

- **All 16 Volatile RAM `.cube` Slots** (`libJit_mlut_usb_template.so` + `push_mlut_cube.py`, 1-step USB upload, 0 flash writes)
- **Tier A 0.0 ms Hardware IPSX Scopes (`MLSP` v1 peer bus @ `+0x0600`)** for `scope_osd_c2_v1` v4.1 — built-in IDs `0` (`EL Zone S-Log3`), `1` (`ARRI False Color`), `5` (`IRE Spectrum`), and `6` (`Astro Night Red`, `8,000/8,000` scotopic `G==0 && B==0`) are frozen bit-exact, and `MLUT_SCOPE_CMD_RESTORE` atomically restores all 11 built-ins and all 16 RAM slots.
- **Lock-Free `xpan_stills_c2_v1` HUD ABI (`dw[8]` @ `+0x20`)** — `d->active_row` (`0..26`) is decoupled from `d->active_mode` (`dw[8]`, always publishing `0..6` for Off/S-709/built-ins and `7..22` for `RAM #1..#16`).

To complement the in-camera hardware engine, Wave 27 also delivers:
1. An **independent external CIE ΔE2000 color-science metrology judge** (`verify_color_science_deltaE.py`) with ARM64 QEMU bit-exact cross-verification (`0 / 264,000` Q13 LSB diffs) and a clean-room `1280×960` perceptual swatch matrix PNG (`out/color_science_swatch_matrix.png`).
2. A **zero-dependency parametric 33³ / 17³ `.cube` Spectral LUT Lab generator** (`lut_lab_generator.py`), a 7-stock `33³` `.cube` cinema pack (`out/luts/`), unit tests (`test_lut_lab_generator.py`, 6/6 PASS), and a drop-in Studio Hub integration patch (`studio_hub_patch/`).

---

## 2. Architecture & 27-Row Native Menu Map

Donor leaf `0x059eca18` (`didx=0x0263`, `grp=602`, `sid=0x06d3`) natively owns **27 contiguous iconless RELRO rows** (`0x059d5f78..0x059d72df`, aliases `2590..2616`, immediately preceding `scope_osd` at `0x059d72e0`, with **0 collisions across all 137 peer `appFw.so` headers**). Because stock `LEAF_VA + 0x54` already equals `27`, the row count is enforced as a read-only guard (`kind=0`) rather than patched.

| Menu Row | Alias | Label | Engine Target | Notes |
|---:|---:|---|---|---|
| 0 | 2590 | `Off (Stock)` | Stock pass-through | Disables user LUT |
| 1 | 2591 | `S-709` | Stock Sony S-709 | Native Ver. 2.01 baseline |
| 2 | 2592 | `EL Zone S-Log3` | Built-in `0` | 15-stop Ed Lachman S-Log3 scale (`MLSP` Tier A) |
| 3 | 2593 | `ARRI False Color` | Built-in `1` | ARRI IRE false color (`MLSP` Tier A) |
| 4 | 2594 | `Kodak 2383 D65` | Built-in `2` | Subtractive CMY Beer-Lambert spectral print (D65) |
| 5 | 2595 | `ARRI Reveal 709` | Built-in `3` | Neutral Cine 709 with luminance-preserving highlight roll-off |
| 6 | 2596 | `Kodak Tri-X 400` | Built-in `4` | Panchromatic silver-gelatin B&W (`8,000/8,000` `R==G==B`) |
| 7 | 2597 | `Fujifilm 3513DI` | Built-in `8` | Subtractive CMY Beer-Lambert Fuji cinema print |
| 8 | 2598 | `CineStill 800T` | Built-in `9` | Tungsten 3200K night-shoulder print stock |
| 9 | 2599 | `2383 D55 [Next]` ↔ `MonoClip [Next]` | Dynamic Bank (`7` ↔ `10`) | Cycles `Kodak 2383 D55` (id `7`) and `Mono Clip Check` (id `10`) with live `ResourceManager::makeText` label update |
| 10–25 | 2600–2615 | `RAM Slot 01..16` | Volatile RAM `.cube` #1–#16 | USB-uploaded or SD-imported 20³ IPSX LUTs (`dw[8]=7..22`) |
| 26 | 2616 | `Import SD *.cube` | Read-only SD scanner | Loads `/PRIVATE/SONY/PRO/LUT/*.cube` into volatile RAM via pure-integer Q30 tetrahedral compiler |
| *(MLSP)* | — | `IRE Spectrum` | Built-in `5` | 11-band stepped IRE contour (`scope_osd` v4.1 Tier A peer) |
| *(MLSP)* | — | `Astro Night Red` | Built-in `6` | 650 nm scotopic night vision (`8,000/8,000` `G==0 && B==0`, Tier A peer) |

### Pure Fixed-Point Integer Photochemical Pipeline (`mlut_ram_block.c`)
- Compiled freestanding with `-mcpu=generic-fp_armv8-neon -mgeneral-regs-only -mno-outline-atomics`.
- **PIC Block Footprint:** `25,152 B` (`40` functions, `5,443` AArch64 instructions).
- **RX Cave:** `0x016566b0..0x0165672c` (`124 B`, `0 ADRP`, `0 LSE`, `0 FP/SIMD`) hooking `load_user_lut` (`0x03021228`), `lut_remove_bin` (`0x03021338`), and `get_is_bin_lut_table` (`0x02887b58`).
- **Mathematical Primitives:** Exact 64-bit integer `Q28` `log2` / `exp2` / `pow` / Beer-Lambert `10^(-D)` transmittance + subtractive CMY interlayer dye-coupling matrices (`M_neg` + `M_dye`), H&D logistic toe/shoulder density curves, and luminance-preserving highlight-gamut pull-in on `ARRI Reveal 709` preventing off-diagonal trilinear inversion dips.

---

## 3. Independent External CIE ΔE2000 Metrology & Proofs

Evaluated by `verify_color_science_deltaE.py` using the exact Sony Ver. 2.01 12-bit IPSX hardware trilinear interpolator (`tools/ipsx_cube_compiler.py`) against:
- **Sharma, Wu & Dalal (2005) CIEDE2000 reference check:** Pair #1 `2.0425` (exact), Pair #2 `2.8615` (exact).
- **ARM64 QEMU Binary Cross-Verification:** Executed compiled AArch64 `test_mlut_ram_v4_aarch64 --dump-builtins` under WSL2 `qemu-aarch64`, dumping all 11 × `48,128 B` hardware tables and comparing every Q13 R/G/B lattice node against `color_science_q28_ref.py`: **`0 / 264,000` Q13 LSB diffs (100% bit-exact)**.
- **24-Patch MacBeth ColorChecker** encoded in S-Gamut3.Cine / S-Log3 → evaluated through 20³ IPSX trilinear hardware grid → CIE L\*a\*b\* (D65) ΔE2000 vs Rec.709 reference.
- **15-Stop S-Log3 Exposure Ramp (`-7.0..+7.0 EV`, 141 samples at 0.1-stop increments):** verifies strict monotonicity and smooth second-derivative continuity (`Max |d²Y| < 0.015` = zero posterization/banding).

| ID | LUT Name | Mean ΔE00 | Max ΔE00 | Neutral ΔE00 | Neut Max C\* | Skin ΔE00 (Dark, Light) | 18% IRE | +6 EV IRE | 15-Stop Mono | Max \|d²Y\| | Hardware Proof / Badge |
|---:|---|---:|---:|---:|---:|---|---:|---:|:---:|---:|---|
| 0 | EL Zone S-Log3 | 33.89 | 67.67 | 28.29 | 62.13 | (51.73, 23.04) | 45.1% | 95.4% | Banded | 0.1295 | `15/15` zones on 20-pt lattice (`MLSP` Tier A) |
| 1 | ARRI False Color | 35.69 | 79.01 | 25.79 | 69.93 | (15.53, 16.43) | 60.5% | 33.0% | Banded | 0.0891 | 18% green + skin pink + clip red (`MLSP` Tier A) |
| **2** | **Kodak 2383 D65** | **6.79** | **15.50** | **5.67** | **1.46** | **(3.16, 8.90)** | **40.6%** | **91.6%** | **YES** | **0.0077** | Subtractive CMY print; neutral gray `C* < 1.5` |
| **3** | **ARRI Reveal 709** | **2.36** | **8.44** | **2.91** | **0.51** | **(0.34, 2.55)** | **39.9%** | **99.4%** | **YES** | **0.0077** | Colorimetric cinema 709 (`ΔE00 < 2.5`, `C* <= 0.51`) |
| **4** | **Kodak Tri-X 400** | **18.93** | **31.04** | **4.22** | **0.00** | (16.53, 18.42) | **49.5%** | **100.0%** | **YES** | **0.0030** | **`8,000/8,000` strictly achromatic (`R==G==B`)** |
| 5 | IRE Spectrum | 33.82 | 82.23 | 18.27 | 79.93 | (21.03, 22.68) | 64.4% | 85.0% | Banded | 0.0558 | 10 active HW contour bands across IPSX domain (`MLSP` Tier A) |
| **6** | **Astro Night Red** | 40.14 | 64.37 | 37.15 | 89.10 | (19.36, 32.09) | 14.3% | 19.1% | **YES** | **0.0007** | **`8,000/8,000` pure scotopic 650 nm (`G==0 && B==0, R>0`)** |
| **7** | **Kodak 2383 D55** | **7.27** | **15.20** | **6.62** | **6.02** | **(3.19, 8.40)** | **40.7%** | **91.8%** | **YES** | **0.0077** | Warm 5500K theatrical print balance (Row 9 Bank[0]) |
| **8** | **Fujifilm 3513DI** | **8.02** | **15.97** | **6.88** | **1.24** | **(5.50, 10.20)** | **41.7%** | **89.8%** | **YES** | **0.0065** | Subtractive CMY Fuji emerald/velvet print (`C* < 1.3`) |
| **9** | **CineStill 800T** | **7.64** | **14.99** | **6.90** | **3.19** | **(6.16, 9.65)** | **43.8%** | **90.8%** | **YES** | **0.0068** | Tungsten 3200K night-shoulder print stock |
| **10** | **Mono Clip Check** | 17.88 | 29.14 | 4.22 | **0.00** | (14.83, 17.04) | **39.0%** | 26.1%\* | Clip-Banded | 0.1409 | Cobalt `<3%` crush (`k=0..1`), pure mono `C*=0.00`, Crimson `>94%` clip (`k=17..19`) |

*\*On `Mono Clip Check`, `+6 EV` deliberately maps to crimson warning `(0xE8, 0x14, 0x28)` whose Rec.709 luminance Y is `26.1%`.*

Perceptual comparison render: `out/color_science_swatch_matrix.png` (`1280×960` RGB PNG, `38,755 B`, strictly `IHDR`/`IDAT`/`IEND` with `0` metadata chunks) and full per-patch L\*a\*b\*/ΔE2000 JSON: `out/color_science_metrics.json`.

---

## 4. Verification & Hardware-Safety Matrix

| Gate | Scope | Result |
|---|---|---|
| **Capstone ISA & ELF Audit** | PIC block (`25,152 B`), RX cave (`124 B`), L36/37/38 `.so`, USB template `.so` | **PASS** — `0` ADRP, `0` LSE, `0` FP/SIMD, `0` `pwrite64` in L36, `0` NVRAM, `0` `/usr/data/lut`, `0` forbidden license strings, `DT_SONAME=libJit.so`, `0` `DT_NEEDED`, `0` undef dynsyms, all `.so <= 55,808 B` (`<= 65,520 B`) |
| **Host x86_64 Pure-C Suite** | `test_mlut_ram_v2.c` (11 built-ins, Row 9 bank, 16 RAM slots, SD import, `MLSP` atomic restore, `dw[8]` HUD ABI) | **PASS** — `288,335` assertions PASSED |
| **WSL2 QEMU AArch64 Suite** | Static AArch64 `test_mlut_ram_v4_aarch64` under `qemu-aarch64` | **PASS** — `288,335` assertions PASSED |
| **ARM64 QEMU Metrology Cross-Verify** | Compiled AArch64 11 × 20³ IPSX binaries vs Python Q28 reference | **PASS** — `0 / 264,000` Q13 LSB diffs |
| **Cross-Module Collision Audit** | All `147` sites (`pb_s0=18`, `pb_ds=94`, `pb_ptr=33`, `pb_tree=2`) vs `137` peer `appFw.so` headers | **PASS** — `0` collisions |
| **`c2_level_run --selftest`** | L36, L37, L38 ELF loading & offline verification | **PASS** — `36/36` (L36), `36/36` (L37), `36/36` (L38) |
| **USB Template & Pusher Selftest** | `push_mlut_cube.py --selftest --template out/libJit_mlut_usb_template.so` | **PASS** — 17³ & 33³ stamping, CRC32, ct6 simulation |
| **Layer-1 WSL2 QEMU Full Lifecycle** | Apply (`26.59 ms`) → Re-Apply (`24.14 ms`) → 27-Row Callback + `28` `makeText` Labels → L36 Check (`24.89 ms`) → Menu Walker (`1,425` leaves / `5,867` rows / `0` warnings / `0` errors) → Put-Back (`26.11 ms`) | **PASS** — `all_ok=True`, `menu_walker.ok=True`, `appfw_text_restored=True`, `cp_diff_bytes=0`, `40.99 ms` callback phase |
| **LUT Lab Generator & Studio Hub API** | `test_lut_lab_generator.py` (all 7 recipes 17³ & 33³, IPSX compile, bounds/NaN/bool/header guards, Studio Hub REST API) + `node --check lut_lab_panel.js` | **PASS** — `6/6` unit tests PASS + JS syntax PASS |
| **Clean-Room 0-Leak & PNG Audit** | Full workspace text scan + PNG chunk inspection | **PASS** — `0` PII/path/serial/license leaks; PNG strictly `IHDR`/`IDAT`/`IEND` |

---

## 5. Parametric Spectral `.cube` LUT Lab & Studio Hub Patch

- **Generator:** `lut_lab_generator.py` — pure Python 3.10+ standard library (zero external dependencies), generating valid Adobe `.cube` files (`17³` or `33³`) across 7 cinema print/DP stocks (`kodak_2383_d65`, `kodak_2383_d55`, `fuji_3513di`, `arri_reveal_709`, `cinestill_800t`, `kodak_trix_400`, `mono_clip_check`) with 6 strictly validated parametric controls (`contrast`, `split_warmth`, `shadow_density`, `highlight_shoulder`, `saturation`, `exposure_ev`), rejecting booleans/NaN/Inf and sanitizing `TITLE` newlines.
- **Pre-Built 33³ Cinema Pack (`out/luts/`):** 7 ready-to-upload `33³` `.cube` LUTs (`~970 KB` each) validated against `hub_model.inspect_cube_text` and `ipsx_cube_compiler.compile_table_to_ipsx`.
- **Studio Hub Integration Patch (`studio_hub_patch/`):**
  - `lut_lab_api.py` — drop-in REST helper exposing `GET /api/lut-lab/recipes` and read-only `POST /api/lut-lab/generate`.
  - `lut_lab_panel.js` — vanilla ES2020 UI panel using safe DOM option construction and hooking straight into Studio Hub's `loadCubeText(cubeText, filename)` + `showToast(msg)`.
  - `STUDIO_HUB_LUT_LAB_INTEGRATION.md` — minimal copy/wire guide verified against `apps/studio_hub/{server.py,static/index.html,static/app.js}`.

---

## 6. Artifact Manifest (`wave27_color_science/out/`)

| Artifact | Bytes | SHA-256 |
|---|---:|---|
| `out/libJit_c2_level36_mlut_ram_c2_v1.so` | 39,504 | `ad55e35bcd070557501b3b1b22c6d1b28d3570af2a686d719ac34583d13d9d39` |
| `out/libJit_c2_level37_mlut_ram_c2_v1.so` | 41,664 | `22dcab0ab2a2d30cec7816dadcb1dfa265db5fbcf43210b708b7bf391606c0da` |
| `out/libJit_c2_level38_mlut_ram_c2_v1.so` | 41,256 | `ea9f511441e2fb0cc5649da77ea81284efe7014623829956d36a593adfdb4b2e` |
| `out/libJit_mlut_usb_template.so` | 55,808 | `79d6c124234eb14507da1c256e74e5bd9e254ae14374789fc143b6444f30cfb6` |
| `out/expected_pb_mlut_ram_c2_v1.h` | 186,320 | `3cc28a9c31940824c237703314ee9994dcc016ee14e71a3280645a8b918267c3` |
| `out/mlut_ram_c2_v1.json` | 4,000 | `975c550ef2f205d068bbd000afcfcf10d7ba82bdc76d8e6d7821d24ab45159b6` |
| `out/color_science_swatch_matrix.png` | 38,755 | `c90eeeeae5bc1f107cf955c3f770d3aa48ee5b15385deeab149d6046e7a73be2` |
| `out/color_science_metrics.json` | 75,053 | `65dcadeac00812095a852103c6482d4d7331ed5467e997cd35a890169ed0339e` |
| `out/luts/a7cii_arri_reveal_709_33.cube` | 970,583 | `ffbf56bfed38f1964ab9b43166996483c78d14c79acb6789d436ac51798bbb79` |
| `out/luts/a7cii_cinestill_800t_33.cube` | 970,581 | `244a0c362444b4e081d8479856769fad39b49593c9c003eaf346d370b8915e15` |
| `out/luts/a7cii_fuji_3513di_33.cube` | 970,579 | `2cfa0b4c7204f0c0c2b1d8c56ecf8493b927272fd4f21b4314ac69dd1ba40ebd` |
| `out/luts/a7cii_kodak_2383_d55_33.cube` | 970,586 | `27bf691dcbc0e53443327bb8eba9a5a21e43ed529f954c54d886e620eb521bf3` |
| `out/luts/a7cii_kodak_2383_d65_33.cube` | 970,581 | `137f8965564dc8aa315c5040fb980fad67d5264e2d3ab8cea6ca78a94c373e37` |
| `out/luts/a7cii_kodak_trix_400_33.cube` | 970,586 | `977724f1de2e21590953ad0e1d2533bd36c0ea84412daeb6cfacba91ebbb54a5` |
| `out/luts/a7cii_mono_clip_check_33.cube` | 970,583 | `01dd414feb489190e4df1cf12153f121ea92b25750db62640522900d8b14fdd8` |
