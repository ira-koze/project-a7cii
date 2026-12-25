# Wave 33 — True In-Movie Seamless Mode Switching & Auto Hardware Bad-Pixel Projection (DDX)

**Target:** Sony ILCE-7CM2 (a7C II, Firmware Ver. `2.01`, ARMv8.0-A Cortex-A53 + CXD90057 / IMX710)  
**License:** GPL-3.0-only · Strictly 0-NAND / 0-NVRAM / 0-License / Volatile LPDDR4 RAM-only  
**Verified Ver. `2.01` Firmware Binaries:**
- `appFw.so`: `SHA256 = 2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b`
- `libObj.so`: `SHA256 = c0897d72a40bf0a161fa7f89e9a34eef4d19e0506c7817a5c11a6f53897cdbbc`
- `cpapp-b.bin`: `SHA256 = f5a477588698ef965748903b8959a39ce4f59ffd4aee4d4234ef1670f56a1428` (`CP_BASE = 0x00108000`)

---

## Deliverable 1 — True In-Movie Seamless Mode Switching (`og_menu_c2_v1`, `og_menu_pal_c2_v1`, `ff60p_menu_c2_v1`)

### 1.1 Problem & Ver. `2.01` Root Cause Analysis
Prior waves restricted Open Gate (`og_menu_c2_v1` / `og_menu_pal_c2_v1`) and Full-Frame 4K 60p (`ff60p_menu_c2_v1`) switching strictly to Stills mode (`sysmode == 2`), requiring a physical dial dance (`Movie -> Stills -> switch -> Movie`) because live-patching `cpapp-b.bin` split records (`0x00D57C18`/`0x00D587D0`), `av-cam.bin` encoder descriptors (`0x401000000+0x38f000`), or `libmpr.so` while `VIDEO_ENC_OPEN` (`Imola2`) and CP `MOVIE_EE` (`LiroSeq 0x08`) are active corrupts the live stream or triggers `WARMBOOT`.

Disassembly of Ver. `2.01` `appFw.so` (`sequence_set_movie_file_format` / `sequence_set_movie_rec_setting` / `sequence_set_apsc_s35` / `comEnterRec @ 0x03450E04`) proves the exact quiescent teardown/reopen sequence Sony uses inside Movie Menu without ever leaving Movie Mode (`sysmode == 3`):

```
[Menu ENTER inside Normal Movie Idle: sm==3, REC==0, UVC==0, shoot_mode in 0x0801F000]
  U. model::release_model_mutex()      (0x02E06A24) — ONLY if current TID owns 0x088385F0 (prevents IPC deadlock)
  X. mpr::ExitRec()                    (0x0357CF94) — sends 0x6A / 0x1031 (VIDEO_ENC_CLOSE: ImolaRemoveCh + frees Imola2 DMM)
  S. img::set_still_ee(req_id)         (0x03546040) — sends 0x3003 over 0x90030001 (CP MOVIE_EE 0x08 -> STILL_EE 0x02;
                                                       quiesces SLVS-EC / CetusSlvsecDriver & frees Movie 0x43F YC pool!)
  W. Atomic Multi-Space Commit         — CP DMA + L1D/L2 invalidate + av-cam.bin + libmpr.so (+ optional 'DDXP' peer sync!)
                                         with strict reverse-order rollback on any mid-write error
  M. img::set_movie_ee(req_id)         (0x035461E8) — sends 0x3000 (CP STILL_EE 0x02 -> MOVIE_EE 0x08 reading patched CP tables)
  E. mpr::EnterRec(shoot_mode)         (0x0357CDE0) — sends 0x68 / 0x1030 (VIDEO_ENC_OPEN reading patched av-cam + libmpr)
  L. model::restraint_model_mutex()    (0x02E07630) — ALWAYS re-acquired if released in step U (even on rollback/error!)
```

### 1.2 Verified Ver. `2.01` `appFw.so` Symbol & Prologue Table

| Symbol | Ver. `2.01` VA | Guarded Prologue Words | Binary Proof & Safety Behavior |
|---|---:|---|---|
| `APPFW_SYSTEM_MODE` | `0x0285F040` | `0xB002AF80, 0xD299EA01, ... 0xD65F03C0` | Returns `&appFw+0x07E5D428` (`2=Stills, 3=Movie, 4=Playback`) |
| `APPFW_REC_STAT_FN` | `0x0285C1E0` | `0x9002AFA0, 0xD288EC01` | Returns `&appFw+0x07E54C38` (`!= 0` => active REC, strictly refused!) |
| `APPFW_SHOOT_MODE_FN` | `0x0287A4D0` | `0xD002AEA0, 0x91136000` | Returns `&appFw+0x07E825F0` (live `shoot_mode` enum) |
| `is_movie_mode` | `0x02D464E4` | `0x7100741F, 0x540001A8` | Proves Normal Movie bitmask `(m <= 29) && ((0x0801F000u >> m) & 1)` (bits 12..16, 27; excludes S&Q / Time-lapse bits 17..21, 28) |
| `APPFW_UVC_MODE_FN` | `0x0288BADC` | `0xB002AE20, 0x91136000, ... 0xD65F03C0` | Returns `&appFw+0x07EDDBB8` (`!= 0` => UVC active, strictly refused!) |
| `APPFW_MODEL_LOCK_OWNER` | `0x088385F0` | — (data slot) | Checked against `APPFW_MODEL_GET_TID_FN()` before releasing mutex |
| `APPFW_MODEL_GET_TID_FN` | `0x02E063C0` | `0xD0016CE0, 0xF9417800` | Returns current model-thread TID (`0x5BA42F0` -> `pthread_self` / `1`) |
| `APPFW_RELEASE_MODEL_MUTEX_FN` | `0x02E06A24` | `0xA9BA7BFD, 0xD002D181` | Releases Sony `ModelLock` (`0x088385F8`) before blocking IPC |
| `APPFW_RESTRAINT_MODEL_MUTEX_FN` | `0x02E07630` | `0xA9B87BFD, 0xB002D181` | Re-acquires Sony `ModelLock` unconditionally on exit |
| `APPFW_GET_IMG_REQ_ID_FN` | `0x0352D794` | `0xA9BD7BFD, 0xB002DF40` | Allocates monotonic Cetus IPC request ID (`0x09116870`) |
| `APPFW_IMG_SET_STILL_EE_FN` | `0x03546040` | `0xA9BB7BFD, 0xD2800202` | Reads `in[0]=req_id`, sends `0x3003` (`STILL_EE`) over `0x90030001`; `*out = (resp != 0xF000)` |
| `APPFW_IMG_SET_MOVIE_EE_FN` | `0x035461E8` | `0xA9BB7BFD, 0x910003FD` | Reads `in[0]=req_id`, sends `0x3000` (`MOVIE_EE`) via `0x035460E4`; `*out = (resp != 0xF000)` |
| `APPFW_MPR_EXIT_REC_FN` | `0x0357CF94` | `0xD11703FF, 0x52800D40` | Sends `0x6A` / `0x1031` (`VIDEO_ENC_CLOSE`); writes error code to `*out` |
| `APPFW_MPR_ENTER_REC_FN` | `0x0357CDE0` | `0xD11743FF, 0xA9BA7BFD` | Reads `in[0]=shoot_mode`; `0x02D465D0(shoot_mode) == 0` for all bits in `0x0801F000` (`w4=0`); sends `0x68` / `0x1030` (`VIDEO_ENC_OPEN`). Non-fatal media/slot codes `{0, 0xBA, 0xBB, 0xBD, 0xBE}` per `0x03450E64..0x03450E88` |

### 1.3 Why This Cannot Corrupt `VIDEO_ENC_OPEN` / `Imola2` or Trigger `WARMBOOT`
1. **Strict Pre-Flight Gating:** Refuses with zero writes if `REC != 0` (`APPFW_REC_STAT_FN`), `UVC != 0` (`APPFW_UVC_MODE_FN`), S&Q/Time-lapse (`!(0x0801F000u >> shoot_mode & 1)`), or Playback (`sm != 2 && sm != 3`).
2. **Deadlock-Free Mutex Discipline:** Suspends `ModelLock` (`0x02E06A24`) only when owned by the calling thread (`owner == tid`), preventing circular waits with background `mpr`/CP completion callbacks during `ExitRec`/`set_still_ee`/`set_movie_ee`/`EnterRec`, and unconditionally re-acquires via `0x02E07630` on every exit path.
3. **Quiescent Hardware Window:** `mpr::ExitRec` tears down `Imola2` (`VIDEO_ENC_CLOSE`) **before** `img::set_still_ee` transitions CP out of `MOVIE_EE` into `STILL_EE` — the exact same quiescent CP/SLVS-EC state already silicon-proven safe in Stills mode (`sm == 2`).
4. **Unconditional Recovery:** If `set_still_ee` fails after `ExitRec`, `mpr::EnterRec` is immediately invoked before returning. Once quiesced, if the 4-space write fails and rolls back, `set_movie_ee -> EnterRec -> restraint_model_mutex` still unconditionally restores live view.
5. **Stills Mode & ABI Preservation:** `sm == 2` bypasses quiesce/restart and runs identically to prior waves; all `_Static_assert` ABI offsets (`og_menu`: `dw[0..17]`, `libmpr_base`, `libsencore_base`; `ff60p_menu`: `cur_mode @ +0x24`, `inited_mode @ +0x48`, `avcam_mode @ +0x4C`) remain 100% intact.

---

## Deliverable 2 — Auto Hardware Bad-Pixel Projection (`ddx_badpixel_c2_v1`)

### 2.1 Root Cause of Bad-Pixel Misalignment in Open Gate & FF 4K 60p
On Ver. `2.01` `cpapp-b.bin`, Sony builds per-mode hardware DDX defect tables at boot (`0x001309D8` -> `cutOutDefectPos @ 0x0036A52C`) into two live CP RAM databases (`sizeof = 0x20F0` = 8,432 B each):
- **DB0 (Factory Defect Database):** `0x01871D28` (`is_user_db = 0`, dynamic DMM pool `pool_base_va @ +0x08`, `pool_cap_bytes @ +0x04`)
- **DB1 (User / Pixel Mapping Database):** `0x01873E18` (`is_user_db = 1`, static pool `0x01F59A30`, cap `0x6E000` = 450,560 B per `0x008DE66A`)

Both stock video modes break bad-pixel alignment once extended readout is enabled:
1. **Open Gate (`0x08C0` NTSC 24p & `0x0880` PAL 25p):** Stock boot-time `cutOutDefectPos` clipped `y < 366` and `y >= 4324` AND subtracted `y0 = 366` from every surviving defect. When Open Gate reads out full `7032 × 4688` (`y0 = 0`), every stock bad pixel is shifted UP by `366` lines, and the top `366` + bottom `364` rows (`730` rows total) have **zero** bad-pixel correction.
2. **FF 4K 60p (`0x0821`, Gate 2F/2G `MODE_SEL=0x08` 2×2 binned):** Stock `0x0821` was built for **S35 1:1 crop** (`x0=1168, y0=1022, w_L=2664, w_R=2768, h=2644, conv_mode=1`). In Full-Frame 2×2 binned readout (`3536 × 2358`, `0 V-ROI`, `h_mid = 2344`, `w_L = 2088`, `w_R = 2176`, `x_right = 1352`), every stock coordinate is off by 2× scale and `(1168, 1022)` offset.

### 2.2 Complete Ver. `2.01` `cpapp-b.bin` DDX Binary Proofs

| Component | Ver. `2.01` CP Address | Disassembly Proof |
|---|---|---|
| Global DDX Valid / Disable | `0x01871A08` (`u32 != 0`) / `0x01B04715` (`u8 == 0`) | Checked in `0x008DFD9C..0x008DFDB6` before DB lookup |
| Hardware Reload Counter | `0x01AA9F8E` (`u16`) | Incremented by Sony at `0x008DFD0A..0x008DFD16` (`ldrh/adds #1/strh`); low byte OR'd into `cached_id` at `0x008DFE2C` forcing `0x008DF11C` to reload DDX SRAM |
| DB Header Layout (`0x20F0` B) | `0x01871D28` (DB0) / `0x01873E18` (DB1) | `+0x04 cap`, `+0x08 pool_base_va`, `+0x10 num_entries (<=300)`, `+0x14 num_keys (<=300)`, `+0x18 key[300]` (`8 B`: `{u32 dm, u8 flags, u8 pad, u16 entry_idx}`), `+0x978 span[300]` (`8 B`: `{u32 off, u32 sz}`), `+0x12D8 attr[300]` (`12 B`: `{u8 flags, u8 p0, s16 x0, s16 y0, u16 w, u16 h, u8 conv, u8 p1}`), `+0x20E8 state (!=2)`, `+0x20EC is_user_db` (`0x0036BC3C`, `0x008E3926`, `0x008E394A`, `0x008E3A5A`) |
| `getDefectPosPtr` quirk | `0x008E3A5A` | `cmp r1, #0; ldr r0, [r2, #8]; beq ret` — `idx == 0` ALWAYS ignores `span[0].byte_offset`! Private slots therefore strictly require `idx >= 1` (`>= orig_num_entries`) |
| 32-bit HW DDX Word Format | `0x0036A640` (`convDDXtoPOS`) / `0x0036A814` (`convPOStoDDX`) | `word = ((y & 0x3FFF) << 16) \| (((x >> 2) & 0xFFF) << 4) \| mask4`, ascending by `(y, x >> 2)`; exact sentinel **`0x3FFEFFE0u`**, even word count (multiple of `8 B`, `>= 8 B`) |
| Hardware DDX SRAM Caps | `0x00D56484` & `0x00130A8E` | Pipe 0 Left (`0xF3510000`, SRAM `0xFF0B0000`): `align16(db0) + align16(db1) <= 0x30000` (192 KB); Pipe 1 Right (`0xF3C10000`, SRAM `0xFF000000`): `<= 0x20000` (128 KB) |
| Runtime Fast-Path DMA330 | `0x008DF1BA..0x008DF232` | When `(attr.x0, attr.y0, attr.w, attr.h) == (r5.x0, r5.y0, r5.w, r5.h)`, programs `0x0078CEEC(fp, 0, 0)` and DMAs DB0+DB1 directly via `HeadDdxSetter::loadDefectPos @ 0x0026ADF8` |
| Full-Sensor Master Sources | `0x8000` primary, `0xA000` L+R fallback | Already live in BOTH DB0 & DB1! `0x8000` (`attr.flags & 0x02`) holds full `7032 × 4688` uncropped defects; `0xA000` L (`0..3528`) + R (`3432..7032`) merges to full `7032 × 4688` if `0x8000` is empty/absent |

### 2.3 Exact Coordinate Projection Formulas (`ddx_badpixel_core.h`)
- **Open Gate (`0x08C0` NTSC & `0x0880` PAL, `conv_mode = 1`):**
  - Pipe 0 Left (`flags & 3 == 1`): keep `x < 3816, y < 4688` -> `(x_p = x, y_p = y)`; `attr = {0x00, 0, 0, 0, 3816, 4688, 1, 0}`.
  - Pipe 1 Right (`flags & 3 == 2`): keep `3080 <= x < 7032, y < 4688` -> `(x_p = x - 3080, y_p = y)`; `attr = {0x10, 0, 3080, 0, 3952, 4688, 1, 0}`.
- **FF 4K 60p (`0x0821`, Gate 2F/2G `MODE_SEL=0x08`, `conv_mode = 4` per `0x00369478` / `0x00D98D7C[2]`):**
  - Exact Bayer-phase-preserving 2×2 transform: `xb = ((x >> 2) << 1) | (x & 1)` (`∈ [0..3515]`), `yb = ((y >> 2) << 1) | (y & 1)` (`∈ [0..2343]`, `0 V-ROI`), sorted ascending + deduplicated via non-recursive O(N log N) heapsort (`ddx_sort_dedup_pos`).
  - Pipe 0 Left (`flags & 3 == 1`): keep `xb <= 2081, yb < 2344` -> **`x_p = xb + 6`** (`∈ [6..2087]`, even shift preserves RGGB!), **`y_p = yb`**; `attr = {0x00, 0, 0, crop_y, 2088, 2344, 4, 0}`.
  - Pipe 1 Right (`flags & 3 == 2`): keep `1346 <= xb <= 3515, yb < 2344` -> **`x_p = xb - 1346`** (`∈ [0..2169]`, even shift preserves RGGB!), **`y_p = yb`**; `attr = {0x10, 0, 1352, crop_y, 2176, 2344, 4, 0}`.
  - `crop_y = (ff60_cp_reg == 0x46460002u) ? 4 : 182` (matches `build_gate2f_8lane.py:L479` P1A 3:2 vs P0 16:9 / P2A 2.4:1 so `0x008DF11C` hits Sony's exact-match DMA330 fast path!).

### 2.4 Deduplication Safety, Concurrency, & `'DDXP'` Peer ABI
- **Deduplication Isolation:** Stock `0x08C0` shares `entry_idx` with `0x0880`, and stock `0x0821` shares `entry_idx` with `0x08C1`/`0x0B21`/`0x0BC1`. `ddx_badpixel_c2_v1` **NEVER overwrites stock `span[]`/`attr[]` or stock pool bytes in place** — it appends private `entry_idx >= orig_num_entries` (`>= 1 && < 300`), writes projected words into unused pool slack past `align64(stock_high_water + 64)` (invisible until header commit), redirects ONLY normal-orientation `(flags & 0x60) == 0` target keys, and rolls back DB0 if DB1 fails.
- **Pixel-Mapping Rebuild Resilience:** Tracks `(orig_pool_base, orig_pool_cap, orig_num_entries, new_num_entries, saved_keys[])`. If Sony's built-in Pixel Mapping rebuilds DB1 underneath us, snapshot verification detects the mismatch and cleanly re-projects fresh without clobbering Sony's rebuilt DB1.
- **Zero Persistent AP Memory / Zero Leaks:** Transient ~1.0 MB `ddx_work_t` is `mmap`'d only inside `ddx_apply_engine()` and `munmap`'d before return (`mmap_live == 0` idle). Transient `16 KB` `dmm_alloc()` bounce buffer is bracketed by `scope_dmm_yield` (`DMYL`) and immediately `dmm_free()`'d.
- **Exclusive Ver. `2.01` Donor Leaf (Claimed `#147`, 0 Collisions, 0 Live-Leaf Leaks, 0 B AP/CP RX Cave):**
  - `LEAF_VA = 0x05AE6AD8` (`didx = 0x02A3`, `grp = 663`, `k = 675 < 1425`, `sid = 0x06FD` 100% unique, sole dead parent container `0x05A823F0` `cid = 0x0297` `vis4c=0/vis4e=0`, `in_tab = 0`, 3 native iconless rows `0x05A9C1E0..0x05A9C350`, aliases `2735..2737`).
  - Menu Title: `"Bad-Pixel DDX"`; Rows: `0 = "Off"`, `1 = "Auto (OG+60p)"`, `2 = "OG 3:2 Only"`. Toast bus: `UX_SRC_DDX = 34u`.
- **`'DDXP'` Peer ABI (`LEAF_VA + 0xA8` -> `hdr_va = avail - 0x40`):**
  - `hdr[0] = 0x50584444u` (`'DDXP'`), `hdr[1] = 1u`, `hdr[12] (+0x30) = e_teardown` (invoked by Level 38 loader BEFORE putting back `appFw.so`), `hdr[13] (+0x34) = e_peer_sync(og_reg_hint, ff60_reg_hint)` (invoked lock-free by `og_menu_block.c` and `ff60p_menu_block.c` while CP is quiescent in Stills or `STILL_EE` right after releasing local DMM/DMYL and right before `set_movie_ee`!).

---

## Staged Artifacts & Verification Matrix

| Module / Artifact | Size | Limit (`<= 65,520 B`) | SHA-256 |
|---|---:|---|---|
| `.build_work/build_og_menu_v1/out/helper_c2/libJit_c2_level36_og_menu_c2_v1.so` | `47,288 B` | PASS (0 `pwrite64`) | `3b7a63c20c294a5f336a98b7832090cce9705ceb1ad5086bc4353b90fe7d51b6` |
| `.build_work/build_og_menu_v1/out/helper_c2/libJit_c2_level37_og_menu_c2_v1.so` | `49,576 B` | PASS | `aba94933328df6f9085652ebde55081107a1088b351c2f01c4117056ef7c35c3` |
| `.build_work/build_og_menu_v1/out/helper_c2/libJit_c2_level38_og_menu_c2_v1.so` | `49,032 B` | PASS | `1ef37987a09f546737becb147efbcc9b1633fab3d8b8c93386332876432fb8a3` |
| `.build_work/build_og_menu_v1/out/helper_c2/libJit_c2_level36_og_menu_pal_c2_v1.so` | `47,296 B` | PASS (0 `pwrite64`) | `4f4d51028668ff4feae1d15f802279025a2e8ef73ebd0fede2cbcc9795042d43` |
| `.build_work/build_og_menu_v1/out/helper_c2/libJit_c2_level37_og_menu_pal_c2_v1.so` | `49,576 B` | PASS | `5116ee765f94a648199bb3e7cab8d419ee51cc381aab0aa7928a604841127d37` |
| `.build_work/build_og_menu_v1/out/helper_c2/libJit_c2_level38_og_menu_pal_c2_v1.so` | `49,032 B` | PASS | `a1067b9235659377469f2874137d31235a038a0d2ca7182da2876799a179edf0` |
| `.build_work/build_ff60p_menu_v1/libJit_c2_level36_ff60p_menu_c2_v1.so` | `29,832 B` | PASS (0 `pwrite64`) | `1114db102adba015db8d95c43a1b76914c76108b6a4c1ef8f8a4e81c2c45f48e` |
| `.build_work/build_ff60p_menu_v1/libJit_c2_level37_ff60p_menu_c2_v1.so` | `31,872 B` | PASS | `d47e53b3b471c67071bbdcb3643f2c975e95332311cb09ac676c6d50e1baad13` |
| `.build_work/build_ff60p_menu_v1/libJit_c2_level38_ff60p_menu_c2_v1.so` | `31,360 B` | PASS | `6bf6fb01b0a91c73f0d2fe2f0f8c062349f216071574a8216c15f1f63ce21692` |
| `.build_work/build_ddx_badpixel_v1/out/libJit_c2_level36_ddx_badpixel_c2_v1.so` | `26,264 B` | PASS (0 `pwrite64`) | `ae1ce16e41c0e5023c4d816c17b6d9961b117ff899b4fac9665d64fbb6f01981` |
| `.build_work/build_ddx_badpixel_v1/out/libJit_c2_level37_ddx_badpixel_c2_v1.so` | `27,968 B` | PASS | `a0ef8a29dc0520d6384955e26001111ffa455edbea8bb5f3cde7d615650f86f6` |
| `.build_work/build_ddx_badpixel_v1/out/libJit_c2_level38_ddx_badpixel_c2_v1.so` | `27,944 B` | PASS | `19c837c6f5b49f19f54d276f799eb2367afb48744dbbc6d252232246c9daac1f` |

### Summary of Passed Audits
- **Host x86_64 + WSL2 QEMU AArch64 Unit Suites:**
  - `test_og_menu_v1.c` (NTSC `0x8c0` & PAL `0x880`): **10/10 PASS** on Host & QEMU (Stills + Movie `U->X->S->W->M->E->L` + rollback + `REC`/`S&Q`/`UVC` refusals + `0xBA` non-fatal EnterRec).
  - `test_ff60p_menu_v1.c`: **ALL PASS** (`ok=48, fail=19, av_sync=34, lm_sync=48, uxmb_seq=61`) on Host & QEMU.
  - `test_ddx_badpixel_v1.c`: **588/588 PASS** on Host & QEMU (`mmap_live_end=0, dmyl_end=0`, DDX pack/unpack, all 16 Bayer phases of `conv_mode=4`, OG top/bottom recovery, FF60p P0/P1A/P2A, deduplication isolation of `0x08C1`/`0x0B21`/`0x0BC1`, `0xA000` fallback, Pixel-Mapping DB1 rebuild resilience, SRAM 192K/128K clamping, Movie `U->X->S->W->M->E->L`, `'DDXP'` peer sync, L38 teardown).
- **Capstone ISA & ELF Hygiene:** `0 ADRP`, `0 ARMv8.1 LSE`, `0 FP/SIMD`, `0 NVRAM`, `DT_SONAME=libJit.so`, `0 DT_NEEDED`, `0 undef dynsyms`, lock-free `_get()` (`ff60_get` `64 B`, `ddx_get` `52 B`), `0 pwrite64` in L36.
- **`c2_level_run --selftest`:** `36/36 PASS` across all **12 `.so`s** (`og_menu` ×3, `og_menu_pal` ×3, `ff60p_menu` ×3, `ddx_badpixel` ×3).
- **Combined Layer-1 QEMU Coexistence Smoke (`cinema_lab + og_menu + ff60p_menu + ddx_badpixel + cinema_lab_label`):** `apply_ok=True (5/5+reapply)`, `check36_ok=True (4/4)`, `putback_ok=True (5/5)`, `menu_walker.ok=True (1425 leaves, 5859 rows, 0 errs)`, `menu_list_bounds.ok=True (max_tab0=18)`, `live_leaf_row_leaks.ok=True (0 leaks)`, `appfw_restored=True`, `cp_diff=0 B`.
- **Global 55-Profile Collision Audit (`audit_all_collisions.py` + direct pairwise check across all peer headers):** `ALL 55 MODE PROFILES (52 MP + 35 CP + 38 L37 PB modules) PASSED: 100% REAL-FIRMWARE STOCK MATCH, 0 COLLISIONS, 0 GUARD CLASHES, AND 0 .RELA.DYN OVERLAPS!`, `0` overlaps for `ddx_badpixel_c2_v1` across all `46` peer `appFw.so` headers.
