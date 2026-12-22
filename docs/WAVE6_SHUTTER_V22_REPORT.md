# Wave 6 Shutter Angle Stability Report (`shutter_dial_c2_v22`)

**Target:** Sony ILCE-7CM2 (a7C II, Ver. 2.01) — `appFw.so`  
**Upgrade:** `shutter_dial_c2_v21` -> **`shutter_dial_c2_v22`**  
**User-Reported Live Bug:**
> *"another thing is shutter angle and speed like changing certain controls makes it sort of wack out but it fixes itself, I want it to not ever even wack out and always be yk 'controlled'"*

---

## 1. Executive Summary

Deep binary forensic disassembly of Ver. 2.01 `appFw.so` and `shutter_dial_c2_v21` uncovered **8 distinct, binary-proven root causes** responsible for transient shutter overshoots, self-healing bounces, AE fighting, Stills dial breakage, and out-of-range fallback blasts across control changes.

`shutter_dial_c2_v22` eliminates every single one of those transient failure modes while fitting strictly inside `shutter_dial`'s existing reserved RX caves (`0x1656000..0x165605f` + `0x1656b00..0x16572ef`, `0 B` in `0x1655000..0x1655dff`), with **`0 B` `.data`/`.bss`/`.got`/`.plt`**, **`0` `ADRP` instructions anywhere** (compiled via `-Oz -mcmodel=tiny` + 4-byte `B` hook at `0x28a9fbc`), **`0` `.rela.dyn`/`.rela.plt` overlaps**, **`0` peer collisions across all 61 active headers** (including `main_control_c2_v2`, `fx3_pack_c2_v3`, `og_menu*_c2_v1`, `scope_osd_c2_v1`, `frontier_cinema_c2_v1`, `cinema_pro_pack_c2_v1`, `dsqmenu_c2_v1`), and **14,877 / 14,877 host state-machine checks passing** (`-O2 -Wall -Wextra -Werror`).

---

## 2. Forensic Root Causes Found in `shutter_dial_c2_v21` (Ver. 2.01 `appFw.so` Proof)

| # | Severity | Live Camera Symptom ("Wack Out & Fix Itself") | Binary-Proven Root Cause in `v21` & Ver. 2.01 `appFw.so` | Exact `v22` Fix |
|---|---|---|---|---|
| **1** | **CRITICAL** | Switching Rec Frame Rate (`30p -> 60p`, `25p -> 50p`, `60p -> 24p`, `24p -> 120p`) transiently overshoots to the wrong shutter speed (e.g. `1/30 -> 1/125` or `1/250 -> 1/80`), then jumps back (`1/60` or `1/96`) | `v21` hooked `0x2d9e568` (`extern_BKID_APP_EXTERN_SYSTEM_FREQUENCY` commit) **before** `cpapp-b.bin` switched sensor FPS, clamped `min_ss`, or swapped the 24p cinema table. `cpapp` applied its own clamp/table change first and *then* executed our queued stale `SHUT_DRIVE` clicks -> overshoot -> `0x2ded56c` pulled it back. | **Removed `0x2d9e568` completely.** Replaced with post-`cpapp` hooks only: **`0x339703c`** (the single `ret` of `0x33921f4` bulk `cpapp` state commit, 0 locks held, covers FPS / File Format / ExposureMode / S&Q / Cine EI / Log / APS-C / Auto Slow Shutter / Flex Tv / Exposure Step), **`0x2ded56c`** (`INFRA_NOTIFY_CURRENT_SHUT_POSITION`), and **`0x2dbe9d4`** (normal `SHUT_DRIVE` completion after `0x259941c` commit + `0x274b3dc` `shut_busy=0`; never fires on cancel `0x2dfa984` or reset `0x274ccac` -> 0 infinite retry loop). |
| **2** | **CRITICAL** | Toggling `Shutter Mode (Speed <-> Angle)` via Main 1 / Main 2 / Fn / Big6 / Touch overshoots by `2 * delta`, then snaps back | `0x1b1ab70` (Touch/Fn/Big6/Main1 Shutter Mode handler) dispatches **both** `0x1b6ec2c` (`MID 0x1a8 +0x80` = `0x1bfe194` -> `ui_set_mode_hook`) **and** `0x1b6ed24` (`MID 0x1a8 +0x88` = `0x1c2562c -> 0x1c25654` -> `menu_set_mode_hook`) back-to-back. Call #1 drove `delta` (`shut_busy=1`, `shutter_speed` still stale) and set `mode=1`; Call #2 entered `switch_shutter_mode` with `old==1, new==1`, ignored `shut_busy==1`, and accumulated `delta` a second time into `*0x285f130` (`0x274b068`)! | Made `switch_shutter_mode` strictly **idempotent** (`if (old_mode == new_mode) return;`), removed spurious exit kick on `Angle -> Speed`, and guarded `sync_shutter` against `shut_busy != 0`. |
| **3** | **CRITICAL** | Rapid dial turns, Touch/Big6 angle picks, or menu picks while a previous `SHUT_DRIVE` is in flight overshoot and bounce back | `appfw_shut_drive` (`0x274afa8` @ `0x274b068`) **accumulates** clicks onto `*0x285f130` whenever `shut_busy` (`0x28a4e44`) == `1`, while `*appfw_shutter_speed()` (`0x28636ac`) still holds the pre-drive speed. `v21`'s `sync_shutter(-1, ..., strict=0)` ignored `shut_busy == 1` and added full absolute click deltas onto `*0x285f130`. | `sync_shutter` **never** issues a drive while `shut_busy != 0` (checked before and inside `0x2e06cc0` lock). Mid-flight angle/FPS edits update `*shutter_angle` + UI immediately and converge in 1 exact hop when `0x2dbe9d4` fires with updated `shutter_speed` and `shut_busy == 0`. |
| **4** | **HIGH** | In Flexible Exposure (`27/28/29`) with Auto Shutter (`Tv = AUTO`), shutter continuously fights AE; inverted `var_shutter` polarity greyed out Shutter Angle on stock cameras | `v21`'s `is_manual_shutter_mode()` unconditionally included `27/28/29` (`0x3b18c000u`) without checking `*0x2869084` (`MID 0x1ba`, `0 = Auto Tv`, `1 = Manual Tv`, verified at `0x1b089a8`) or `*0x286ecb0` (`Var. Shutter`, prop `0x08ea`, `.data 0x5eee57c = 1`, `0x2d4bba4`, `0x2da798c`: **inverted polarity — `1 = Var. Shutter OFF`, `0 = Var. Shutter ON`**). | Split bitmask into always-manual `{14,15,19,20,24,25}` (`0x0318c000u`) and Flexible `{27,28,29}` (`0x38000000u`) requiring `*0x2869084 == 1u`, plus `*0x286ecb0 != 0u` (`Var. Shutter OFF`) and `*0x285f040 == 3u` (Movie), with permanent anti-lockout `allow_exit=1` escape in `clr_mode_hook`/`toggle_shutter_mode` when `*mode_shutter == 1u` so the user can never be locked out of switching back to Speed. |
| **5** | **HIGH** | Stills mode physical shutter dial broken when `mode_shutter == 1`; turning dial / Big6 in Movie P/A/Auto/Flex-Auto corrupts `shutter_angle` and kicks shutter | `0x1b08738` (`0x1b08768`) read raw `*mode_shutter` (`0x2868e04`) without checking `system_mode == 3`, routing Stills S/M dial to `angle_step_hook`. Meanwhile `v21` hardcoded `0x28a9fbc` (`angle_inhibit`) and `0x1befe48` to constant `0` and NOPped `0x1b087fc`, bypassing all native inhibit gates in `0x1b08738`, `0x1b1abc8`, `0x1b1f3d8`, `0x22e6c60..0x22e7f04`, and OSD snapshotters. | Hooked `0x1b08768` (`bl dial_mode_shutter_hook`: returns `&ZERO_U32` in Stills or Var. Shutter ON -> 100% native Stills Shutter Speed dial!). Replaced `0x28a9fbc` with dynamic 1-insn `b angle_inhibit_hook` (`0` iff `is_angle_controllable()`, else `1`), **restored stock `0x1b087fc`, `0x1befe48`, `0x1b087e8`, `0x1b087ec`**, and gated `clr_mode_hook`/`clr_ang_hook`. |
| **6** | **HIGH** | S&Q Mode (`SQ_S=19`, `SQ_M=20`, `SQ_FLEX=28`) targets wrong shutter speeds / bounces | `v21` read Movie Rec FPS (`0x28660dc`, e.g. 24p) instead of S&Q Shooting Frame Rate (`*0x286680c`, `MID 0x056`: `0..15 -> 240, 200, 120, 100, 60, 50, 30, 25, 15, 12, 8, 6, 4, 3, 2, 1` fps). | When `em in {19, 20, 28}`, `get_fps_num()` reads `*0x286680c` (`SQ_FPS[16]`). Full rational exposure-time math supports `1..240 fps` including `0.4"`, `0.5"`, `1.0"` slow speeds. |
| **7** | **HIGH** | Wild `+12..+26` click blasts during zeroed transitions (`0x268e8e0`), `[min, max]` clamps, slow speeds, or `Exposure Step = 0.5 EV` (`*0x2869174 == 0`) | When `appfw_calc_shut_delta` returned `0` (zeroed `0/0` speed during transition, `tgt` outside live `[min, max]`, `0.5 EV` omitting `1/25, 1/50, 1/100...`, or slow speed `ss[0] != 1`), `v21`'s `strict == 0` fell back to `nearest_ss_idx(0) = 0` (`1/4s`) and 1/3-EV `ss_rank` click counts -> massive overshoot. | Eliminated hardcoded `SS[37]` & blind fallback completely. `sync_shutter` atomically snapshots `ss[0..8]`, `exp_step`, `no_bulb`, `fps` under recursive mutex `0x2e06cc0/0x2e068cc`, rejects zeroed/single-point/BULB states, and calls Sony's own pure live-table builder **`0x2d4c500`** (`appfw_build_shut_table`, `x8` sret, 0 locks) -> exact geometric nearest index in live `[min, max]`, `0.3 EV` & `0.5 EV`, `24p` cine & std, skipping BULB! |
| **8** | **MEDIUM** | Selecting a Shutter Angle in Menu while in `Shutter Speed` mode (`mode_shutter == 0`) moved Shutter Speed behind the user's back | `v21`'s `menu_set_angle_hook` forced `sync_shutter(...)` whenever `*appfw_mode_shutter() != 1u`. | `menu_set_angle_hook` delegates cleanly to `appfw_set_angle_tx` -> `0x2684520 -> angle_step_hook(ctx, 0)`, which drives **only** when `mode_shutter == 1 && is_angle_controllable() && shut_busy == 0`. |

---

## 3. Cave Footprint, Hooks & ABI Verification

### Exclusive RX Caves (0 B in `0x1655000..0x1655dff`)
- **C2 Stub:** `0x1656000..0x1656060` (`96 B`, unchanged reservation, `bl toggle_shutter_mode @ 0x1656b00`)
- **Main Cave (`shutter_dial_v22.bin` + `shut_pos_tramp`):** `0x1656b00..0x16572f0` (`2,032 B / 2,048 B`, **`16 B` spare** before `main_control_c2_v2` at `0x1657300`)
  - `.text` (+ merged `.rodata`, `-Oz`): `2,006 B`, padded to `0x16572e0`
  - `shut_pos_tramp`: `0x16572e0..0x16572f0` (`bl auto_resync_hook; b 0x2db5d40`)
  - `.data`: **`0 B`** | `.bss`: **`0 B`** | `.got`: **`0 B`** | `.plt`: **`0 B`**
  - `ADRP` instructions (all compiled functions + `c2_stub` + `shut_pos_tramp` + all 14 hooks): **`0`**
  - `x8` sret ABI to `0x2d4c500` Capstone-verified at `0x1656fd4..0x1656ff0` (`add x8, sp, #0x20; add x0, sp, #0x41c; mov w1, w20; mov w2, w22; mov w3, w23; bl #0x2d4c500; ldr x20, [sp, #0x28]`)

### Hook Map (14 `mp_lm` Code Sites + 3 `mp_ld` Menu Flags — 100% Stock-Matched)
- `0x1e79d64`: `sub sp, sp, #0x480` -> `b #0x1656000` (`c2_stub`)
- `0x268448c`: `stp x29, x30, [sp, #-0x60]!` -> `b #0x1656b44` (`angle_step_hook`)
- `0x1c25654`: `bl #0x256e10c` -> `bl #0x1656be8` (`menu_set_mode_hook`)
- `0x1c25694`: `bl #0x26845ec` -> `bl #0x1656bec` (`menu_set_angle_hook`)
- `0x1bfe194`: `stp x29, x30, [sp, #-0x70]!` -> `b #0x1656c4c` (`ui_set_mode_hook`)
- `0x2ded56c`: `b #0x2db5d40` -> `b #0x16572d0` (`shut_pos_tramp` -> `auto_resync_hook` -> `0x2db5d40`)
- `0x339703c`: `ret` -> `b #0x1656c24` (`auto_resync_hook` — post-`cpapp` bulk commit `0x33921f4`, 0 locks)
- `0x2dbe9d4`: `bl #0x251dd5c` (no-op `ret`) -> `bl #0x1656c24` (`auto_resync_hook` — post-normal `SHUT_DRIVE` completion, 0 locks)
- `0x1b08768`: `bl #0x2868e04` -> `bl #0x1656c9c` (`dial_mode_shutter_hook` — Stills/Var.Shutter Speed isolation)
- `0x28a9fbc`: `adrp x0, #0x7e50000` -> `b #0x1656c80` (`angle_inhibit_hook` — 4 B, 0 ADRP, dynamic inhibit)
- `0x2868e28`: `ret` -> `b #0x1656cbc` (`clr_mode_hook` — Movie + Var.Shutter OFF gated)
- `0x2868e78`: `ret` -> `b #0x1656ce0` (`clr_ang_hook` — `is_angle_controllable()` gated)
- `0x268454c`: `cbnz w0, #0x268455c` -> `nop` (internal `0x2684520` angle commit during `Speed -> Angle` snap)
- `0x2684558`: `cbz w0, #0x2684578` -> `b #0x2684578` (same)
- **Restored to stock (removed from `v21`):** `0x2d9e568`, `0x1befe48`, `0x1b087e8`, `0x1b087ec`, `0x1b087fc` (5 fewer patch sites!).
- `mp_ld` menu visibility flags (unchanged, verified 0 overlap with `main_control_c2_v2`): `0x59f2e06`, `0x5997a92`, `0x5997b4a` (`0x0000 -> 0x0001`).

---

## 4. Exhaustive Verification Results

1. **Host State-Machine Suite (`test_shutter_dial_v22.c`):**
   - Uses real Ver. 2.01 91-entry `0x4b84510` table (`sony_4b84510_table.inc`) + exact `0x2d4c500` builder + async `cpapp` `0x285f130` accumulator + `0x1b1ab70` double-dispatch + `0x1b08738` dial + 5,000-step multi-control chaos fuzzer + Suite 14 inverted `var_shutter` (`1=Off/0=On`) & anti-lockout Angle->Speed escape tests across 14 suites.
   - `ziglang cc -Wall -Wextra -Werror -O2`: **14,877 / 14,877 PASS** (0 double-counts, 0 overshoots, 0 bounces, 0 lock leaks).
   - **REC-path & lock/clobber audit (`0x2dbe9d4`, `0x2ded56c`, `0x339703c`, `0x274b1f8`, `0x2e06cc0`):** Proven 0 locks held at all 3 hook points, async non-blocking cmd `0x5f` enqueue, recursive TID mutex, and 0 IPA-RA caller-saved hazards across all 236 callers.
2. **Firmware Stock Match & Relocation Audit (`appFw.so` Ver. 2.01):**
   - **100%** stock byte match across all `149` `mp_lm` + `6` `mp_ld` entries (`MP_MAX = 160`).
   - **`0`** overlaps across all **`974,404`** `.rela.dyn` + `.rela.plt` relocation entries.
   - **`24 / 24`** unique external branch targets in the cave verified against exact Ver. 2.01 `appFw.so` symbols (`unknown = 0`).
3. **Full Cross-Suite Peer Collision Audit (Write-vs-Write, Write-vs-Guard, Guard-vs-Write):**
   - **`0`** collisions across all **61 active peer headers** in `helper/` and `helper_pp/` (including `main_control_c2_v2`, `fx3_pack_c2_v3`, `og_menu_c2_v1`, `og_menu_pal_c2_v1`, `scope_osd_c2_v1`, `frontier_cinema_c2_v1`, `cinema_pro_pack_c2_v1`, `dsqmenu_c2_v1`, `cineei_ui_c2_v4`, `big6_home_c2_v2`, `big6_pro_c2_v1`, `sleeper_pack_c2_v1`, `precap_ui_c2_v1`, `battery_ui_c2_v1`, `hevc25_c2_v1`).

---

## 5. Dual-Deployed Artifacts (Byte-Identical in `a7cii-open-gate-test` & `a7cii-open-gate-kit-v1`)

| Artifact | Size | Limit | SHA-256 (Verified Identical in Both Trees) |
|---|---|---|---|
| `expected_mp_shutter_dial_c2_v22.h` (`helper/`) | `36,621 B` | — | `4f42db8bb39dc9faadedcce170b26c5958419bcb7185be57ef65f8085ce2d13b` |
| `libJit_c2_level19_shutter_dial_c2_v22.so` (`helper_c2/`) | `29,192 B` | `65,520 B` | `c75a6a53fef0be70f95deb876d4f074f5bfa31661adeeba1b8fbb6e1ba67f920` |
| `libJit_c2_level20_shutter_dial_c2_v22.so` (`helper_c2/`) | `29,152 B` | `65,520 B` | `b5b174b94fedafbc84f96007371f4b64ca7ac3acf4cd90ebd3f929bfd1d0d015` |

Source files (in `tools/`): `tools/src/shutter_dial_v22.c`, `tools/src/shutter_dial_v22.ld`, `tools/tests/sony_4b84510_table.inc`, `tools/tests/test_shutter_dial_v22.c`, `tools/builders/build_shutter_dial_v22.py`.
Integrated in `tools/apply_a7cii_suite.py` (replacing `shutter_dial_c2_v21`).
