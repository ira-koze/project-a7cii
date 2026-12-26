# Wave 42 Track 4 — Seamless Movie-Mode Open Gate, 4K 3:2 REC-Freeze Root Cause & Native `NATV` Companion UX

**Target Firmware:** Sony ILCE-7CM2 (`a7C II`), Ver. `2.01` (`appFw.so`, `cpapp-b.bin`, `av-cam.bin`, `vcd_firmware_imola2.bin`, `0800_appli/setting/DmmCfg.bin`)  
**Scope (100% Volatile RAM-Only, `0` NAND, `0` NVRAM):** `og_multi_file_w15_c2_v1` (NTSC & PAL), `ff60p_og32_file_c2_v1`, `og_menu_c2_v1` (NTSC & PAL), `ff60p_menu_c2_v1`, `cp_wake_heal_c2_v1` (NTSC & PAL)

---

## 1. Root-Cause Analysis & Silicon Fix: `4K 3:2` & `FF 60p 3:2 OG` Movie-REC Freeze

Live field testing established a sharp binary contrast:
- **Worked cleanly:** `FF 4K60 16:9` (`3840x2160`) and `5.7K 24p Open Gate` (`5760x3840`) recorded without freezing.
- **Froze the camera on Movie REC:** `4K 3:2 Open Gate` (`3840x2560` @ `24p/25p`) and `FF 60p 3:2 OG` (`3840x2560` @ `50p/60p`).

### 1.1 Exact Imola2 VCD `MultiBuf` Pool Allocation Formula (`vcd_firmware_imola2.bin`)

Disassembly of `vcd_firmware_imola2.bin` (`0x800663f4` sizing routine and `0x800671d8` `dyn_pool_mng` allocator) yields the exact byte requirement of the Imola2 VCD `MultiBuf` pool for any resolution `(W, H)`:

```text
mb_w     = W / 16
mb_h     = H / 16
n_tiles  = (W / 64) * (H / 64)       # 64x64 CTU tile count
s3_hevc  = n_tiles << 9              # 512 B/tile (2x AVC's 256 B/tile)
s1_10bit = n_tiles << 6              #  64 B/tile (10-bit HEVC)
s1_8bit  = n_tiles << 7              # 128 B/tile ( 8-bit HEVC)
n_mb     = 11 if PredMode == 3 (B-frame, M=3) else 7 if PredMode == 1 (P-only, M=1)
n_mv     = n_mb
MultiBuf = align32k(s3 * n_mb + s1 * n_mv + (mb_h << 8) * fp)
```

From `0800_appli/setting/DmmCfg.bin` and `av-cam.bin:0x0039181c`, the active 4-pool `A0` DMM descriptors are:

| `A0` Table (`av-cam.bin:0x39181c`) | Slot 0 (`CD`) | Slot 1 (`LD`) | Slot 2 (`MultiBuf`) | Slot 3 (`Etc`) |
|---|---|---|---|---|
| `A0_VALID` (4K `3:2` & `FF 60p 3:2`) | `0x0486` (`100.00 MiB`) | `0x0474` (`48.44 MiB`) | **`0x0477` (`0x00d90000` = `13.56 MiB`)** | `0x047a` (`192 KiB`) |
| `A0_57K` (`5.7K` / `6.9K`) | `0x0477` (`13.56 MiB`) | `0x0486` (`100.00 MiB`) | **`0x0474` (`0x03070000` = `48.44 MiB`)** | `0x047a` (`192 KiB`) |

### 1.2 Smoking Gun #1: Deterministic `dyn_pool_mng err 0x3000` Overflow in `3840x2560` HEVC (`XAVC HS 4K`)

For `3840x2560` (`mb_w = 240`, `mb_h = 160`, `n_tiles = 60 * 40 = 2,400`), `s3_hevc = 1,228,800 B`, `s1_10bit = 153,600 B`, `s1_8bit = 307,200 B`:

| Profile (`XAVC HS 4K` HEVC) | Resolution | `A0` Pool (`MultiBuf` Cap) | `PredMode` / `M` | Computed `MultiBuf` | Delta vs Cap | Hardware Outcome |
|---|---|---|---:|---:|---:|---|
| Stock `FF 4K60 16:9` | `3840x2160` (`2,040` tiles) | `0x0477` (`0x00d90000`, `13.56 MiB`) | `1` (`n=7`) | `0x00c68000` (`12.41 MiB`) | `-1.16 MiB` (OK) | **Recorded cleanly** |
| `5.7K 24p OG` (Mode 2) | `5760x3840` (`5,400` tiles) | `0x0474` (`0x03070000`, `48.44 MiB`) | `1` (`n=7`) | `0x020c0000` (`32.75 MiB`) | `-15.69 MiB` (OK) | **Recorded cleanly** |
| **BUGGY** `4K 3:2` / `FF 60p 3:2` (10-bit) | `3840x2560` (`2,400` tiles) | `0x0477` (`0x00d90000`, `13.56 MiB`) | **`3` (`n=11`)** | **`0x00e98000` (`14.58 MiB`)** | **`+1.02 MiB` OVERFLOW** | **`err 0x3000` -> `iml_ch = 0xFF` -> REC FREEZE** |
| **BUGGY** `4K 3:2` / `FF 60p 3:2` (8-bit) | `3840x2560` (`2,400` tiles) | `0x0477` (`0x00d90000`, `13.56 MiB`) | **`3` (`n=11`)** | **`0x01038000` (`16.22 MiB`)** | **`+2.66 MiB` OVERFLOW** | **`err 0x3000` -> `iml_ch = 0xFF` -> REC FREEZE** |
| **FIXED** `4K 3:2` / `FF 60p 3:2` (10-bit) | `3840x2560` (`2,400` tiles) | `0x0477` (`0x00d90000`, `13.56 MiB`) | **`1` (`n=7`)** | **`0x00950000` (`9.31 MiB`)** | **`-4.25 MiB` HEADROOM** | **Fits `0x0477` with 4.25 MiB margin** |
| **FIXED** `4K 3:2` / `FF 60p 3:2` (8-bit) | `3840x2560` (`2,400` tiles) | `0x0477` (`0x00d90000`, `13.56 MiB`) | **`1` (`n=7`)** | **`0x00a58000` (`10.34 MiB`)** | **`-3.22 MiB` HEADROOM** | **Fits `0x0477` with 3.22 MiB margin** |

Previous audits (`Wave 20.3` / `Wave 32`) checked `LD` (`0x0474`, `err 0x2000`) and left all **12 `24p/25p` HEVC profiles** in `og_menu` Mode 1 and all **18 `50p/60p` HEVC profiles** in `ff60p_menu` Mode 1 at `PredMode = 3`. Switching all 30 `3840x2560` HEVC profiles to **`PredMode = 1` / `M = 1`** (`base+0x85 = 1`, `poff+0x97 = 1` in `build_og_menu_v1.py`; `base+0x85 = 1`, `poff+0x91 = 1` in `build_ff60p_menu_v1.py` — matching Sony's own stock 4K 60p `PredMode = 1` HEVC descriptors at `av-cam.bin:0x3cf01c..0x3cf51c` bit-for-bit) completely eliminates the `err 0x3000` overflow. Both builders now enforce a hard build-time `_vcd_multibuf_bytes(...)` assertion across every mode and every profile (`0` overflows permitted).

### 1.3 Cold-Boot `t = 0` L19 Apply Fix (`build_mode_a_and_og_w15.py`) + Defense-in-Depth Auto-Heal

Because `og_menu_c2_v1` is a Movie-only leaf (`leaf+0x28 = 0, leaf+0x29 = 1`), a user who applies Flagship in Stills, unplugs USB, flips directly to Movie, and presses REC in `4K 3:2 XAVC HS 4K` never invokes `og_cond()` / `og_avail()` in Stills prior to first Movie REC. Therefore `tools/builders/build_mode_a_and_og_w15.py` has been patched directly so all three Level 19/20 encoder modules write **`PredMode = 1 / M = 1`** at `t = 0`:
1. **`og_multi_file_w15_c2_v1` & `og_multi_file_pal_w15_c2_v1` (L19/L20):** Directly write `base+0x85: 3 -> 1` and `poff+0x97: 3 -> 1` on all 12 `24p/25p` 4K HEVC profiles (`24` bytes, `MultiBuf = 0x00950000` 10-bit / `0x00a58000` 8-bit `<= 0x00d90000`) at apply time (`t = 0`), with a build-time `_vcd_multibuf()` proof. First Movie REC works immediately with zero menu detour.
2. **`ff60p_og32_file_c2_v1` (L19/L20):** Directly writes both the `24` `24p/25p` (`3 -> 1`) bytes AND all `54` `50p/60p` `3840x2560` HEVC bytes (`base+0x85: 4 -> 1`, `poff+0x91: 4 -> 1`, `poff+0x97: 4 -> 1`; `0` stale `4 -> 3` writes), matching `ff60p_menu_c2_v1` Mode 1 bit-for-bit.
3. **Defense-in-Depth in `og_menu_block.c`:** Retains `check_av_mode_ex()` + `maybe_heal_legacy_m1_in_stills()` + self-commit heal (`cur == target == 1`) so mixing with an older L19 build still heals cleanly instead of failing with `OG_ERR_AVDATA`.

---

## 2. Secondary Freeze Vectors & Fail-Closed Pre-Commit Guards

### 2.1 Ver. `2.01` `appFw.so` Live Settings Getters (Prologue + Boot-Guard Verified)

Every runtime state getter in `og_menu_block.c` and `ff60p_menu_block.c` validates an 8-word Ver. `2.01` instruction prologue (and runtime singleton boot-guard pointer where applicable) before dereferencing, failing safely to an unknown sentinel (`0xff`) if any guard fails:

| Setting | Ver. `2.01` `appFw.so` Getter | Backing / Boot Guard | Proven Enum Mapping |
|---|---|---|---|
| **Movie File Format** | `0x0286608c` (fallback `0x028660a0`) | `0x07e6cbd8` | `6 = XAVC HS 4K`, `7 = XAVC S 4K`, `8 = XAVC S HD`, `9 = XAVC S-I 4K`, `10 = XAVC S-I HD`, `11 = DCI 4K`, `12 = INVALID` |
| **Movie Frame Rate** | `0x028660dc` | `appFw.so` setting getter | `0 = 60p`, `1 = 50p`, `2 = 30p`, `3 = 25p`, `4 = 24p`, `5 = 120p`, `6 = 100p` |
| **APS-C / S35 Shooting** | `0x0285f180` | `0x07e5d550`; guard `*(u64*)(base+0x07e5d560) == base+0x07e5d558` | `0 = OFF` (CP `2`), `1 = AUTO` (`temp_auto`), `2 = ON` (CP `0`), verified via `0x02aa3204..0x02aa3210` & `set_apsc_mode_i @ 0x03524abc` |
| **Proxy Recording** | `0x02860dc8` | `0x07e65c38`; guard `*(u64*)(base+0x07e65c48) == base+0x07e65c40` | `0 = ON`, `1 = OFF`, `2 = INVALID` |

### 2.2 Fail-Closed Pre-Commit Guard & Guidance Matrix

| Module | Condition | Severity | Error Code / Action | `UXMB` Toast | `NATV` Corner Pill (`NATV_PF_SHOW_REC`) |
|---|---|---|---|---|---|
| `og_menu` | Modes `2..4` (`5.7K`/`6.9K`) while `Movie File Format == XAVC S-I 4K (9)` (`CD = 0x0bde0000 > A0_57K[0] 0x0477 = 0x00d90000` -> `err 0x6000`) | **Hard Fail-Closed** (0 writes) | `OG_ERR_FMT_SI (24u)` | `"OPEN GATE * USE HS/S FOR >4K"` (WARN) | `"OG >4K * USE HS/S"` (WARN) |
| `og_menu` | Modes `1..5` while `APS-C S35 == ON (2)` (S35 readout vs full-frame 3:2 stride conflict) | **Hard Fail-Closed** (0 writes) | `OG_ERR_APSC_ON (25u)` | `"OPEN GATE * TURN APS-C S35 OFF"` (WARN) | `"OG * APS-C S35 ON"` (WARN) |
| `ff60p_menu` | Modes `1..3` while `APS-C S35 == ON (2)` | **Hard Fail-Closed** (0 writes) | `FF60_ERR_APSC_ON (19u)` | `"FF 4K60 * TURN APS-C S35 OFF"` (WARN) | `"FF 4K60 * S35 ON"` (WARN) |
| `ff60p_menu` | Mode `2` (`3:2 OG`) while `Movie File Format == XAVC S-I 4K (9)` AND `av-cam.bin:0x39181c == A0_57K` (`CD = 0x05468000 > 0x0477` -> `err 0x6000`) | **Hard Fail-Closed** (0 writes) | `FF60_ERR_FMT_CONFLICT (20u)` | `"FF 4K60 * SET OG 4K/OFF FOR S-I"` (WARN) | `"FF 4K60 * OG/S-I"` (WARN) |
| `ff60p_menu` | Modes `1..3` enabled while `Movie FPS > 1 && != 0xff` (`24p`/`25p`/`30p`/`120p`/`100p`) | **Actionable Guidance** (commits cleanly) | `FF60_ERR_OK` | **`"FF 4K60 ARMED * SET 60P FPS"`** (GOLD, 2600 ms) | **`"FF 4K60 16:9"`** / **`"FF 4K60 3:2"`** / **`"FF 4K60 2.4"`** (GOLD) |
| `og_menu` | Modes `1..5` enabled while `Movie FPS != 24p` (NTSC) / `!= 25p` (PAL) | **Actionable Guidance** (commits cleanly) | `OG_ERR_OK` | `"OG ARMED * SET 24P FPS"` / `"OG ARMED * SET 25P FPS"` (GOLD, 2600 ms) | `"OG ARMED * SET 24P"` / `"OG ARMED * SET 25P"` (GOLD) |
| `og_menu` | Modes `2..4` (`>4K`) enabled while `Proxy == ON (0)` | **Advisory** (commits cleanly) | `OG_ERR_OK` | `"OG >4K * TURN PROXY OFF"` (GOLD, 2600 ms) | `"OG >4K * PROXY ON"` (GOLD) |

---

## 3. Ver. `2.01` Seamless Movie-Mode Reload Forensic Audit (`appFw.so` + `cpapp-b.bin`)

### 3.1 `og_menu_c2_v1` & `ff60p_menu_c2_v1`: Seamless In-Movie Reload **PROVEN & ACTIVE** (0 Stills-Dial Detour)

Under strict idle Normal-Movie gating (`SystemMode == 3`, `RecStatus == 0`, `shoot_mode` in normal Movie mask `0x0801f000` excluding S&Q/Time-lapse, `!uvc_streaming_active()`), both `og_menu` and `ff60p_menu` perform a complete volatile in-Movie sensor/DMM reload using Sony's own `U -> X -> S -> W -> M -> E -> L` sequence (0 NVRAM writes):

1. **`U`** — `release_model_mutex` (`appFw.so:0x02e06a24`) if `ModelLock` is held by the caller thread.
2. **`X`** — `mpr::ExitRec` (`appFw.so:0x0357cf94`) -> `VIDEO_ENC_CLOSE` (`ImolaRemoveCh` + releases Imola2 DMM pools).
3. **`S`** — `img::set_still_ee` (`appFw.so:0x03546040`, `LiroSeq 0x3003`) -> transitions CP `MOVIE_EE (0x08)` -> `STILL_EE (0x02)`.
4. **`W`** — Atomic 4-space (`og_menu`) / 3-plane (`ff60p_menu`) volatile RAM mutation + post-DMA CP L1D/L2 cache invalidation (`sen_control_cache_cp`) + optional `DDXP` sync, with strict reverse-order rollback on any error.
5. **`M`** — `img::set_movie_ee` (`appFw.so:0x035461e8`, `LiroSeq 0x3000`) -> transitions CP `STILL_EE (0x02)` -> `MOVIE_EE (0x08)`.
6. **`E`** — `mpr::EnterRec` (`appFw.so:0x0357cde0`) -> `VIDEO_ENC_OPEN` reading the newly patched `av-cam.bin` + `libmpr.so` tables (accepting benign no-card/slot status codes `{0, 0xba, 0xbb, 0xbd, 0xbe}` per `sequence_set_movie_format::comEnterRec @ 0x03450e64..0x03450e88`).
7. **`L`** — `restraint_model_mutex` (`appFw.so:0x02e07630`).

**New Ver. `2.01` `cpapp-b.bin` YC DMM Pool Proof (eliminating the last theoretical pool-pinning concern):**
- **`0x004d3680` (`YC_free`, called via `0x00b2e874` during `MOVIE_EE -> STILL_EE` teardown):** unconditionally releases **both** the standard `0x02d9` (`13,271,040 B`) and large `0x043f` (`30,801,920 B`) Movie YC DMM buffers. CP does **not** pin the Movie YC pool across `LiroSeq 0x3003 -> 0x3000`.
- **`0x00b2c1b8` (invoked from all 8 Movie-EE bring-up sites `0x4c14dc..0x4cb8fc` on `img::set_movie_ee`):** calls `0x004d3554` (`calc_yc_frame_bytes`) and automatically promotes the YC pool allocation from `0x02d9` (`13.27 MB`) to `0x043f` (`30.80 MB`) whenever `frame_bytes >= 0x00ca8001`. Both `3840x2560` 4:2:0 (`14.75 MB`) and 4:2:2 10-bit (`24.58 MB`) fit cleanly inside `0x043f` in place — **no physical Stills-dial detour is required for `og_menu` or `ff60p_menu` switches**.

### 3.2 `cp_wake_heal_c2_v1`: Hardware Wall **PROVEN** — Stills Gate Mandatory, Guided by Persistent `NATV` Pills

Forensic audit of `cp_wake_heal_block.c` and Ver. `2.01` `appFw.so` / `cpapp-b.bin` proves that running `cp_wake_heal` in place inside Movie mode (`sm == 3`) is **not** safe on Ver. `2.01` silicon for two independent hard reasons:
1. **OSD Framebuffer Draw-Thread Execution Context:** `wake_heal_tick(sm)` executes synchronously inside `xpan_stills_c2_v1`'s `xpan_hook_draw_fb` OSD draw hook — **not** on the Sony Model UI thread. Invoking `release_model_mutex` / blocking `mpr::ExitRec` / `img::set_still_ee` IPC from the OSD draw thread deadlocks the VSYNC / `ModelLock` dependency graph.
2. **Live CP `.text` Hot-Patching + ARMv7 I-Cache Flush:** Unlike `og_menu` / `ff60p_menu` (which mutate pure data tables while CP is quiescent), `cp_wake_heal` must restore 7 L16 CP `.text` branch hooks, L13 `dmmwb4688` DMM records, and temporarily redirect the live UIPC SenSlave callback (`0x01a7eaac -> node+0x14`, `0x00bef5c3 -> 0x00c2ff00`) to run ARMv7 `ICIALLUIS + BPIALLIS`. Mutating live CP `.text` while CP Movie-EE pipelines are executing risks torn instruction fetches before `ICIALLUIS` retires.

**Mitigation Implemented in `cp_wake_heal_block.c`:**
- On Movie/Playback resume (`sm != 2`), `cp_wake_heal` writes **`0` bytes** to CP, posts GOLD WARN toast `"WAKE-HEAL * FLIP STILLS 1S"`, and pins persistent GOLD `NATV` corner pill **`"WAKE * FLIP STILLS"`** (`NATV_PF_SHOW_REC`, 18 chars `<= 19`).
- The instant the dial enters Stills (`sm == 2`, `rec == 0`), the pill transitions to CYAN **`"WAKE-HEAL * HEALING"`** (19 chars), heals CP in `< 200 ms`, immediately clears the pill via `natv_clear_pill(bus, UX_SRC_WAKEHEAL)`, and confirms with TEAL toast `"WAKE-HEAL * CP RESTORED (OK)"`.
- False-alarm clock jumps (CP intact), fail-closed aborts, exhausted probe budgets, and Level 38 Put-Back teardown ALL cleanly invoke `natv_clear_pill`.

---

## 4. `NATV` Bus (`natv_card_bus.h`) Wiring & Zero Peer ABI Breakage

All three modules wire directly to `natv_card_bus.h` (`NATV` v1, pure 7-bit ASCII `*` separators, `<= 19` printable chars + NUL, `NATV_PF_SHOW_REC`):

| Module | Source ID | Active / Guided Pills (`<= 19` chars) | Clear Paths | Peer ABI `_Static_assert` Status |
|---|---|---|---|---|
| `og_menu` (`NTSC`/`PAL`) | `UX_SRC_OG (1u)` | `"OG 4K 3:2 * READY"`, `"OG 5.7K * READY"`, `"OG 6.9K * READY"`, `"OG 5.7K 2.4 * RDY"`, `"OG 4K 2.4 * READY"`, `"OG ARMED * SET 24P"` / `"25P"`, `"OG >4K * PROXY ON"`, `"OG >4K * USE HS/S"`, `"OG * APS-C S35 ON"` | Mode 0 (`Off 16:9`), `OG_ERR_CP_RELOADED`, **L38 Put-Back (`l38_clear_natv_og`)** | 100% preserved (`dw[0..17]`, `libmpr_base @ 0x48`, `libsencore_base @ 0x50`; reused `pending_pad @ 0x5c` as `m1_hevc_healed`) |
| `ff60p_menu` | `UX_SRC_FF60 (2u)` | `"FF 4K60 16:9"`, `"FF 4K60 3:2"`, `"FF 4K60 2.4"` (GOLD if FPS != 50p/60p, CYAN if 50p/60p), `"FF 4K60 * S35 ON"`, `"FF 4K60 * OG/S-I"` | Mode 0 (`Off`), **L38 Put-Back (`l38_clear_natv_ff60`)** | 100% preserved (`dw[0..15]`, `cur_mode @ 0x24`, `inited_mode @ 0x48`, `avcam_mode @ 0x4c`) |
| `cp_wake_heal` (`NTSC`/`PAL`) | `UX_SRC_WAKEHEAL (8u)` | `"WAKE * FLIP STILLS"` (GOLD), `"WAKE-HEAL * HEALING"` (CYAN) | Heal complete, CP intact false-alarm, fail-closed/budget exhausted, **L38 Put-Back (`l38_clear_natv_wh`)** | 100% preserved (0 fields added to `struct data`; `dw[0..103]`, `libmpr_base @ 0x70`, `sizeof <= 0x200`) |

Level 38 teardown hooks (`l38_clear_natv_og`, `l38_clear_natv_ff60`, `l38_clear_natv_wh`) are injected solely into a temporary `LEVEL == 38` copy of `readcheck.c` inside each builder (leaving shared `readcheck.c` untouched), validating `NATV_UXER_LEAF_VA + 0xA8`, `NATV_UXER_MAGIC`, `NATV_MAGIC`, and `NATV_VERSION` via safe `pb_rd()` before calling `natv_clear_pill()`.

---

## 5. Complete Verification Matrix & Rebuilt `.so` SHA-256 Pins

### 5.1 Verification Gates (100% Observed Pass)

| Gate | Result |
|---|---|
| **Capstone PIC & ELF Audit (All 21 `.so`s)** | **PASS:** Every `.so <= 65,520 B`; `0 ADRP` (in PIC/cave code), `0 ARMv8.1 LSE`, `0 FP arith`, `0 NVRAM`, `L36 pwrite64 = 0`, `DT_SONAME = libJit.so` |
| **Host `zig cc -O2 -Wall -Wextra -Werror`** | **PASS:** `test_mode_a_and_w15_og`; `og_menu` NTSC (`0x8c0`) & PAL (`0x880`) 11/11 suites; `ff60p_menu` (`ok=51, fail=23`); `cp_wake_heal` NTSC (`1993/1993`) & PAL (`1663/1663`) |
| **Ubuntu WSL Native `gcc -std=gnu11 -O2 -Wall -Wextra -Werror`** | **PASS:** `test_mode_a_and_w15_og`; `og_menu` NTSC & PAL 11/11 suites; `ff60p_menu` (`ok=51, fail=23`); `cp_wake_heal` NTSC (`1993/1993`) & PAL (`1663/1663`) |
| **WSL2 QEMU AArch64 (`qemu-aarch64-static`)** | **PASS:** `test_mode_a_and_w15_og`; `og_menu` NTSC & PAL 11/11 suites; `ff60p_menu` (`ok=51, fail=23`); `cp_wake_heal` NTSC (`1993/1993`) & PAL (`1663/1663`) |
| **`c2_level_run.py --selftest` (All 21 `.so`s)** | **PASS:** `21 x 36/36 = 756/756` PASS |
| **`tools/audit_all_collisions.py` (incl. simulated post-deploy w15 MP headers)** | **PASS:** `73/73` mode profiles (`53 MP + 37 CP + 60 L37 PB` modules, `61 expected_pb_*.h` PIC-ptr clean): `0` collisions, `0` guard clashes, `0` `.rela.dyn` overlaps |
| **`tools/tests/test_macos_macho_compile.py --static-only`** | **PASS:** `230 tools/src/*.[ch] + 114 tools/tests/*.[ch]`: `0` unguarded ELF sections, `0` OS-header/`svc #0` traps |
| **Repo `.pyc` / `__pycache__` Hygiene** | **PASS:** `0` `.pyc` files, `0` `__pycache__` directories |

### 5.2 All 21 Rebuilt `.so` SHA-256 Pins

| Level | Design | Size (`<= 65,520 B`) | Headroom | SHA-256 |
|---:|---|---:|---:|---|
| 36 | `og_menu_c2_v1` | `50,544 B` | `14,976 B` | `6d5215768ad767e5974383f4855773bf5fd3cd6bf1a667e524380e2ac9e0dcd1` |
| 37 | `og_menu_c2_v1` | `52,832 B` | `12,688 B` | `71352857348a92908750ac3acf9e36039f5ef91713ccd165188c763e4236d711` |
| 38 | `og_menu_c2_v1` | `52,880 B` | `12,640 B` | `1fe2ee486950395eda5eba321a863221c7852910a749ced2765fd5b2d86ca377` |
| 36 | `og_menu_pal_c2_v1` | `50,552 B` | `14,968 B` | `cade51a2d2ae65df6f09092ea0ef647c65b0ff317293410cbaaffeebb5fbe7f6` |
| 37 | `og_menu_pal_c2_v1` | `52,832 B` | `12,688 B` | `b7556cf0b86d171a84569bfd7d900d5f0836bd7fbdf64acb9cddff23a39b4dc3` |
| 38 | `og_menu_pal_c2_v1` | `52,880 B` | `12,640 B` | `019b71defe22bd57f3807cb82f189c0a67bb7c26acfb06b106b66a7010b0bc71` |
| 36 | `ff60p_menu_c2_v1` | `31,304 B` | `34,216 B` | `1d9bc9dfb748110dfb5820b45d55b71b971dc6defdb5530348e2e0340d590d4f` |
| 37 | `ff60p_menu_c2_v1` | `33,344 B` | `32,176 B` | `67d147110d4987de0a193b1c5fa7fe05b675449758308b7bc509ee5001700bfe` |
| 38 | `ff60p_menu_c2_v1` | `33,400 B` | `32,120 B` | `4410b5caea71217a79b40a1e5acd649ec93c4e8862ce7de45772f729ca77f1a8` |
| 36 | `cp_wake_heal_c2_v1` | `41,056 B` | `24,464 B` | `0084056a4fc3d51e5c8c4294a870b3ddde212ded54d115dc2a8876dd0f796e3e` |
| 37 | `cp_wake_heal_c2_v1` | `42,536 B` | `22,984 B` | `b98fffd87fc1acedc7993406e75be3728339280286d36a1089c98c963a4d3756` |
| 38 | `cp_wake_heal_c2_v1` | `42,656 B` | `22,864 B` | `73719cb114408813e8c25dcd681003c0968203f0dc9d418566b67ca3bdef74d1` |
| 36 | `cp_wake_heal_pal_c2_v1` | `35,272 B` | `30,248 B` | `06128f180273646dd53eb7a98da2b17209e12111a00cd945c20db7fd1d877a46` |
| 37 | `cp_wake_heal_pal_c2_v1` | `36,752 B` | `28,768 B` | `e38cec69e3369c8b4052baecf36740379c36ebeb43dba01b326629521417d289` |
| 38 | `cp_wake_heal_pal_c2_v1` | `36,880 B` | `28,640 B` | `fe2f934e7a92f93b7cf3aa15249b911dd4daa6d769f103813d27328a1ae03911` |
| 19 | `og_multi_file_w15_c2_v1` | `38,488 B` | `27,032 B` | `0ec3d5d9b214d65fb785332158d7f2564da9eb6c707db6fb1418c851e1f17b5f` |
| 20 | `og_multi_file_w15_c2_v1` | `38,504 B` | `27,016 B` | `ae0fa91d0b8f33bb08a08c75304120046cb1161af61dd5983780cee7bc0dbad6` |
| 19 | `og_multi_file_pal_w15_c2_v1` | `38,496 B` | `27,024 B` | `5c05c69d7d377b98592c95342dbc1cccf18ec02bcbc3652478ce34c228df01c1` |
| 20 | `og_multi_file_pal_w15_c2_v1` | `38,504 B` | `27,016 B` | `1515dce5bc85f621eef8088dc917ad8331a5d4b55ecb685f6cd1a5f4433ff3c0` |
| 19 | `ff60p_og32_file_c2_v1` | `53,448 B` | `12,072 B` | `cc19ace83c8195903d8e539512c0d6e8a474b6f630d6e12b77612f52b10d0ab9` |
| 20 | `ff60p_og32_file_c2_v1` | `53,456 B` | `12,064 B` | `31a27cb8e900cd27ac435e99181176b531753f1107fc60a91a5759aa26e53570` |
