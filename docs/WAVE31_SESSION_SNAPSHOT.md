# Wave 31 Track 9 — In-Camera SD-Card Session Snapshot & Battery-Swap Auto-Restore (`session_snap_c2_v1`)

**Target:** Sony ILCE-7CM2 (a7C II, Firmware Ver. `2.01`, ARMv8.0-A Cortex-A53)  
**Architecture:** Standalone Freestanding Levels `36 / 37 / 38` (`libJit.so`), `Tab 0 G01 #14` (`"Session Snapshot"`, `G01: 13 -> 14 <= 18`)  
**Safety Guarantee:** **0 B `appFw.so` RX cave**, **0 B CP RX cave**, **0 `libObj` vtable hooks**, **0 NAND writes**, **0 NVRAM writes**, **0% brick risk**.

---

## 1. Overview

RAM-resident Cinema Lab modules reset to stock defaults whenever the camera is power-cycled or a battery is swapped. `session_snap_c2_v1` adds atomic, CRC-32-protected SD-card persistence under `/mnt/sd/PRIVATE/CINEMALAB/` (with `/mnt/sd0/PRIVATE/CINEMALAB/` fallback) without writing a single byte to camera NAND or NVRAM and without modifying any peer module binary.

### Menu Rows (`Tab 0 G01 #14` — `"Session Snapshot"`)

| Row | Alias | Raw Val | Label | Action |
|----:|------:|--------:|-------|--------|
| 0 | `1257` | `0` | `Auto-Save: ON` / `Auto-Save: OFF` | Flips `auto_save_on` (`1 <-> 0`), updates Row 0 label immediately, persists `SESSION_STATE.BIN`, posts UXMB toast (`UX_SRC_SESSION = 30`) |
| 1 | `1258` | `1` | `Save Session` | Immediate atomic snapshot of all loaded Cinema Lab peers -> `SESSION_STATE.BIN` + `SESSION_STATE.JSON` |
| 2 | `1259` | `2` | `Restore Session` | Reads + CRC-32-verifies `SESSION_STATE.BIN`, replays all safe saved states cleanly |
| 3 | `1260` | `3` | `Save Slot A` | Atomic snapshot -> `SESSION_SLOT_A.BIN` + `SESSION_SLOT_A.JSON` |
| 4 | `1261` | `4` | `Load Slot A` | Verifies + replays `SESSION_SLOT_A.BIN` |
| 5 | `1262` | `5` | `Save Slot B` | Atomic snapshot -> `SESSION_SLOT_B.BIN` + `SESSION_SLOT_B.JSON` |
| 6 | `1263` | `6` | `Load Slot B` | Verifies + replays `SESSION_SLOT_B.BIN` |
| 7 | `1264` | `7` | `Clear Saved` | Unlinks `SESSION_STATE.BIN` + `SESSION_STATE.JSON` (and any stale temp files) |

---

## 2. Ver. `2.01` Dead-Leaf Allocation (100% Dead-Owner, 0 Leaks, 0 Collisions)

Audited directly against stock Ver. `2.01` `appFw.so` and all `136` existing peer headers plus Wave 31 tracks:

| Field | Value |
|-------|-------|
| Donor Leaf VA | `0x05A9EA48` |
| Descriptor Index (`didx`) | `0x0170` |
| Native Group (`grp`) | `365` (`< 1425`) |
| Setting ID (`sid`) | `0x060C` |
| Stock Visibility (`en9`) | `0` -> `1` (flipped strictly last) |
| Stock Tab Presence (`in_tab`) | `0` (not in any stock tab) |
| Stock Parent Container | `cid = 0x016E` @ `0x05A60218` (`vis4c = 0`, `vis4e = 0`) |
| Event Pairs (`ev_pairs`) | `0` |
| Native Contiguous Rows | `0x05A96198..0x05A966A0` (8 rows, stride `0xB8`, all native `grp = 365`) |
| Aliases | `1257..1264` (`row+0x60 = 0..7`, `row+0x64 = 0x060C`, `stmv = (1, 1)`) |
| Iconless Clearing | Leaf `+0x60` and row `+0x48` cleared to `0xFFFFFFFF`; leaf `+0x24` patched `0x00F0 -> 0x04B7` |
| RB-Tree Rebinds | `0` |
| `clab_rel_ptrs` | `0` |
| `appFw.so` `pb_ptr` Slots | `21` stock `R_AARCH64_RELATIVE` slots (5 leaf + 16 row), `0` stock-NULL slots |
| `appFw.so` `seg0` Writes | `0` (`s0 = 2` read-only guards only: ELF header + `dlsym@plt`) |

---

## 3. Zero-Coupling Dynamic Peer Discovery & Safe Replay (22 Peers)

`session_snap_c2_v1` discovers loaded Level 37 peers at runtime by reading each peer's `hdr_leaf_va + 0xA8` (`fn_avail`), aligning down to the 4 KiB page boundary (`blk = fn_avail & ~0xFFFULL`), and validating both `hdr.magic` and `hdr.base == appFw_base`. Unloaded peers are skipped without error.

### 20 Discoverable Menu Peers

| ID | Peer | Leaf VA | Header Leaf VA | Magic | Mode Guard | Safe Row Mask | Excluded One-Shot / Destructive Rows |
|---:|------|---------|----------------|-------|------------|---------------|--------------------------------------|
| 0 | `open_gate` | `0x05A43BC8` | `0x05A43BC8` | `MOGN` / `MOGP` | STILLS ONLY (`sysmode==2`) | `0x0000003F` (`0..5`) | — |
| 1 | `ff60p` | `0x05AA80B0` | `0x05AA80B0` | `F60P` | STILLS ONLY | `0x0000000F` (`0..3`) | — |
| 2 | `desqueeze` | `0x05A10C08` | `0x05A10C08` | `DSQ2` | STILLS ONLY | `0x000007FF` (`0..10`) | — |
| 3 | `monitor_lut` | `0x059ECA18` | `0x059ECA18` | `MLTR` | STILLS / MOVIE idle | `0x000003FF` (`0..9`) | RAM slots `10..25`, row `26` (SD Import) |
| 4 | `cinema_scopes` | `0x05A196D0` | `0x05A196D0` | `SCOP` | STILLS / MOVIE idle | `0x00000FFF` (`0..11`) | row `12` (`ETTR Snap`) |
| 5 | `frame_guides` | `0x05A59068` | `0x05A59068` | `FMGD` | STILLS / MOVIE idle | `0x00000FFF` (`0..11`) | — |
| 6 | `guide_matte` | `0x05A53430` | `0x05A59068` | `FMGD` | STILLS / MOVIE idle | `0x0000003F` (`0..5`) | — |
| 7 | `comp_grid` | `0x05A86B50` | `0x05A59068` | `FMGD` | STILLS / MOVIE idle | `0x007FFFFF` (`0..22`) | — |
| 8 | `cinema_hud` | `0x05AB8790` | `0x05A31D60` | `XPAN` | STILLS / MOVIE idle | `0x0000001F` (`0..4`) | — |
| 9 | `evf_debounce` | `0x05AE9440` | `0x05AE9440` | `WEVF` | STILLS / MOVIE idle | `0x0000001F` (`0..4`) | Non-contiguous `raw_val` (`0x1F,0x02,0x20,0x09,0x1E`) |
| 10 | `lcd_d65_cal` | `0x05AADD50` | `0x05AADD50` | `LCD6` | STILLS / MOVIE idle | `0x00000007` (`0..2`) | — |
| 11 | `film_roll` | `0x05A22440` | `0x05A22440` | `FILM` | STILLS ONLY | `0x00000007` (`0..2`) | — |
| 12 | `film_recipes` | `0x05A534F0` | `0x05A534F0` | `FRCP` | STILLS ONLY | `0x000003FF` (`0..9`) | — |
| 13 | `pano_xpan` | `0x05A31D60` | `0x05A31D60` | `XPAN` | STILLS ONLY | `0x00000007` (`0..2`) | — |
| 14 | `stills_fx` | `0x05A657A8` | `0x05A657A8` | `STFX` | STILLS ONLY | `0x000001FF` (`0..8`) | row `9` (Stock Grain toggle), row `10` (Clean Copy toggle) |
| 15 | `live_film_fx` | `0x05ADDAD8` | `0x05ADDAD8` | `FFXL` | STILLS / MOVIE idle | `0x0000007F` (`0..6`) | — |
| 16 | `textures` | `0x059C1C90` | `0x059C1C90` | `CTEX` | STILLS / MOVIE idle | `0x0000003F` (`0..5`) | — |
| 17 | `ghost_ire` | `0x05AB8C10` | `0x05AB8C10` | `GHST` | STILLS / MOVIE idle | `0x0000007D` (`0,2..6`) | row `1` (`Grab Ref Frame`) |
| 18 | `pro_audio` | `0x05AAEA10` | `0x05AAEA10` | `AUDL` | STILLS / MOVIE idle | `0x0000000F` (`0..3`) | row `4` (`1kHz WAV`), row `5` (`SMPTE LTC WAV`) |
| 19 | `cinema_vitals` | `0x05AAE590` | `0x05AAE590` | `VITL` | STILLS / MOVIE idle | `0x0000003F` (`0..5`) | — |

### 2 Direct Volatile Extended Metadata Peers

- **Digital Slate (`0x05AE6598`, magic `SLAT`):** reads/restores `inited (+0x24, latched to 1 before write)`, `roll (+0x28, 1..99)`, `scene (+0x2C, 1..999)`, `take (+0x30, 1..999)`, `auto_log (+0x34, 0..1)` directly in `hdr.data` without ever invoking Clap/Beep/SD Bench callbacks.
- **Focus Rack A-B (`0x05A7F400`, magic `FCRK`):** skips if `rack_active (+0x24) != 0`; otherwise reads/restores `has_a (+0x28)`, `has_b (+0x2C)`, `pos_a (+0x30)`, `pos_b (+0x34)`, `stored_lens_id (+0x38)`, `speed_idx (+0x3C, 0..4)`, `speed_init (+0x84, latched to 1)`, and focus limiter `lim_active (+0x260)` / `lim_lo (+0x264)` / `lim_hi (+0x268)` without ever driving the focus motor.

### Strict Replay Safety Guards

- Recording guard (`rec_stat != 0`): refuses restore and pauses auto-save.
- Playback/USB guard (`sysmode != 2 && sysmode != 3`): skips all peer replays.
- Stills-only guard: `open_gate`, `ff60p`, `desqueeze`, `film_roll`, `film_recipes`, `pano_xpan`, and `stills_fx` only replay when `sysmode == 2` (STILLS) and `rec_stat == 0`.
- Per-peer validation: verifies `entry.leaf_va`, `entry.magic`, `safe_row_mask`, live `row+0x60 == entry.raw_val`, and `peer_avail() == 0` before calling `peer_set(raw_val)` + `peer_commit(alias)`; skips no-op matches to avoid redundant CP DMA or toast churn.
- Boot override protection: any manual user menu action sets `boot_restored = 1` so a deferred boot restore never clobbers explicit user choices.

---

## 4. Atomic Crash-Safe SD Format & Zero-Wear Worker

- **Directory:** `/mnt/sd/PRIVATE/CINEMALAB/` (fallback `/mnt/sd0/PRIVATE/CINEMALAB/`), created via `SYS_mkdirat (34)` and probed using exact Linux AArch64 `O_DIRECTORY = 0x4000` (`0x10000` is `O_DIRECT` on AArch64!).
- **Binary Struct (`struct snap_file_v1`, 512 B = 1 SD sector):**
  - `+0x000`: `magic = 0x504E5343` (`CSNP`), `version = 1`, `flags` (`bit 0 = auto_restore_on`, `bit 1 = has_slate`, `bit 2 = has_rack`), `entry_count`, `seq`, `sysmode`
  - `+0x018`: Digital Slate metadata (`roll`, `scene`, `take`, `auto_log`)
  - `+0x028`: Focus Rack metadata (`has_a`, `has_b`, `point_a`, `point_b`, `speed_idx`, `lim_en`, `lens_id`)
  - `+0x048`: `entries[24]` (`16 B` each: `peer_id`, `row_idx`, `flags`, `raw_val`, `leaf_va`, `magic`)
  - `+0x1FC`: IEEE 802.3 `crc32` over bytes `[0x000 .. 0x1FC)`
- **Atomic Write Sequence:** `openat(*.TMP, O_WRONLY|O_CREAT|O_TRUNC = 0x241, 0644)` -> `write()` -> `fsync(fd)` -> `close(fd)` -> `renameat(*.TMP, *.BIN)` -> best-effort `fsync(dir_fd)`. Companion human-readable `*.JSON` (`0` PII, `0` serial numbers) written atomically alongside `*.BIN`.
- **Detached Background Worker (`pthread_create`, `PTHREAD_CREATE_DETACHED`):**
  - Spawned at Level 37 load via `hdr.e_boot_kick (+0x34)` (and idempotently on menu open).
  - **Boot Auto-Restore:** waits ~1.2 s (`24 x 50 ms`, interruptible by shutdown or manual command), reads `SESSION_STATE.BIN`, verifies CRC-32, checks `auto_restore == 1 && sysmode == 2 && rec_stat == 0`, replays once (`boot_restored = 1`), and posts `"SESSION RESTORED (N MODS)"`.
  - **Zero-Wear 3 s Auto-Save:** every `60 x 50 ms = 3.0 s` while idle (`rec_stat == 0`) and `auto_save_on == 1`, snapshots peers in RAM and computes a durable-state CRC-32 — writes **0 bytes** to SD when unchanged (`auto_skips++`), and atomically writes `SESSION_STATE.BIN` + `.JSON` only when a setting changes (`auto_writes++`).
  - **Clean Level 38 Teardown:** Level 38 loader writes `d->shutdown = 1`, waits for `d->worker_state == 0` (exits in `<= 50 ms`), and restores all `appFw.so` sites and pointers in reverse order.

---

## 5. Verification Evidence

### Built Artifacts & ISA Audit (`-mgeneral-regs-only`, `DT_SONAME=libJit.so`, `<= 65,520 B`)

| Artifact | Size | SHA-256 | ISA & Security Audit |
|----------|-----:|---------|----------------------|
| `pb_block` (`session_snap_block.c`) | `20,032 B` | `7c21bb72e065a4e4440adc84319f83c17a4d52d489199a670a977f8d9eef693e` | `4,376` insns, `0` ADRP, `0` LSE, `0` FP/SIMD regs, `0` NVRAM, lock-free `snap_get()` |
| `libJit_c2_level36_session_snap_c2_v1.so` | `31,040 B` | `902235d6c2d6e51bc4e26f903a961a8640d2fd5bc0102be328ec662955f8c8e0` | `0` `pwrite64` in `.text`, `0` FP/SIMD, `0` LSE, `0` `DT_NEEDED`, `c2_level_run --selftest 36/36` |
| `libJit_c2_level37_session_snap_c2_v1.so` | `32,712 B` | `a593ec1a54920513bd33e44050bdd4428db3b1e63f5ec453d747a7005cbeb99a` | `0` FP/SIMD, `0` LSE, `0` `DT_NEEDED`, `c2_level_run --selftest 36/36` |
| `libJit_c2_level38_session_snap_c2_v1.so` | `32,480 B` | `c466a1bb90f9b8ab3b3d05a33e85b04c09c63ff27914de8db8ce9a391e533145` | `0` FP/SIMD, `0` LSE, `0` `DT_NEEDED`, `c2_level_run --selftest 36/36` |

### Test & Coexistence Results

- **Host x86_64 Unit Tests (`-O2 -Wall -Wextra -Werror`):** `233 / 233` assertions PASSED (IEEE 802.3 CRC-32, full 22-peer battery-swap wipe + boot auto-restore including PAL `'MOGP'` & non-contiguous `EVF_RAW_VALS`, zero-wear auto-save proof, 5-offset CRC-32 corruption rejection, Slot A/B + Clear Saved round-trip, Movie/REC/forged one-shot guards, Auto-Save OFF reboot persistence, and manual-override boot suppression).
- **WSL2 QEMU AArch64 Unit Tests (real AArch64 `svc #0` syscalls + `O_DIRECTORY = 0x4000`):** `233 / 233` assertions PASSED.
- **Independent Outside Verifier (`verify_session_snap.py`):** `236 / 236` QEMU AArch64 assertions PASSED; independent Python `zlib.crc32` & `json.loads()` verified `SESSION_STATE` (`0xd24d470f`), `SESSION_SLOT_A` (`0xaad7e3ca`), and `SESSION_SLOT_B` (`0x5cf264e0`) — exact `512 B`, valid JSON, `0` PII/serials, `0` leftover `.TMP` files.
- **Cross-Module Collision & Static Anti-Leak Audit:** `0` overlaps across `136` peer `appFw.so` headers; `verify_pb_stock_against_firmware = 0` mismatches; `verify_no_live_leaf_row_leaks_static = 0` leaks.
- **Layer-1 QEMU Coexistence (11-step stack with `cinema_lab`, `xpan_cp`, `scope_osd`, `frame_guides`, `xpan_stills`, `digital_slate`, `ghost_overlay`, `pro_audio_lab`, `cinema_vitals`, `session_snap`, `cinema_lab_label`):**
  - `all_ok = True` (`1890.85 ms` in WSL2 QEMU)
  - `pb_callbacks = 11/11 PASS` (`leaf=0x05A9EA48 didx=0x0170 ok=True nrows=8 trans=8/8 rt_lbls=8`)
  - `menu_walker.ok = True (leaves=1425, rows=5836, errs=0)`
  - `menu_list_bounds.ok = True (max_tab0=15, errs=0)`
  - `live_leaf_row_leaks.ok = True (leaks=0, errs=0)`
  - `putback_clean = steps=11/11 appfw_restored=True cp_diff=0 B`
