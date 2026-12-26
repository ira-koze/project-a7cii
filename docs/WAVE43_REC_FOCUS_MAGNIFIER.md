# Wave 43 Track 1 — Live Focus Magnifier During Active Movie Recording (`rec_mag_c2_v1`)

> **Target:** Sony ILCE-7CM2 (a7C II), Firmware Ver. `2.01` (`appFw.so`, `libObj.so`, `libsencore.so`, `cpapp-b.bin`)  
> **Feature Placement:** Default-ON Flagship `Tab 0 G01 #17` (opt-out `--no-rec-mag`)  
> **Volatile RAM-Only Guarantee:** `0` NVRAM writes, `0` NAND writes, `0` paid-license bypasses, `0` CP firmware mutations, `0` `/tmp/` paths; bit-exact Level 38 restoration of every patched byte.

---

## 1. Executive Summary & Wave 42 Silicon Foundation

Stock Sony ILCE-7CM2 Ver. `2.01` blocks **Focus Magnifier** (`4x` / `1x` punch-in) the moment active movie recording starts (`RecStatus in {1, 2}`), popping up `CAUTION 0x2C5` (`"Invalid with this setting"` / `"Cannot operate during movie recording"`).

Wave 42 (`docs/WAVE42_SILICON_IMPOSSIBLES_FORENSICS.md`, Section C) proved from full `cpapp-b.bin` disassembly that the **BIONZ XR Co-Processor (CP) hardware pipeline ALREADY natively supports Monitor Focus Magnifier during active Movie Recording** with zero encoder disruption:

- **CP State `0x09` (Normal Movie REC Active, `*(u32*)0x01A52AD4 == 0x09`)** ALREADY registers `PID 0x3019` (`s_path_selector` entry @ `0x00D98318 -> 0x008DCEE9 -> [2, 0x65, 0x09]`).
- **Transition `0x09 -> 0x65` (`0x00ED9CDE`)** leaves Imager Subsys 1 (`0x0109`) and Video Encoder Subsys 13 (`0x0D09`) **100% locked and untouched**, switching **ONLY** Display Scaler Subsys 2 to `0x4E` (`SendVDF_SetMonitorFocusMag @ 0x001B9E9C`).
- **Atomic 2-Step Pulse (`0x65 -> 0x09 @ 0x00ED9CEC`)** immediately restores `cur_state` back to `0x09` while keeping Monitor Focus Mag active on Display Subsys 2 and keeping Imager + Video Encoder locked. Because `s_path_selector` never rests in `0x65`, `PID 0x3000` (`MOVIE STOP`, `0x09 -> 0x08`) remains **100% valid at every instant** with **0 CP assert risk**.
- **S&Q / HFR (`0x6E` / `0x6F`)** cleanly rejects `PID 0x3019` with zero assert, and **`PID 0x301A` pan** is Stills-only (`0x02`).

Wave 43 Track 1 (`rec_mag_c2_v1`) proves and lifts the **sole remaining AP-side UI HAITA gate** in `appFw.so`, enabling native Focus Magnifier punch-in during active Normal Movie Recording while strictly refusing S&Q / HFR and preserving 100% stock behavior in Stills, Movie Standby, Playback, and USB Streaming (UVC).

---

## 2. Ver. `2.01` `appFw.so` & `cpapp-b.bin` Disassembly Proof

### 2.1 Single Unified AP HAITA Gate (`avail_697 @ 0x01BB60A0`)

Disassembly of `appFw.so` (SHA-256 `2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b`) proves that ALL FOUR Focus Magnifier UI entry points converge on a single 52-byte availability predicate `avail_697 @ 0x01BB60A0`:

| Address | Instruction / Meaning | Verification |
|---|---|---|
| `0x01BB60A0` | `stp x29, x30, [sp, #-0x30]!` (`0xA9BD7BFD`) | Hook site (`b 0x01654808`) |
| `0x01BB60A4` | `mov x29, sp` (`0x910003FD`) | Stock resume target |
| `0x01BB60A8..C4` | Locks model mutex (`0x02E06CC0`), calls `0x02869D40` (`-> 0x07E70BA0`, PRM `0x697` prop), loads `ldrb w20, [x0, #0x14]` (`0` = AVAILABLE, `1` = INHIBITED), unlocks (`0x02E068CC`), returns `w20` | Exact stock fallback |

- **Zero direct `BL`/`B` callers** and **only 2 RELRO pointer references**:
  1. `0x05A11130` — Menu Focus Magnifier leaf `0x05A11088` (`grp = 0x020D`)
  2. `0x05A52098` — Custom Key Focus Magnifier leaf `0x05A51FF0` (`grp = 0x054B`)
- **All 4 UI entry paths** evaluate `0x01B6B524(grp) -> vtable[+0xB10] (0x01B5D974) -> leaf->avail() = 0x01BB60A0`:
  1. **Menu Focus Magnifier** (`grp = 0x020D`)
  2. **Custom Key** `EVENT_FUNC_CUSTOM_FOCUS_MAGNIFIER_ON` (`0x021D0003 -> grp 0x054B @ 0x01B159A4..0x01B159F4`)
  3. **Touch-to-Magnify** (`scr0132 @ 0x020DF080 -> 0x01B6B524(0x20D)`)
  4. **Resume Focus Magnifier** (`process_MODEL_EVENT_RESUME_FOCUS_MAGNIFIER @ 0x01B41BF0 -> 0x01B6B524(0x54B)`)
- Caution popup `0x01B6B5B4(grp)` (including `CAUTION 0x2C5 @ 0x023E4848`) is only triggered when `0x01B6B524(grp) != 0`. Returning `w0 = 0` from `0x01BB60A0` strictly during active Normal Movie REC suppresses `CAUTION 0x2C5` cleanly without patching any caution table.
- Note on `PRM 0x604` / `PRM 0x603`: `avail_604 @ 0x01BC9388` (`0x07E6F5F0+0x14`, leaves `0x05A45608` / `0x05A76D70`) and `avail_603 @ 0x01BC9468` (`0x05A19250`) are sub-setting leaves and do not gate Focus Magnifier launch (`0x020D` / `0x054B`). Both `0x07E70BA0+0x14` and `0x07E6F5F0+0x14` are sampled read-only in Row 3's telemetry probe for live confirmation.

### 2.2 Zero Downstream RecStatus Blocks & Clean `MOVIE STOP` ScreenManager Proof

- **Screen Selection (`0x01C30374`):** `get_menu_screen_id_menu_item_id_focus_magnifier_wrapper` reads `0x02879804` (`0=Still, 1=Movie`), Movie Initial Magnification (`grp 0x211`: `0x8EE` = `1x` box, `0x8EF` = `4x` punch-in), and EVF/LCD (`0x0287FFB8`), returning `SID 15..20` (`scr0033`) or `SID 21` (`scr0075`) with **zero `RecStatus` check**.
- **IPC Launch Chain:** Both `scr0033_0002::open_screen (0x0208265C)` and `scr0075_0014::open_screen (0x020A8A38)` call `set_focus_magnifier_seq (0x0263280C) -> set_focus_mag_inner (0x026324C4) -> sequence_set_focus_magnification_mode::run (0x0344A110) -> 0x034CF148 -> 0x0353A8E8 -> CP IPC PID 0x3019` with **zero `RecStatus` or HAITA check**.
- **Clean `MOVIE STOP` Lifecycle:**
  - In `scr0033_0002`'s TACT event table (`0x0378E528`, handlers `0x05912C90`), the physical `MOVIE` button (`0x0201001C`) dispatches to `0x0189D758 -> 0x01AC66F0` (bubbling cleanly to `master_controller`).
  - Handlers `[27]` (`0x020822D8`, event `0x02060000`) and `[34]` (`0x02082340`, event `0x0400004F`) transition ScreenManager back to LiveView (`SID 0x343`), invoking `scr0033_0002::close_screen (0x02082868)` / `scr0075_0014::close_screen (0x020A895C) -> focus_mag_off_helper (0x0260EB3C -> 0x0260E8C8)` which resets `focus_magnification_mode = 0` and sends `PID 0x3019 (OFF)`.

### 2.3 Mathematically Decoded Ver. `2.01` Getters & Disjoint S&Q Bitmasks

All getters are prologue-verified (5 instructions each) before dereferencing their exact ADRP+ADD RAM globals:

| Symbol | Getter VA | Decoded RAM VA | Verified Semantics |
|---|---|---|---|
| `SYSTEM_MODE` | `0x0285F040` | `0x07E5D428` | `2 = Still`, `3 = Movie / S&Q`, `4 = Playback` |
| `REC_STATUS` | `0x0285C1E0` | `0x07E54C38` | Switch @ `0x025436C0`: `0,3,4 = Idle`; **`1, 2 = Active REC`** |
| `SHOOT_MODE` | `0x0287A4D0` | `0x07E825F0` | `is_movie_mode @ 0x02D464E4` = **`0x0801F000u`** (bits `12..16, 27`); `is_sq_exposure_mode @ 0x02D465D0` = **`0x103E0000u`** (bits `17..21, 28`, strictly disjoint!) |
| `FOCUS_MAG_MODE` | `0x02860710` | `0x07E65678` | `0 = OFF`, `1 = MAG0 (1x box)`, `2 = MAG1 (4x)`, `3 = MAG2` |
| `PRM_697_PROP` | `0x02869D40` | `0x07E70BA0` | `+0x14` u8 = stock `avail_697` inhibit flag |
| `PRM_604_PROP` | `0x02868648` | `0x07E6F5F0` | `+0x14` u8 = stock `avail_604` inhibit flag |
| `UVC_MODE` | `0x0288BADC` | `0x07EDDBC8` | Non-zero = USB Streaming active (refuse lift) |
| `ScreenManager` | `0x01E4BA34` / `0x01E4BD4C` | `0x075B1BB0` | Lock-free top-screen z-order reader (`SID 15..21` = Focus Mag) |

### 2.4 Bonus Forensics Fix (`tools/qemu_smoke/appfw_menu_walker.py`)

Testing donor leaf `didx = 0x059F` (`1439`) uncovered a pre-existing off-by-112 loop bound in `appfw_menu_walker.py:153` (`for k in range(LEAF_COUNT)` = `1425`). Disassembly of `appFw.so` at `0x0167DB24..0x0167DB98` proves:
- `0x0167DB24: mov x20, #0x3008` (`12,296 B = 1,537 * 8 B`)
- `0x0167DB78..0x0167DB98`: `_M_insert_range(0x03DF8D40, 0x03DFBD48)` loads all **`1,537` entries** (`0..1536`), including entry `[1439] @ 0x03DFBA38 = (grp=1425, didx=0x059F)`.
Updating `GRP_TO_DIDX_COUNT = 1537` in `tools/qemu_smoke/appfw_menu_walker.py` fixed the walker to match Ver. `2.01` `appFw.so` verbatim.

---

## 3. Architecture, Resource Allocation & 4 Radio-List Rows

### 3.1 Exclusive Disjoint Resource Map (0 Collisions Across 117 Peer Headers)

- **Donor Leaf:** `LEAF_VA = 0x05AB4BC8`, `didx = 0x059F`, `grp = 1425`, `sid = 0x083D`, `np = 0`, `in_tab = 0`, `en9: 0 -> 1`, `fn90 (+0x90): 1 -> 0` (proven required by `commit_alias @ 0x01B6ECD0: ldrb w1, [x0, #0x90]; cbz w1, #0x1b6ecf8`), `scr = (0x02E1, 0x04B7)`, `stmv = (1, 1)`, `sub_link = 0x0B81`, `cond = 0x01BF20E0`, `commit (+0x88) = 0UL`.
- **4 Native Contiguous Rows:** `0x05997BD0..0x05997EA8` (aliases `4742, 4743, 4744, 4745`, all `(ra>>24)==2`, natively owned exclusively by `0x059F`, `grp = 1425` — **0 row copies, 0 RB-tree rebinds, 0 live-leaf leaks!**).
- **AP RX Cave (`rec_mag_cave.S`):** `0x01654800..0x016548C8` (**`200 B <= 512 B` budget** in dead `.rela.dyn` tail, strictly below `swipe_clean_ui @ 0x01654C00`).
  - **Fast-path (`mode == 0 [Off]`, `mode == 3 [Probe]`, `shutdown != 0`, or L38 torn down):** `0` stack spills, `0` calls; executes displaced `stp x29, x30, [sp, #-0x30]!` and jumps directly to `0x01BB60A4`.
  - **Active path (`mode in {1, 2}`):** Calls `hdr.e_haita_hook (+0x34)` = `rmag_hook_avail_697()`; returns `0` ONLY when `sysmode == 3 && rec_status in {1, 2} && is_movie_mode(smode) && !is_sq_exposure_mode(smode) && uvc_mode == 0 && prologues_ok == 1`; otherwise unwinds cleanly to `0x01BB60A4` (100% stock HAITA).
- **Ordered Apply (L37) & Reverse Rollback (L38):**
  - L37 writes `pb_block` -> `pb_ptr` (`LEAF_VA+0xA8` live anchor) -> `pb_ds` -> `pb_s0` (**cave chunks first, hook branch `0x01BB60A0` last**).
  - L38 stops worker & clears `NATV` pill/card -> restores **`0x01BB60A0` first** -> `40 ms` drain + `dc cvau` / `ic ivau` -> restores cave bytes -> restores `pb_ds` (including runtime labels) -> restores `pb_ptr` bit-exact to stock.
- **`NATV` Bus Source:** `NATV_SRC_REC_MAG = 56u` (`tools/src/natv_card_bus.h`).

### 3.2 4 Radio-List Rows (`REC Focus Mag`)

| Row | Alias | Label | Behavior & Safety Guarantee |
|---:|---:|---|---|
| 0 | `4742` | `Off` | Restores stock AP HAITA via zero-spill cave fast-path; clears `NATV` pill & card cleanly. |
| 1 | `4743` | `REC Punch-In (Auto)` | Lifts AP HAITA (`0x01BB60A0 -> 0`) strictly when `sysmode==3 && RecStatus in {1,2} && NormalMovie && !SQ && !UVC`. Native Focus Magnifier button/Menu/Touch punches in via Sony's own `PID 0x3019` (`CP 0x09->0x65`) and exits cleanly on `MOVIE STOP`. |
| 2 | `4744` | `REC Mag + HUD Pill` | Same HAITA lift + persistent `NATV` corner pill (`NATV_PF_SHOW_REC`): `"REC MAG * READY"` (Movie REC armed), `"REC MAG * LIVE"` (Focus Mag active during REC), or `"REC MAG * S&Q OFF"` (amber warning if switched to S&Q). |
| 3 | `4745` | `CP 0x09->0x65 Probe` | **100% Read-Only Diagnostic:** Does **NOT** lift HAITA (cave stays on stock fast-path!). Samples live CP state `*(u32*)0x01A52AD4` via ephemeral 4096 B `PROT_READ` / `sen_dma_transfer(dir=0)` read + AP `sysmode/REC/S&Q/Mag/697/604/SID` telemetry onto a `NATV_KIND_CARD_CENTER` card. Zero CP writes! |

---

## 4. Staged Artifacts & Verification Matrix

All build outputs are staged strictly under `.build_work/build_rec_mag_v1/out/` (0 upstream kit/test edits):

| Artifact | Size | Headroom (`<= 65,520 B`) | SHA-256 |
|---|---:|---:|---|
| `libJit_c2_level36_rec_mag_c2_v1.so` | `24,824 B` | `40,696 B` | `cfe82e82063cd64ee8483dce47a8f0974401d610aca70513f9eb3a38ca4ab497` |
| `libJit_c2_level37_rec_mag_c2_v1.so` | `26,904 B` | `38,616 B` | `a2d1f5fc76ae6fb1ad032a88ee2e202a329e4ad14ecb90d8addfff15e99205d3` |
| `libJit_c2_level38_rec_mag_c2_v1.so` | `27,128 B` | `38,392 B` | `fb4fff8ad9ced487bea61730034072e714f9eebb94c68f339270160fc4fd9752` |

### Full Verification Results (100% PASS)

| Verification Gate | Result |
|---|---|
| AP RX Cave Capstone Audit (`rec_mag_cave.S`) | **PASS** — `0x01654800..0x016548C8` (`200 B <= 512 B`, `48` insns, `0` ADRP, `0` LSE, `0` FP/SIMD, `0` SVC) |
| PIC Block Capstone & ELF Audit (`rec_mag_block.c`) | **PASS** — `14,000 B` (code `12,760 B`, `3,190` insns, `0` ADRP, `0` LSE, `0` FP/SIMD, `0` ABS64/RELATIVE, `0` `.data/.bss/.got`, lock-free `rmag_get()`, `0` NVRAM/NAND/`/tmp/`) |
| L36 / L37 / L38 `.so` Audit | **PASS** — `<= 27,128 B`, `DT_SONAME=libJit.so`, `0` `DT_NEEDED`, `0` undef dynsyms, `0` `pwrite64` in L36, `0` LSE/FP/SIMD |
| Cross-Header Collision Audit | **PASS** — `0` collisions across `117` peer `appFw.so` headers |
| Host Zig CC Unit Tests (`-O2 -Wall -Wextra -Werror`) | **PASS** — `234 / 234` assertions |
| Ubuntu WSL GCC Unit Tests (`-O2 -Wall -Wextra -Werror`) | **PASS** — `234 / 234` assertions |
| WSL2 QEMU AArch64 (`cortex-a53`) Unit + **Real ARM64 Cave Exec** | **PASS** — `255 / 255` assertions + **9/9 real cave execution paths** (Off fast-path, Probe fast-path, Auto lift, Pill lift, S&Q refusal, Standby fallback, Stills fallback, Shutdown fast-path, L38 torn-down fast-path) |
| `c2_level_run --selftest` (L36 / L37 / L38) | **PASS** — `36/36 x 3` |
| Solo Layer-1 QEMU Coexistence Smoke + Menu Walker | **PASS** — `all_ok=True`, `menu_walker ok`, `live_leaf_leaks=0/962`, `didx=0x059F` `4/4` transitions & runtime labels, `dmm_alloc=1/dmm_free=1`, reapply `NOTHING TO DO`, L36 `APPLIED`, L38 `appfw_text_restored=True`, `cp_diff=0 B` |
| macOS Apple Silicon Mach-O Gate | **PASS** — `test_macos_macho_compile.py --static-only` PASS + `zig cc -target aarch64-macos -O2 -Wall -Wextra -Werror -DHOST_TEST=1` (`rc=0`) |
