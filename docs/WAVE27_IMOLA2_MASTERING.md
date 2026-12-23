# Wave 27 — Imola2 Hardware Video Codec Mastering (`av-cam.bin` + MIPS32 SPU)

**Target:** Sony ILCE-7CM2 (A7C II), Firmware Ver. 2.01 (`av-cam.bin` AArch64 RTOS @ phys `0x401000000`, KVA `0xffffffc001000000`; `vcd_firmware_imola2.bin` MIPS32-LE SPU @ VA `0x80000000 + offset`; `libmpr.so` AArch64 userspace)  
**Deliverable:** `imola_cinema_master_c2_v1` (`--imola-master`, Levels 19/20, `0 B` RX cave, `0 B` CP footprint, 100% Wake-Heal compatible, `0` NAND/NVRAM writes, `0` paid commercial license flag touches)  
**Short-GOP Verdict:** `imola_short_gop_c2_v1` **intentionally NOT shipped** — blocked by 6 binary-proven firmware/VBV/muxer constraints documented in Section 5.

---

## 1. Executive Summary & Critical Wave 25 Audit Finding

Full disassembly of `av-cam.bin` (`imola_common_api_enc_handler::enc_start` `0x21c348..0x21dd60`, `create_imola_enc_start_param` `0x21e6a4..0x21f32c`, `imola_enc_param.cpp` `0x2426b8..0x242860`, `imola_enc_qos_param.cpp` `0x2451a8..0x245988`) alongside the MIPS32-LE Imola2 SPU firmware (`vcd_firmware_imola2.bin`: `cmd_check.cxx`, `cmd_check_depend_param.cxx`, `cmd_adaptor_venc.cxx`, `venc_param_hevc.cxx`, `venc_param_avc.cxx`, `venc_scaling_matrix_hevc.cxx`, `venc_deblk_hevc.cxx`, `venc_deblk_avc.cxx`, `venc_qscale.cxx`, `venc_cmd_hevc.cxx`) revealed four foundational truths about Sony's Imola2 hardware encoder:

1. **Wave 25 `imola_tune_grain_c2_v1` (`0x21ed28/30/38`) Actually Targeted HEVC VUI Color Metadata, NOT SAO/DBF:**
   - At `0x21ea74`, `create_imola_enc_start_param` calls `0x277d90` to write 6 VUI color metadata bytes (`VFullRange`, `ColourDesc`, `ColourPrim`, `TransferChar`, `MatrixCoeffs`, `ChromaLoc`) to `[sp+0x48..0x4d]`.
   - `0x21ed28`, `0x21ed30`, and `0x21ed38` load `[sp+0x49..0x4b]` (`w10`) and store to `[x8+0x2d/2e/2f]` = `enc_config + 0x59/5a/5b` — which the SPU (`0x18df60..0x18dfa8`) emits as HEVC VUI `colour_description_present_flag`, `colour_primaries`, and `transfer_characteristics`, **not** `HevcSaoMode`, `DbfAlphaValue`, or `DbfBetaValue`.
   - Wave 27 `imola_cinema_master_c2_v1` leaves `0x21ed18..0x21ed4c` completely untouched (0 collision) and patches the **true** hardware scaling-matrix and RC-table SAO/DBF control paths.
2. **True Mathematically Flat `16x16` Quantization (`SM_NONE`) in Both HEVC and H.264/AVC via One 4-Byte Instruction (`0x242794`):**
   - Stock `av-cam.bin` sets `set_matrix_table = 2` (`0x242794: mov w24, #2`), selecting SPU `SM_ADAPT_1` (or `SM_PQ_ADAPT`), whose ROM scaling matrices (`0x2031d8..0x20e8f0`) aggressively roll off high spatial frequencies up to weight `255` (~21× coarser quantization than flat `16`), deadzoning fine 35mm grain and micro-texture.
   - Patching `0x242794` from `mov w24, #2` (`f8031f32`) to `mov w24, wzr` (`f8031f2a`) passes `set_matrix_table = 0` to the SPU, which selects **`SM_NONE`** in **both** `venc_param_hevc.cxx` (`0x0f5d88 -> 0x0f5e9c -> $s0+0x54`, vtable `0x8023fed8`) and `venc_param_avc.cxx` (`0x1166a8 -> 0x11672c -> $s0+0x80`), clearing `sps_scaling_list_enabled_flag` / `seq_scaling_matrix_present_flag` for exact flat `16x16` quantization across every 4×4/8×8/16×16/32×32 transform in XAVC HS, XAVC S, and XAVC S-I!
3. **True `HevcSaoMode = 0` + Manual `DbfAlpha = -6` + `DbfBeta = -6` via the 26-Row Imola2 RC Table (`0x3e291c`):**
   - `create_imola_enc_start_param` (`0x21f220..0x21f248`) copies `0x118` bytes from `0x3e291c + rc_idx * 0x118` into `enc_config + 0x88..0x19f`, unpacked by SPU `rc_tbl_unpack` (`0x18ee08..0x18f5d0`) into `$rc`.
   - Patching the 8 active movie rows (`AVC rows 0, 2` and `HEVC rows 18..23`) sets `auto_dbf = 0`, `DbfAlpha = -6` (`0xfa`), `DbfBeta = -6` (`0xfa`), and clears all 3 SAO flags (`0x00070000 -> 0` in rows `22..23`: SPS + slice luma + slice chroma), while leaving XAVC S-I All-Intra native `DBF OFF` (`rows 1, 10, 12, 13`) and HEIF still photography (`rows 24..25`) 100% untouched.
4. **Why Stock S-Log3 Shadow AQ & `MinQp` Are Deliberately Preserved:**
   - Every HEVC movie row (`18..23`) and 10-bit AVC row (`0..2`) **already** uses `MinQp = -12` (`0xf4`, exact 10-bit hardware floor `QP' = 0`) and has `row+0x9c` bit 15 (`0x8000`) set, enabling SPU dynamic gamma/bit-depth `aid_th` AQ selection (`0x198080..0x198378`) that automatically loads dedicated S-Log3/HLG/10-bit shadow-preserving activity threshold tables (`modes 4..8, 11..15` in SPU ROM `0x2398b4/914/974`). Overriding `aid_th` statically would disable dynamic S-Log3 gamma tracking.

---

## 2. Complete `av-cam.bin` + SPU Imola2 Encoder Parameter Map

### 2.1 `av-cam.bin` Encoder Tables & `create_imola_enc_start_param`

| Component | `av-cam.bin` Offset | Structure / Role |
|---|---|---|
| `imola_enc_param` (`set_matrix_table`) | `0x2426b8..0x242860` | Calls `0x228d3c` / `0x228d64` (movie codec bitmasks); sets `[x19, #3] = set_matrix_table` (`2` stock -> **`0` patched @ `0x242794`**) |
| `imola_common_api_enc_handler::enc_start` | `0x21c348..0x21dd60` | Builds Imola2 IPC start packet (`start_req` byte `+5` = `set_matrix_table`) and `enc_config` |
| `create_imola_enc_start_param` | `0x21e6a4..0x21f32c` | Populates `enc_config` from selected table row (`[x21+0xdff8]` AVC / `[x21+0xe000]` HEVC) and copies `0x118 B` RC row via `0x21f220..0x21f248` |
| `imola_enc_qos_param` | `0x2451a8..0x245988` | Active only when streaming QoS `[x19+0xc] != 0`; never touches scaling matrix, SAO, or DBF |
| AVC Mode Table | `0x3a9c1c..0x3c121c` | `374` rows × `0x100 B`; `row+0xfa` = `rc_idx ∈ {0, 1, 2, 10, 12, 13}`; `M/N/Nd` at `+0x9b/+0x9c/+0x9e` |
| HEVC Mode Table | `0x3c121c..0x3d4f1c` | `317` rows × `0x100 B`; `row+0xfa` = `rc_idx ∈ {18, 19, 20, 21, 22}`; `M/N/Nd` at `+0x97/+0x98/+0x9a` |
| HEIF Still Table | `0x3d4f1c..0x3e291c` | `218` rows × `0x100 B`; `row+0xfa` = `rc_idx ∈ {24, 25}` (`mode = 0x16`, untouched!) |
| **Imola2 RC Table** | **`0x3e291c..0x3e458c`** | **`26` rows (`0..25`) × `0x118 B`; sole xref `0x21f220`; ZERO collisions across 273 peer headers** |

### 2.2 Complete RC Table (`0x3e291c`, stride `0x118`) Usage & Field Layout

Verified directly from SPU `rc_tbl_unpack` (`0x18ee08..0x18f5d0`), `venc_deblk_hevc.cxx` (`0x0fcd30..0x0fce40`), `venc_deblk_avc.cxx` (`0x11c67c..0x11c73c`), `venc_qscale.cxx` (`0x09a860..0x09b2fc`), and `venc_cmd_hevc.cxx` (`0x15f090..0x15f1c0`):

| RC Row Offset | Unpacked `$rc` | Hardware Meaning & Legal Clamp |
|---|---|---|
| `+0x20` byte 0 | `0x27($rc)` | `MinQp` (signed `i8`): `-12` (`0xf4`) in all 10-bit HEVC/AVC rows (`QP'=0` lossless floor); `0` in 8-bit rows `15..16` |
| `+0x20` bytes 3..1 | `0x24..0x26($rc)` | `MaxQpI / MaxQpP / MaxQpB`: `(46, 45, 40)` on rows `18, 19, 22, 23`; `(51, 51, 51)` on high-rate rows `20, 21` (VBV guard) |
| `+0x24`, `+0x28` | `0x28..0x2f($rc)` | Per-picture-type QP delta bounds (`-4,-4 / +4,+4` on rows `18, 19, 22, 23`; `0` on `20, 21` for strict 60p/120p VBV) |
| **`+0x50` byte 3** | **`0x54($rc)`** | `dbf_raw`: bits `[1:0]` = `DbfMode` (`0`=ON, `1`=OFF, `2`=no-cross-slice); bit `[2]` = `auto_dbf` (`1`=SPU overrides Alpha/Beta; **`0`=honor manual Alpha/Beta**) |
| **`+0x50` byte 2** | **`0x55($rc)`** | **`DbfAlphaValue`** (`tc_offset_div2` / `slice_alpha_c0_offset_div2`), signed `i8`, SPU-clamped `[-6, +6]` (`0x0fcd54..64`, `0x11c6f8..11c724`) |
| `+0x50` bytes 1..0 | `0x56..0x57($rc)` | Secondary DBF/QP offset (`0xf8, 0xf8` = `-8, -8`, clamped `[-12, +12]` in AVC, preserved verbatim) |
| `+0x8c..0x9f` | `0x90..0xa1($rc)` | Activity AQ `aid_th` (18 bytes -> HW `0x9c0($s0)+0x3c..0x4d`); `+0x9c` bit 15 (`0x8000`) enables dynamic S-Log3/HLG ROM table selection (`0x19815c..0x198378`) |
| `+0xb8..0xba` | `0xbd..0xbf($rc)` | Chroma QP override (`0xbd != 0` disables override; stock `0x01, 0, 0` = neutral chroma QP) |
| **`+0xf8` bits `[18:16]`** | **`0xfc($rc)` `[13:15]`** | **`HevcSaoMode`**: bit 18 = `sps_sao_enabled_flag`, bit 17 = `slice_sao_luma_flag`, bit 16 = `slice_sao_chroma_flag` (`0x18f4fc..0x18f52c`) |
| **`+0xf8` byte 0** | **`0xff($rc)`** | **`DbfBetaValue`** (`beta_offset_div2` / `slice_beta_offset_div2`), signed `i8`, SPU-clamped `[-6, +6]` (`0x0fce18..28`, `0x11c72c..38`) |

### 2.3 Exact SPU MIPS32 Proof (`vcd_firmware_imola2.bin`, 26/26 Capstone-Verified)

- **`cmd_check.cxx` (`0x191278..0x191600`) & `cmd_check_depend_param.cxx` (`0x1931f0`, `0x193d48`)**: Only verify 64-byte alignment (`andi 0x3f`) and D-cache flush (`cache 0x19`); **zero** rejection of `set_matrix_table == 0`, `HevcSaoMode == 0`, `auto_dbf == 0`, or `DbfAlpha/DbfBeta == -6`.
- **HEVC `SM_NONE` (`0x18dc7c..0x18dca4` -> `0x0f5d88..0x0f5ea4`)**:
  - `0x18dc7c: lbu $v1, 5($s5)` (`set_matrix_table == 0`) -> `0x18dca0: sw $zero, 0x9c($s0)` and clears `0x94($s0)[3:0]`.
  - `0x0f5d88: lw $v1, 0x68($s1)` (`0`) -> `0x0f5e9c: beqz $v1, 0x800f5e80; 0x0f5ea0: addiu $v0, $s0, 0x54` (**`SM_NONE`**, vtable `0x8023fed8`), bypassing both `SM_PQ_ADAPT` (`0x33c`) and `SM_ADAPT_1`/`SM_FIXED`!
- **AVC `SM_NONE` (`0x18cf84..0x18cfac` -> `0x1166a8..0x116734`)**:
  - `0x18cf84: lbu $v1, 5($s6)` (`set_matrix_table == 0`) -> `0x18cfa8: sw $zero, 0x9c($s1)` and clears `0x94($s1)[3:0]`.
  - `0x1166a8: lw $v1, 0x68($s1)` (`0`) -> `0x11672c: beqz $v1, 0x80116710; 0x116730: addiu $v0, $s0, 0x80` (**`SM_NONE`**), clearing `seq_scaling_matrix_present_flag`.
- **HEVC & AVC DBF (`0x0fcd30..0x0fce30`, `0x11c67c..0x11c73c`)**:
  - Both read ONLY `0x54($rc)[1:0]` (`DbfMode`) and `0x54($rc)[2]` (`auto_dbf`), clamp `0x55($rc)` (`DbfAlpha`) and `0xff($rc)` (`DbfBeta`) to `[-6, +6]`, and disable automatic per-frame override when `auto_dbf == 0`.
- **HEVC SAO (`0x18f4fc..0x18f52c` -> `0x0f55a0`)**:
  - `row+0xf8` bits `[18:16]` map directly to SPS/slice SAO enable bits; clearing `0x00070000 -> 0` in rows `22..23` disables SAO at SPS and slice levels.

---

## 3. `imola_cinema_master_c2_v1` Patch Specification (`--imola-master`)

- **Helper Architecture:** Freestanding AArch64 Level 19 (Apply) / Level 20 (Put Back) (`readcheck_imola_master_v1.c`), mapping 1 VIPT-aliased code page (`0x242000`, mod `2 MB` to `KVA + 0x242000`) + 1 contiguous 3-page data region (`0x3e2000..0x3e5000`, `0x3000 B`), with `CTR_EL0.L1Ip >= 2` verification, dual user+kview (`pread64`) preflight, `libmpr.so` ELF header guard, pre-write `dc cvau / ic ivau / dsb ish / isb` probe, atomic 32-bit writes, strict Apply (`code -> icache sync -> data`) and Put-Back (`data -> code -> icache sync`) ordering, and full rollback on any readback mismatch.
- **Total Footprint:** **17 aligned 32-bit words** (`1` code + `16` data), `6` `av-cam.bin` guards (`2` code + `4` data including untouched HEIF still row `24`), `1` `libmpr.so` guard, **`0 B` RX cave**, **`0 B` CP footprint** (100% compatible with Proven 911 ms Wake-Heal).

| Region | `av-cam.bin` Offset | Stock (`LE32`) | Patched (`LE32`) | Hardware Effect |
|---|---|---|---|---|
| Code `0x242000` | `0x242794` | `f8031f32` (`mov w24, #2`) | `f8031f2a` (`mov w24, wzr`) | `set_matrix_table = 0` -> **`SM_NONE`** flat `16x16` quantization (HEVC & AVC) |
| AVC Row 0 (`0x04`/`0x11`) | `0x3e296c` / `0x3e2a14` | `0600f8f8` / `00000000` | `02faf8f8` / `000000fa` | XAVC S Long-GOP: preserve `m=2`, `auto_dbf=0`, `Alpha=-6`, `Beta=-6` |
| AVC Row 2 (`0x14`) | `0x3e2b9c` / `0x3e2c44` | `0c00f8f8` / `00000000` | `00faf8f8` / `000000fa` | XAVC S I+P/Proxy: `m=0`, `auto_dbf=0`, `Alpha=-6`, `Beta=-6` |
| HEVC Row 18 (`0x0e`) | `0x3e3d1c` / `0x3e3dc4` | `0000f8f8` / `00000000` | `00faf8f8` / `000000fa` | XAVC HS Long-GOP (194 modes): `SAO=0`, `auto_dbf=0`, `Alpha=-6`, `Beta=-6` |
| HEVC Row 19 (`0x15`) | `0x3e3e34` / `0x3e3edc` | `0000f8f8` / `00000000` | `00faf8f8` / `000000fa` | HEVC I+P (36 modes): `SAO=0`, `auto_dbf=0`, `Alpha=-6`, `Beta=-6` |
| HEVC Row 20 (`0x0e`) | `0x3e3f4c` / `0x3e3ff4` | `0000f8f8` / `00000000` | `00faf8f8` / `000000fa` | XAVC HS High-Rate (22 modes): `SAO=0`, `auto_dbf=0`, `Alpha=-6`, `Beta=-6` |
| HEVC Row 21 (`0x0e`) | `0x3e4064` / `0x3e410c` | `0000f8f8` / `00000000` | `00faf8f8` / `000000fa` | XAVC HS High-Rate (6 modes): `SAO=0`, `auto_dbf=0`, `Alpha=-6`, `Beta=-6` |
| HEVC Row 22 (`0x13`) | `0x3e417c` / `0x3e4224` | `0000f8f8` / `00070000` | `00faf8f8` / `000000fa` | HEVC Proxy/Stream (58 modes): **`SAO=7->0`**, `auto_dbf=0`, `Alpha=-6`, `Beta=-6` |
| HEVC Row 23 (backup) | `0x3e4294` / `0x3e433c` | `0000f8f8` / `00070000` | `00faf8f8` / `000000fa` | HEVC SAO Backup Row: **`SAO=7->0`**, `auto_dbf=0`, `Alpha=-6`, `Beta=-6` |

*Explicitly Preserved Untouched:*
- **XAVC S-I All-Intra (`mode 0x18`, RC rows `1, 10, 12, 13`)**: retains stock `dbf=0x05` (`m=1`, DBF OFF) while gaining **`SM_NONE` flat `16x16` quantization** from `0x242794`.
- **HEIF Still Photography (`mode 0x16`, RC rows `24..25`)**: 100% untouched (explicitly guarded at `0x3e435c` and `0x3e43ac`).
- **Dynamic S-Log3/HLG AQ (`w9c bit 15 = 1`) & 10-bit `MinQp = -12`**: 100% preserved across all patched rows.

---

## 4. Build Artifacts, Hashes & Verification Results

| Artifact (`out/`) | Size | Headroom (`<= 65,520 B`) | SHA-256 |
|---|---:|---:|---|
| `helper_c2/libJit_c2_level19_imola_cinema_master_c2_v1.so` | `22,312 B` | `43,208 B` | `0d97223336346877c6668ac6f19404e768760c77ebd72aee8f5797475e8f9f28` |
| `helper_c2/libJit_c2_level20_imola_cinema_master_c2_v1.so` | `22,312 B` | `43,208 B` | `288a5c8b56ee0646583fe4a10c815a240b14c899b25bf70c097032de278d41cd` |
| `helper/expected_mp_imola_cinema_master_c2_v1.h` | Generated | — | Matches Ver. 2.01 `av-cam.bin` & `libmpr.so` |
| `designs/imola_cinema_master_c2_v1.json` | Generated | — | Full machine-readable verification manifest |

### Verification Matrix (100% PASS)

| Gate | Result | Details |
|---|---|---|
| **Capstone MIPS32 SPU Proof** | **26/26 PASS** | Verified exact `SM_NONE`, `auto_dbf`, DBF `[-6, +6]` clamp, and SAO unpack opcodes in `vcd_firmware_imola2.bin` |
| **Capstone ARM64 ELF Audit** | **PASS (both `.so`)** | `DT_SONAME=libJit.so`, `0 DT_NEEDED`, `0` undef dynsyms, `.init_array=8 B`, `0` LSE, `0` undecoded `.text`, `mrs ctr_el0` + `dc cvau` + `ic ivau` + `dsb ish` + `isb` verified, `0` NVRAM/`LICENSE_TYPE` tokens |
| **Global Cross-Module Collision Audit** | **0 / 273 PASS** | Audited **273** unique peer `expected_mp_*.h` headers across kit, test, and all waves — **0 byte collisions** (completely disjoint from Wave 25 `imola_tune_grain_c2_v1`, `og_multi_file*`, `play2560`, `avdec_og`, `bitrate_4k_pro`) |
| **Host C Unit + Behavioral Simulation** | **66/66 PASS** | L19 **51/51** + L20 **15/15** (fresh apply/put-back ordering, idempotency, all guard/kview/CTR_EL0 refusals, mid-write code & data rollback, exact ARM64 `0x242794` + MIPS32 SPU `SM_NONE`/DBF/SAO simulation, CT6 parser `written={av_cam: 17, libmpr: 0}`) |
| **WSL2 QEMU AArch64 Static Unit Suite** | **66/66 PASS** | L19 **51/51** + L20 **15/15** compiled `-target aarch64-linux-musl -mcpu=cortex_a53 -mno-outline-atomics -static` |
| **`c2_level_run --selftest`** | **72/72 PASS** | L19 **36/36** + L20 **36/36** |
| **WSL2 Layer-1 QEMU Solo Smoke** | **PASS** | Live Ver. 2.01 `av-cam.bin`: Apply `DONE` (`3.71 ms`), Re-Apply `NOTHING TO DO` (`2.88 ms`), Put-Back `DONE` (`3.31 ms`), `cp_diff_bytes = 0`, `appfw_text_restored = True` |
| **WSL2 Layer-1 QEMU Stacked Smokes** | **2/2 PASS** | `og_multi_file_c2_v1 + avdec_og_c2_v2 + avcam_aspect_compat_c2_v1 + imola_cinema_master_c2_v1` (4 modules, `all_ok=True`, `cp_diff=0 B`) AND `bitrate_4k_pro_c2_v1 + avdec_og_c2_v2 + imola_cinema_master_c2_v1` (3 modules, `all_ok=True`, `cp_diff=0 B`) |

---

## 5. Short-GOP / I+P-Only / All-Intra Safety Audit — Honest Disassembly Verdict: **BLOCKED**

An exhaustive audit of `av-cam.bin`, `vcd_firmware_imola2.bin`, and `libmpr.so` proved that overriding `M` (B-frame spacing), `N` (GOP length), or `Nd` (IDR interval) inside `create_imola_enc_start_param` (`0x21eb18..0x21eb98`) is **NOT safe** and would risk SPU startup rejection, MP4 `stss`/`ctts`/stop-frame corruption, VBV underflow, or table collisions with the Open Gate / Bitrate Pro suite. Therefore **`imola_short_gop_c2_v1` is intentionally NOT shipped**.

### 6 Binary-Proven Blockers

1. **Coupled B-Pyramid / DPB / Reorder / HRD Parameters in `0x3c121c`:**
   - Diffing Sony's native HEVC Long-GOP rows (`mode 0x0e`, `M=3/4`, e.g. row `10` `N=24` and row `0` `N=60`) against native HEVC I+P rows (`mode 0x15`, `M=1`, row `237` `N=24` and row `222` `N=60`) proves **14–16 coupled bytes change simultaneously** with `M` (`+0x97`): mirror `M` (`+0x91`), temporal hierarchy (`+0x9c`), `max_num_reorder_pics` (`+0x9d`: `4->2`, `2->1`), SPS DPB/level byte (`+0x9e`), B-pyramid flag (`+0x9f`: `1->0`), ref-pic list / bidirectional ref count (`+0xa0/+0xa1`: `2->1`, `1->0`), and HRD `NalCpbSize`/bitrate fields (`+0xac..0xbc`). Overriding `M=1` alone leaves B-pyramid (`enc_config+0x21 = 1`) and `max_num_reorder_pics` inconsistent with an I+P bitstream.
2. **SPU `cmd_check_depend_param.cxx` Strict Validation (`0x19681c..0x1969c0`, `0x193f54..0x194134`):**
   - Strictly enforces `M <= max_m` (error `0x3002`), `N >= M` & `N != 0` (error `0x3004`), **`Nd % N == 0`** (error `0x3005`), and checks B-hierarchy (`0x21($s0)`) and SPU DRAM frame-buffer allocation via `0x197d38` (error `0x6006` if exceeded).
3. **`av-cam.bin` `CdSeqCtrlEnc::CalcStopFrame()` Hardcoded Static GOP Table (`0x087c74..0x087dc4`):**
   - Reads a static 8-entry `(frame_rate, scan_type) -> gop_frame` ROM table at `0x402d9d`: `{30, 15, 12, 12, 24, 12, 15, 12}`, computing `stop_frame = ((recording_frame + gop_frame) / gop_frame) * gop_frame + gop_frame` completely independent of Imola2's `N/Nd`. Any `N` that does not match `gop_frame` desynchronizes recording stop-frame closure (`close_open_gop_deadline`).
4. **`av-cam.bin` `gop_configuration` / `num_pic_in_gop` Hardcoded Table (`0x138de8..0x138f6c`) & Muxer Flush Cadence (`0x14f134..0x14f1c0`):**
   - Uses a static 16-entry ROM table at `0x421a75` (`num_info ∈ {12, 15, 24, 30, 50, 60, 100, 120}`) to populate `[mux+0x54]` (`0x14f134`) and fire GOP-boundary callback event `8` every `2 * num_pic_in_gop` frames (`0x14f164..0x14f198`), bypassing `create_imola_enc_start_param`.
5. **`libmpr.so` Hardcoded `GopStructure` Selection (`0x0d22e0..0x0d23a4`, `0x0d0fb0..0x0d10b0`):**
   - `_ZN3mpr15GetGopStructureENS_14VideoParamCombE` partitions codecs via fixed bitmasks (`0x28ff` -> `XAVC_LONG` with `ctts` + periodic `stss` vs `0x1600` -> `XAVC_INTRA` / `XAVCS_MP4_I` codec `0x13` + `ENC_XAVCI_STUFFING_SRC` DMM allocation) prior to `ImolaEncStart`.
6. **HRD VBV Budget & Peer Table Collision Boundary:**
   - Long-GOP rows in `0x3c121c` allocate `InitCpbLen = 90000` (1.0 s VBV) sized for 1 IDR per 24–120 frames; shortening `N` at 45–100 Mbps XAVC HS bitrates starves I-frame bits and risks CPB underflow. Moreover, patching coupled rows in `0x3c121c` (`0x3c1000..0x3d0000`) or `0x3a9c1c` (`0x3a9000..0x3b4000`) would directly collide with `og_multi_file*`, `ff60p_og32_file`, `gate3_pal50_12b_file`, `og1080_hfr_file`, `highfps_scope_file`, and `bitrate_4k_pro_c2_v1`.

*Practical Recommendation:* Creators wanting zero-interframe-latency All-Intra recording should select Sony's native **XAVC S-I (`mode 0x18`)**, which with `--imola-master` automatically receives **100% flat `16x16` quantization (`SM_NONE`)** while preserving native `DBF OFF` and full MP4/VBV compliance.
