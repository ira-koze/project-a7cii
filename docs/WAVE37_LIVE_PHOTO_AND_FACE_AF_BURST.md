# Wave 37: Full-Frame Apple Live Photo (`apple_live_photo_c2_v1`) & Face-Only Video AF Hold + Smart Burst Buffer Throttle (`face_af_burst_c2_v1`)

**Target:** Sony ILCE-7CM2 (a7C II, Firmware Ver. `2.01`, ARMv8.0-A Cortex-A53)  
**Architecture:** 100% Volatile RAM-Only Level 36/37/38 `pb_block` Modules (`0` NAND writes, `0` NVRAM writes, `0` paid Sony commercial licenses, `0` B AP RX cave, `0` B CP footprint, `0` `R_AARCH64_ABS64`/RELATIVE/Section `1B` internal ASCII ptrs, `0` `ADRP`, `0` ARMv8.1 LSE, `0` FP-arith, all `.so <= 65,520 B`, `DT_SONAME=libJit.so`, `0` `DT_NEEDED`).

---

## 1. Verified Ver. `2.01` Firmware Binaries

| Binary | Size | Verified SHA-256 |
| --- | ---: | --- |
| `appFw.so` | `99,960,744 B` | `2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b` |
| `libObj.so` | `2,997,608 B` | `c0897d72a40bf0a161fa7f89e9a34eef4d19e0506c7817a5c11a6f53897cdbbc` |
| `libInfraFsys.so` | `687,960 B` | `33451a884b65f946ac8aca44b620cd3cec677d05752c52f2ff0e212a01824bfa` |
| `libsencore.so` | `385,520 B` | `3362d4b6e03dc517b04f1eb04d4199ff16d33f6e8f1bfddce657a375778d79e7` |

---

## 2. Module 1: Full-Frame Apple Live Photo (`apple_live_photo_c2_v1`, opt-in `--apple-live-photo`)

### 2.1 Exclusive Ver. `2.01` Donor Leaf & Menu Layout
- **Donor Leaf:** `didx = 0x0024`, `LEAF_VA = 0x05AD08B0` (`grp = 34`, `sid = 0x0515`, `en9 = 0 -> 1`, stock `stmv = [1, 1, 1, 0]` Stills+Movie visible, `scr = (0x02E1, 0x00D4 -> 0x04B7)`, `nrows = 6` exact, unique `rbase = 0x05A9BAB0..0x05A9BEFF`, aliases `143..148`, stock leaf/row icons cleared to `0xFFFFFFFF`, `idx60` normalized `0..5`).
- **Collision Proof:** `0` byte overlap across all existing `appFw.so` headers and `0` live-leaf row leaks across all `962` live leaves (`4,073` live rows).
- **UXMB Source & HUD:** `UX_SRC_LIVE_PHOTO = 45u`; peer HUD telemetry magic `'ALVP'` (`0x50564C41`) at `H.data + 0x0200`.
- **Menu Title:** `Apple Live Photo`
  - Row 0 (`143`): `Off` — stops worker and immediately unmaps scratch (`mmap_live == 0`).
  - Row 1 (`144`): `On (1.5s + 1.5s)` — `22` pre-shutter + `22` post-shutter frames (`15 fps`, `3.0 s` clip, Q72).
  - Row 2 (`145`): `On (1.0s + 1.0s)` — `15` pre-shutter + `15` post-shutter frames (`15 fps`, `2.0 s` clip, Q72).
  - Row 3 (`146`): `On (HQ 15fps)` — `22` pre-shutter + `22` post-shutter frames (`15 fps`, `3.0 s` clip, Q85).
  - Row 4 (`147`): `Play Last Live Photo` — triggers Playback motion preview of the most recent Live Photo clip (also triggered by physical `REC` key in Playback `sm == 4`; restores `display_row` to active capture mode on completion).
  - Row 5 (`148`): `Save Test Live Photo` — generates a deterministic `15`-frame synthetic Live Photo pair (`LIVE####.JPG` + `LIVE####.MOV`) into `DCIM/100LIVE_` (restores `display_row` to active capture mode on completion).

### 2.2 Ver. `2.01` Runtime Hooks, `/dev/mem`-Mapped RO DMA & 0-NAND SD Contract
- **100% Read-Only LiveView PRC L1 Grabber (`dir == 0` Hard Invariant, `/dev/mem` `PROT_READ`):**
  - Resolves `libsencore.so` (`_Z9dmm_allocjPj @ 0x0000EDA0`, `_Z8dmm_freej @ 0x0000EFA4`, `_Z16sen_dma_transferimmj @ 0x00013D90`).
  - Acquires cooperative `scope_dmm_yield_acquire(H.base)` / `scope_dmm_yield_release(H.base)` from `scope_dmm_yield.h` around DMM use.
  - Validates the 64-bit LPDDR4 physical address returned by `_Z9dmm_allocjPj` (`0x400000000..0x500000000`, 64 B aligned) and maps it read-only via `/dev/mem` (`O_RDONLY | O_SYNC`, `PROT_READ`, `MAP_SHARED`) — NEVER dereferencing raw physical addresses!
  - Tries `32 KiB` (`ALP_DMM_FAST_SIZE`) with automatic `4 KiB` (`ALP_DMM_SAFE_SIZE`) fallback, reading ADAM PRC ring (`0x01211C80`) / LC fallback (`0x0169D840`) strictly with `dir == 0` (`3/3` `fn_xfer()` calls statically verified by builder).
  - Supports **ALL 3 Ver. `2.01` LiveView RAM banks**: Bank 1 Linux DRAM (`0x400000000..0x500000000` via direct `/dev/mem` `PROT_READ`), Bank 2 CP DRAM 5G (`0x500000000..0x57E000000`), and Bank 3 CP DRAM 8G (`0x800000000..0x880000000`), using true **multi-row chunked DMA (`rows_per_dma`)** (~5 DMAs/frame at `32 KiB`).
- **Bounded Lazy Scratch RAM:**
  - `alp_scratch_t` (`<= 4 MiB` anonymous `MAP_PRIVATE | MAP_ANONYMOUS` mmap) holds **`48` MJPEG ring slots (`64 KiB` max/slot)**, LiveView YCbCr scratch, `moov`/`APP1` builders, `32 KiB` streaming I/O buffer, and the `0xC30`-byte `Fsys_FindFirst` context off the pthread stack. Freed immediately to `mmap_live == 0` on `Off` or Level 38 `alp_putback @ H+0x34`.
- **Stills Shutter Edge & Frame-Accurate Post-Capture:**
  - `SYSMODE`: `0x0285F040 -> 0x07E5D428` (`u32`, `2 = Stills`, `4 = Playback`).
  - `STILL_STAT` (`PRM 0x180`, `still_image_shooting_status`): `0x0285F248 -> 0x07E5D5F0` (`u8` primary value byte; `0x0285F25C -> 0x07E5D5F8` is its `+0x08` shadow/observer record).
  - `STILL_WR_S1` (`media_still_writing_state_slot1`): `0x02861458 -> 0x07E66438` (`u32`).
  - Post-shutter counter `d->post_taken` increments ONLY when a LiveView frame is actually grabbed and pushed (skipping shutter-blackout ticks with a 60-tick safety bound) so `snap_still_idx` stays pinned to the exact shutter frame.
  - `libObj.so` RO `InfraInput` (`0x000CD77C / 0x000CE77C / 0x000CE7D0 / 0x002EB6F8`): reads physical `REC` keys (`0x000001F0`, `0x000071D3`, `0x000071A4`) in Playback (`sm == 4`).
- **Strict 0-NAND `libInfraFsys.so` SD I/O:**
  - All `14/14` exports verified against Ver. `2.01` `libInfraFsys.so` (`Fsys_GetMountDrives`, `Fsys_GetDriveLetter`, `Fsys_FindFirst`, `Fsys_FindNext`, `Fsys_Open`, `Fsys_Close`, `Fsys_Read`, `Fsys_Write`, `Fsys_Seek`, `Fsys_Flush`, `Fsys_FlushVolume`, `Fsys_Mkdir`, `Fsys_Rename`, `Fsys_Remove`).
  - Resolved via `dlsym` (`0x0165E810`) guarded by 4-word prologue AND `dlsym@GOT` (`0x05BC1C10 >= 0x10000`).
  - Queries `/dev/mmca` and `/dev/mmcb` ONLY, cross-checked against `Fsys_GetMountDrives()`; fails closed (`LIVE PHOTO · INSERT SD CARD`) if `drv == 0`; atomic temp-file write + basename-only `Fsys_Rename(tmp_full, basename)`; hard `<= 3` simultaneous FD cap; `0 ms` Playback preemption (`sm == 4`); automatic orphan `.MOV` removal on `.JPG` failure.

### 2.3 Genuine Apple Live Photo Container & Lossless EXIF-Preserving Pairing
Each shutter capture emits a paired asset in `<drv>:/DCIM/100LIVE_/LIVE####.JPG` + `LIVE####.MOV` sharing a fresh RFC-4122 v4 uppercase UUID (`getrandom(2)` + SplitMix64 fallback):
1. **QuickTime `.MOV` (`LIVE####.MOV`):**
   - `ftyp`: major brand `'qt  '`, compatible `'qt  '`.
   - `mdat`: concatenated pure-integer baseline Motion-JPEG (`jpeg` 4CC) video frames + 9-byte timed metadata sample (`[9, 1, int8(0)]` for `still-image-time`).
   - `moov -> meta`: QuickTime-native `meta` (no ISO version/flags before `hdlr`) containing `hdlr` (`'mdta'`), `keys` entry 1 = `"com.apple.quicktime.content.identifier"`, and `ilst` item 1 `data` (type `1` UTF-8) = 36-char UUID.
   - `moov -> trak[1]`: Motion-JPEG (`'jpeg'`) video track (`timescale = 600`, `frame_delta = 40` -> `15.0 fps`).
   - `moov -> trak[2]`: Timed metadata (`'meta'` / `'mebx'`) track declaring `"com.apple.quicktime.still-image-time"` with QuickTime `datd` type **`0x41`** (BE signed 8-bit integer) and `stts` pinning the 9-byte sample onto exact capture frame `still_idx`.
2. **Full-Frame `.JPG` (`LIVE####.JPG`) — Zero EXIF Destruction, Zero Duplicate `APP1 Exif`:**
   - Streams `SOI (FF D8)` and walks leading `APP0`/`APP1` segments directly across the file up to the full `65,535 B` JPEG segment ceiling (handling `> 32 KiB` a7C II Sony `APP1 Exif` + embedded preview thumbnail seamlessly in `<= 32 KiB` streaming chunks):
     - **When source already has Sony `APP1 Exif`:** stream-copies Sony's entire original `APP0` + `APP1 Exif` **100% byte-for-byte intact** (preserving DateTimeOriginal, ISO, Shutter, Aperture, LensModel, GPS, Orientation, and preview thumbnail), skips any stale `APP1 XMP`, and injects ONLY our paired **`APP1 XMP`** (`"http://ns.adobe.com/xap/1.0/\0"` with `<rdf:Description rdf:about="" xmlns:Apple="http://ns.apple.com/livephoto/1.0/" Apple:ContentIdentifier="UUID"/>`) — producing **exact 1 `APP1 Exif` + 1 paired `APP1 XMP`**.
     - **When source has NO `APP1 Exif` (synthetic test or fallback MJPEG frame):** injects BOTH our Apple MakerNote `APP1 Exif` (`"Apple iOS\0\x00\x01MM"`, tag `0x0011` ContentIdentifier) AND `APP1 XMP`.
   - Streams all remaining full-frame quantization/ICC/scan/EOI bytes verbatim and toasts `LIVE PHOTO · SAVED 100LIVE_/LIVE####`.

---

## 3. Module 2: Face-Only Video AF Hold + Smart Burst Buffer Throttle (`face_af_burst_c2_v1`, opt-in `--face-af-burst`)

### 3.1 Exclusive Ver. `2.01` Donor Leaf & Menu Layout
- **Donor Leaf:** `didx = 0x0054`, `LEAF_VA = 0x05AEE810` (`grp = 81`, `sid = 0x0542`, `en9 = 0 -> 1`, `scr = (0x02E1, 0x00D4 -> 0x04B7)`, `stmv = [0, 1] -> [1, 1]` Stills+Movie visible, `nrows = 7 -> 6` leaving row 6 `alias = 344` untouched `en9 = 0`, unique `rbase = 0x05ACA120..0x05ACA56F`, aliases `338..343`, stock leaf/row icons cleared to `0xFFFFFFFF`, row 5 `idx60` `7 -> 5`).
- **Collision Proof:** `0` byte overlap across all existing `appFw.so` headers and `0` live-leaf row leaks across all `962` live leaves.
- **UXMB Source & HUD:** `UX_SRC_FACE_AF = 46u`; peer HUD telemetry magic `'FAFB'` (`0x42464146`) at `H.data + 0x0200`.
- **Menu Title:** `Face-AF & Burst Ctrl`
  - Row 0 (`338`): `Off` — stops worker and unconditionally releases `PID 0x406F` & restores `PID 0x4008`.
  - Row 1 (`339`): `Face-Only AF (0.5s)` — Movie Face-Only AF Hold with `500 ms` grace window.
  - Row 2 (`340`): `Face-Only AF (1.5s)` — Movie Face-Only AF Hold with `1500 ms` grace window.
  - Row 3 (`341`): `Burst Throttle: Soft` — Stills Burst Buffer Gauge + Soft throttle (`<= 25%` pace / `<= 12%` guard / `>= 60%` full).
  - Row 4 (`342`): `Burst Throttle: Safe` — Stills Burst Buffer Gauge + Safe throttle (`<= 30%` pace / `<= 15%` guard / `>= 65%` full).
  - Row 5 (`343`): `Face-AF + Burst Both` — Movie Face-Only AF Hold (`1000 ms` grace) + Stills Burst Throttle Soft (`25% / 60%`) active together across mode switches.

### 3.2 Ver. `2.01` `appFw.so` Disassembly Proofs (0 NVRAM, Volatile Cetus IPC)
All `13/13` 5-instruction PRM getters, `cont_count_proc_normal`, `PID 0x406F`, and real `PID 0x4008` (`set_drive_mode_i`) are mathematically decoded and asserted by `build_face_af_burst_v1.py`:

| Signal / IPC | Ver. `2.01` `appFw.so` VA | Target / Disassembly Proof |
| --- | --- | --- |
| `SYSMODE` | getter `0x0285F040` | RAM `0x07E5D428` (`u32`: `2=Stills`, `3=Movie`, `4=Playback`) |
| `REC_STAT` | getter `0x0285C1E0` | RAM `0x07E54C38` (`u32`: `1..3 = REC active`) |
| `STILL_STAT` (`PRM 0x180`) | getter `0x0285F248` | RAM `0x07E5D5F0` (`u8` primary byte; `!= 0` shooting) |
| `CONT_VALID` (`PRM 0x224`) | getter `0x028600F8` | RAM `0x07E64888` (`u32`, written by `cont_count_proc_normal @ 0x034AD864`) |
| `CONT_COUNT` (`PRM 0x225`) | getter `0x02860120` | RAM `0x07E648A8` (`u32`, live remaining burst shots via `NID_CONT_COUNT_NOTIFY 0x1008 @ 0x034AD8AC`) |
| `STILL_WR_S1` | getter `0x02861458` | RAM `0x07E66438` (`u32`, `1 = SD writing`) |
| `DRIVE_MODE` | getter `0x02867BE4` | RAM `0x07E6ECE8` (`u32`, verified `@ 0x018722C8..0x0187239C`: `0=Single`, `1=Continuous`, `3=Self-Timer`, `5=Bracket`) |
| `CONT_SPEED` (`PRM 0x615`) | getter `0x028688DC` | RAM `0x07E6F870` (`u32`, verified `@ 0x05895918..0x05895948`: `0=HI_PLUS`, `1=HI`, `2=MID`, `3=LOW`) |
| `FOCUS_MODE` | getter `0x02869764` | RAM `0x07E706C0` (`u32`, `6 = MF`) |
| `FOCUS_HOLD` | getter `0x0285C460` | RAM `0x07E55CA0` (`u32`, `0/1`) |
| `AF_LOCK` (`PRM 0x252`) / `EYE_LOCK` | `0x02860828` / `0x02860878` | RAM `0x07E65760` (`== 1u` `VAL_AF_LOCKSTATE_CMP` ONLY!) / `0x07E657B0` (`NID_AF_LOCK_STATUS 0x2004`) |
| `TRACK_ACTIVE` | getter `0x02879D2C` | RAM `0x07E81F98` (`u32`, `NID_TRACKING_STATUS 0x202D`) |
| `frame_info_holder` | `0x035A60CC` / `0x035A7088` | `__cxa_guard @ 0x0955D6C0`, `mgr @ 0x0955D6E0`, `pthread_mutex_trylock(mgr+0x18)`, `trk_ring` (`5x32 B`), `face_ring` (`50x32 B`) |
| `PID_SET_FOCUS_HOLD_MODE` (`0x406F`) | wrapper `0x034CC508` -> inner `0x03543E38` | 8 B input `{sub_id, mode(0/1)}` -> volatile Cetus UIPC `0x90030001` (`0x035358B8`, **0 NVRAM**) |
| `PID_SET_DRIVE_MODE` (`0x4008`) | wrapper `0x034CD108` -> inner `0x035427E0` -> `set_drive_mode_i @ 0x0351DCA8` | 28 B input `{sub_id, drive_mode(0=Single,1=Cont), cont_shooting(0..3), 0, 0, 0, 0}` -> jump table `0x04C7CA64` (`0->0x0351DCE8`, `1->0x0351DCF8`) + wire mapper `0x03519048`/`0x04C7C850` (`0->3, 1->0, 2->1, 3->2`) -> volatile 16 B UIPC `0x90030001` (**0 NVRAM**) |
| `ScreenManager` Menu-Safe | `0x075B1BB0` (`0x01E4BA34` / `0x01E4BD4C`) | Hardware-verified LiveView SID masks (`LCD=0x00805A2D`, `EVF=0x01002412`, `MAG=0x001F8000`, plus `225/226/0x343`) |

### 3.3 State Machine Guarantees
- **Face-Only Video AF Hold (`fafb_face_step`):**
  - `IDLE -> TRACKING -> GRACE (500/1500/1000 ms) -> HOLDING`.
  - Never freezes focus in landscapes/scenes where no face/eye was previously tracked; brief occlusions shorter than grace recover with zero holds; sustained face/eye exit engages `PID 0x406F (mode=1)` to prevent background hunting; face/eye re-entry releases `PID 0x406F (mode=0)` on the exact `20 ms` (`50 Hz`) tick.
  - Active Movie REC respects the REC-time quiet filter (`UX_PRIO_INFO` only, `800 ms` cooldown, silent release).
  - Leaving Movie (`sm != 3`), entering MF (`focus_mode == 6`), opening Menu, selecting `Off`, or Level 38 `fafb_putback @ H+0x34` unconditionally releases `PID 0x406F (mode=0)`.
- **Smart Burst Buffer Throttle & Live Gauge (`fafb_burst_step`):**
  - `IDLE -> FULL -> PACED -> GUARD -> FULL`.
  - Auto-calibrates peak shots from idle `CONT_COUNT` (including smooth recalibration across JPEG/RAW switches).
  - Strictly gates `PID 0x4008` on `DRIVE_MODE == 1` (Continuous Shooting); Single Shooting (`0`) and Self-Timer (`3`) emit `0` drive IPCs while still displaying the read-only buffer gauge during writes.
  - At `<= 25%` (`Soft`) / `<= 30%` (`Safe`): steps `Hi+ (0)` / `Hi (1)` / `Mid (2)` cleanly down to `Continuous Lo (drive_mode=1, cont_shooting=3)` (or Single/Lo cadence breathing if already shooting `Lo (3)`). At `<= 12%` (`Soft`) / `<= 15%` (`Safe`) or `<= 3` shots: engages alternating `Single (0)` breathe / `Continuous Lo (1, 3)` shoot zero-lockup guard.
  - Restores exact original `(drive_mode=1, saved_cont_shooting)` immediately upon recovery (`>= 60%` Soft / `>= 65%` Safe), mode exit, Menu, Single switch, `Off`, or Level 38 `fafb_putback @ H+0x34`.

---

## 4. Verification Summary (ALL PASS)

| Gate | `apple_live_photo_c2_v1` | `face_af_burst_c2_v1` |
| --- | --- | --- |
| Ver. `2.01` Binary & ABI Proofs | 3/3 getters, GOT `0x05BC1C10`, 14/14 `libInfraFsys`, `libsencore` + 3/3 RO `dir==0` DMA + `/dev/mem` + `scope_dmm_yield` | 13/13 getters, `PID 0x406F` & real `PID 0x4008 set_drive_mode_i` (4/4 enum & wire map, 0 NVRAM), `cont_count_proc_normal`, GOT `0x05BC1C10` |
| ELF64 `.rela.*` & `.data.rel.ro*` | `0` ABS64/RELATIVE across `175` relocs | `0` ABS64/RELATIVE across `152` relocs |
| Capstone PIC + Section `1B` | `32,832 B`, `0` ADRP/LSE/FP/NVRAM, `0` Section `1B` ptrs, lock-free `alp_get()` | `11,728 B`, `0` ADRP/LSE/FP/NVRAM, `0` Section `1B` ptrs, lock-free `fafb_get()` |
| `.so` Sizes (`<= 65,520 B`, `DT_SONAME=libJit.so`, `0 pwrite64` in L36) | L36 `42,976 B` / L37 `44,576 B` / L38 `44,320 B` | L36 `22,096 B` / L37 `23,688 B` / L38 `23,440 B` |
| Host x86_64 C Tests (`-O2 -Wall -Wextra -Werror`) | `215 passed, 0 failed` | `302 passed, 0 failed` |
| WSL2 QEMU AArch64 Cortex-A53 C Tests (`-static`) | `215 passed, 0 failed` | `302 passed, 0 failed` |
| `c2_level_run.py --selftest` | `36/36 PASS` × 3 (L36/L37/L38) | `36/36 PASS` × 3 (L36/L37/L38) |
| Layer-1 QEMU Coexistence (`menu_walker`, `reapply`, L38 putback) | `PASS` (`didx=0x0024` `6/6` transitions & labels, `0/962` leaks) | `PASS` (`didx=0x0054` `6/6` transitions & labels, `0/962` leaks, coexisting with `apple_live_photo` + 3 peers) |
| Combined `audit_all_collisions.py` (7 Wave 35–37 extra `helper_pp` dirs) | **ALL 59/59 MODE PROFILES PASS** (`55` `expected_pb_*.h` PIC-ptr clean, `0` collisions, `0` `.rela.dyn` overlaps) | **ALL 59/59 MODE PROFILES PASS** (`55` `expected_pb_*.h` PIC-ptr clean, `0` collisions, `0` `.rela.dyn` overlaps) |
| Clean-Room & `.pyc` Hygiene | `0` leaks, `0` `.pyc`/`__pycache__` | `0` leaks, `0` `.pyc`/`__pycache__` |

---

## 5. Exact SHA-256 Artifact & Owned File Manifest

### Staged Artifacts (`.build_work/`)
- `.build_work/build_apple_live_photo_v1/helper_pp/expected_pb_apple_live_photo_c2_v1.h` (`216,278 B`): `d2d67e8c72022d393f84a3e0d268f1252ce12ccac8dc27a3bcf44e7213fdfd43`
- `.build_work/build_apple_live_photo_v1/helper_c2/libJit_c2_level36_apple_live_photo_c2_v1.so` (`42,976 B`): `313f931994eb177d402513c2a488537f078d045a419ac60fb97efd22fce83c8d`
- `.build_work/build_apple_live_photo_v1/helper_c2/libJit_c2_level37_apple_live_photo_c2_v1.so` (`44,576 B`): `6a0a612df3106758546c686520a6751f461e488fb8056fbf7b1dcde4368d8b19`
- `.build_work/build_apple_live_photo_v1/helper_c2/libJit_c2_level38_apple_live_photo_c2_v1.so` (`44,320 B`): `ba526bd2b7a45f5e69e378c0839a407fba5e38e3ebdfbfbd8f158e88222ff6ff`
- `.build_work/build_apple_live_photo_v1/designs/apple_live_photo_c2_v1.json` (`2,812 B`): `cd94d275c605de8599d5306c249a78be66cd941d78d386ce3b764d81e1908d3a`
- `.build_work/build_face_af_burst_v1/helper_pp/expected_pb_face_af_burst_c2_v1.h` (`85,549 B`): `43d456cfe3a735b2d3d54a055999d716589215e08b42455027e8def6abf314bf`
- `.build_work/build_face_af_burst_v1/helper_c2/libJit_c2_level36_face_af_burst_c2_v1.so` (`22,096 B`): `229189da556f19b0118962f862520d79724eaf92f9395729bbeef916009484c7`
- `.build_work/build_face_af_burst_v1/helper_c2/libJit_c2_level37_face_af_burst_c2_v1.so` (`23,688 B`): `7c71b91a71f9b56d52fe86485ab26d938e1d0e74fde2263eada567cb487714c6`
- `.build_work/build_face_af_burst_v1/helper_c2/libJit_c2_level38_face_af_burst_c2_v1.so` (`23,440 B`): `a6c8904f2f439bba59ff1fb70a55ea3d8f739d81e65d521e37fb176af4d71a1d`
- `.build_work/build_face_af_burst_v1/designs/face_af_burst_c2_v1.json` (`2,151 B`): `4c38b1a15609ddc8284e6db3998141709d6d53e7840c2ddd83691de425f911d2`

### Owned Source, Builder & Test Files
- `tools/src/apple_live_photo_core.h` (`59,424 B`): `67d9fcb47fdcaf11cd33eb325a7c30b4c94ed3ca6c94baa837a6ba8ce6ac33cd`
- `tools/src/apple_live_photo_block.c` (`62,309 B`): `0498b6c9cfbe3ccb2b124ba6619191ae6f3a72a594be4d64af63d08dd074e94b`
- `tools/builders/build_apple_live_photo_v1.py` (`42,255 B`): `d8a357c1674d4a88da4f967ba604a2cd9b9b59a480d7281be33ff80a2629e819`
- `tools/tests/test_apple_live_photo_v1.c` (`23,899 B`): `19e2594ba73ae90c49a054499b3a72f61e18f5eec0cbd65cda6313fbbc445e56`
- `tools/src/face_af_burst_core.h` (`31,795 B`): `311a5d1c2484459cfb38f1555ca97253e22e6fe6ec88218b15c330118933ff27`
- `tools/src/face_af_burst_block.c` (`34,099 B`): `13fb81441de0dff984e35af07e3c4874cd0c9f4098e4a30583f7cf0713b7ccad`
- `tools/builders/build_face_af_burst_v1.py` (`44,693 B`): `4c8149999afecb25af9fa8492e302bc3cf7c909e8144bbb4eafd588681428791`
- `tools/tests/test_face_af_burst_v1.c` (`21,704 B`): `233b3396c948e42893197a8adc6f8d206e2d2ef2a598c43ac3bc13d88e5e54fe`
