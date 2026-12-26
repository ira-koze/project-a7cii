# Wave 40.0 — Real-Silicon `libInfraFsys.so` SD Fix, Pixel Shift PASM/Sub-Row Fix & Electronic Shutter Sound / Dial Switch SFX

**Target Hardware & Firmware:** Sony ILCE-7CM2 (a7C II), Firmware Ver. `2.01` (`appFw.so` SHA-256 `2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b`, `libInfraFsys.so` from `nflasha15`).
**Modules Updated:** `raw_stack_c2_v1`, `pro_audio_lab_c2_v1`, `pixel_shift_c2_v1`, `shutter_sound_c2_v1`.
**Safety Invariants:** `0` NAND writes/probes (`/dev/nflasha*` strictly excluded), `0` NVRAM writes, `0` paid-license touches, `<= 65,520 B` per `.so`, `0` `R_AARCH64_ABS64`/`RELATIVE` relocs, `0` `ADRP`/`LSE`/FP-arith violations, `0/962` live-leaf leaks.

---

## 1. Mission 1 — Real-Silicon `libInfraFsys.so` SD Card Detection (`raw_stack_c2_v1`, `pro_audio_lab_c2_v1`, `shutter_sound_c2_v1`)

### 1.1 Ver. 2.01 Disassembly Root Cause (`libInfraFsys.so` + `appFw.so`)
Hardware testing reported *"Insert SD Card"* on both `raw_stack_c2_v1` and `pro_audio_lab_c2_v1` (1 kHz `-20 dB` reference WAV writer) despite a mounted SD card. Disassembly of `libInfraFsys.so` (`Fsys_GetDriveLetter @ 0x321b0 -> 0x2c48c`, `Fsys_GetMountDrives @ 0x31cb4`, `m_deviceFileInfo[0..37] @ 0xb4638`, stride `0x28`) proved:

1. **Wrong Device Path (`"/dev/mmca"` vs `"/dev/mmcaa"`):**
   - `m_deviceFileInfo[0..37]` (`0xb4638`, stride `0x28` bytes per entry; exact string lookup into `by_dev[dev_idx]`) maps:
     - `dev_idx 4..10`: `/dev/nflasha15,23,24,25,27,28,29` internal NAND partitions (**STRICTLY FORBIDDEN — 0-NAND invariant**).
     - `dev_idx 11..13`: `"/dev/mmca"`, `"/dev/mmcb"`, `"/dev/mmcc"` — raw unpartitioned ("superfloppy") media ONLY.
     - `dev_idx 14..17`: **`"/dev/mmcaa"`** (MBR Partition 1 of Slot 1, mapped by `libInfraMediaConfig.so` `m_medCfgDevInfTbl @ 0x81e8`, matching live `klog: mmca: mmca1`), `"/dev/mmcab"`, `"/dev/mmcac"`, `"/dev/mmcad"`.
     - `dev_idx 18..21`: `"/dev/mmcba"`, `"/dev/mmcbb"`, `"/dev/mmcbc"`, `"/dev/mmcbd"` (Slot 2 MBR partitions 1..4).
     - `dev_idx 22..25`: `"/dev/mmcca"`..`"/dev/mmccd"`.
     - `dev_idx 32..33`: `"/dev/mssdadp0"`, `"/dev/mssdadp1"`.
   - Previous code probed only `"/dev/mmca"` (`dev_idx=11`), leaving `by_dev[11]` NULL (`0`) on every standard camera-formatted MBR SDHC/SDXC card mounted on `"/dev/mmcaa"` (`dev_idx=14`).
2. **Exact Verified `libInfraFsys.so` ABI:**
   - `int Fsys_GetDriveLetter(const char *dev)` (`0x321b0 -> 0x2c48c`): returns ASCII uppercase `'A'..'Z'` (`0x41..0x5A`), or `0` if unmounted.
   - `unsigned int Fsys_GetMountDrives(void)` (`0x31cb4`): returns 32-bit bitmask (`bit (drv - 'A')`).
   - `Fsys_Open(const char *path, void **out_hdl, unsigned int flags)` expects `"<DRV>:/DCIM/..."` (`'A'..'Z'`, forward slashes; `0x01=RDONLY`, `0x0E=WR|CREAT|TRUNC`, returns `0` on success).
3. **Ver. 2.01 `appFw.so` PLT Stubs & Live Media Slot Table:**
   - Verified 11 `appFw.so` `Fsys_*` PLT stubs (`.rela.plt`, each ending in `br x17 == 0xD61F0220`) as runtime-guarded fallbacks if `dlsym(RTLD_DEFAULT, ...)` returns `NULL`:
     - `Fsys_FindFirst @ 0x0165d610`, `Fsys_GetDriveLetter @ 0x0165d660`, `Fsys_Remove @ 0x0165da00`, `Fsys_Write @ 0x0165db20`, `Fsys_Read @ 0x0165dcc0`, `Fsys_Mkdir @ 0x0165e080`, `Fsys_Open @ 0x0165e3f0`, `Fsys_Seek @ 0x0165e460`, `Fsys_FindNext @ 0x0165f550`, `Fsys_Rename @ 0x0165f880`, `Fsys_Close @ 0x0165fa20`.
   - Verified live media slot table getter `0x0285ef78 -> appFw + 0x07E5D0F8` (`exec_mount 0x0337bb78..0x0337bf6c`, 3 x `0x70`-byte entries: `+0x04` 21 B device name, `+0x19` `u8` ASCII drive letter) for secondary cross-check, strictly filtered through `*_is_removable_sd_dev()` (rejecting `/dev/nflash*`).
   - Also fixed `raw_stack_c2_v1` `APPFW_GETTER_STILL_STAT` from `0x07E5D5F0` (Stills-mode standby) to real Ver. 2.01 capture active flag `0x0285e02c -> 0x07E5BB38` (`SID 0x10c`).

### 1.2 Implementation & Zero-ABS64 PIC Hygiene
- Packed all 14 removable SD device strings (`mmcaa, mmca, mmcab..d, mmcba, mmcb, mmcbb..d, mmcca, mmcc, mssdadp0..1`) into a NUL-separated char table (`sd_devs_z[]`) traversed via `*_zstr_nth()` so `zig cc` emits **0 `R_AARCH64_ABS64`/`RELATIVE` relocations**.
- Eliminated LLVM SIMD memset lowering (`movi v0.2d, #0`) in `audio_fsys_resolve()` via a `volatile u64 *` zeroing loop so `pro_audio_lab_c2_v1` maintains **0 FP/SIMD registers** across its entire `25,456 B` PIC block.
- Added dedicated unit tests in `test_raw_stack_v1.c`, `test_pro_audio_lab_v1.c`, and `test_shutter_sound_v1.c` covering `/dev/mmcaa` MBR detection, `NULL` bitmask fallback, secondary `/dev/mmcba` slot, and NAND-only `/dev/nflasha*` fail-closed rejection.

---

## 2. Mission 2 — Pixel Shift `ExposureMode` PASM Enum, FlashStatus & Interval Sub-Row Arming (`pixel_shift_c2_v1`)

### 2.1 Ver. 2.01 Disassembly & `string_english_horizontal.uxc` Proofs
Hardware testing reported: *"enabling it tells me set pasm mode even tho im already in m"* AND *"i get to the pixel shift menu and i can set the settings but soon as i capture it right its a regular pic and going back to that setting its off"*.

Decoding all 6 prerequisite PRM tables directly from Ver. 2.01 `appFw.so` + `string_english_horizontal.uxc` revealed **three independent root causes**:

| PRM | Getter VA | RAM VA | Ver. 2.01 Verified Enum Values (`string_english_horizontal.uxc`) | Previous Bug |
|---|---|---|---|---|
| `ExposureMode` (`SID 0xf8a`) | `0x0287a4d0` | `0x07E825F0` | **`0=AUTO`, `1=P`, `2=A`, `3=S`, `4=M`**, `5..11=SCN/MR`, `12..16=Movie`, `17..29=S&Q` | Checked `em > 3u`, which **ALWAYS rejected Manual (`M == 4`)** and falsely allowed `AUTO (0)`! |
| `FlashMode` (`SID 0x657`) + `FlashStatus` | `0x0286932c` / `0x0285e234` | `0x07E702D8` / `0x07E5BCD8` | `FlashMode`: `0=Flash Off`, `1=Autoflash`, `2=Fill-flash`, ...; `FlashStatus`: `0=No external flash`, `1=Attached/Ready`, `2=Charging` (`0x034a7724..0x034a773c`) | ILCE-7CM2 has no pop-up flash, so stock `FlashMode` defaults to `2` (`Fill-flash`, greyed out) with no flash attached — previously triggered false lockout unless hotshoe flash status `0x07E5BCD8` is checked! |
| `SilentMode` (`SID 0x5e1`) | `0x028680bc` | `0x07E6F140` | `0=On`, `1=Off` | Verified exact (`sm == 0u` rejects Silent Mode ON) |
| `ShutterType` (`SID 0x5e7`) | `0x028681ac` | `0x07E6F200` | `0=Mechanical Shutter`, `1=Electronic Shutter`, `2=-` | Verified exact (`st == 0u` rejects Mechanical) |
| `FileFormat` (`SID 0x500`) | `0x02865d94` | `0x07E6C8F0` | `0=RAW`, `1=RAW & JPEG`, `2=RAW & HEIF`, `3=JPEG`, `4=HEIF` | Verified exact (`ff > 2u` rejects JPEG/HEIF-only) |
| `DriveMode` (`SID 0x5c2`) | `0x02867be4` | `0x07E6ECE8` | `0=Single Shooting`, `1=Cont. Shooting`, `5=Self-timer(Single)`, ... | Verified exact (`dm != 0u && dm != 5u`) |

**Interval Sub-Row Arming Proof (`Row 993 +0x80` & `Row 994 +0x80`):**
- When a user clicks into `4 Shots -> Shortest/1s..30s` (sub-aliases `0x1AE..0x1B6`) or `16 Shots -> Shortest/1s..30s` (sub-aliases `0x1B7..0x1BF`), `appFw.so` invokes `Row 993 +0x80` (`0x059F0948 -> 0x01C2BA6C`) or `Row 994 +0x80` (`0x059F0A00 -> 0x01C2BAAC`), which ONLY write interval PRMs `SID 0x8a8`/`0x8a9` and do NOT arm `SID 0x5db` (`0x07E6F070`) or dispatch `PID 0x40ee` (`0x03538160`)!
- Tracing the full stock Pixel Shift capture pipeline (`0x01c24b6c -> 0x0259a2e0 (evt 0x413f) -> 0x0259a194 -> 0x03119ed0 -> 0x03470870 -> 0x034cf988 -> 0x03538160 (PID 0x40ee) -> 0x034a18c4 -> 0x034a7970 -> 0x034a07cc`) confirmed zero `model_idx` lockout on ILCE-7CM2 once `SID 0x5db` is cleanly armed.

### 2.2 Fixes Implemented
- Fixed `ExposureMode` check in `ps_preq_check()` to `(em < 1u || em > 4u)` (accepting `P=1, A=2, S=3, M=4`; rejecting `AUTO=0` and `SCN/Movie/S&Q >= 5`).
- Added `APPFW_FLASH_STAT_FN = 0x0285e234 / 0x07E5BCD8` and gated `PS_PREQ_FLASH_OFF` on `fl != 0u && fs != 0u`.
- Hooked `Row 993 +0x80` (`ps_sub4_commit`, `0x059F0948 -> 0x01C2BA6C`) and `Row 994 +0x80` (`ps_sub16_commit`, `0x059F0A00 -> 0x01C2BAAC`), bringing `pb_ptr` hooks from 46 to 48, so selecting any interval inside `4 Shots`/`16 Shots` commits the stock interval AND arms `SID 0x5db` (`1`/`2`) + `PID 0x40ee`.
- Added live RAM readback of `[0x07E6F070]` inside `ps_commit()` so the status toast reflects genuine armed state.
- Preserved 100% zero-NVRAM safety: 36 B RX cave @ `0x01655bc0..0x01655be4`, 10/10 intact Backup hash maps (`len==1`), 20/20 neutered Backup RB-trees, and `CaptureManager.cpp:2082` safety.

---

## 3. Mission 3 — Real Electronic Shutter Capture Trigger + New "Dial Switch SFX" Feature (`shutter_sound_c2_v1`)

### 3.1 Ver. 2.01 Disassembly Proofs (`sequence_still_record` in `appFw.so`)
Hardware testing discovered that `0x07E5D5F0` (`PRM 0x0180`, previously labeled `STILL_STAT`) actually toggles on **Stills ↔ Movie/S&Q Mode Dial** switches (creating an enjoyable dial-switch sound), while actual electronic shutter captures did not trigger it.

Disassembly of `sequence_still_record` in Ver. 2.01 `appFw.so` proved the exact live capture signals:
1. **Stills Standby Flag (`0x07E5D5F0`, `PRM 0x0180`, getter `0x0285f248`):** `1` in Stills mode, `0` in Movie/S&Q. Toggles strictly on Mode-Dial switches -> **repurposed intentionally as the new Row 6 `"Dial Switch SFX"` feature!**
2. **Real Capture Active Flag (`0x07E5BB38`, `SID 0x10c`, getter `0x0285e02c`, `u32`):** Written `1` in `sequence_still_record::capture_start_proc` (`0x034a7980..0x034a799c`) on every still capture start, cleared `0` on capture finish in `still_info_proc` (`0x034ad0b0..0x034ad0e0`).
3. **Secondary Capture Flag (`0x07E67ED8`, `SID 0x344`, getter `0x02862d50`, `u8`):** Written `1` at `0x034a7a04` on capture start, cleared `0` at `0x034ad1b8` / `0x034ad6bc` on completion (polled in tandem with `0x07E5BB38` for rock-solid edge detection).
4. **Per-Frame Burst Decrement Counter (`0x07E81890`, `SID 0xf27`, getter `0x0287955c`, `u32`):** Decremented by 1 per frame inside `sequence_still_record` (`0x034a2b64`) during continuous Hi/Hi+ electronic shutter bursts, allowing per-frame shutter ticks with 45 ms refractory guard.
5. **Mechanical Shutter Gate (`0x07E6F200`, `SID 0x5e7`, getter `0x028681ac`):** `0 = Mechanical Shutter`, `1 = Electronic Shutter`, `2 = Auto/Unset`. Shutter sound fires strictly when `ShutterType != 0` so physical mechanical shutters never double-clack, while muting cleanly during Movie/S&Q, active REC, Timelapse/Interval, and Silent Mode ON (`0x07E6F140 == 0`).

### 3.2 New 8-Row Menu Layout (Zero New Leaves/Rows, 100% Dead-Owner `0x05A9E988`)
- `Row 0 (1249)`: `Off` (disables shutter sound; Dial Switch SFX remains independently controllable)
- `Row 1 (1250)`: `Leica M Click`
- `Row 2 (1251)`: `Film SLR Mech`
- `Row 3 (1252)`: `Hasselblad Leaf`
- `Row 4 (1253)`: `Contax G2 Snick`
- `Row 5 (1254)`: `SD Custom WAV` (upgraded to verified `/dev/mmcaa..mssdadp1` + `0x07E5D0F8` `libInfraFsys.so` reader)
- `Row 6 (1255)`: **`Dial Switch SFX`** — independent ON/OFF toggle (`d->dial_sfx_en`) that chimes on Stills ↔ Movie/S&Q dial transitions (250 ms debounce) using the active shutter preset or a dedicated standalone `SHUTTER_SYNTH_DIAL_CHIME` preset when Shutter Mode is `Off`!
- `Row 7 (1256)`: `Preview Sound` (auditions current shutter sound, or Dial Chime if Shutter Mode is `Off` & Dial SFX is `On`)

---

## 4. Verification Summary (100% PASS)

| Verification Gate | Result |
|---|---|
| **Ubuntu GCC (`-O2 -Wall -Wextra -Werror -DHOST_TEST=1`)** | **4/4 PASS** (`raw_stack` 4,054/4,054; `pro_audio_lab` 145/145; `pixel_shift` ok=15/map=10/tree=20/toasts=27/san=3; `shutter_sound` 354/354) |
| **Windows Host x86_64 (`zig cc -O2 -Wall -Wextra -Werror`)** | **4/4 PASS** (identical counts) |
| **WSL2 QEMU AArch64 (`cortex-a53`)** | **4/4 PASS** (`raw_stack` 4,095/4,095 NEON + 4/4 DNG 1.4 SNR/Ghost/CinemaDNG/HUD gates; `pro_audio_lab` 150/150; `pixel_shift` unit + RX cave 5/5 blocked & 8/8 pass-through; `shutter_sound` 354/354) |
| **macOS Apple Silicon (`aarch64-macos` Mach-O + Static Guard)** | **4/4 Mach-O PASS** (`cf fa ed fe` magic on all 4 tests) + **0 issues** across all 9 owned C/H files in `scan_static_macho_guards()` |
| **Capstone PIC / ISA / Relocation / NVRAM Audit** | **4/4 PASS** (`0` ABS64/RELATIVE/Section-1B ptrs, `0` ADRP, `0` LSE, `0` FP-arith, `0` FP/SIMD regs in `pro_audio_lab` & `shutter_sound`, `0` NAND/NVRAM) |
| **`c2_level_run --selftest`** | **12/12 staged `.so` PASS (`36/36` each)**, all `<= 65,520 B` |
| **Global `tools/audit_all_collisions.py`** | **73/73 mode profiles PASS**, **61/61 `expected_pb_*.h` PIC-ptr clean**, `0` collisions, `0` guard clashes, `0` `.rela.dyn` overlaps |
| **Global Layer-1 QEMU Coexistence (`run_wave10_smoke.py --mode multi --no-layer2` w/ all 4 overrides)** | **PASS** — `67/67` apply + idempotent re-apply, `37/37` `pb_block` leaves (`329` live commits, `377` runtime labels), `52/52` st_accessors + `20/20` getters, `36/36` L36 APPLIED, `67/67` reverse put-back (`appFw .text stock=True`, `CP diff=0 B`, `DMM 112/112`), `0/962` live-leaf leaks |
| **Workspace Hygiene** | `0` `.pyc` files, strict disjoint file ownership, clean-room verified |

---

## 5. Staged `.so` Manifest (12 Files, All `<= 65,520 B`)

| Module | Level | Path (repo-relative) | Size (B) | SHA-256 |
|---|---|---|---|---|
| `raw_stack_c2_v1` | L36 | `.build_work/build_raw_stack_v1/out/helper_c2/libJit_c2_level36_raw_stack_c2_v1.so` | 62,408 | `46119f134454d81130e125157953266147fd6361af4b240a34faf60f1d430c02` |
| `raw_stack_c2_v1` | L37 | `.build_work/build_raw_stack_v1/out/helper_c2/libJit_c2_level37_raw_stack_c2_v1.so` | 64,032 | `96a548b54a637914bf61ca9b92fa460b62c6621b046a5ec892f6ccaebbd71a01` |
| `raw_stack_c2_v1` | L38 | `.build_work/build_raw_stack_v1/out/helper_c2/libJit_c2_level38_raw_stack_c2_v1.so` | 63,880 | `dbed55617318ad4b561023993ad35a410b3e993a9325c6a05638a86efce21cec` |
| `pro_audio_lab_c2_v1` | L36 | `.build_work/build_pro_audio_lab_v1/out/helper_c2/libJit_c2_level36_pro_audio_lab_c2_v1.so` | 35,640 | `fb8fca876f6e8d748db118b7be805e1dc61ab3b2190cd87b85bda8923c76dcd1` |
| `pro_audio_lab_c2_v1` | L37 | `.build_work/build_pro_audio_lab_v1/out/helper_c2/libJit_c2_level37_pro_audio_lab_c2_v1.so` | 37,272 | `90191b04c0ded028ed51a5586e36b52066653dd42efd1e48d3121f3992d29e78` |
| `pro_audio_lab_c2_v1` | L38 | `.build_work/build_pro_audio_lab_v1/out/helper_c2/libJit_c2_level38_pro_audio_lab_c2_v1.so` | 37,184 | `bfeb7b02e552859d61dd81f01a5c348cf28868c0f74620c35bb6b75f9b4077e9` |
| `pixel_shift_c2_v1` | L36 | `.build_work/build_pixel_shift_v1/libJit_c2_level36_pixel_shift_c2_v1.so` | 17,928 | `606cfbd08efc5c582507ab2b3143a97bddea443fb8fa569c601bee2d29d29d8e` |
| `pixel_shift_c2_v1` | L37 | `.build_work/build_pixel_shift_v1/libJit_c2_level37_pixel_shift_c2_v1.so` | 19,960 | `730d3ada2d5ed3f7d3924882398c31e9068da786fbecf688f651e00228a44bcf` |
| `pixel_shift_c2_v1` | L38 | `.build_work/build_pixel_shift_v1/libJit_c2_level38_pixel_shift_c2_v1.so` | 19,400 | `6e582eae88859f41204e256780640f9213d904a0cc240845d0b316829396c336` |
| `shutter_sound_c2_v1` | L36 | `.build_work/build_shutter_sound_v1/out/helper_c2/libJit_c2_level36_shutter_sound_c2_v1.so` | 28,808 | `19b7426c653b102bcd9029fa080beff3d89213a075e8829f3698f4fc361669b5` |
| `shutter_sound_c2_v1` | L37 | `.build_work/build_shutter_sound_v1/out/helper_c2/libJit_c2_level37_shutter_sound_c2_v1.so` | 30,424 | `7df64e023242210bdd157417f565d1eff6c4f4d569efabf0706212abd8b440c5` |
| `shutter_sound_c2_v1` | L38 | `.build_work/build_shutter_sound_v1/out/helper_c2/libJit_c2_level38_shutter_sound_c2_v1.so` | 30,392 | `6e10d6894f74d2c27dd85401ba93a634d42ee96d1f51817250a3ce14ace1f325` |
