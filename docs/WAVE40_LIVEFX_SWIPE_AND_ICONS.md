# Wave 40 — Real-Silicon Polish & Bug Fixes: Live Film FX, Movie Clean Double-Swipe, Cinema Scopes Icon, and Focus Hold / 24mm GM Snap Focus

**Target:** Sony ILCE-7CM2 (a7C II), Firmware Ver. `2.01`  
**Safety Invariants:** 100% Volatile RAM-Only (`0` NAND writes, `0` NVRAM writes, `0` paid Sony licenses, `0` ADRP, `0` ARMv8.1 LSE, `0` FP arithmetic, `100%` Read-Only DMA `dir == 0`, `<= 65,520 B` per `.so`, `DT_SONAME=libJit.so`, `0` `.pyc`).

---

## 1. `film_fx_live_c2_v1` — Open-Gate Full-Frame (`0..480`) & Zero-Lag Live Halation

### Root Causes Found on Real Ver. `2.01` Silicon
1. **16:9 Top/Bottom Cutoff & 60 px Vertical Misalignment (`film_fx_live_block.c`):**
   - Previously `out_y0 = (src_h >= 200u) ? 0u : 60u;` assumed PRC L1 always reported `valid_h == 213` in 3:2 modes. In Stills (`sm == 2`) and 3:2/4:3 Open Gate Movie (`og_menu` / `ff60p_menu`), PRC L1 frequently reports `valid_h == 180` (stretched 3:2 packed into a 320×180 buffer), clipping halation off the top 60 px and bottom 60 px and shifting halation vertically away from highlight sources.
2. **~0.5–1.0 s Trailing Lag & Frame Cache Thrashing:**
   - Primary capture had been switched to `LC PRC` (`0x0169d840`), a single-slot AE/AWB metering descriptor whose sequence words can pause between AE metering ticks (causing `dup_frame = 1u` stalls), unlike `AdamSequencer` (`0x01211c80`, 4-slot completion-synchronized ring buffer proven zero-lag in `scope_osd_block.c:1636`).
   - Rendering & blitting full `640×480` RGBA4444 (`614 KB`/buffer, `1.23 MB` double-buffered >> Cortex-A53 L2 cache) scanned all 480 rows on both worker and Sony's synchronous UI thread even when most rows had zero halation.

### Fixes Implemented
- **Lock-Free Open Gate & Stills Viewport Classifier (`ffx_compute_active_band`):**
  - Lock-free read-only peer probes matching `xpan_stills_block.c` ABI:
    - `og_menu_c2_v1` / `og_menu_pal_c2_v1` (`LEAF_VA = 0x05A43BC8`, magic `'MOGN'`/`'MOGP'`, `dw[3] = last`).
    - `ff60p_menu_c2_v1` (`LEAF_VA = 0x05AA80B0`, magic `'F60P'`, `dw[9]`/`dw[3]`).
  - Stills (`sm == 2`) OR `src_h >= 200` OR Open Gate Movie (`og_mode in {1, 2, 6}` or `ff60_mode == 2`) -> **full-frame `[0..480)`**.
  - 2.4:1 CinemaScope Movie (`og_mode in {3..5}` or `ff60_mode == 3`) -> **exact `[106..374)`**.
  - Stock 16:9 Movie -> **`[60..420)`**.
- **Zero-Lag `AdamSequencer` Primary + Anti-Stall `LC PRC` Fallback:**
  - Restores `AdamSequencer` (`0x01211c80`, 512 B RO DMA) as primary capture source with `LC PRC` (`0x0169d840`, 192 B RO DMA) as seamless fallback capped at max `2` consecutive duplicate skips (`lc_dup_streak < 2u`) so a static AE descriptor word can never freeze Live Film FX.
- **Half-Res `320×240` Optical Halation + Per-Row Non-Zero Bitmask (`row_nz[4]`) + 1-Instruction NEON 2× Upscale Blit (`live_halation_neon.c`):**
  - Halation-only presets (`Halation 250D`, `Halation 800T`) render into `320×240` (`153 KB`, `4×` fewer pixels, fits inside Cortex-A53 L2 cache) via `lh_render_halation_half_ex`, skipping all-zero horizontal blur rows (100% bit-exact in `lh_box_blur_pass`) and skipping empty output rows on both worker (`0` writes) and UI thread (`lh_blit_half_surface_under_hud`: `0` OffBitmap bus traffic on dark rows, 1-instruction NEON `vzip1q_u16`/`vzip2q_u16` pixel doubling on active rows).
  - Grain and Combined Cinema presets retain crisp 1:1 `640×480` synthesis while inheriting the zero-lag `AdamSequencer` primary cadence and Open-Gate `[0..480)` full-frame viewport.
  - Peer `hdr.e_hook` ABI and `live_halation_neon.h` are 100% unchanged; Capstone verifies `0 udiv/sdiv`, `0 ADRP`, `0 LSE`, `0 FP`, and `100%` RO DMA (`dir == 0`).

### Measured Latency Benchmarks (800T Open-Gate `0..480`, 40 iterations)
| Target | Full-Res `640×480` | Wave 40 Half-Res `320×240` + `row_nz` | Speedup |
|---|---:|---:|---:|
| **QEMU AArch64 NEON (`cortex-a53`) Worker Render** | `1,547 us/fr` | **`837 us/fr`** | **`1.85×` faster** |
| **QEMU AArch64 NEON (`cortex-a53`) Total** | `3,062 us/fr` | **`2,433 us/fr`** | **`1.26×` faster** |
| **Ubuntu GCC 13.3.0 x86_64 Total** | `1,484 us/fr` (`418` ren / `1,066` blit) | **`572 us/fr`** (`169` ren / `403` blit) | **`2.59×` faster** |
| **Host Windows Zig CC Total** | `950 us/fr` (`300` ren / `650` blit) | **`500 us/fr`** (`150` ren / `350` blit) | **`1.90×` faster** |

---

## 2. `swipe_clean_ui_c2_v1` — Movie Clean Double-Swipe Hiding ALL Native Sony Icons

### Ver. `2.01` `appFw.so` Disassembly Proofs (4 Root Causes Fixed)
1. **Missing Synchronous UI Broadcast (`PROP_FLUSH` @ `0x024CB494`, prologue `0xA9BD7BFD`):**
   - `PRM_FF0` (`0x02506FF0`) only enqueues the PRM ID onto Sony's deferred queue `0x07E4E630`.
   - `PRM_218` (`0x02506218` -> `0x02506054`) only invokes single callbacks registered in hash map `0x07E4E680`; it does **not** drain `0x07E4E630`.
   - `PROP_FLUSH` (`0x024CB494` -> `0x024CB320`) drains `0x07E4E630` and broadcasts `0x0247192C` synchronously to every subscribed LiveView presenter/widget (Audio Level Meter, Top Movie Format/Rec bar, Bottom Exposure bar, Histogram, Level) with **0 NVRAM writes** (already proven on real silicon in `menu_icons_ux_block.c:323`).
2. **Exact PRM Struct Layout (`0x028D0B40..0x028D0B58`, `0x01B29D64`, `0x0266C1D4`):**
   - `[P + 0x00]` = `cur_val`, `[P + 0x08]` = `committed_val` (read by `193` callers of `0x02879890` and `19` callers of `0x028A17A8`), `[P + 0x10]` = `u32 *shadow_ptr` (initialized at boot to `&(P + 0x08)`).
   - `[P + 0x18..0x1F]` holds `PrmMeta` mode-availability flags (never written by Sony's setters). The cave now writes ONLY `[+0x00]`, `[+0x08]`, and `*[+0x10]` (if non-NULL), never touching `[+0x18]`.
3. **All 5 Synchronized LiveView Monitor DISP PRMs Updated Together:**
   - `PRM 0x0F3B` (`0x07E81B50`, `203/193` callers): Unified LV Monitor DISP (`1 = NO_INFO`).
   - `PRM 0x3552` (`0x0802B428`, `36/21` callers) / `PRM 0x3553` (`0x0802B450`, `25/19` callers): Stills / Movie LV Monitor DISP (`1 = NO_INFO`). Mode-specific PRM is now read **first** on Hide so the true Movie/Stills DISP mode is always saved.
   - `PRM 0x0930` (`0x07E76C90`, `10/10` callers): `disp_mode_shoot_monitor`.
   - `PRM 0x0937` (`0x07E76D70`, `9/9` callers) / `PRM 0x093E` (`0x07E76E50`, `9/9` callers): Stills / Movie `disp_mode_*_shoot_monitor`.
   - `PRM 0x1A61` (`0x07EDA5C0`, `8` callers): Synced LV DISP status mapped via Sony's exact Ver. `2.01` `0x02D99664` table (`0->1, 1(NO_INFO)->3, 2->5, 3->4, 4->6, 5->7`).
4. **Opposite-Side Native Touch Icons (`PRM 0x22F4` @ `0x07EF5E28` & `PRM 0x22F5` @ `0x07EF5E48`):**
   - Stock `HIDE_ICON_RIGHT` (`0x020E1078`) skips hiding Left touch icons (`0x22F4`) unless `sw_left_cfg == 1` (`0x07E72E68`), leaving opposite-side Movie touch icons stuck visible.
   - The cave now snapshots both `0x22F4` and `0x22F5` on Stage-1 Hide, hides all visible touch icons in volatile RAM (saving bits `[9:8]` in `XPAN_SAVED_DISP_OFF`), flushes `PROP_FLUSH`, invokes `osd_transfer_sender::hideCpWidget(1)`, and unconditionally restores all saved DISP PRMs, saved touch icons, `PROP_FLUSH`, and `hideCpWidget(0)` on 2nd Swipe-Show.
- **Cave Placement & Verification:** Relocated into verified 100%-free 2,048 B dead `.rela.dyn` gap `0x01654C00..0x016553FF` (strictly below `arcade_optin` @ `0x01655400`): `1,504 B <= 2,048 B`, `329` instructions, `0 ADRP`, `0 LSE`, `0 FP/SIMD`, `0 SVC`, `0 BL`, `0 NVRAM`, `0` collisions across all 73 suite profiles, `50/50` real WSL2 QEMU AArch64 cave execution assertions PASS.

---

## 3. `menu_icons_ux_c2_v1` — Restore Fitting Cinema Scopes Icon

- **Root Cause:** Cinema Scopes (`menu_id = 0x0415`, `didx = 0x0422`, `scope_osd`) was mapped to UXC ID `0x02000F8D` (Sony's Zebra stripes — a box with 3 diagonal lines) instead of a crisp Gamma/Waveform Scope Curve graphic.
- **Fix:** Remapped `menu_id = 0x0415` (`didx = 0x0422`, `scope_osd`) in `tools/src/menu_icons_ux_core.h` and `tools/builders/build_menu_icons_ux_v1.py` to native Ver. `2.01` UXC ID **`0x020023A3`** (`70×60`, `flg=0xC0000000` verified directly in `appFw.so`, `43/43` UXC icons valid, `324 B <= 512 B` AP RX cave, `429/429` unit assertions + real QEMU AArch64 cave + Layer-1 smoke PASS).

---

## 4. `focus_hold_c2_v1` — Intuitive 24mm GM & Lens-Agnostic Ricoh Snap Focus

- **Root Cause:** Users whose lens Focus Hold button (e.g., FE 24mm f/1.4 GM) is not mapped to `Focus Hold` in Sony's Custom Key menu experienced no visible snap action when selecting `AF-Lock / Snap` from the menu.
- **Fix:**
  - Renamed Row 5 (`alias 2637`) to **`Snap Focus / Lock`** (`build_focus_hold_v1.py`).
  - First menu commit of Row 5 **immediately drives the encoded lens** to **`2.5m`** (`FH_SNAP_2_5M`) and emits an actionable UXMB toast (`"SNAP 2.5M · PRESS AGAIN TO CYCLE"`).
  - Subsequent commits cycle smoothly through **`2.5m -> 5.0m -> Hyperfocal -> 1.5m -> AF-Lock Latch -> 2.5m`**, working 100% independently of any physical lens button while still supporting instant 1-press cycling from the physical lens Focus Hold button when mapped.
  - Emits `"SNAP FOCUS · NO ENCODED LENS"` if triggered with an unencoded/manual lens.
  - **1-Line Sony Custom Key Mapping (24mm GM & All G/GM Lenses):**  
    `Setup (Yellow Suitcase) -> Operation Customize -> Custom Key/Dial Set. -> Focus Hold Button -> Focus Hold`

---

## 5. Verification Matrix & Staged SHA-256 Manifest

### Automated Verification Gates (100% PASS)
- **Ubuntu GCC `13.3.0` (`-O2 -Wall -Wextra -Werror -DHOST_TEST=1`):**
  - `test_film_fx_live_v1.c`: `219/219 PASS`
  - `test_swipe_clean_ui_v1.c`: `8/8 PASS`
  - `test_menu_icons_ux_v1.c`: `429/429 PASS`
  - `test_focus_hold_v1.c`: `102/102 PASS`
- **WSL2 QEMU AArch64 (`cortex-a53`):**
  - `test_film_fx_live_v1_a64` (real NEON vs scalar bit-exact): `219/219 PASS`
  - `test_swipe_clean_ui_v1` (real AArch64 cave execution): `50/50 PASS`
  - `test_menu_icons_ux_v1` (real AArch64 cave execution): `429/429 PASS`
  - `test_focus_hold_v1`: `102/102 PASS`
- **macOS Apple Silicon Mach-O Gate:**
  - `test_macos_macho_compile.py`: `229 src + 114 tests`, `0` unguarded ELF sections, `0` OS/svc traps, `110` Mach-O `.o` + linked `cf fa ed fe` PASS.
  - Direct `zig cc -target aarch64-macos -O2 -Wall -Wextra -Werror -DHOST_TEST=1 -c` on all 4 edited test suites: `4/4 PASS` (`magic = cffaedfe`).
- **`c2_level_run --selftest`:** `36/36 PASS` on all `12/12` staged `.so` files (`<= 65,520 B`).
- **Global Collision Audit (`audit_all_collisions.py` with all 4 staged header dirs):** `ALL 73 MODE PROFILES PASSED` (`0` collisions, `0` guard clashes, `0` `.rela.dyn` overlaps, `0` unrelocated PIC ptrs).
- **Full 67-Step Layer-1 QEMU Coexistence (`run_wave10_smoke.py --mode multi --no-layer2` overriding all 4 Wave 40 modules):** `SMOKE VERDICT: PASS`, `Reverse Put-Back: 67/67 DONE` (`appFw .text stock=True`, `CP diff=0 B`, `DMM 112/112`), `Live-Leaf Leaks: 0/962`.

### Staged `.so` SHA-256 Manifest
| File | Size | SHA-256 |
|---|---:|---|
| `libJit_c2_level36_film_fx_live_c2_v1.so` | `45,768 B` | `0cbe34789c6b3e4f40d5ed63115a054431fa35e2bebcd500e5ccd2195a28de75` |
| `libJit_c2_level37_film_fx_live_c2_v1.so` | `47,384 B` | `ff6e0c98fae5f5ed4e50599f3b2dfbda7d0ec299180fbb2426d7937a324eecdc` |
| `libJit_c2_level38_film_fx_live_c2_v1.so` | `47,256 B` | `827e4a371e6cdb6e06db051895e26d24d048bdbfdb3efeb451206c5c89c4d5c4` |
| `libJit_c2_level18_swipe_clean_ui_c2_v1.so` | `12,464 B` | `3241feae37a037dcc02aa020244d311afd830f2994b147da52ee240de7e5d68a` |
| `libJit_c2_level19_swipe_clean_ui_c2_v1.so` | `14,368 B` | `5ced9e6cd0d432a5c6224c0800ef703cd5343ef761da8c717c2f7610a480f99f` |
| `libJit_c2_level20_swipe_clean_ui_c2_v1.so` | `14,376 B` | `f30c2415c1f7ba2983ddd2c02a484accfe996242cf52fa9f9c145f3be956982b` |
| `libJit_c2_level36_menu_icons_ux_c2_v1.so` | `11,000 B` | `24d9e50f0ccc2de461fa87928afe5e6f6f165a30b4c0f6baa02a32b2636eef86` |
| `libJit_c2_level37_menu_icons_ux_c2_v1.so` | `27,496 B` | `ddfd8d49cad83917508a1481491470b5ad373a079e1ec09e3dd8d09b5fa7c909` |
| `libJit_c2_level38_menu_icons_ux_c2_v1.so` | `12,744 B` | `4fc3a44ae48b55dba9dad155677edcdf541a7e84a61c5e851d466b90ff64ec2b` |
| `libJit_c2_level36_focus_hold_c2_v1.so` | `23,080 B` | `203d159b9fd4ab9f68d953deeb4efb8d02d48dc73a7c81ba297b63c86f54923a` |
| `libJit_c2_level37_focus_hold_c2_v1.so` | `24,712 B` | `eac80a12570eee4ec4dcd0a784319097f8cf0d5d9f002a1fe568819f4ef8124e` |
| `libJit_c2_level38_focus_hold_c2_v1.so` | `24,504 B` | `b06b414f5f1ca66a7d64956e2e263df083fb390a9fb7b15a83b3a9672a7280ee` |
