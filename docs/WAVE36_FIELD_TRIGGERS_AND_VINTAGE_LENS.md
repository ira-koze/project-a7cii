# Wave 36 — Field Auto-Triggers & Vintage Lens Live Sharpness Bank

Target: **Sony ILCE-7CM2 (a7C II, Firmware Ver. `2.01`, ARMv8.0-A Cortex-A53)**
Architecture: **100% Volatile RAM-Only AP Level 36/37/38 `pb_block` Modules** (`0` NAND writes, `0` NVRAM writes, `0` paid commercial licenses, `0` `R_AARCH64_ABS64`/Section 1B internal string pointers, `0` `ADRP`, `0` ARMv8.1 LSE, `0` FP/SIMD instructions, `<= 65,520 B`, `DT_SONAME=libJit.so`, `0` `DT_NEEDED`).

---

## 1. Module 1 — `field_triggers_c2_v1` (Opt-In `--field-triggers`)

Brings hands-free wildlife, street, lightning, and studio field triggers directly onto stock Ver. `2.01` `appFw.so` with zero NVRAM writes and zero writes to LiveView DMA buffers.

### Exclusive Ver. `2.01` Donor Leaf
| Field | Value |
| --- | --- |
| Donor Leaf `didx` / `LEAF_VA` | `0x007F` / `0x05AA7F30` (`grp = 127 < 1425`, `sid = 0x0569`) |
| Stock State | Dead (`en9 = 0 -> 1`), `nrows = 7 -> 6`, `scr = (0x02E1, 0x04B7)` stock, `stmv = 0001 -> 0101`, iconless |
| Native Rows (`6` exclusive) | `0x05AE8C38..0x05AE9087` (`aliases = 485..490`, stock `idx60 = {0,1,2,3,4,6}` mapped cleanly; row 6 untouched `en9 = 0`) |
| Pointer Hooks (`17` `R_AARCH64_RELATIVE`) | 5 leaf (`+0x70/+0x78/+0x80/+0x88/+0xA8`) + 12 row (`+0x58/+0x98` x 6) |
| Toast Bus / Telemetry | `UXMB` v1 `UX_SRC_FIELD_TRIG = 42u`, lock-free HUD telemetry `'FTRG'` @ `H.data + 0x0200` |

### Menu Rows (`Field Auto-Triggers`)
| Row | Alias | Stock `idx60` | Label | Behavior |
| --- | --- | --- | --- | --- |
| 0 | `485` | `0` | `Off` | Disarms triggers, exits worker, unmaps 12 KB scratch (`mmap_live == 0`). |
| 1 | `486` | `1` | `Trap Focus (Single)` | Watches Ver. `2.01` `PRM 0x252` (`0x07E65760 == 1` `VAL_AF_LOCKSTATE_CMP` **ONLY**, never `4=UNFOCUSING`, `2=ALERT`, `3=FOCUSING`, or `0=CLEAR`), plus optional MF Tenengrad sharpness peak when `focus_mode == 6`. Fires one synthetic S2 capture per lock with `150 ms` continuous defocus re-arm. |
| 2 | `487` | `2` | `Trap Focus (Burst)` | Continuous multi-shot S2 burst while focus remains locked, strictly capped at `<= 20` shots per lock hold (`150 ms` continuous defocus re-arm). |
| 3 | `488` | `3` | `Motion Auto-Capture` | Tripod-armed strictly read-only (`dir == 0`) LiveView Center-1/2 `64x64` luma + edge-gradient SAD detector (`200 ms` settle, `1.0 s` cooldown). |
| 4 | `489` | `4` | `Lightning Trigger` | Fast `10 ms` luma flash-spike detector (`delta >= +48` luma over adaptive EMA baseline without baseline contamination on flash frames, `350 ms` re-arm). |
| 5 | `490` | `6` | `Audio Clap Trigger` | Reads live Ver. `2.01` RAM mic meters (`0x07E827F8/2818/2878/2898`, `0` CP IPC) to fire S2 in Stills or toggle Movie REC in Movie mode on clap/pop/thunderclap (`1.5 s` debounce). |

### Disassembly-Verified Ver. `2.01` `appFw.so` ABI Proofs
- `appFw.so` SHA-256: `2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b`
- `libObj.so` SHA-256: `c0897d72a40bf0a161fa7f89e9a34eef4d19e0506c7817a5c11a6f53897cdbbc`
- **Menu-Safe & Mode Interlocks:** Lock-free `ScreenManager` (`0x075B1BB0`, `getActiveScreenId @ 0x01E4BA34`, `topId @ 0x01E4BD4C`), `SYSMODE` (`0x0285F040 -> 0x07E5D428`), fused 4-getter Movie REC check (`0x0285C1B8/E0/208/230 -> 0x07E54C20/38/60/88`), and `STILL_STAT` (`0x0285F248 -> 0x07E5D5F0`, `0x0285F25C -> 0x07E5D5F8`). All Stills trigger modes immediately disarm when Menu is open, Playback is active, Movie mode is active, or Movie REC is running.
- **AF Lock & Focus Mode:** `PRM 0x252` (`0x02860828 -> 0x07E65760`), `FOCUS_MODE` (`0x02869764 -> 0x07E706C0`).
- **Live RAM Mic Meters (`0` CP IPC):** `ch1_lvl` (`0x0287A660 -> 0x07E827F8`), `ch2_lvl` (`0x0287A688 -> 0x07E82818`), `ch1_pk` (`0x0287A700 -> 0x07E82878`), `ch2_pk` (`0x0287A728 -> 0x07E82898`).
- **Volatile Capture & REC Controls (`0` NVRAM):**
  - Synthetic S2: `PID 0x4038` (`0x034D1588 -> 0x03539F44`, `CAPTURE_START`) + `45 ms` + `PID 0x4039` (`0x034D15C8 -> 0x03539DD4`, `CAPTURE_END`).
  - Movie REC Toggle: Ver. `2.01` OSAL key mailbox `0x005503E0` (`UIBIZ_KEY_TACT_STARTSTOP = 0x1C`, verified from `key_status::send_key @ 0x01794860..0x01794984`), allocated via PLT/GOT-guarded 4-arg `osal_valloc_msg_wait(0x005503E0, &msg, 0x20, 1)` (`0x01660060`, GOT `0x05BC2838`), posted via `osal_snd_msg` (`0x0165EAD0`, GOT `0x05BC1D70`), and freed on send error via `osal_free_msg(0x005503E0, msg)` (`0x01660350`, GOT `0x05BC29B0`, zero OSAL block leaks).
- **Read-Only LiveView ROI (`0%` LV DMA writes):** Acquires `scope_dmm_yield_acquire()` (`DMYL`), allocates 4 KB DMM buffer via `dlsym` (`APPFW_DLSYM = 0x0165E810`, GOT `0x05BC1C10`), executes strictly `dir == 0` `sen_dma_transfer` from AdamSequencer PRC L0 ring (`0x01211C80`, `+0x10`, 4 slots x `0x74 B`), reads Center-1/2 UYVY luma via `/dev/mem` `O_RDONLY` `pread64`, frees DMM, and releases `DMYL`.
- **UI Redraw & Teardown:** Posts `UX_PRIO_ACTION` toasts to `UXMB` + kicks `draw_state_b` (`0x01E4C4DC`, GOT `0x05B884E0 -> 0x05C1EFE0`). Level 38 invokes `ftrig_putback` (`H+0x34`) to drain the `SCHED_OTHER` worker cleanly before unhooking pointers.

---

## 2. Module 2 — `vintage_lens_c2_v1` (Opt-In `--vintage-lens`)

Gives non-CPU adapted vintage glass (`Leica M`, `Voigtlander`, `Helios 44-2`, `Canon FD`, `Nikkor`, etc.) instant one-click volatile IBIS focal-length configuration, an 8-slot SD-customizable lens bank, and a pure-integer live focus-box Tenengrad/Sobel sharpness gauge.

### Exclusive Ver. `2.01` Donor Leaf
| Field | Value |
| --- | --- |
| Donor Leaf `didx` / `LEAF_VA` | `0x01BD` / `0x05A3C0F8` (`grp = 436 < 1425`, `sid = 0x0649`) |
| Stock State | Dead (`en9 = 0 -> 1`), `nrows = 9 -> 8`, `scr = (0x00D4, 0x00D4) -> (0x02E1, 0x04B7)`, `stmv = 0001 -> 0101`, icons cleared to `0x20000001` |
| Native Rows (`8` exclusive) | `0x059918E8..0x05991EA7` (`aliases = 1807..1814`, stock `idx60 = 0..7` exact; row 8 untouched `en9 = 0`) |
| Pointer Hooks (`21` `R_AARCH64_RELATIVE`) | 5 leaf (`+0x70/+0x78/+0x80/+0x88/+0xA8`) + 16 row (`+0x58/+0x98` x 8) |
| Toast Bus / Telemetry | `UXMB` v1 `UX_SRC_VINTAGE_LENS = 43u`, lock-free HUD/EXIF telemetry `'VLNS'` @ `H.data + 0x0200` |

### Menu Rows (`Vintage Lens Bank`)
| Row | Alias | Label | Built-In Default Slot | Configured Sony Ver. `2.01` IBIS |
| --- | --- | --- | --- | --- |
| 0 | `1807` | `Off` | Restores original Auto/Manual SteadyShot & focal length | Restored stock |
| 1 | `1808` | `1: 28mm f/2` | Slot 1: `28mm f/2.0` (`Leica M 28`) | `28mm` (enum `16`) |
| 2 | `1809` | `2: 35mm f/1.4` | Slot 2: `35mm f/1.4` (`Leica M 35`) | `35mm` (enum `19`) |
| 3 | `1810` | `3: 50mm f/1.4` | Slot 3: `50mm f/1.4` (`Canon FD 50`) | `50mm` (enum `22`) |
| 4 | `1811` | `4: 58mm Helios` | Slot 4: `58mm f/2.0` (`Helios 44-2`) | `60mm` (enum `24`, nearest) |
| 5 | `1812` | `5: 85mm f/1.8` | Slot 5: `85mm f/1.8` (`Canon FD 85`) | `85mm` (enum `28`) |
| 6 | `1813` | `6: 135mm f/2.8` | Slot 6: `135mm f/2.8` (`FD 135`) | `135mm` (enum `33`) |
| 7 | `1814` | `7/8: Custom + SD` | Cycles Slot 7 (`40mm f/1.2 Voigt`, IBIS `40mm` enum `20`) <-> Slot 8 (`200mm f/4.0`, IBIS `200mm` enum `36`) and reloads `LENSES.CFG` | `40mm` (`20`) / `200mm` (`36`) or SD custom |

### Disassembly-Verified Ver. `2.01` Volatile SteadyShot Manual Focal Length ABI (`0` NVRAM!)
- **Live RAM Getters (5-insn RET-terminated):**
  - `PRM_setting_steadyshot_adjustment` (`0=Auto, 1=Manual`): `0x02868634 -> 0x07E6F5E8`
  - `PRM_setting_steady_focal_length` (`0..46` enum): `0x0286865C -> 0x07E6F608`
  - Live lens focal length & aperture (CPU detection): `0x028805A8 -> 0x07EAF728`, `0x0286432C -> 0x07E69DB8`
- **Volatile CP IPCs (`0` Backup/NVRAM calls verified across full callgraph):**
  - `PID 0x40CA` (Still SteadyShot Adjust + Manual Focal Length): mutex wrapper `0x034CDA08` -> `0x0354117C` -> `set_steadyshot_advanced_still_i @ 0x0351F4F8` -> `0x035358B8` (UIPC `0x90030001`, 12 B `{ seq=0, adjust, focal_enum }`).
  - `PID 0x40CB` (Movie SteadyShot Adjust + Manual Focal Length): mutex wrapper `0x034CD788` -> `0x03541694` -> `set_steadyshot_advanced_movie_i @ 0x0351F1E8` -> `0x035358B8` (UIPC `0x90030001`, 12 B `{ seq=0, adjust, focal_enum }`).
  - Both IPCs are blocked during active Movie REC (`rec_active != 0`), and the original `(adjust, focal_enum)` pair is saved before first mutation and restored cleanly on Row 0 (`Off`) or Level 38 Put-Back (`vlens_putback @ H+0x34`).
- **47-Entry Ver. `2.01` Focal-Length Switch Table (`0x04C7CC88`, `0x0351F5D8 + (sxtb(jtab[i]) << 2)`):**
  - All 47/47 enum-to-millimeter mappings (`8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 24, 25, 28, 30, 32, 35, 40, 45, 50, 55, 60, 70, 75, 80, 85, 90, 100, 105, 120, 135, 150, 180, 200, 210, 250, 300, 350, 400, 450, 500, 600, 800, 1000 mm`) are automatically disassembled and verified by `build_vintage_lens_v1.py`. Any custom focal length snaps to the nearest supported Ver. `2.01` enum.

### Strict 0-NAND SD `LENSES.CFG` Loader (`libInfraFsys.so`)
- `libInfraFsys.so` SHA-256: `33451a884b65f946ac8aca44b620cd3cec677d05752c52f2ff0e212a01824bfa` (5/5 exports verified: `Fsys_GetMountDrives`, `Fsys_GetDriveLetter`, `Fsys_Open`, `Fsys_Close`, `Fsys_Read`).
- Uses `APPFW_DLSYM` (`0x0165E810`) guarded by `APPFW_DLSYM_GOT` (`0x05BC1C10 >= 0x10000`).
- Queries **ONLY** `"/dev/mmca"` and `"/dev/mmcb"` and cross-checks the returned drive letter against `Fsys_GetMountDrives()`. If `libInfraFsys.so` is present and `drv == 0` (or partially resolved), the loader **fails closed** (retains built-in defaults, never touches NAND, never falls back to `/mnt/sd*`).
- POSIX fallback (`/mnt/sd/PRIVATE/CINEMALAB/LENSES.CFG`) executes strictly only when `libInfraFsys.so` is completely absent (host/QEMU).
- **File Path:** `<drv>:/PRIVATE/CINEMALAB/LENSES.CFG` (read-only, max `2,048 B`, `#` comments allowed, malformed lines ignored):
  ```text
  # slot (1..8), focal_mm (8..1000), aperture (0.9..64.0), name (<= 15 chars)
  1, 28, 2.0, Leica M 28
  2, 35, 1.4, Leica Lux 35
  4, 58, 2.0, Helios 44-2
  7, 40, 1.2, Voigt Nokton
  8, 105, 2.5, Nikkor 105
  ```

### Live Pure-Integer Sharpness Gauge
- Samples the native 1:1 center `64x64` focus box from RO LiveView UYVY (`dir == 0`, `0%` LV DMA writes) at `20 Hz`.
- Computes pure-integer Tenengrad/Sobel local contrast (`vlens_tenengrad_score`), tracks a smooth-decaying rolling focus peak (`vlens_gauge_update`), publishes `sharp_pct` (`0..100%`) / `sharp_peak` / `sharp_locked` (`>= 92%`) lock-free into `struct vlens_hud_telemetry` at `H.data + 0x0200`, provides a pure-integer Porter-Duff UNDER safe-zone bar renderer (`vlens_render_sharpness_bar` supporting `RGBA4444` and `ABGR8888`), and emits live `UXMB` toasts (`LENS · 35mm f/1.4 · IBIS 35mm` on slot selection; `PEAK 100% [##########] 58mm f/2` while focusing on LiveView).

---

## 3. Verification Summary

| Gate | `field_triggers_c2_v1` | `vintage_lens_c2_v1` |
| --- | --- | --- |
| Ver. `2.01` Binary Proofs | 13/13 RAM getters, 4 PLT GOTs, `send_key` 4-arg OSAL ABI, PID `0x4038/4039`, `draw_state_b` | 9/9 RAM getters, PID `0x40CA/40CB` (`0` NVRAM), 47/47 IBIS jump table, 5/5 `libInfraFsys.so` exports |
| ELF64 Reloc Audit (`blk.o`) | `0` `ABS64`/`RELATIVE`/`.data.rel.ro*` (169 relocs) | `0` `ABS64`/`RELATIVE`/`.data.rel.ro*` (157 relocs) |
| Capstone PIC + Section 1B | `0 ADRP/LSE/FP/NVRAM`, `0` internal ASCII ptrs, lock-free `get()`, `12,592 B` | `0 ADRP/LSE/FP/NVRAM`, `0` internal ASCII ptrs, lock-free `get()`, `13,952 B` |
| `.so` Sizes (`<= 65,520 B`, `DT_SONAME=libJit.so`, `0 DT_NEEDED`) | L36 `22,608 B` (`0 pwrite64`), L37 `24,200 B`, L38 `23,952 B` | L36 `24,512 B` (`0 pwrite64`), L37 `26,104 B`, L38 `25,856 B` |
| Host x86_64 C Tests (`-Wall -Wextra -Werror`) | **`144 passed, 0 failed`** | **`61 passed, 0 failed`** |
| WSL2 QEMU AArch64 Cortex-A53 C Tests | **`144 passed, 0 failed`** | **`61 passed, 0 failed`** |
| `c2_level_run.py --selftest` | **`36/36`** x 3 (L36/L37/L38) | **`36/36`** x 3 (L36/L37/L38) |
| Layer-1 QEMU Coexistence (Solo & Combined 6-Mod) | `all_ok=True`, `menu_walker ok`, `leaks=0/962`, `didx=0x007f` `6/6` transitions & `6/6` labels, clean L38 | `all_ok=True`, `menu_walker ok`, `leaks=0/962`, `didx=0x01bd` `8/8` transitions & `8/8` labels, clean L38 |
| Global `audit_all_collisions.py` (Both Staged) | **ALL 59/59 MODE PROFILES PASS** (`50` `expected_pb_*.h` PIC-ptr clean, `0` collisions, `0` `.rela.dyn` overlaps) | Same combined run PASS |

---

## 4. Staged Artifacts Manifest

- `.build_work/build_field_triggers_v1/helper_pp/expected_pb_field_triggers_c2_v1.h` (`89,065 B`) — `3f409cb47d4bd53e411265d369b3c841ae36c4ff257faed8c44c451429c535d8`
- `.build_work/build_field_triggers_v1/helper_c2/libJit_c2_level36_field_triggers_c2_v1.so` (`22,608 B`) — `aeb9207ac0e9324d007c24c78fe528dd841df8c26ecff0dabc7ddce54bdddb1e`
- `.build_work/build_field_triggers_v1/helper_c2/libJit_c2_level37_field_triggers_c2_v1.so` (`24,200 B`) — `c0d18f3dc15ca7b67f38ed04430d0da31db23ed9f3a3ce56c7932c56102741a7`
- `.build_work/build_field_triggers_v1/helper_c2/libJit_c2_level38_field_triggers_c2_v1.so` (`23,952 B`) — `7eca171180ed8fd2696029406288528c28b30733fb6b2c8be03a568020358bc4`
- `.build_work/build_vintage_lens_v1/helper_pp/expected_pb_vintage_lens_c2_v1.h` (`100,344 B`) — `08ebd89192e40f20ac4af2618b21afa55968d170a78b9721a887f4819253f117`
- `.build_work/build_vintage_lens_v1/helper_c2/libJit_c2_level36_vintage_lens_c2_v1.so` (`24,512 B`) — `79dea729a74f1dab8dce325357802cfa1590effe6334a03ad536006ea31053f4`
- `.build_work/build_vintage_lens_v1/helper_c2/libJit_c2_level37_vintage_lens_c2_v1.so` (`26,104 B`) — `99c6e439ddc7bcc974d79dc92fb32b8a5c0fcb035d3c6d7675d279f95b53bd31`
- `.build_work/build_vintage_lens_v1/helper_c2/libJit_c2_level38_vintage_lens_c2_v1.so` (`25,856 B`) — `f8bd36417d12fca41dd6ac708d58b97b2cc539916ef78527abe3e7e30cb535e7`
