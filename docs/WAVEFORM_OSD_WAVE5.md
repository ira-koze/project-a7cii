# Wave 5 — Live On-Screen Waveform Monitor & Hardware False Color Architecture + 100% Read-Only Hardware Probe (`scope_probe_c2_v1`)

**Target:** Sony ILCE-7CM2 (a7C II, Ver. 2.01)  
**Scope:** Strictly benign cinematography exposure tools (0% flash/NAND writes, strictly excluding all paid commercial `LICENSE_TYPE_*` / DRM features).

---

## Executive Summary & Honest Engineering Gate Verdict

1. **Deliverable 1 — 100% Read-Only Live Hardware Telemetry Probe (`scope_probe_c2_v1`) — BUILT, AUDITED & DEPLOYED:**
   - Compiled freestanding AArch64 `.so` (`13,848 B`, `<= 65,520 B` with `51,672 B` headroom, `.bss = 24 B` with line-by-line streaming `/proc/self/maps` reader handling `> 83 KB` live maps cleanly), copied byte-identically to both `helper_c2/` directories:
     - `libJit_c2_level31_scope_probe_c2_v1.so`
     - **SHA-256:** `542713dbee8cd90b9817b5bdbea1aff2228d70456d23d0dbf045fd103097c6ec`
   - **Mathematically Verified Read-Only (Capstone AArch64 + ELF Audit):**
     - `DT_SONAME = libJit.so`, `.init_array = 8 B` (1 constructor), `.bss = 24 B`
     - Dynamic imports & PLT strictly `{_Z9dmm_allocjPj, _Z8dmm_freej, sen_dma_transfer}` (3 PLT slots only, `-fvisibility=hidden`, zero libc, zero calls into `libObj`/`appFw`)
     - **EXACTLY 1** `sen_dma_transfer` call (`0x3dac`), verified `w0 == 0` (**ZERO direction-1 writes!**)
     - **ALL** `mmap` (`svc #0` nr `222`) calls strictly `PROT_READ (1)` (`0x33f8`, `0x37c0`)
     - **ZERO** `pwrite64` (nr `68`) or `mprotect` (nr `226`) syscalls anywhere in `.text`
     - All in-process reads (`appFw.so` / `libObj.so`) use safe `pread64` on `/proc/self/mem` (**0 SIGSEGV risk**, 0 locks, 0 heap allocations)
   - **End-to-End Verification:**
     - `test_scope_probe_v1.c` (`-O2 -Wall -Wextra -Werror`): **27/27 checks PASS** (0 failures), including `> 92 KB` chunked streaming `/proc/self/maps` across 500B chunk boundaries (verifying `/libObj.so` at 62 KB & `/libsencore.so` at 69.5 KB + overlong-line resync), `DCD=1` refusal, `CP_DRAM_8G` bank translation, null/unmapped fault tolerance, and exact CT6 Level 31 header/footer byte-offset verification.
     - `parse_scope_probe.py --selftest`: **4/4 fixtures PASS** (Linux DMM 8b GO, CP 8G 10b GO, `DCD=1` NO-GO, Stills/Hook/CLUT8 NO-GO).
     - `run_scope_probe.py --selftest`: **36/36 CT6 simulated-camera checks PASS** + `--dry-run` verified.

2. **Deliverable 2 — Upgraded Freestanding C Core (`waveform_fc_core.{h,c}`) — BUILT & HOST-TESTED; Live OSD Hook GATED on 3-Second Probe:**
   - **Upgraded `waveform_fc_core.{h,c}` (`4,916 B` AArch64 `.text`, `0 B` `.data`, `0 B` `.bss`, `0` undefined symbols):**
     - Fixed **R/B channel swap bug** caught in Ver. 2.01 disassembly: added native **`ABGR8888`** (`libObj.so` `FormatInfo[1] @ 0x27fa10`: `R@0, G@8, B@16, A@24`) alongside `ARGB8888` (`FormatInfo[5]`).
     - Added **10-bit unpacked YUV (`wordlen == 1`)** waveform + histogram support alongside 8-bit (`wordlen == 0`).
     - Added **Luma Histogram (`256×128`)** with S-Log3 41%/94% & Rec.709 vertical guides + shadow-crush/highlight-clip bars.
     - Added strict **`wf_parse_and_validate_vph_desc()`** (`dcd == 0`, `wordlen <= 1`, `320 <= W <= 1920`, `180 <= H <= 1280`, 64B-aligned valid DRAM bank + `0x00cee7b0` CP address translation) and **`wf_should_render_osd()`** Movie-LiveView-only suppression guard.
     - `test_waveform_fc_core.c` (`-O2 -Wall -Wextra -Werror`): **55/55 checks PASS** (0 failures) + regenerated 33³ `.cube` zero-patch Display LUTs (`a7cii_FalseColor_SLOG3.cube`, `a7cii_FalseColor_REC709.cube`).
   - **Honest Engineering Gate — Why `waveform_osd_c2_v1` Live OSD Hook Is Intentionally HELD Until `scope_probe_c2_v1` Runs on Live Silicon:**
     - **Unknown 1 (`VPH` Live `dcd` Flag):** `cpapp 0x001f9f0c` (`VDF::set_vph_dcd_info`) supports both `dcd == 0` (uncompressed) and `dcd == 1` (`comp_rate 0..3` proprietary DRAM compression). Reading a DCD-compressed buffer as raw luma yields garbage; live silicon MUST confirm `dcd == 0` first.
     - **Unknown 2 (`y_phys` Memory Bank, Stride & Packing):** `VPH +0x00` is a 40-bit bus address (Linux `0x4_xxxxxxxx` DMM vs CP `0x5_xxxxxxxx` / `0x8_xxxxxxxx` via `cpapp 0x00cee7b0`), and the `0x98`-byte struct carries `W×H` + `wordlen` without an explicit byte stride or plane layout (planar vs semi-planar NV12 vs interleaved vs 10-bit packed). Furthermore, live `#72` telemetry proved `sen_dma_transfer` takes `~1.29 ms` per OSAL IPC — knowing whether `y_phys` sits in Linux DMM (`< 0.3 ms` direct read) vs CP DRAM (requires background/throttled DMA off the 60fps UI compositor thread) is mandatory to guarantee zero UI stall.
     - **Unknown 3 (`drawFramebuffer` Cadence & Movie-LiveView Active-Screen Guard):** `GraphicsEngine::drawFramebuffer` (`libObj + 0x174dbc`) only fires when dirty (`0x12dec0() != 0`), and `APPFW_SYSTEM_MODE` (`appFw + 0x07e5d428`) separates Movie (`3`) from Stills (`2`) / Playback (`1`), NOT whether Menu or Big6 (`scr7286_0001`) is open over Movie Live View.
     - **Unknown 4 (Display-Only `MLUT IPTYPE` Isolation):** `cpapp 0x01a7e578` (`0x80 B`) + `0x01a6aefc` (`0x20 B`) must be read live (Display LUT ON vs OFF) to isolate the exact Display/EVF/HDMI `IPTYPE` before ever touching `MLUT_FCD` (`0xF4009000 + IPTYPE*0x100000 + 0x540`) so recorded video is 100% untouched.

---

## 1. Binary Proofs Verified Against Unpacked Ver. 2.01 Firmware

### 1.1 `libObj.so` — Pre-Swap Hook, `OffBitmap`, Pixel Format, and GPERM FIFO

| Symbol / Structure | Verified Ver. 2.01 Offset | Disassembly Proof |
|---|---|---|
| `GraphicsEngine::drawFramebuffer` | `libObj + 0x174dbc` | Calls `SetDirtyRegion` (`0x163648`) -> UX sprite GPERM draws (`0x173fc4`) -> pre-swap call (`0x1637bc`). |
| Pre-swap hook pointer | `[*(libObj + 0x2ec900) + 0xc8]` | Alias of `[*(libObj + 0x2ec7f0) + 0xd0]`, initialized by ctor `0x15a538` from `GOT 0x27d888` to **`libObj + 0x159d80`** (`void fn(void)` -> `GraphicsSystemCore::PrepareSwap 0x15a11c`). |
| `PrepareSwap` -> `Fbrm::Swap` order | `0x15a11c` -> `0x157b78` -> `0x11554c` -> `0x1156b8` -> `0x0f85a0` | `PrepareSwap` flushes the GPERM queue (`GpermSync 0x134ecc..0x134f78`); completion callback `0x1156b8` invokes `Fbrm::Swap` (`0x0f85a0`), which swaps full-screen `[w, h]`. |
| `Fbrm` singleton pointer (BSS) | `libObj + 0x002ebde0` | Loaded via `GOT 0x27da30` (`RELA` addend `0x002ebde0`) in `Fbrm::getInstance` (`0x0f8040`). |
| `OffBitmap*` / `OnBitmap*` chain | `fbrm -> [+0x08] -> [+0x70] -> [+0x00]` | Verified in `0x0f82d8` -> `0x0f89e0` (`OffBitmap` at `+0x70`, `OnBitmap` at `+0x68`). |
| `OffBitmap` `0x40`-byte descriptor | `[off_bmp + 0x08]` (virt buf at `[off_bmp + 0x10]`) | `BMP` base ctor `0x0f66d4`, `init_phys` `0x0f6ad0`, vtable `0x26d210`: `+0x00 magic = 0x00abcdef`, `+0x08 u16 width`, `+0x0a u16 height`, `+0x18 u16 row_pixel_count` (verified via `BMP::GetRowPixelCount 0x0f478c -> vtable[+0x30] 0x0f622c`), `+0x1c u32 format_id`, `+0x20 u32 flags`, `+0x28 u64 phys_addr`. |
| Native `OffBitmap` pixel format | `FormatInfo` table `libObj + 0x27fa10` (stride `0x18`) | `Canvas` (`0x1155d8`) passes `format = 1` to `GRM_fbrmInitScreen` (`0x0f8b7c`). Entry `[1]` bytes `20 00 08 00 08 08 08 10 08 18` = **32-bit `ABGR8888`** (`R@0, G@8, B@16, A@24`, LE bytes `[R, G, B, A]`). Entry `[5]` is `ARGB8888` (`R@16, B@0`). |
| `GRM_gpermRectblit` | `libObj + 0x1070e0` -> `0x106b0c` -> `0x1018a0` | Verified exact 5-arg ABI from Sony's caller `0x105894`: `GRM_gpermRectblit(&req_id, NULL, &p, NULL, NULL)` (`p` size `0x58 B`, `+0x00 src_bmp`, `+0x08 src_rect`, `+0x10 dst_bmp`, `+0x18 dst_rect`, `+0x20 clip_rect`, `+0x28 blend_mode {1=copy,2=alpha,3=premul}`, `+0x2c global_alpha`). Enqueues FIFO onto global GPERM queue before `PrepareSwap`'s sync fence — zero `OffBitmap` CPU lock contention. |
| `GRM_bitmapGetSize` pitfall caught | `libObj + 0x100c3c` -> `0x0f5e10` | Returns **64-bit byte size** (`height * row_bytes`), NOT `(w, h)`! |

### 1.2 `cpapp-b.bin` (VA `0x00108000`) — `VPH UpdateYuv`, Live Frame Counters, DRAM Map & `MLUT`

| Symbol / Structure | Verified Ver. 2.01 Address | Disassembly Proof |
|---|---|---|
| `VPH UpdateYuv` Ch 0 (`output_dev != 1`) | `0x02269860` (`0x98 B`) | Written by `memcpy(r5, r4, 0x98)` at `0x00bc6170` (`0x00bc5f18`, called by `0x00bc1376` every LiveView frame). |
| `VPH UpdateYuv` Ch 1 (`output_dev == 1`) | `0x022698f8` (`0x98 B`) | Selected when `[+0x68] == 1` (`0x00bc5f22..0x00bc5f3c`). |
| `VPH` live frame counters | `0x01a7e744` (Ch 0), `0x01a7e714` (Ch 1) | Incremented on every `UpdateYuv` call (`0x00bc60aa`, `0x00bc6136`). |
| `VPH` `0x98`-byte field layout | `+0x00..+0x73` | Verified in `0x006cfe7e`, `0x006e2f72`, `0x001f9f0c`, `0x006d0294`, `0x00bc617e`: `+0x00 u64 y_phys` (40-bit), `+0x08 u16 width`, `+0x0a u16 height`, `+0x0c..+0x12 crop_{x,y,w,h}`, `+0x30 u32 dcd` (`0=OFF, 1=ON`), `+0x34 u32 wordlen` (`0=8-bit, 1=10-bit`, `0x006d0294`), `+0x38 u32 dcd_comp_rate`, `+0x4c u32 aspect`, `+0x50 u32 yrange_cs`, `+0x68 u32 output_dev`, `+0x6c..+0x72 dst_{x,y,w,h}`. |
| `cpapp` DRAM address map | `0x00cee7b0` | `[0]`: `0x5_00000000` <-> CP `0x80000000` (size `0x7e000000`); `[1]`: `0x8_00000000` <-> CP `0x00000000` (size `0x80000000`). Linux System RAM / DMM = `0x4_00000000..0x4_ffffffff`. |
| `MLUT` MMIO bases (`IPTYPE 0..6`) | `0x00e9515c` | `0xf4009000 + IPTYPE * 0x100000` (`0xf4009000..0xf4609000`). `acquire_id 3..9` -> `IPTYPE {0,1,2,3,5,6,4}` (`0x0054d2b8`). |
| `MLUT` acquire/owner & config table | `0x01a7e578` (`0x80 B`) | `0x01a7e578..0x01a7e597`: 4 × `{u32 owner, u32 in_use}` for `MLUT_0..3`; `0x01a7e598..0x01a7e5f7`: 4 × `0x18 B` config slots (`0x0054d190..0x0054d4be`). |
| `VFX MLUT` active state | `0x01a6aefc` (`0x20 B`) | `0x004e87b0..0x004e8910`: `+0x00 state`, `+0x04 lookname`, `+0x08 ei_gain`, `+0x0c base_iso`, `+0x10 acquire_id`. |

### 1.3 `appFw.so` & `libsencore.so`

- **`appFw.so` `APPFW_SYSTEM_MODE`:** `0x285f040` returns `&*(u32*)(appFw_base + 0x07e5d428)` (`3 = Movie`, `2 = Stills`, `1 = Playback`).
- **`libsencore.so::sen_dma_transfer` (`+0x13d90`):** Calls `sen_control_cache_cp(dir, cp_addr, size)` (`+0xa450`), translates `0xf0000000..0xffffffff` via `+0xad30`, then executes `/dev/pcidma` ioctl. Direction `0` reads CP -> DMM (`scope_probe_c2_v1` uses ONLY direction `0`).

---

## 2. How to Run the 3-Second Zero-Write Probe on Your a7C II

1. Turn on your a7C II (Ver. 2.01) in **Movie Live View** (`Display LUT = ON` first, optionally repeat once with `Display LUT = OFF` to diff active `MLUT` slots).
2. Run offline verification first (zero USB):
```bash
python -B tools/run_scope_probe.py --selftest
python -B tools/parse_scope_probe.py --selftest
```
3. Run the 3-second **100% read-only** USB probe (auto-saves `readcheck_result.txt` into `camera_private/` and prints the decoded GO/NO-GO report):
```bash
python -B tools/run_scope_probe.py --go --firmware-shown 2.01
```
4. Re-parse any saved capture anytime:
```bash
python -B tools/parse_scope_probe.py "<path/to/readcheck_result.txt>"
```

---

## 3. Deliverables, Test Proofs & Exact SHA-256 Pins

| File | Purpose / Verification | Size | SHA-256 / Status |
|---|---|---:|---|
| `helper_c2/libJit_c2_level31_scope_probe_c2_v1.so` *(both `test` & `kit` copies identical)* | 100% read-only live hardware probe (`1 dir=0 DMA`, `0 dir=1`, `0 pwrite64`, `0 mprotect`, `PROT_READ` mmap only, `.bss=24 B`, streaming `>83 KB` maps) | `13,848 B` | `542713dbee8cd90b9817b5bdbea1aff2228d70456d23d0dbf045fd103097c6ec` |
| `scope_probe_c2_v1.c` | Freestanding AArch64 C source for read-only probe (streaming `/proc/self/maps` reader) | — | 27/27 host checks PASS (`-O2 -Wall -Wextra -Werror`) |
| `test_scope_probe_v1.c` | Exhaustive host test (`>92 KB` chunked maps, Linux DMM GO, `DCD=1` refusal, `CP_DRAM_8G` translation, fault tolerance, CT6 Level 31 contract) | — | 27/27 PASS |
| `build_scope_probe_v1.py` | End-to-end build, host test, CT6 contract check, Capstone read-only audit, dual `helper_c2/` deploy | — | PASS |
| `parse_scope_probe.py` | Full VPH / MLUT / `libObj` `OffBitmap` decoder + GO/NO-GO verdict | — | 4/4 `--selftest` PASS |
| `run_scope_probe.py` | Zero-edit standalone CT6 Level 31 runner + auto-decoder | — | 36/36 `--selftest` PASS + `--dry-run` PASS |
| `waveform_fc_core.h` / `waveform_fc_core.c` | Freestanding C core: 8/10-bit Waveform (IRE & S-Log3), Luma Histogram, native `ABGR8888` + `ARGB8888`, `MLUT_FCD`, VPH validator & Movie-LV guard | `4,916 B` `.text` | `0 B .data`, `0 B .bss`, `0` undef syms (`waveform_fc_core_arm64.o`) |
| `test_waveform_fc_core.c` | Host test suite + 33³ `.cube` False Color LUT generator | — | 55/55 PASS (`-O2 -Wall -Wextra -Werror`) |
| `a7cii_FalseColor_SLOG3.cube` / `a7cii_FalseColor_REC709.cube` | Zero-patch 60fps SD-card Display LUTs (`PRIVATE/SONY/PRO/LUT/`) | — | Verified & regenerated |

**Zero-Collision Guarantee:** Zero edits to `readcheck.c`, `apply_a7cii_suite.py`, `c2_level_run.py`, `ct6_level1_run.py`, `og_menu_*`, `big6_*`, `cineei_*`, `shutter_dial_*`, or any existing Wave 1–4 `.so` binaries. `libJit_c2_level31_scope_probe_c2_v1.so` writes **0 bytes** to camera RAM, registers, or flash.
