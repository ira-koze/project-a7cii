# Wave 32 — `raw_stack_c2_v1` v3 (NEON SIMD Engine & 6 Real-Silicon Fixes)

**Target Hardware:** Sony ILCE-7CM2 (a7C II), Firmware Ver. `2.01`, ARMv8.0-A Cortex-A53 (`NEON` integer SIMD, `-mno-outline-atomics`, zero LSE, zero FP arithmetic)  
**Module:** `raw_stack_c2_v1` — Revision **3** (`L36` / `L37` / `L38`, exclusive donor leaf `0x05AC0618`, `didx=0x043E`, `grp=1073`, `sid=0x07FD`, 6 exclusive native rows `3313..3318 @ 0x05A84E70`, zero new menus)  
**Safety Invariants:** `0 B` RX cave, `0 B` CP cave, `0` NVRAM writes, `0` NAND writes, `0` `pwrite64` in Level 36, `0` paid license touches, `0` PII, 100% RAM-only & put-back clean (`cp_diff = 0 B`).

---

## 1. Executive Summary

Wave 32 upgrades `raw_stack_c2_v1` from Wave 29 v2 to production-ready **v3** without adding any new menu entries or altering its exclusive donor footprint (`0x05AC0618 / didx=0x043E`). v3 closes **all 6 real-silicon hardware bugs** identified during Wave 32 architecture auditing and wires **all 6 verified Cortex-A53 NEON SIMD kernels** directly into the freestanding PIC `appFw.so` block:

1. **Bug 1 (CRITICAL — Real-Silicon Showstopper):** Fixed Linux AArch64 `O_DIRECTORY = 0x4000` (v2 used x86_64 `0x10000`, which is `O_DIRECT` on AArch64!) across all directory `openat` calls and probed `/mnt/sd/DCIM` first with `/mnt/sd0/DCIM` and `/mnt/sd1/DCIM` fallback.
2. **Bug 2 (HUD Overlap + Dual Pixel Format):** Relocated the `rawnr_render_offbitmap` HUD pill strictly inside the `640×480` safe zone (`y = 54..66`, `x = 16..204`; **`0 px`** on Sony top bar `y < 48` and bottom bar `y >= 432`) and added full support for both Sony `fmt == 1` (`RGBA4444` = `(R4<<12)|(G4<<8)|(B4<<4)|A4`) and `fmt == 2` (`ABGR8888` = `(A8<<24)|(B8<<16)|(G8<<8)|R8`) via Porter-Duff UNDER compositing.
3. **Bug 3 (Burst Flush Race):** Replaced the hardcoded `80 ms` post-burst delay with an async burst-completion stability poll (`rs_flush_poll`) that waits for `STILL_STAT == 0`, expected `.ARW` arrival, and byte-size stability (`200 ms` consecutive match, `20 s` timeout, clean cancel).
4. **Bug 4 (Reboot-Safe Sequence Counter & Atomic Writes):** Scans existing `/DCIM/103RAWN/` (`RAWN_NNNN.DNG`) and `/DCIM/104CDNG/` (`C####`) entries on initialization so `out_seq` and `cdng_clip_seq` never clobber earlier shots across power cycles; every DNG/sidecar writes atomically via `*.TMP -> fsync(82) -> close(57) -> renameat(38)` + parent directory `fsync`.
5. **Bug 5 (CinemaDNG 14-Bit Packing & Continuous Hi+ Burst):** Added lossless 14-bit MSB-first NEON bit-packing (`BitsPerSample = 14`, **`-12.50%`** SD write bandwidth, `32,768/32,768` bit-exact round-trip) and continuous Hi+ `S2` shutter-hold capture (`PID 0x4038` / `0x4039`) with Single-Shot fallback and guaranteed `S2` release on exit/cancel.
6. **Bug 6 (Metadata & Cross-Module Parity):** Added 256 KB ARW header probe with Sony XOR LFSR decryption (`SR2SubIFD` `0x7313` WB + `0x7310` BlackLevel), live Ver. `2.01` `appFw.so` PAL/NTSC selector read (`0x0287ABD8 -> 0x07E82C90`: `0 = 23.976p [24000/1001, TB=24]`, `1 = 25p [25/1, TB=25]`), live Digital Slate `'SLAT'` (`0x05AE6598`) Roll/Scene/Take sync into CinemaDNG `ReelName` (`A001_R<RR>_C<CCCC>`) and JSON sidecar, and full Session Snapshot `'CSNP'` (`0x05A9EA48`) state ABI preservation (`out_seq @ +0x50`, `cdng_clip_seq @ +0x54`, `v3_flags @ +0x60`).

---

## 2. Verified Artifacts & SHA-256 Pins

All three freestanding shared objects are strictly under the `65,520 B` loader ceiling, carry `DT_SONAME = libJit.so`, `0` `DT_NEEDED`, `0` undefined dynamic symbols, `0` LSE, `0` FP/SIMD registers in loader `.text`, `0` `pwrite64` in Level 36, and emit the strict M11 verification banner (`== level 36/37/38: ... the sites of raw_stack_c2_v1 in appFw.so` + ` mapped at `).

| Artifact | Size (Bytes) | Cap Headroom | SHA-256 |
|---|---:|---:|---|
| `helper_c2/libJit_c2_level36_raw_stack_c2_v1.so` | `47,432` | `-18,088 B` | `6b6a79e58bb6e3606c3fdc3d28615f8a2e9dc7e084a63b9b4fe962ff5b92b944` |
| `helper_c2/libJit_c2_level37_raw_stack_c2_v1.so` | `49,048` | `-16,472 B` | `037d49fb6d7e591ff48928202e215144ce7345fb3b1fe94c741f30314ad65c67` |
| `helper_c2/libJit_c2_level38_raw_stack_c2_v1.so` | `48,896` | `-16,624 B` | `36d50951e9c8f73a04615d3ec73ea2661ee6f34f186d5851c10993a39b92e01a` |
| Embedded PIC NEON Block (`rawnr.bin`) | `37,680` | `8,752` AArch64 insns | `0` ADRP, `0` LSE, `0` FP arithmetic, lock-free `rawnr_get()` |

### Capstone Verified AArch64 NEON Integer SIMD Opcodes (`16/16` Present)

`addv`, `ld4`, `rshrn`, `rshrn2`, `shrn`, `st3`, `st4`, `uabd`, `uadalp`, `uaddw`, `uaddw2`, `umin`, `umlal`, `umlal2`, `umull`, `umull2`.

---

## 3. All 6 Real-Silicon Bug Fixes — Technical Verification

### Bug 1: AArch64 `O_DIRECTORY = 0x4000` & SD Mount Probing
- **Root Cause:** On Linux AArch64 (`include/uapi/asm-generic/fcntl.h`), `O_DIRECTORY` is `0040000` (`0x4000`), whereas `0x10000` is `O_DIRECT`. Passing `0x10000` to `openat` on real AArch64 silicon caused `-EINVAL` when opening `/mnt/sd/DCIM`.
- **Fix:** Defined `RS_AARCH64_O_DIRECTORY = 0x4000u` and used `O_RDONLY | 0x4000u` in `rs_open_dir()` across all DCIM/subfolder scans, plus probe order `/mnt/sd/DCIM` -> `/mnt/sd0/DCIM` -> `/mnt/sd1/DCIM`.
- **Verification:** Executed real Linux AArch64 `svc #0` `openat(AT_FDCWD, dir, 0x4000)` + `getdents64` inside WSL2 QEMU Cortex-A53; confirmed directory open succeeds and regular-file open with `0x4000` returns `-ENOTDIR` (`-20`).

### Bug 2: Safe-Zone HUD (`y = 54..66`) + Dual `RGBA4444` / `ABGR8888` Porter-Duff UNDER
- **Root Cause:** v2 rendered at `y = 14..32` (overlapping Sony's top status bar `y < 48`), assumed 16-bit only, and packed alpha in the high nibble instead of Sony's `RGBA4444` low nibble.
- **Fix:** Relocated the glass status pill strictly to `x = 16..204, y = 54..66` (`13 px` height: 1 px border + 2 px pad + 7 px 5×7 glyph row + inline 5 px progress bar + 2 px pad + 1 px border). Implemented both `fmt == 1` (`RGBA4444`) and `fmt == 2` (`ABGR8888`) with exact Porter-Duff UNDER (`dst_hud OVER src`) so Sony native overlays always remain on top.
- **Verification:** Independent Python judge audited the ARM64-rendered `640×480` buffers:
  - Bounding box: `x = [16..204]`, `y = [54..66]`, `2,453` non-zero pixels.
  - Top bar (`y < 48`) overlap: **`0 px`**. Bottom bar (`y >= 432`) overlap: **`0 px`**.
  - Cross-format parity (`RGBA4444 == ABGR8888` on 4-bit channels): **`0` mismatches across `2,453 px`**.
  - Visual render inspected in `renders/raw_stack_v3_hud.png`.

### Bug 3: Async Burst-Completion SD Flush Barrier
- **Root Cause:** v2 slept a fixed `80 ms` after triggering a burst before scanning DCIM, racing Sony's asynchronous SD writer on 33 MP ARW bursts.
- **Fix:** Added `rs_flush_poll` state machine + `rs_wait_burst_flush()`: polls `STILL_STAT == 0`, waits until at least `target_new` fresh `.ARW` files appear past the pre-burst high-water mark, and confirms every new file's size is non-zero and unchanged across `200 ms` (`2` consecutive ticks), with a `20 s` safety ceiling and immediate cancel on mode change or shutdown.

### Bug 4: Reboot-Safe Sequence Counter & Atomic File Writes
- **Root Cause:** In-RAM `out_seq` and `cdng_clip_seq` reset to `0` on camera reboot, overwriting `RAWN_0001.DNG` / `C0001`.
- **Fix:** Added `rs_parse_rawn_seq()` and `rs_parse_cdng_seq()` to scan `/DCIM/103RAWN/` and `/DCIM/104CDNG/` on first worker init and advance past the highest existing sequence (`1..9999`). Every DNG and JSON sidecar writes via `*.TMP -> fsync(82) -> close(57) -> renameat(38)` + parent directory `fsync`.

### Bug 5: Lossless 14-Bit Bit-Packed CinemaDNG (`-12.5%` BW) & Hi+ Burst Optimization
- **Root Cause:** Unpacked 16-bit DNG frames wasted 2 zero bits per 14-bit IMX710 sample (`66 MB/frame` vs `57.75 MB/frame`), and single-shot polling capped CinemaDNG capture cadence.
- **Fix:** Implemented `rs_neon_pack14_u16()` (4 pixels -> 7 bytes MSB-first, TIFF/DNG `BitsPerSample = 14`, `Compression = 1`, exact **`-12.50%`** raw payload reduction) and continuous Hi+ `S2` hold burst (`PID 0x4038` / `0x4039`) with automatic Single-Shot fallback and guaranteed `S2` release.

### Bug 6: `SR2SubIFD` WB (`0x7313`), Live PAL/NTSC Frame Rate, Digital Slate `'SLAT'` Sync & `'CSNP'` ABI
- **Sony `SR2SubIFD` WB & BlackLevel:** Probes up to `256 KB` of the reference `.ARW`, parses `IFD0 -> ExifIFD (0x8769) -> MakerNote (0x927C)` and `SubIFD / SR2SubIFD (0x7200/0x7201/0x7221)`, decrypts with the Sony 4-word XOR LFSR (`rs_sony_decrypt_words()`), and extracts `WB_RGGBLevels` (`0x7313`) into DNG `AsShotNeutral` (`50728`) plus `BlackLevel` (`0x7310`) into `BlackLevel` (`50714`).
- **Live Ver. `2.01` PAL/NTSC Selector:** Reads `appFw.so` getter `0x0287ABD8 -> 0x07E82C90` (`0 = NTSC 23.976p [24000/1001, TB=24]`, `1 = PAL 25p [25/1, TB=25]`).
- **Digital Slate `'SLAT'` Sync (`0x05AE6598`):** Reads live Roll/Scene/Take (`+0x28/+0x2C/+0x30` when magic `'SLAT'` and `inited != 0`) into CinemaDNG `ReelName` (`A001_R<RR>_C<CCCC>`, tag `51081`) and `CLIP.JSON` sidecar (`0` PII).
- **Session Snapshot `'CSNP'` ABI (`0x05A9EA48`):** Preserved `_Static_assert`-verified offsets in `struct rawnr_state`: `out_seq @ +0x50`, `cdng_clip_seq @ +0x54`, `v3_flags @ +0x60`.

---

## 4. NEON v3 Kernel Suite & Bounded Memory Budget

All 6 kernels from `raw_stack_v3_proto_bench.c` are integrated into `tools/src/raw_stack_neon.c` and compiled directly into the PIC block:

| Kernel | Function | Measured Performance / Accuracy |
|---|---|---|
| 64-B NEON Band Zero | `rs_neon_zero()` | `56.5×` QEMU / `166.2×` Host speedup over scalar zero |
| 32-px Unrolled Widen-Accum | `rs_neon_accum_u16_to_u32()` | Paired with 64-row streaming `pread64` (**`64×` fewer `pread64` syscalls**) |
| Q32 NEON Reciprocal Divide | `rs_neon_finalize_recip_u32_to_u16()` | **`9.39×`** Host speedup for non-pow2 `N=2..16`; **`61,440/61,440` bit-exact** (`0` errs) |
| Adaptive Poisson-Gaussian Ghost Rejector | `rs_neon_ghost_accum_u16()` + `rs_ghost_finalize_u32()` | **`+41.62 dB`** (`99.17%`) moving-object ghost RMSE suppression (`1834.04 -> 15.22 LSB`) while keeping **`+9.142 dB`** static 8f SNR (vs `+9.151 dB` v2); Q2 `u8 wacc` halves weight buffer |
| 3×3 Multi-Tile 3-Level Pyramid + Q4 Align | `rs_align_tile_c2f()` + `rs_align_3x3_robust()` | `±64 px` range; recovers `[+44, -36]` shift to exact pixel despite moving foreground center outlier (`339` SAD evals/tile) |
| NEON 14-Bit MSB-First Bit-Packer | `rs_neon_pack14_u16()` / `rs_unpack14_to_u16()` | **`-12.50%`** payload size; **`32,768/32,768`** bit-exact round-trip & scalar parity (`0` errs) |

**33 MP Streaming Scratch Footprint:** By encoding adaptive ghost weights in Q2 (`w_q2 ∈ {0,1,2,3,4}`, max 16-frame sum `64 <= 255` in `u8 wacc_band`), aliasing alignment tiles onto `acc_band`, and writing finalized rows in-place onto `cur_band`, the full `7008 × 64`-row streaming buffer stays strictly under `4 MiB` (**`4,036,608 B = 3.85 MiB`**).

---

## 5. End-to-End Verification Matrix

| Verification Gate | Result | Details |
|---|---|---|
| Host x86_64 C Unit Tests (`-O2 -Wall -Wextra -Werror`) | **PASS** | `379/379` assertions (`FAIL=0`) |
| WSL2 QEMU AArch64 Cortex-A53 C Unit Tests (`-O2 -Wall -Wextra -Werror`) | **PASS** | `420/420` assertions (`TARGET=AArch64-NEON-SIMD`, `FAIL=0`), incl. real Linux AArch64 `openat(..., 0x4000)` + `-ENOTDIR` + atomic `renameat` |
| Python Outside Judge — 4× DNG 1.4 SNR (`verify_raw_dng_snr.py`) | **PASS** | `4f`: `+6.05 dB` (Δ `+0.03 dB`), `8f`: `+9.05 dB` (Δ `+0.02 dB`), `16f`: `+12.08 dB` (Δ `+0.04 dB`), `8f handheld`: `+9.11 dB` (Δ `+0.08 dB`), `27/27` DNG 1.4 tags |
| Python Outside Judge — Moving-Object Ghost Rejection | **PASS** | Static 8f SNR `+9.142 dB` (v2 `+9.151 dB`); moving-object RMSE `1834.04 -> 15.22 LSB` (**`+41.62 dB` = `99.17%` suppression**) |
| Python Outside Judge — 6-Frame 14-Bit Packed CinemaDNG + Slate + SR2 WB | **PASS** | `6` frames, `31/31` tags, `BPS=14` (`-12.5%` BW), Reel `A001_R03_C0001` (`Slate R03/S07/T02`), SR2 WB `0x7313` verified, `0` pixel diffs, valid `CLIP.JSON` |
| Python Outside Judge — `640×480` ARM64 HUD & Visual PNG Audit | **PASS** | `y=[54..66] x=[16..204]`, `0 px` on `y<48` & `y>=432`, `RGBA4444 == ABGR8888` (`0` diffs across `2,453 px`), visual render verified (`renders/raw_stack_v3_hud.png`) |
| Capstone PIC + NEON v3 Audit (`rawnr.bin`) | **PASS** | `37,680 B` (`8,752` insns), `0` ADRP, `0` LSE, `0` FP arith, `0` NVRAM, lock-free `rawnr_get()`, `16/16` NEON ops |
| ELF & M11 Banner Audit (`L36/37/38`) | **PASS** | All `<= 49,048 B <= 65,520 B`, `DT_SONAME=libJit.so`, `0` `DT_NEEDED`, `0` LSE/FP/SIMD in loader `.text`, `0` `pwrite64` in L36, strict M11 banners |
| Cross-Module Collision Audit | **PASS** | `0` overlaps across `150` peer `appFw.so` headers |
| `c2_level_run --selftest` (`L36`, `L37`, `L38`) | **PASS** | `3 × 36/36` PASS |
| Layer-1 QEMU Coexistence (10-Module Cinema Lab Stack) | **PASS** | `all_ok=True`, `pb_callbacks=10/10`, `raw_stack didx=0x43e` (`nrows=6`, `transitions=6/6`, `row_labels=6/6`), `menu_walker.ok=True`, `menu_list_bounds.ok=True`, `live_leaf_row_leaks=0`, `putback appfw_text_restored=True`, `cp_diff=0 B` |
