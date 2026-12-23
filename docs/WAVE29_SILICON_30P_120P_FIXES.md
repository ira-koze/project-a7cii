# Wave 29 Track 2 — Real-Silicon `libmpr.so` `fr=8/9` (`100p/120p`) Fix & `og30p_4k` 16:9 Forensic Root-Cause Report

**Target:** Sony ILCE-7CM2 (a7C II), Firmware Ver. `2.01` (`cpapp-b.bin`, `av-cam.bin`, `libmpr.so`)  
**Safety Boundary:** 100% volatile RAM-only (`0` NAND/NVRAM writes, `0` paid Sony commercial license touches, `0` `cp_wake_heal*`/`scope120p*` touches, `<= 65,520 B` per `.so`, `DT_SONAME=libJit.so`, `0` LSE, `0` FP/SIMD in ALL loader `.text` and caves, `0` ADRP in caves).

---

## 1. Objective 1 — Proven `libmpr.so` `DefStruct::FrameRate` `fr=8/9` (`100p/120p`) Enum Fix

### Firmware Disassembly Proof (Ver. `2.01` `libmpr.so`)
Disassembling ALL four `DefStruct::FrameRate` consumers in `libmpr.so` proves that encoder setup and MP4 track merge share the **exact same `0..11` enum**:

1. **`SetEncOpenParam` (`0x0d2ce4: ldr w0, [x20, #0x770]; bl 0x834b0`)** and **`SetEncOpenParam2` (`0x0d2fc4: ldr w0, [x20, #0x78c]; bl 0x834b0`)** both call PLT `0x834b0` -> `_ZN3mpr5pconv24ConvertFrameRateForCodecEN9DefStruct9FrameRateEPNS_11FramePerSecEPhS5_` (`0x2c3b78`, jump table `0x2e3600`, base `0x2c3b98`).
2. **`ConvertFrameRateToNumerAndDenom` (`0x2c3c5c`)**, **`ConvertFrameRateToNumer` (`0x2c3d0c`)**, and **`MP4TrackMerge` (`0x21f328: ldr w3, [x1, #0x18]` -> Q16.16 table `0x2d5d78`)** decode the exact same mapping:

| `fr` | Frame Rate | Q16.16 @ `0x2d5d78` | Decimal FPS |
|---:|---|---:|---:|
| `0` | 23.976p | `0x0017f9dc` | 23.976 |
| `1` | 24.000p | `0x00180000` | 24.000 |
| `2` | 25.000p | `0x00190000` | 25.000 |
| `3` | 29.970p | `0x001df853` | 29.970 |
| `4` | 50i | `0x00320000` | 50.000 |
| `5` | 50.000p | `0x00320000` | 50.000 |
| `6` | 59.94i | `0x003bf0a6` | 59.940 |
| `7` | 59.940p | `0x003bf0a6` | 59.940 |
| **`8`** | **100.000p (PAL)** | **`0x00640000`** | **100.000** |
| **`9`** | **119.880p (NTSC)** | **`0x0077e14f`** | **119.880** |
| `10` | 200.000p | `0x00c80000` | 200.000 |
| `11` | 239.760p | `0x00efc29f` | 239.760 |

`_ZN3mpr16g_videoParamCombE` (`0x2cdb08`, dynsym `#0xc4a`, GOT `0x2fca50`) confirms `comb in {0, 2, 5, 7, 9}` are all five 4K `3840x2160` combos and `comb in {1, 3, 6, 8, 10}` are all HD `1920x1080` combos.

### Root Cause & Fixes Applied
- **`og1080_120p_file_c2_v1`** (`og1080_120p_file_resolver.c`, `test_og1080_120p_file_v1.c`, `build_og1080_120p_v1.py`):
  - **Bug:** Checked `fr in {10, 11}` (`200p`/`239.76p`), so 100p PAL (`fr=8`) and 119.88p NTSC (`fr=9`) never triggered `1920x1280` in `SetEncOpenParam` or `MP4TrackMerge`.
  - **Fix:** Updated `og12_fr_ok(fr)` to **`(fr == 8u) || (fr == 9u)`** and updated exhaustive host + QEMU C tests (31,360 checks) to prove `fr in {8, 9}` -> `1920x1280` and `fr in {10, 11}` stay strictly stock.
- **`og1080_hfr_file_c2_v1`** (`og1080_hfr_file_resolver.c`, `test_og1080_hfr_file_v1.c`, `build_og1080_hfr_v1.py`):
  - **Bug:** Checked `fr in {5, 7, 10}` (`50p`/`59.94p`/`200p`), missing 100p PAL (`fr=8`).
  - **Fix:** Updated `og10_fr_ok(fr)` to **`(fr == 5u) || (fr == 7u) || (fr == 8u)`** while strictly rejecting `fr == 9` (`119.88p NTSC`) and `fr == 10` (`200p`).

---

## 2. Objective 2 — Forensic Diagnosis & Fix of Real-Camera `og30p_4k` 16:9 (`CT6_20261223T150514Z_one_session_41steps`)

On real ILCE-7CM2 hardware (Ver. `2.01`, NTSC), Wave 27 `--mode menus-only --lab-og30p-4k` applied all 41 steps cleanly with zero crashes, recorded 4K 30p cleanly, yet produced 16:9 instead of 3:2 Open Gate. Full disassembly and ARMv7-R concrete simulation of every link proved **three concrete root causes** (and proved the remaining links clean):

### Root Cause #1 (Critical — Stage-2 Vertical Crop to 16:9 Every Frame): Missing `rec_ff + 0x06 = 0x101bu` in `ntsc30p_cp_drv.c`
- Diffing `BuildRec` output `rec_ff[0..0x170]` of silicon-proven `ff60p_2f_8lane` P1A (`3504x2328` 3:2 -> `4336x2438` anamorphic 32/27 LRC -> `3840x2560` VENC) against Wave 27 `og30p_4k` proved every non-timing byte matched EXCEPT **`rec_ff + 0x06`**:
  - `ff60p_2f_8lane_drv.c:123` explicitly writes `*(volatile uint16_t *)(void *)(rec_ff + 6u) = 0x101bu;` (`v_num=27, v_den=16`, i.e. `2 * 27/32 = 27/16`).
  - Wave 27 `ntsc30p_cp_drv.c:128` omitted that write, leaving `rec_ff + 4..7 = [2, 1, 2, 1]` (`0x0102`).
- Disassembly of `SyncRCCalc` (`0x004d491e..0x004d4950` -> `0x00b392a4` -> `0x00b38d20` -> `0x0013e950`, which executes **unconditionally even with IBIS OFF**) proves it computes Stage-2 pixel aspect ratio `PAR_Q12` from `rec_ff[4..7]` and scales height before cropping to target aspect `(16, 9)`:
  - **Wave 27 (`rec_ff+6 = 0x0102`):** `PAR_Q12 = 3466` (`27/32 * 4096`), causing `0x0013e950` to **vertically crop the 3:2 `4336x2438` LRC back down to 16:9 on every frame**!
  - **Wave 29 Fix (`rec_ff+6 = 0x101bu` under `#ifndef NTSC30P_VARIANT_SCOPE12B`):** `PAR_Q12 = 4108` (`~1.00`, matching `(16, 9)` with **zero vertical crop and zero horizontal pillarbox**, identical to proven `ff60p_2f_8lane` P1A!).
  - `scope30p_12b` uses unbinned 1:1 square-pixel `7008x2880 -> LRC 4336x1782` + `tramp_aspect_n30` `(16, 9) -> (12, 5)`, so `rec_ff+6` stays `0x0101` (`[1, 1, 1, 1]`).

### Root Cause #2 (Critical — Broken NTSC/PAL Gate): `imx + 0x667` Is NOT `is_pal`
- `ntsc30p_cp_drv.c:59` (`n30_is_ntsc_enabled()`) and `og1080_hfr_cp_drv.c:64` (`og10_is_pal()`) read `*(u8*)(imx + 0x667)` based on a mislabeled comment in `cp_oracle.py:1072`.
- Disassembly of Ver. `2.01` `cpapp-b.bin` proves:
  - `0x0098d014` writes `imx[0x667] = ([0x012110ac] != 1)` (called via `0x0098a2d6` from `0x008e0394`/`0x008e03f4`) and is read ONLY at `0x0098c410..0x0098c420` for Stills `0xa000` (`cmp.w r0, #0xa000`). Whenever `imx[0x667] == 1` on a real NTSC body, `n30_is_ntsc_enabled()` returned `0` and silently bypassed ALL of `og30p_4k_cp` and `scope30p_12b_cp` (returning stock 16:9 `0x0880` & `3840x2160`!) and broke PAL/NTSC isolation in `og1080_hfr_cp`!
  - **TRUE Ver. `2.01` `is_pal` (`0=NTSC, 1=PAL`)**: `orig_dp[0x0c]`, where `orig_dp = *(u32*)(imx + 0x684)`, proven directly by `SetPalMode` (`0x0039ccac` -> `0x0039ccce` -> `DrvParam::vt[+8]` @ `0x0098d8ce: strb r1, [r0, #0xc]`) and `DrvParam::GetHV` (`0x0098cdd2: ldrb r0, [r3, #0xc]`).
- **Fix:** Updated BOTH `n30_is_ntsc_enabled()` (`ntsc30p_cp_drv.c`) and `og10_is_pal_enabled()` (`og1080_hfr_cp_drv.c`) to dereference `orig_dp = *(u32*)(imx + 0x684u)` (NULL-guarded) and read `orig_dp[0x0c] & 1u`.

### Root Cause #3 (LiveView 16:9 Letterbox in `--mode menus-only --lab-*`): `evffill_c2_v1` Reads `0x00115780` (`OG_MODE_REG_CP`)
- In `CT6_20261223T150514Z_one_session_41steps`, `evffill_c2_v1` ran without `og_multi_cp_w15`. Its CAVE2 (`0x00c2ffac`) reads `0x00115780` (`OG_MODE_REG_CP`), falling back to stock `LINE_A @ 0x001f8f4c = 3` (16:9) whenever `0x00115780 == 0`.
- **Fix:** Added dynamic `0x00115780` coupling (`0x4F470001` = 3:2 in `og30p_4k`, `og1080_120p`, `og1080_hfr`; `0x4F470005` = 2.4:1 in `scope30p_12b`; cleared to `0` whenever inactive, S&Q/TL, PAL/NTSC mismatch, Force-OFF, or switching to Stills). Zero static header writes -> zero peer collisions and clean L17 put-back.

### Confirmed Clean Links (Verified via Disassembly — No Bug)
- `cpapp-b.bin` sensor mode selector (`0x004c05da -> 0x004c07e4 -> 0x004c00ec`): `Fr == 2` FF 4K unconditionally selects `0x0880`.
- `SyncRCCalc` (`0x004d436c` `tbh` case 3 -> `0x004d43b0 -> 0x004d442c`; clamp `0x004d4624` skipped for normal movie `[r6,#0x1c]==0`).
- `og30p_4k_file_c2_v1`: `libmpr.so` `fr == 3` (`29.970p`) + `comb in {0, 2, 5, 7, 9}` + `av-cam.bin` 21 exclusive `f8 == 2, f4 == 0, f0 in {0x04, 0x18, 0x0e}` descriptors (`poff != 0x3C481C` `+0x9e` skip preserved for 0-byte collision with `bitrate_4k_pro_c2_v1`).

---

## 3. Hardening & RX Cave Bounds Improvements

- **RX Cave Margin:** Tightened `og1080_hfr_cp_c2_v1` from `0x00c2fd98` down to **`0x00c2fd74`** (`2,420 B / 2,432 B`, **36 B clear of `af_spot_custom_cp @ 0x00c2fd98`** and **188 B clear of `evffill_c2_v1 @ 0x00c2fe30`**). ALL 4 CP drivers fit strictly inside `0x00c2f400..0x00c2fd80`:
  - `og30p_4k_cp_c2_v1`: `0x00c2f400..0x00c2fa7c` (`1,660 B`, free `772 B`)
  - `scope30p_12b_cp_c2_v1`: `0x00c2f400..0x00c2fae4` (`1,764 B`, free `668 B`)
  - `og1080_120p_cp_c2_v1`: `0x00c2f400..0x00c2fb10` (`1,808 B`, free `624 B`)
  - `og1080_hfr_cp_c2_v1`: `0x00c2f400..0x00c2fd74` (`2,420 B`, free `12 B`)
- **AArch64 ISA Hardening:** Enforced `-mcpu=cortex_a53-fp_armv8-neon -mgeneral-regs-only -fno-vectorize -fno-slp-vectorize` on **both** `libmpr.so` caves and all 16 `.so` loaders, plus Capstone assertions (`0` LSE, `0` FP/SIMD, `0` ADRP in caves; `0` non-stack `ldrd/strd` and `0` VFP in Thumb drivers).

---

## 4. 4-Stage Verification Matrix (100% PASS)

### Stage 1 — Concrete ARMv7-R Silicon Oracle A–P (`0E/0W`) + Behavioral Regression Proofs
| Config | Sensor -> LRC | S3 Live | `T_ro` / Budget (Margin) | Oracle A–P |
|---|---|---:|---:|---|
| `og30p_4k` NTSC 29.97p (`0x0880`) | `3504x2328 -> 4336x2438` | `2510` | `12.411 / 33.367 ms (+20.956 ms)` | **PASS (0E/0W)** |
| `scope30p_12b` NTSC 29.97p (`0x0880`) | `7008x2880 -> 4336x1782` | `3040` | `21.132 / 33.367 ms (+12.234 ms)` | **PASS (0E/0W)** |
| `og1080_120p` NTSC 119.88p (`0x0ae0`) | `2134x1422 -> 1920x1280` | `1582` | `7.855 / 8.342 ms (+0.487 ms)` | **PASS (0E/0W)** |
| `og1080_120p` PAL 100p (`0x0ae0`) | `2134x1422 -> 1920x1280` | `1582` | `7.832 / 10.000 ms (+2.168 ms)` | **PASS (0E/0W)** |
| `og1080_hfr` PAL 100p (`0x0ae0`) | `2334x1554 -> 1920x1280` | `1722` | `8.525 / 10.000 ms (+1.475 ms)` | **PASS (0E/0W)** |
| `og1080_hfr` NTSC 59.94p (`0x0b20`) | `2334x1554 -> 2160x1440` | `1722` | `8.515 / 16.683 ms (+8.169 ms)` | **PASS (0E/0W)** |
| `og1080_hfr` PAL 50p (`0x0b20`) | `2334x1554 -> 2160x1440` | `1722` | `8.525 / 20.000 ms (+11.475 ms)` | **PASS (0E/0W)** |

Concrete `ARMv7RStrictITSim` behavioral regression proofs (including co-resident `evffill_c2_v1` CAVE2 execution @ `0x00c2ffac`):
- **`og30p_4k`:** `rec_ff[4..7] == [2, 1, 27, 16]` (`PAR_Q12 = 4108`, previously `3466`); with `imx+0x667 = 1, orig_dp+0x0c = 0` (NTSC) -> ACTIVE `3504x2328 -> 3840x2560`, `0x00115780 = 0x4F470001`, `evffill` returns `(D=3, N=2, force_xm=1)`; with `imx+0x667 = 0, orig_dp+0x0c = 1` (PAL), S&Q, TL, 23.98p, 59.94p, HD, or Force-OFF -> 100% STOCK `3840x2160`, `0x00115780 = 0`, `evffill` returns `(16, 9, 0)`.
- **`scope30p_12b`:** `rec_ff[4..7] == [1, 1, 1, 1]`, `tramp_aspect_n30` rewrites `(16, 9) -> (12, 5)`; with `imx+0x667 = 1, orig_dp+0x0c = 0` -> ACTIVE `7008x2880 -> 3840x1600`, `0x00115780 = 0x4F470005`, `evffill` returns `(12, 5, 1)`; PAL -> 100% STOCK `(16, 9, 0)`.
- **`og1080_hfr`:** with `imx+0x667 = 0, orig_dp+0x0c = 1` (PAL 100p) -> ACTIVE `0x0ae0` `2334x1554 -> 1920x1280`, YC pool `0x004be75c -> 0x004be892` (`0x295`), `evffill = (3, 2, 1)`; with `imx+0x667 = 1, orig_dp+0x0c = 0` (NTSC 119.88p) -> 100% STOCK `1920x1080`, YC pool `0x4fa`, `evffill = (16, 9, 0)`; 50p/59.94p (`Fr=0`) -> ACTIVE `1920x1280`, `evffill = (3, 2, 1)`.
- **`og1080_120p`:** NTSC 119.88p & PAL 100p -> ACTIVE `0x0ae0` `2134x1422 -> 1920x1280`, `evffill = (3, 2, 1)`; non-120p -> 100% STOCK `1920x1080`, `evffill = (16, 9, 0)`.

### Stage 2 — Host x86_64 + WSL2 `qemu-aarch64-static` C Unit Tests
- `test_og1080_120p_file_v1`: **PASS** (`29,568` track + `1,792` enc checks; `fr in {8, 9}` active, `fr in {10, 11}` stock) — Host & QEMU AArch64.
- `test_og1080_hfr_file_v1`: **PASS** (`331/331` checks; `fr in {5, 7, 8}` active, `fr == 9` [119.88p NTSC] & `fr == 10` [200p] stock) — Host & QEMU AArch64.
- `test_ntsc30p_file_v1` (`H=2560`): **PASS** (`896` track + `1,792` enc checks; `fr == 3` 4K main ONLY) — Host & QEMU AArch64.
- `test_ntsc30p_file_v1` (`H=1600`): **PASS** (`896` track + `1,792` enc checks; `fr == 3` 4K main ONLY) — Host & QEMU AArch64.

### Stage 3 — `c2_level_run --selftest`, ELF/Capstone ISA Audit & Peer Collisions
- **16/16 `.so` binaries:** `12,712 B – 34,288 B` (`<= 65,520 B`), AArch64 ELF64 LE, `DT_SONAME=libJit.so`, `0` unexpected `DT_NEEDED`/`undef` (`libsencore.so` only on L16/L17; `0 DT_NEEDED`/`0 undef` on L19/L20), **`0` LSE**, **`0` FP/SIMD** across ALL `.text` & caves, `0` ADRP in caves, `0` NVRAM addresses, `0` paid license strings, **`576/576` selftest (`36/36` each)**!
- **Peer Collision Audit:** **`0` byte collisions** across **`11` co-resident CP peers** (incl. `evffill`, `af_spot_custom_cp`, `xpan_cp`, `cineei_cp`, `focusmap_og`, `lcdfill`, `precap_cp`) and **`64` co-resident MP peers** (incl. `bitrate_4k_pro`, `play2560`, `avdec_og`, `avcam_aspect_compat`, `play57proxy`, `play_cinema_compat`, `hevc25`, `avcam_bt_audio`, `imola_cinema_master`, `cinema_lab`).

### Stage 4 — WSL2 Layer-1 Real-Firmware QEMU Smoke (Co-Resident with `evffill` + `af_spot_custom_cp` + `bitrate_4k_pro`)
| Session | Apply + Re-Apply | Reverse Put-Back | `cp_diff_bytes` | `all_ok` |
|---|---|---|---:|---|
| `og30p_4k` + peers (`5` steps) | PASS (`reapply=True`) | `5/5` | `0 B` | **`True`** |
| `scope30p_12b` + peers (`5` steps) | PASS (`reapply=True`) | `5/5` | `0 B` | **`True`** |
| `og1080_120p` + peers (`5` steps) | PASS (`reapply=True`) | `5/5` | `0 B` | **`True`** |
| `og1080_hfr` + peers (`5` steps) | PASS (`reapply=True`) | `5/5` | `0 B` | **`True`** |

---

## 5. Staged Binary & Source Manifest (`wave29_silicon_fixes/out/`)

### Compiled `.so` Helpers (`helper_c2/`, 16 files)
| File | Size | SHA-256 |
|---|---:|---|
| `libJit_c2_level16_og1080_120p_cp_c2_v1.so` | `26,592 B` | `14d8f809f9cd35fde6edcaafaa84492bce6dbcc2fc383565846f621042e52866` |
| `libJit_c2_level17_og1080_120p_cp_c2_v1.so` | `26,544 B` | `d8fed6d61428b6519afa1e78820f1d3e5b44895ea8ff19ddd70c33885418c6c7` |
| `libJit_c2_level19_og1080_120p_file_c2_v1.so` | `12,712 B` | `9f3d019fadffbd05c446080aa99c86d3551606a082ddd8f1bfeea85637ad3fc6` |
| `libJit_c2_level20_og1080_120p_file_c2_v1.so` | `12,728 B` | `2363b3b3248d9c4797bba57e8e25f176b7f3f51bb5e25bcb0efb6b7ef86139db` |
| `libJit_c2_level16_og1080_hfr_cp_c2_v1.so` | `31,984 B` | `d16541e21424018cf8797bdc1c184b1582f077bb3cf00b5011410316e737feec` |
| `libJit_c2_level17_og1080_hfr_cp_c2_v1.so` | `31,952 B` | `045d7f42b53072ce47be1b7dbaaedcff4bc9e8064e76b90609ffe4226f0607ad` |
| `libJit_c2_level19_og1080_hfr_file_c2_v1.so` | `21,720 B` | `cc99c6c7a76e5b7eb02c10bf9e22ed4a0ba9bd7144601f75160249f7d927ca00` |
| `libJit_c2_level20_og1080_hfr_file_c2_v1.so` | `21,736 B` | `322f7d6b263f60c59c6f936cc0c847e73ee065bc9954b4eb95113d3f1b70a6e6` |
| `libJit_c2_level16_og30p_4k_cp_c2_v1.so` | `34,288 B` | `c581b97a6002f21b7aedf88945318ee6c283994977d733d36eb4fe9509b9fb27` |
| `libJit_c2_level17_og30p_4k_cp_c2_v1.so` | `34,256 B` | `630fe79096253c7672873a195b149b2394cb9f343a2fe2ae2a67eed88dde809d` |
| `libJit_c2_level19_og30p_4k_file_c2_v1.so` | `16,248 B` | `47dfebaa0ee9cc90a13340a8539466dcc51e8aeb3e4b84cfcd1033605c9d9199` |
| `libJit_c2_level20_og30p_4k_file_c2_v1.so` | `16,256 B` | `a25924d63242633ab7bb86316dc9436cd416e1167dc84cced1a17531920d294a` |
| `libJit_c2_level16_scope30p_12b_cp_c2_v1.so` | `30,160 B` | `41861973101166beeefe6fec618a30b748d184477f93219113d4fd189b924d7d` |
| `libJit_c2_level17_scope30p_12b_cp_c2_v1.so` | `30,128 B` | `2217caab728c8ee1c8ba2149368abd7d5759fe0c1cfdcb3fa78291213ff21218` |
| `libJit_c2_level19_scope30p_12b_file_c2_v1.so` | `15,416 B` | `df9f3680a6d216eebea17efa954ca377cba1288b753fd7ed62bf230b3e8bec65` |
| `libJit_c2_level20_scope30p_12b_file_c2_v1.so` | `15,424 B` | `0a54f67835a5087adf47594b90029e9d3c4d163251b8634271e3b106af661729` |

### Headers (`helper/`, 8 files), Designs (`designs/`, 8 files), and Drop-In Tools (`tools/`, 18 files)
- `helper/expected_{words,mp}_{og1080_120p,og1080_hfr,og30p_4k,scope30p_12b}_{cp,file}_c2_v1.h` (8 files)
- `designs/{og1080_120p,og1080_hfr,og30p_4k,scope30p_12b}_{cp,file}_c2_v1.json` (8 files)
- `tools/builders/{build_og1080_120p_v1.py,build_og1080_hfr_v1.py,build_wave27_30p_silicon_v1.py}` (3 files)
- `tools/src/{ntsc30p_cp_drv.{h,c},ntsc30p_cp_tramps.S,ntsc30p_file_resolver.c,og1080_120p_cp_drv.{h,c},og1080_120p_cp_tramps.S,og1080_120p_file_resolver.c,og1080_hfr_cp_drv.{h,c},og1080_hfr_cp_tramps.S,og1080_hfr_file_resolver.c}` (12 files)
- `tools/tests/{test_ntsc30p_file_v1.c,test_og1080_120p_file_v1.c,test_og1080_hfr_file_v1.c}` (3 files)
- `WAVE29_SILICON_30P_120P_FIXES.md` (this forensic report; 51 staged files total).
