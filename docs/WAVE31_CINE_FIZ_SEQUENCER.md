# Wave 31 Track 6 — In-Camera 4-Point Programmable Cinema FIZ Focus Cue Sequencer (`cine_fiz_cue_c2_v1`)

**Target:** Sony ILCE-7CM2 (a7C II, Firmware Ver. `2.01`, ARMv8.0-A Cortex-A53)  
**Module:** `cine_fiz_cue_c2_v1` (Standalone Levels `36 / 37 / 38`, Cinema Lab `Tab 0 G02` Slot `#18` of `18`)  
**Peer ABI:** Zero-Cave 6-arg OffBitmap Peer Hook (`LEAF_VA + 0xA8`, magic `'FIZC'` `0x435A4946u`, version `1`, `e_avail = 0x40`, `e_worker = 0x84`, `e_hook = 0x1EC4`)  
**Toast Bus:** Lock-free `UXMB` v1 (`UX_SRC_FIZ = 29u`)

---

## 1. Capabilities & 8 Programmable Cinema FIZ Rows

All overlays composite strictly **Porter-Duff UNDER** Sony's native HUD (`dst_hud OVER src_fiz`) inside `x = 80..559, y = 374..421` (`480×48 px`) with **`0 px` collision** on Sony's top bar (`y < 48`) and bottom status bar (`y >= 432`).

| Row | Alias | Menu Label | Behavior & Safety Guarantees |
|---:|---:|---|---|
| `0` | `2950` | `Off / Clear Cues` | **Pure-Stock `0 px` Rule:** immediately cancels any active sequence with `PID 0x4069(0)` + `PID 0x4175(cmd=6)` emergency stop, clears cue slots `A..D`, returns `0` from `fiz_render_offbitmap()` with `0` pixel writes, unmaps lazy scratch (`mmap_live == 0`). |
| `1` | `2951` | `Mark Cue A` | Records live lens encoder position (`PID 0x414D`) + physical focus distance (`0x07E829D8` in `cm`/`m`/`INF`) into Slot A; emits `UXMB` v1 toast `"FIZ CUE A · 1.2M"`. |
| `2` | `2952` | `Mark Cue B` | Records Slot B; emits `UXMB` v1 toast `"FIZ CUE B · 2.4M"`. |
| `3` | `2953` | `Mark Cue C` | Records Slot C; emits `UXMB` v1 toast `"FIZ CUE C · 4.1M"`. |
| `4` | `2954` | `Mark Cue D` | Records Slot D; emits `UXMB` v1 toast `"FIZ CUE D · INF"`. |
| `5` | `2955` | `Run A-D (Smooth)` | **Menu-Safe 2/3/4-Cue Sequencer (`1.8 s`/leg + `0.5 s` waypoint dwell):** Waits cleanly for Shooting screen via lock-free Ver. `2.01` `ScreenManager` (`0x075B1BB0`), then smoothly pulls across all marked cues (`A->B`, optional `->C`, optional `->D`) using pure-integer Q16 Cubic Hermite S-Curve easing (`3t² - 2t³`, `0` FP-arith). Auto-cancels immediately on mid-pull Menu open, manual focus ring override, or lens swap! |
| `6` | `2956` | `Run A-D (Slow 4s)` | **Cinema Drift Mode (`4.0 s`/leg + `0.5 s` dwell):** Dramatic ultra-smooth slow dolly / commercial tabletop focus glides across all marked cues. |
| `7` | `2957` | `Reverse D-A` | **Instant Second Take (`1.8 s`/leg + `0.5 s` dwell):** Smoothly reverses through the exact active marked cue list (`D->C->B->A`, `C->B->A`, or `B->A`). |

---

## 2. Exclusive Dead-Owner Donor Allocation Proof (Ver. `2.01` `appFw.so`)

Verified directly against real Ver. `2.01` `appFw.so` (`SHA-256: 2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b`), strictly disjoint from ALL existing modules AND Wave 31 `pro_audio_lab` (`0x05AAEA10`) & `cinema_vitals` (`0x05AAE590`):

- **Donor Leaf (`0x03B5 @ 0x05AA76F0`):**
  - `LEAF_VA = 0x05AA76F0`, `LEAF_DIDX = 0x03B5` (`>= 0x200`), `LEAF_GRP = 936` (`< 1425`, `ec_map[936] == 0x03B5`), `LEAF_SID = 0x379E`.
  - Stock state: `en9 (+0x3E) == 0`, `fn90 (+0x90) == 0`, `fna0 (+0xA0) == 0`, `help (+0x04) == 0xFFFFFFFF`, `scr20 (+0x20) == 0x000000B1`, `scr24 (+0x24) == 0x000004B7`, `stmv (+0x28) == (1, 1)`, `nrows (+0x54) == 11`, `rows_ptr (+0x58) == 0x05A625A0`.
  - Only **2** `R_AARCH64_RELATIVE` references across all of `appFw.so`: master leaf table (`0x051C4EF0`) and sole parent container `cid=0x03B3 @ 0x05ABA380` (`vis4c == 0` AND `vis4e == 0`, 100% dead). Zero direct references in stock Menu Tabs `0..7`.
- **8 Native Contiguous Dead Iconless Rows (`0x05A625A0..0x05A62AA8`, stride `0xB8`, aliases `2950..2957`):**
  - All 8 rows belong **natively** to `grp = 936` (`ec = 0x03B5`), have sole owner `(0x03B5, 0x05AA76F0, en9=0)`, `en9 == 0`, `stmv == (1, 1)`, `ic0c == 0xFFFFFFFF`, `ic48 == 0xFFFFFFFFFFFFFFFF`, `row+0x64 == 0x379E`.
  - Result: **`0` RB-tree rebinds**, **`0` `clab_rel_ptrs`**, **`0` live-leaf row leaks**, and **`0` collisions** across all **`131`** scanned `appFw.so` peer headers (including Wave 31 `pro_audio_lab_c2_v1` & `cinema_vitals_c2_v1`)!
  - Leaf activation writes `scr20` (`0xB1 -> 0x2E1`), `nrows` (`11 -> 8`), and flips `en9` (`0 -> 1`) **strictly last** (and restores in exact reverse on Level 38 after draining worker, stopping focus motor, and unmapping scratch).

---

## 3. Verified Ver. `2.01` Hardware IPCs & Getters (`0` Invented Offsets)

Every address and prologue is reused verbatim from `focus_rack_block.c` and `astro_macro_block.c`, verified against real Ver. `2.01` `appFw.so` at build time and re-checked dynamically via `prologue_ok()` before every invocation:

| Hardware Function / Getter | Ver. `2.01` VA | Prologue Guard | Purpose |
|---|---|---|---|
| `GET_LENS_FOCUS_POS` (`PID 0x414D`) | `0x034CF548` | `6I` | Live `ul_InternalFocusPos` & `us_LensID` closed-loop feedback |
| `SET_PRESET_FOCUS_ZOOM` (`PID 0x4175`) | `0x034CF5C8` | `6I` | `cmd=6` Instant Stop ONLY (NEVER `3, 4, 5`!) |
| `SET_MF_STEP` (`PID 0x4020`) | `0x034CF348` | `6I` | Bounded proportional S-curve stepping (`1..64` steps, `0=Far`, `1=Near`) |
| Direct Cetus TX (`PID 0x4069` & `0x40DD`) | `0x035358B8` | `6I` | `0x4069` stop/cruise (`0=Stop, 1=Near, 2=Far`) & `0x40DD` fine micro-step |
| Focus Distance Getter (`mm`) | `0x0287A8B8` -> `0x07E829D8` | `5I` (`RET`) | Physical focus distance (`cm`/`m`/`INF`) for toast & HUD |
| Focus Mode Getter | `0x02869764` -> `0x07E706C0` | `5I` (`RET`) | Pre-flight MF (`6`) / DMF (`4`) check (0 ms AF-C/AF-S rejection) |
| System Mode Getter | `0x0285F040` -> `0x07E5D428` | `5I` (`RET`) | Stills (`2`) / Movie (`3`) shooting mode guard |
| `ScreenManager` Z-Order (Menu-Safe) | `0x075B1BB0` (`0x01E4BA34`/`0x01E4BD4C`) | `8I` + `8I` | Lock-free Menu deferral & immediate mid-pull Menu-open cancel |
| Redraw Trigger (`DRAW_STATE_B`) | `0x01E4C4DC` -> `0x05C1EFE0` | `7I` + GOT | Wake UI thread cleanly on HUD/dot updates |

---

## 4. Staged Binaries, SHA-256 Pins & Verification Evidence

| Artifact | Size | SHA-256 | Gates Verified |
|---|---:|---|---|
| `pb_block` (`expected_pb_cine_fiz_cue_c2_v1.h`) | `18,608 B` | `471a6d34e26bf8805e78f25dc29333697a82fa6e51e0fd29b9a9536f61df9932` | `4,236` insns, `0` ADRP, `0` LSE, `0` FP-arith, `0` FP/SIMD regs, `0` NVRAM, lock-free `fiz_get()`, `e_hook=0x1ec4`, `16,724 B < 64 KB` lazy scratch |
| `libJit_c2_level36_cine_fiz_cue_c2_v1.so` | `29,176 B` | `f506c5ab80cb34b681083d07693dcfc35592ec769dc22ea5e97d232ce028aaf8` | `<= 65,520 B`, `DT_SONAME=libJit.so`, `0` `DT_NEEDED`, `0` undef, `0` FP/SIMD regs, **`0` `pwrite64`**, `36/36` selftest |
| `libJit_c2_level37_cine_fiz_cue_c2_v1.so` | `30,808 B` | `7cb728181caf85e5138b78014a8c3350df70d3ec4966cb5f20d4c5ac181b82ec` | `<= 65,520 B`, `DT_SONAME=libJit.so`, `0` `DT_NEEDED`, `0` undef, `0` FP/SIMD regs, `0` LSE, `36/36` selftest |
| `libJit_c2_level38_cine_fiz_cue_c2_v1.so` | `30,784 B` | `1360d5516c5fb02aaf9dc13f5d518df5c96254f75f8de7f6cf0f5e3b88194d65` | `<= 65,520 B`, `DT_SONAME=libJit.so`, `0` `DT_NEEDED`, `0` undef, `0` FP/SIMD regs, clean worker/motor/mmap drain, `36/36` selftest |

### Full Verification Summary
- **Hard Safety Boundaries:** `0 B` AP RX cave, `0 B` CP RX cave, `0` `libObj` vtable hooks, `0` NVRAM writes, `0` NAND writes, `0` paid Sony commercial license touches, `0` live-leaf row leaks, `0` personal/clean-room leaks.
- **Host x86_64 C Unit Tests (`test_cine_fiz_cue_v1.c`, `-O2 -Wall -Wextra -Werror`):** **`163/163` PASS** (exhaustive `65,537`-point Cubic Hermite `3t² - 2t³` monotonicity/zero-overshoot/exact-symmetry proof, midpoint velocity peak, `cm`/`m`/`INF` formatting & `UXMB` toasts, 2/3/4-cue forward Smooth/Slow 4s & reverse sequencing with `0.5 s` dwell, Menu-safe deferral, mid-pull Menu cancel, manual ring override abort, lens swap & AF-C guards, `0 px` OFF rule, Porter-Duff UNDER protection, `mmap_live == 0`).
- **WSL2 QEMU `aarch64` Cortex-A53 C Unit Tests:** **`163/163` PASS** (`173/173` PASS in `--dump-artifacts` judge run).
- **Independent Outside Python Verifier (`verify_cine_fiz_cue.py` -> `cine_fiz_cue_verify_report.json`):** `all_ok = True` on real QEMU ARM64 outputs:
  - Cubic Hermite `3t² - 2t³` exact at `t=0 -> 0`, `t=0.5 -> 32768/65536 (0.5)`, `t=1 -> 65536/65536 (1.0)`; max abs error vs IEEE-754 double `7.50e-06`; exact 101/101 symmetry; symmetric normalized `ds/dt` velocity bell peaking cleanly at midpoint `[49, 50]`; closed-loop 4-cue forward (`320` ticks, `50` dwell ticks) & reverse (`320` ticks, `50` dwell ticks) zero overshoot; `scratch = 16,724 B < 64 KB`; `mmap_live = 0`.
  - Real `640×480` ARM64 OSD PNGs: `renders/fiz_cue_midpull.png` (`dot x=192.0` on `A->B`, `cyan=1,862 px`, `white=415 px`) & `renders/fiz_cue_reverse.png` (`dot x=316.0` on `C->B`, `teal=2,137 px`, `white=294 px`) — **`0 px` overlap on `y < 48` & `y >= 432`**!
- **Cross-Module Collision & Static Anti-Leak Audit:** **`0` overlaps** across `131` peer `appFw.so` headers (explicitly including Wave 31 `pro_audio_lab_c2_v1` & `cinema_vitals_c2_v1`); `audit_all_collisions` static stock & live-leaf anti-leak checks: **`0` mismatches, `0` leaks**.
- **CT6 Wire Contract (`c2_level_run --selftest`):** **`3× 36/36` PASS** (`L36`, `L37`, `L38`).
- **WSL2 Layer-1 QEMU Coexistence Smoke (`cine_fiz_cue_c2_v1_layer1_report.json`):** `10` modules loaded simultaneously (`cinema_lab`, `xpan_cp`, `scope_osd`, `xpan_stills`, `digital_slate`, `ghost_overlay`, `pro_audio_lab_c2_v1`, `cinema_vitals_c2_v1`, `cine_fiz_cue_c2_v1`, `cinema_lab_label`):
  - `all_ok = True` (apply + idempotent reapply + L36 check + 10/10 reverse put-back all PASS)
  - **`pb_callbacks = 8/8 PASS`** (`0x03b5 @ 0x05AA76F0`: `8/8` transitions, `8/8` runtime row labels, `leaf_title_runtime = True`, alongside `pro_audio_lab` `6/6` & `cinema_vitals` `6/6`!)
  - `menu_walker.ok = True` (`1,425` leaves, `5,862` rows, `0` errors)
  - `menu_list_bounds.ok = True` (`max_tab0 = 15 <= 20`, `0` errors)
  - `live_leaf_row_leaks.ok = True` (`0` leaks)
  - `putback_clean`: `10/10` steps, `appfw_text_restored = True`, `cp_diff_bytes = 0 B`.

---

## 5. Exact Wiring Contract for `w31-integrator`

1. **Cinema Lab Menu Container (`tools/builders/build_cinema_lab_v1.py`, `Tab 0 G02` Slot `#18` of `18`):**
   ```python
   ("Cine FIZ Cues", 0x03B5, 0x05AA76F0),  # Tab 0 G02 Slot #18 of 18 (Wave 31 Track 6)
   ```
2. **UXMB v1 Toast Source ID (`tools/src/ux_toast_bus.h`):**
   ```c
   #define UX_SRC_FIZ 29u
   ```
3. **Zero-Cave Peer Compositor Registration (`tools/src/wave24_frontier_peer.h` & `tools/src/xpan_stills_block.c`):**
   ```c
   #define PEER_FIZ_LEAF_VA    0x05AA76F0ULL
   #define PEER_FIZ_MAGIC      0x435A4946u /* 'FIZC' */
   #define PEER_FIZ_VERSION    1u
   /* Discovery: probe_peer_offbmp_hook(PEER_FIZ_LEAF_VA, PEER_FIZ_MAGIC, PEER_FIZ_VERSION)
    *   - Reads *(u64*)(appfw_base + 0x05AA76F0ULL + 0xA8ULL) -> blk + 0x40 (e_avail)
    *   - Validates blk->magic == 0x435A4946u, blk->version == 1u, blk->base == appfw_base, blk->e_avail == 0x40u
    *   - Invokes ((peer_offbmp_fn_t)(blk + blk->e_hook))(dst_virt, bmp_w, bmp_h, rowpx, fmt, sm)
    *   - Note: fiz_render_offbitmap() returns 0 immediately in Row 0 (Off / Clear Cues) with 0 pixel writes. */
   ```
4. **CT6 Runner & CLI (`c2_level_run.py`, `cinema_lab_run.py`, `hub_model.py`, `bridge_server.py`):**
   - Design name: `"cine_fiz_cue_c2_v1"` (Levels `36`, `37`, `38`; exact SHA-256 pins in Section 4 above).
   - CLI opt-out flag: `--no-cine-fiz` (default-ON in Cinema Lab, matching `bridge_server.py` v31.0 preset sync).
   - Apply order: anywhere after `cinema_lab_c2_v1` (`L19`) and before `cinema_lab_label_c2_v1` (`L37`); Put-back order: reverse (`L38` before `cinema_lab_c2_v1` `L20`).
