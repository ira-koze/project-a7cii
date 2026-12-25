# Wave 34 Path A — True Continuous 24p Internal Bayer RAW Video (`raw_video_cp_c2_v1` + `raw_video_c2_v1`)

> **Opt-In `--lab-raw-video` · 100% Volatile RAM-Only · `0` NAND · `0` NVRAM · `0` Paid Sony Licenses · `0 B` `appFw.so` RX Cave**
>
> Target: Sony ILCE-7CM2 (a7C II), Firmware Ver. `2.01` (`cpapp-b.bin` / `appFw.so` / `libObj.so` / `libsencore.so`).
> Silicon research foundation: [`docs/WAVE34_CONTINUOUS_RAW_VIDEO_SILICON_RESEARCH.md`](WAVE34_CONTINUOUS_RAW_VIDEO_SILICON_RESEARCH.md).

---

## 1. Architecture Overview

Wave 34 Path A taps the CXD90057 / BIONZ XR pre-ISP Bayer path (`CAMHEAD -> CAM0 L0 AIF_RawOut [aif_id=30] -> idle DmmCfg 0x0047 LPDDR4 8-slot ring`) while the normal `L0 -> L1` On-The-Fly (OTF) Movie LiveView & EVF/AF pipeline continues running, pulls frames across the 4-lane interchip PCIe fabric with zero CP CPU load via `/dev/pcidma` (`ioctl 0x40185001` -> `pcidma_transfer_async`), optionally compresses 12-bit Bayer losslessly using pure-integer ARM64 NEON ITU-T T.81 SOF3 LJ92, and writes standard Magic Lantern Video (`.MLV` v2.0) clips exclusively to removable SD storage via `libInfraFsys.so` (`Fsys_*`).

```text
IMX710 Sensor (2.3K OG 0x5020 / 2.3K 16:9 0x0b20|0x0ae0 / 3.5K 16:9 0x5002)
   |
   +--> CAM0 L0 --[OTF]--> L1 ISP / EVF / LCD / AF (unchanged)
   |       |
   |       +--> aif_id=30 RdcL0 (encType 0x07 12b packed | 0x00 16b)
   |              --> Lock-free 8-slot ring inside idle DmmCfg 0x0047 (333 MiB)
   |                  Controlled by raw_video_cp_c2_v1 (472 B Thumb-2 @ 0x00C2F5C0)
   |                  128 B Strongly-Ordered CP<->AP mailbox @ 0x00116900
   |
   +--> AP Linux AArch64 (`raw_video_c2_v1`, donor leaf didx=0x0221, 6 rows)
          --> /dev/pcidma ioctl 0x40185001 (multi-MB zero-CP-CPU eDMA pull)
          --> Pure-integer ARM64 NEON LJ92 (12b Bayer DPCM + Huffman, ~0.50x lossless)
          --> Strict 0-NAND libInfraFsys.so Fsys_* (/dev/mmca & /dev/mmcb ONLY)
          --> <drv>:/DCIM/107RAWV/RAWV0001.MLV  --->  tools/mlv_to_cinemadng.py
                                                       --> CinemaDNG 1.4 (31 sorted tags + sidecar)
```

---

## 2. Verified Ver. `2.01` Address & Disjoint Resource Map

### 2.1 CP Module (`raw_video_cp_c2_v1`, Levels `16` / `17`)

| Resource | Address / Range | Size | Verification / Disjointness |
| :--- | :--- | :--- | :--- |
| CP RX Cave | `0x00C2F5C0..0x00C2F798` | `472 B` (`<= 480 B`, 209 Thumb-2 insns) | `0` overlap vs all co-resident flagship CP modules (`og_multi_cp_w15`, `evffill`, `xpan_cp`, `af_spot_custom_cp`, `lcdfill`, `focusmap_og`, `cineei_cp`, `cp_wake_heal[_lab]`). Mutually exclusive with opt-in `ff60p_*` / `sq240p_cp` sensor modes. |
| CP RW Mailbox | `0x00116900..0x0011697F` | `128 B` (2 cache lines) | **Strongly-Ordered RW** (`XN=1`, bypasses D-cache). `0` overlap across **ALL 49+ existing CP modules** (strictly disjoint from `0x00117000` `ff60p_menu`, `0x00116000..0x00116820` `og_multi_cp_w15`, `0x00115780..0x001158C0` menus, `0x00117380..0x001173C0` Wake-Heal). |
| Hook 1 (`SetParamL0`) | `0x004E2C7A` (`d9 f8 70 00`) | `4 B` (`b.w 0x00C2F5C0`) | `SyncUtilityCamCore::SetParamL0` (`0` other CP modules touch `0x004E2000..0x004E4000`). Passthrough returns to `0x004E2C7E`; active rawOut returns to `0x004E2CE0`. |
| Hook 2 (`Post-EE`) | `0x004E2E48` (`09 f5 a9 60`) | `4 B` (`b.w 0x00C2F6CC`) | Captures `EEController::SetParamL0` return (`r1`), `RdcImage` `width`/`height` (`[r5+4]/[r5+6]`), computes stride & IEEE 802.3 CRC-32, publishes `wr_seq` with `dmb sy`. |
| `DmmCfg 0x0047` Lookup | `*(u32*)0x01A8C0CC + 0x238` | Runtime read-only check | Verifies `key == 0x0047`, `flags & 1 == 0` (undivided), `owner == 0` (idle in Movie), `size >= slot_count * slot_stride`. Fails closed (`ERR_POOL_BUSY`) if Stills capture holds `0x0047`. |
| Guard Anchors | `0x0012D660` (`setAif_RawOut`), `0x004E2C70`, `0x004E2E40` | `32 B` total | Verifies Ver. `2.01` `cpapp-b.bin` bytes verbatim before any write. |

### 2.2 5-State CP Mailbox Protocol (`0x00116900`, `magic = 'RAWV'`)

- **Cache Line 0 (`0x00..0x3F`, AP -> CP):** `magic`, `version=1`, `mode (0..4)`, `enc_type (0x00|0x07)`, `flags`, `slot_count (1..8)`, `slot_stride`, `rd_seq (+0x1C)`, `ring_phys_lo/hi`, `pool_bytes`, `probe_done`, `active_slot`, `target_sensor`.
- **Cache Line 1 (`0x40..0x7F`, CP -> AP):** `wr_seq (+0x40)`, `drop_cnt`, `width`, `height`, `bpp`, `line_stride`, `last_phys_lo/hi`, `otf_ok`, `otf_ret`, `crc32 (+0x68)`, `err`, `ts_ticks`, `vsync_hits`, `dmm_obj_va`.
- **5 Modes:**
  1. `mode = 0` (**Off**): 100% stock transparent passthrough (`0` overhead, `0` ring slots touched; AP restores 64 zero bytes so CP put-back diff is `0 B`).
  2. `mode = 1` (**Safe Single-Frame Silicon Gate Probe**): Arms `aif_id=30` for **exactly 1 frame** into slot 0 of idle `DmmCfg 0x0047`, computes IEEE 802.3 CRC-32 over `{w, h, bpp, stride, phys_lo, wr_seq}`, sets `probe_done = 1`, and **auto-disarms `mode = 0` in CP ISR**. Proves simultaneous `L0 -> L1` OTF + `aif_id=30` on first live silicon test with zero hang risk.
  3. `mode = 2` (**2.3K 3:2 Open Gate 24p RAW**): `0x5020` (`2334x1558`, 12-bit packed `encType=0x07`, `line_stride=3504`, `131.0 MB/s`).
  4. `mode = 3` (**2.3K 16:9 Low-RS 24p RAW**): `0x0b20`/`0x0ae0` (`2334x1314`, `8.34 ms` RS, 12-bit packed `110.4 MB/s`).
  5. `mode = 4` (**3.5K 16:9 24p RAW + NEON LJ92**): `0x5002` (`3504x1972` crop, `248.8 MB/s` raw -> `~125–175 MB/s` lossless LJ92).
- **Backpressure & Watchdog Safety:** When `(wr_seq - rd_seq) >= slot_count`, CP increments `drop_cnt` and falls straight through to stock `0x004E2C7E` (never spins, never blocks VSYNC, never trips CP WDT). On any non-zero `EEController::SetParamL0` error, CP sets `otf_ok = 0`, records `err`, and auto-disarms `mode = 0`.

### 2.3 AP Module (`raw_video_c2_v1`, Levels `36` / `37` / `38`)

- **Exclusive Dead Ver. `2.01` Donor Leaf:** `LEAF_VA = 0x059D9FE8`, `didx = 0x0221`, `grp = 536`, `sid = 0x06A2` (100% unique across all 1,425 leaves, `0` live-leaf leaks across all 962 stock live leaves), 6 native iconless rows @ `0x05987398..0x05987730` (`aliases 2299..2304`):
  - Row 0 (`2299`): `Off`
  - Row 1 (`2300`): `Silicon Probe (1f)`
  - Row 2 (`2301`): `2.3K OG 12b 24p`
  - Row 3 (`2302`): `2.3K 16:9 12b 24p`
  - Row 4 (`2303`): `3.5K LJ92 24p`
  - Row 5 (`2304`): `Probe Report Toast`
- **All 17 RELRO Callback Pointers Patched (`PB_N_PTR = 17`):** 5 leaf callbacks (`cond`, `get`, `set`, `commit`, `avail`) + 12 row `cond`/`avail` pointers so rows never show *"This function is currently disabled"*.
- **Zero Unrelocated PIC Pointers & Pure-Integer NEON:**
  - Strict inline `char[N]` arrays (zero `const char*` tables): `0` `R_AARCH64_ABS64`, `0` `R_AARCH64_RELATIVE`, `0` `.data.rel.ro*`, Section `1B` `0` internal ASCII pointers.
  - Capstone verified: `0` `ADRP`, `0` ARMv8.1 LSE, `0` FP-arithmetic, `0` NVRAM, lock-free `rawv_get()`, real AArch64 integer NEON instructions (`ld2`, `ld3`, `st2`, `ext`, `umin`, `umax`, `uaddw`, `addv`, `uminv`, `umaxv`).
  - Bounded anonymous bounce `mmap` allocations with `mmap_live == 0` when `Off` or after L38 `rawv_putback()`.
- **Strict 0-NAND Storage & Safety Invariants:**
  - Resolves `Fsys_GetDriveLetter`, `Fsys_GetMountDrives`, `Fsys_MakeDirectory`, `Fsys_Open`, `Fsys_Write`, `Fsys_Flush`, `Fsys_Close` dynamically with `APPFW_DLSYM_GOT` (`0x05BC1C10`) guard.
  - Queries **ONLY** removable SD block devices `"/dev/mmca"` and `"/dev/mmcb"`, cross-checks against `Fsys_GetMountDrives()`, and **fails closed** (`RAWV · INSERT SD CARD`) if `drv == 0` (POSIX fallback is ONLY permitted if `libInfraFsys.so` itself is absent, e.g., host/QEMU testing).
  - Writes `<drv>:/DCIM/107RAWV/RAWV0001.MLV` with UXMB toasts (`UX_SRC_RAWV = 33`) and `request_appfw_redraw()`.
  - Movie/Stills safety guard checks `PRM_whole_system_mode` (`0x07E5D428`) and `PRM_still_capture_status` (`0x07E5D5F8`) before arming.

---

## 3. Host `.MLV` v2.0 -> CinemaDNG 1.4 Pipeline (`tools/mlv_to_cinemadng.py`)

Pure Python standard library (zero external dependencies):
- Decodes `.MLV` v2.0 (`MLVI`, `RAWI`, `VIDF`, `WAVI`, `INFO`, `RTCI`, `EXPO`, `LENS`) across **all 3 pixel encodings**: 12-bit packed (`encType=0x07`), 16-bit uncompressed (`encType=0x00`), and ITU-T T.81 SOF3 12-bit 2-component Bayer LJ92 (`videoClass & 0x20`).
- Emits DaVinci Resolve-ready **CinemaDNG 1.4** sequences with **31 strictly ascending IFD0 tags**: `NewSubfileType`, `ImageWidth`, `ImageLength`, `BitsPerSample=16`, `Compression=1`, `Photometric=32803 (CFA)`, `Make`, `Model`, `StripOffsets`, `Orientation`, `SamplesPerPixel`, `RowsPerStrip`, `StripByteCounts`, `Software`, `DateTime`, `CFARepeatPatternDim (2x2)`, `CFAPattern (RGGB)`, `DNGVersion (1.4.0.0)`, `DNGBackwardVersion (1.4.0.0)`, `UniqueCameraModel`, `BlackLevel`, `WhiteLevel`, IMX710 `ColorMatrix1` (StdA) & `ColorMatrix2` (D65), `AsShotNeutral`, `BaselineExposure`, `CalibrationIlluminant1 (17)`, `CalibrationIlluminant2 (21)`, SMPTE 12M `TimeCodes (51043)`, `FrameRate (51044)`, and `ReelName (51081)` + `<reel>_sidecar.json`.
- Built-in `--validate` mode enforces strictly ascending tag order, all 31 required tags, valid DNG 1.4/CFA/strip bounds.
- Security hardened: rejects UNC/Windows device prefixes (`\\`, `//`, `\\?\`, `\\.\`), control bytes (`< 0x20`), `..` path traversal, unsafe reel names, symlink ancestors, symlinked destination subtrees, and malformed/truncated MLV blocks before performing filesystem writes.

---

## 4. Verification Summary

| Gate | Scope | Verdict |
| :--- | :--- | :--- |
| ARMv7-R CP ASM + Capstone | `raw_video_cp_tramps.S` @ `0x00C2F5C0` | **PASS** — `472 B <= 480 B` (209 Thumb-2 insns; `vsync=0x00c2f5c0`, `done=0x00c2f6d4`) |
| ARMv7-R CP Concrete Oracle | `cp_oracle.ARMv7ROracleSim` (8 scenarios) | **PASS 8/8** — Mode 0 passthrough, Mode 1 1f probe + `0x0047` auto-resolve + bit-exact CRC-32 (`0xd3eb3ece`) + auto-disarm, Mode 2 8-slot ring + drop + wrap, Stills `0x0047` fail-closed, OTF error fail-closed, pool OOB + u32-wrap + oversized probe fail-closed (`ERR_BAD_CFG`) |
| CP Peer Collision Audit | 49 existing CP modules | **PASS** — `0` collisions (`0x00116900..0x0011697F` disjoint from ALL 49 CP modules; `0x00C2F5C0..0x00C2F798` disjoint from all co-resident flagship CP) |
| Host x86_64 C Tests | `test_raw_video_v1.c` (`-O2 -Wall -Wextra -Werror`) | **PASS** — `213 passed, 0 failed` (`0.501x` lossless LJ92 ratio on 2.3K/3.5K Bayer slices) |
| WSL2 QEMU AArch64 NEON | `qemu-aarch64-static -cpu cortex-a53` | **PASS** — `TARGET=AArch64-NEON-SIMD`, `213 passed, 0 failed`, bit-exact NEON vs scalar LJ92 & 12b unpack |
| ELF64 `.rela.*` + Capstone PIC | `raw_video_block.c` -> `blk.o` / `blk.bin` (`17,872 B`) | **PASS** — `0` ABS64/RELATIVE, `0` `.data.rel.ro*`, `0` ADRP, `0` LSE, `0` FP-arith, `0` NVRAM, Section `1B` `0` ptrs, lock-free `rawv_get()`, real NEON integer ops (`addv/ext/ld2/ld3/st2/uaddw/umax/umaxv/umin/uminv`) |
| `c2_level_run --selftest` | All 5 staged `.so` modules (L16/L17/L36/L37/L38) | **PASS 5/5** — `36/36` each, all `<= 29,128 B` (`>= 36 KB` headroom under `65,520 B`) |
| Layer-1 QEMU Coexistence | 10-module CP+AP coexistence + Menu Walker | **PASS** — `all_ok=True`, `cp_diff=0 B`, `raw_video didx=0x0221 nrows=6 transitions=6/6 ok=True`, `1,425` leaves walked, `0` live-leaf leaks across `962` live leaves |
| Global Collision & Section 1B | `audit_all_collisions.py` w/ staged headers | **PASS** — `58/58` mode profiles, `48/48 expected_pb_*.h` PIC-ptr clean, `0` collisions / guard clashes / `.rela.dyn` overlaps |
| CinemaDNG 1.4 & Security Suite | `tools/tests/test_mlv_to_cinemadng.py` | **PASS 6/6** — 12b packed, 16b uncomp, LJ92 lossless, C-emitted `.MLV` bit-exact cross-val, 31 sorted DNG 1.4 tags, UNC/device/`..`/control/symlink/corrupt-MLV rejection |

### Staged Binary & Header Artifacts (`.build_work/build_raw_video_v1/`)

- `helper_c2/libJit_c2_level16_raw_video_cp_c2_v1.so` (`11,840 B`, `sha256=e891684669fdc08266e8110122f832fe4e353acd0ac3d3c024b7f555ae1ec579`)
- `helper_c2/libJit_c2_level17_raw_video_cp_c2_v1.so` (`11,808 B`, `sha256=1e6560e83c0aa1c5c74e1f7f81499227dd2160b2f36b399ac62c80a7737b2885`)
- `helper_c2/libJit_c2_level36_raw_video_c2_v1.so` (`27,528 B`, `sha256=d8c56814012386151ee070688cbc06cc03cbf3a3fd1b9e1d553aa5c78d3e7e79`)
- `helper_c2/libJit_c2_level37_raw_video_c2_v1.so` (`29,128 B`, `sha256=1d801605c8f68a0bc9fc38b5a50881ec68f4dba132e402483d23b9abd929b24a`)
- `helper_c2/libJit_c2_level38_raw_video_c2_v1.so` (`28,872 B`, `sha256=33f1992faa6518320e94b5682e9f245cec6838d3c100a8c9a03004378d92dc4d`)
- `helper/expected_words_raw_video_cp_c2_v1.h`
- `helper_pp/expected_pb_raw_video_c2_v1.h`

