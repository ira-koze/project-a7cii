# Wave 30 Track 1 — Unified All-FPS Open Gate Engine (`--lab-allfps`) & Universal Lab Suspend-to-RAM Wake-Heal (`cp_wake_heal_lab_c2_v1`)

**Target Firmware:** Sony ILCE-7CM2 (a7C II) Ver. 2.01  
**Safety Posture:** 100% Volatile RAM-only (`0` NAND writes, `0` NVRAM writes, `0` Page-0 `av-cam.bin` writes, `0` paid commercial license unlocks).

---

## 1. Mission 1 — Unified All-FPS Open Gate Engine (`--lab-allfps`)

Previously, shooters had to choose separately at USB injection time between 24p/25p Open Gate, 29.97p Open Gate, 50p/59.94p Full-Frame Open Gate, and 100p/119.88p 1080p Open Gate because each lab module occupied the same CP RX cave (`0x00C2F400`) and `libmpr.so` cave (`0x2E4700`).

Because all four IMX710 video sensor drive modes, `libmpr.so` frame-rate codes (`fr`), and `av-cam.bin` descriptor groups (`f8`) are **100% mutually disjoint**, **`og_allfps_cp_c2_v1` (L16/L17)** + **`og_allfps_file_c2_v1` (L19/L20)** unify all seven NTSC/PAL frame rates into a single live session — **zero reboots, just turn Sony's own Frame Rate setting**.

### Usage & Mutual Exclusion
- Strictly opt-in via `--mode menus-only --lab-allfps`.
- Mutually exclusive with `--mode multi` and all other `--lab-*` CP modes (`--lab-og30p-4k`, `--lab-scope30p-12b`, `--lab-og1080-120p`, `--lab-og1080-hfr`, `--lab-gate3-pal50`).
- **Companion L13 `dmmwb4688_c2_v1`:** For Tier 1 (12-bit unbinned `7008x4672` 23.98p/25p), apply L13 `dmmwb4688_c2_v1` alongside `og_allfps_cp_c2_v1` (`0` byte collisions; auto-detected and healed by `cp_wake_heal_lab_c2_v1`).
- **Strict Isolation:** S&Q, APS-C/S35 (including APS-C 4K 24p/25p/30p sharing `0x0821` via `in_5060p` selector hooks), Proxy/Sub streams, and Stills remain 100% stock.
- **Automatic LiveView Framing:** Dynamically drives `OG_MODE_REG_CP` (`0x00115780` = `0x4F470001` when active, `0x0` when inactive/Stills/S&Q/APS-C) for zero-collision coexistence with `evffill_c2_v1`.

### 7-FPS Silicon Architecture & Oracle A–P Verification Matrix (`0E / 0W` Across All 7 Tiers)

| Tier | Mode / Region | Sensor ID | `fr` / `f8` | Engine | Active Readout | LRC Pipe (`rec+6`, `ZPD`) | VENC Out | `T_ro` / Budget | Margin (`ms` / Lines) | Oracle A–P |
| :--- | :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| **1A** | NTSC **23.98p** 4K | `0x08c0` | `0` / `5` | **A** (12-bit 8L unbinned) | `7008x4672` | `4336x2438` (`0x201b`, `ZPD=3`) | `3840x2560` | `33.895 / 41.701 ms` | **`+7.806 ms`** (`+1124 L`) | **0E / 0W PASS** |
| **1B** | PAL **25.00p** 4K | `0x0880` (`dp[0x0c]==1`) | `2` / `3` | **A** (12-bit 8L unbinned) | `7008x4672` | `4336x2438` (`0x201b`, `ZPD=3`) | `3840x2560` | `33.861 / 40.000 ms` | **`+6.139 ms`** (`+884 L`) | **0E / 0W PASS** |
| **2** | NTSC **29.97p** 4K | `0x0880` (`dp[0x0c]==0`) | `3` / `2` | **B** (11-bit 8L `MS=0x08`) | `3504x2328` | `4336x2438` (`0x101b`, `ZPD=2`) | `3840x2560` | `12.411 / 33.367 ms` | **`+20.956 ms`** (`+4238 L`) | **0E / 0W PASS** |
| **3A** | PAL **50.00p** 4K | `0x0821` (`in_5060p==1`) | `5` / `1` | **B** (shared `3504x2328`) | `3504x2328` | `4336x2438` (`0x101b`, `ZPD=2`) | `3840x2560` | `12.426 / 20.000 ms` | **`+7.574 ms`** (`+1530 L`) | **0E / 0W PASS** |
| **3B** | NTSC **59.94p** 4K | `0x0821` (`in_5060p==1`) | `7` / `0` | **B** (shared `3504x2328`) | `3504x2328` | `4336x2438` (`0x101b`, `ZPD=2`) | `3840x2560` | `12.411 / 16.683 ms` | **`+4.272 ms`** (`+864 L`) | **0E / 0W PASS** |
| **4A** | PAL **100.0p** HD | `0x0ae0` (FREE XAVC S HD) | `8` / `8` | **C** (Winner A4 `3x3 E=4`) | `2134x1422` | `1920x1280` (`0x0103`, `ZPD=1`) | `1920x1280` | `7.832 / 10.000 ms` | **`+2.168 ms`** (`+438 L`) | **0E / 0W PASS** |
| **4B** | NTSC **119.88p** HD | `0x0ae0` (FREE XAVC S HD) | `9` / `6` | **C** (Winner A4 `3x3 E=4`) | `2134x1422` | `1920x1280` (`0x0103`, `ZPD=1`) | `1920x1280` | `7.855 / 8.342 ms` | **`+0.487 ms`** (`+98 L`) | **0E / 0W PASS** |

### Memory Budget & Clean Coexistence
- **CP Thumb-2 RX Cave (`og_allfps_cp_c2_v1`):** `0x00C2F400..0x00C2FD70` = **`2,416 B / 2,432 B`** (`16 B` free, `40 B` clear of `af_spot_custom_cp @ 0x00C2FD98`, `192 B` clear of `evffill @ 0x00C2FE30`, `0` non-stack `ldrd/strd`, `0` VFP/FP, `0 B` `.data/.bss/.rodata`).
- **CP RW State & RLE Delta Tables:** `0x00117000..0x0011F168` (`8,808 B` RLE deltas, `3,365` total CP words). Strictly preserves Wake-Heal hardware receipt `0x00117380..0x001173BF` (`64 B` zero) and cold I-cache stub `0x00C2FF00..0x00C2FF3F`.
- **`libmpr.so` AArch64 Cave (`og_allfps_file_c2_v1`):** `0x2E4700..0x2E4910` = **`528 B / 944 B`** (`131` insns, `0` ADRP, `0` LSE, `0` FP/SIMD).
- **`av-cam.bin` Patch Scope:** `104` strictly exclusive descriptors (`64x` 4K 24/25/30p + `36x` 4K 50/60p with Imola2 `2CORE_ESRAM_SPEED` / `PredMode=3` / L6.0 + `4x` FREE XAVC S HD 100/120p) + `4x` HEVC Proxy `compat[4]=6`, coalesced into `600` spans (`0` Page-0 writes, `0` collisions with `bitrate_4k_pro`, `imola_cinema_master`, `avcam_bt_audio`, `play2560`, `play57proxy`, `avdec_og`, `avcam_aspect_compat`, `play_cinema_compat`).

---

## 2. Mission 2 — Universal Lab Suspend-to-RAM Wake-Heal (`cp_wake_heal_lab_c2_v1`, L36/37/38)

Previously, `--mode menus-only --lab-*` sessions lost their volatile CP RAM patches across Power OFF->ON or Auto-Sleep because Flagship `cp_wake_heal[_pal]_c2_v1` embeds a static Flagship-only pool. **`cp_wake_heal_lab_c2_v1`** is a standalone, opt-in `appFw.so` `pb_block` module (strictly mutually exclusive with Flagship `cp_wake_heal[_pal]_c2_v1`; Flagship files are completely untouched) that heals **every Lab CP mode** automatically with **0 NAND writes and 0 NVRAM writes**.

### Dynamic Live Snapshot & Coherent Restore Architecture
1. **Drop-in `xpan_stills_c2_v1` ABI Compatibility:** Uses the exact same dead `en9=0` donor leaf (`0x05A053E0`, `+0xa8` stock `0x1BDE748`), header magic `'WHAL'` (`0x4C414857`), version `1`, `tick_off = 0x40`, `pad[0] = 'WLAB'` (`0x42414C57`), and `heal_pending` at `dw[8]` (`+0x20`), so `xpan_stills_c2_v1` automatically invokes `wake_heal_tick(sm)` and displays UXMB toasts with zero changes to `xpan_stills_c2_v1`.
2. **Union Hook Table + 5-Region Dynamic Live Snapshot:** On the first awake Stills frame (`sm==2, rec==0`), performs read-only DMA into a persistent 40 KB AP LPDDR4 anonymous RW `mmap`:
   - Scans all **48 union hook spans** (`336 B`, 100% consistent stock bytes across all 12 Lab + co-resident CP modules: `og_allfps`, `og30p_4k`, `scope30p_12b`, `og1080_120p`, `og1080_hfr`, `gate3_pal50`, `evffill`, `lcdfill`, `focusmap_og`, `xpan_cp`, `af_spot_custom_cp`, `cineei_cp`), capturing only live modified hooks.
   - Scans 5 static cave/RW windows (`0x00C2F3E0..0x00C2FF00`, `0x00C2FF40..0x00C30000`, `0x00117000..0x00117380`, `0x00117400..0x00117D80`, `0x0011CF00..0x00123000`), coalescing non-zero 4B-aligned spans while strictly skipping `0x00C2FF00..3F` (cold flush stub) and `0x00117380..BF` (hardware receipt).
   - Auto-detects optional L13 `dmmwb4688_c2_v1` (`4 x 20 B` records) and seals the snapshot with CRC-32.
3. **Zero-DMA Awake Fast-Path + Fail-Closed Pre-Flight Guards:**
   - Normal awake frames incur `0` DMA reads and `0` DMA writes.
   - Detects Suspend-to-RAM / Power OFF->ON via 4 monotonic/boottime/realtime clock signals, defers safely in Movie (`sm==3`, `heal_pending=1`, amber toast) or while recording (`rec!=0`), and verifies snapshot CRC-32, UIPC handle chain (`0x01a7eaac -> +0x14 == 0x00bef5c3`), zero cold cave, optional DMM stock bytes, zero target caves, and stock hook bytes before writing a single byte.
4. **3-Stage Hardware-Guaranteed Cortex-R5 I-Cache Flush:**
   - Restores optional `dmmwb4688` -> Caves/RW first -> Text hooks second -> executes the proven 56-byte ARMv7 `ICIALLUIS + BPIALLIS` cold-cave stub (`0x00C2FF00`) via cached DMA, rawpoke fallback, or CP-side **DMM copy (`0x36900000`) fallback**, verifies hardware receipt increment at `0x00117380`, restores `uipc_node+0x14 = 0x00bef5c3`, re-syncs live `dsq` / `xpan` peer registers, and posts green UXMB toast.

---

## 3. Staged Binaries & Exact SHA-256 Pins

| Level | Binary (`helper_c2/`) | Size | Free (`<=65,520 B`) | `SONAME` / `DT_NEEDED` | SHA-256 |
| :---: | :--- | ---: | ---: | :--- | :--- |
| **L16** | `libJit_c2_level16_og_allfps_cp_c2_v1.so` | `51,120 B` | `14,400 B` | `libJit.so` / `libsencore.so` | `88f827a06fbf0f28d784c5de02e5a49a956be28308ee5b5ffabe353ab3a2cbcd` |
| **L17** | `libJit_c2_level17_og_allfps_cp_c2_v1.so` | `51,088 B` | `14,432 B` | `libJit.so` / `libsencore.so` | `c1b78241b42bb8a2b52a38887c64aa1a35be753daed81556f3bc3866baed2c2a` |
| **L19** | `libJit_c2_level19_og_allfps_file_c2_v1.so` | `36,112 B` | `29,408 B` | `libJit.so` / `[]` | `f14ba7f83e1bb4c7a4e6eab79cebb8df25426d39acdb2c038cd6ea36d246e038` |
| **L20** | `libJit_c2_level20_og_allfps_file_c2_v1.so` | `36,120 B` | `29,400 B` | `libJit.so` / `[]` | `2f5385aacd955df46a93db7a931aecd269fadfb16ba1fdc7792fe1d80d7f9419` |
| **L36** | `libJit_c2_level36_cp_wake_heal_lab_c2_v1.so` | `21,832 B` | `43,688 B` | `libJit.so` / `[]` (`0` `pwrite64`) | `0539099a97e05738ced86c22631e0e4151096d654554f5bae9a837c97fcbe9de` |
| **L37** | `libJit_c2_level37_cp_wake_heal_lab_c2_v1.so` | `23,312 B` | `42,208 B` | `libJit.so` / `[]` | `803a242e5ddc872dcccfea9873f6f55bbb5d17bd2bb55e748c53677b025bc200` |
| **L38** | `libJit_c2_level38_cp_wake_heal_lab_c2_v1.so` | `22,872 B` | `42,648 B` | `libJit.so` / `[]` | `870d65d4b679ea69e2a22fd01919ffaac07577e663cc9c3e707244cde9cf934b` |

---

## 4. Verification Summary (All 4 Stages Passed 100%)

1. **Silicon Oracle A–P + Live `ARMv7ROracleSim` (`verify_og_allfps_oracle.py` -> `verify_og_allfps_oracle.json`):**
   - **7/7 FPS tiers:** `0` errors, `0` warnings across all invariants A–P.
   - Live Thumb-2 simulator verified co-resident `evffill_c2_v1` (`0` collisions), zero `0x00117380..BF`, all 7 live FPS transitions in one session, live `orig_dp[0x0c]` NTSC<->PAL switch on `0x0880`, `0x0821` APS-C/S35 stock isolation, `16/16` SyncRC+EVF matrix, and `7/7` Aspect matrix.
2. **Host x86_64 + WSL2 `qemu-aarch64-static` C Unit Tests (`-O2 -Wall -Wextra -Werror`):**
   - `test_og_allfps_file_v1.c`: **PASS** on both x86_64 and AArch64 (`track_checks=59,904`, `enc_checks=3,328`, `og4k_hits=900`, `oghd_hits=202`).
   - `test_cp_wake_heal_lab_v1.c`: **`225/225` PASS** on both x86_64 and AArch64 (real `og_allfps_cp` payload + peers + `dmmwb4688`, 100 awake zero-DMA frames, 4 wake triggers, Movie deferral + `dw[8]` ABI, `rec==1` guard, 3 consecutive sleep->wake cycles, cached/rawpoke/DMM `0x36900000` flush fallbacks, PCIe backoff, all 5 additional Lab CP profiles covering all 48 union hooks + all 5 scan regions + `dmmwb`-only, and all 9 fail-closed guard refusals with `0` writes).
3. **ELF/ISA + `c2_level_run --selftest` + Collision Gates (`verify_wave30_allfps_gates.py` -> `verify_wave30_gates.json`):**
   - All 7 `.so` binaries: `<= 51,120 B`, `DT_SONAME=libJit.so`, `0` LSE, `0` FP/SIMD in `.text`/caves/`pb_block`, `0` ADRP in `libmpr` cave & `pb_block` (`13,328 B`, `2,891` insns), `0` `pwrite64` in L36, `0` NVRAM, `0` Page-0 `av-cam.bin`, `0` paid license touches, **`7 x 36/36` `c2_level_run --selftest` PASS**.
   - Cross-header collision audit: **`0` collisions** across 6 CP peers + `dmmwb4688`, 8 file peers, and **119 peer `appFw.so` headers**.
4. **Live WSL2 Layer-1 QEMU Real-Firmware Coexistence Smokes:**
   - **Smoke A (`layer1_qemu_allfps_smoke.json`):** `dmmwb4688` + `og_allfps_cp` + `evffill` + `af_spot_custom_cp` + `og_allfps_file` + `bitrate_4k_pro` + `cp_wake_heal_lab` -> **`all_ok=True`**, `reapply=True` on 7/7 apply steps, L36 `APPLIED`, clean reverse putback **`cp_diff=0 B`**, `live_leaf_row_leaks.ok=True`, `menu_list_bounds.ok=True`.
   - **Smoke B (`layer1_qemu_og30p_wakeheal_smoke.json`):** `og30p_4k_cp` + `evffill` + `og30p_4k_file` + `cp_wake_heal_lab` -> **`all_ok=True`**, `reapply=True` on 4/4 apply steps, L36 `APPLIED`, clean reverse putback **`cp_diff=0 B`**, `live_leaf_row_leaks.ok=True`, `menu_list_bounds.ok=True`.
