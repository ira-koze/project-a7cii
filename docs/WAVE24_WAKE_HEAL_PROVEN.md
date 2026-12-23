# Wave 24 — Suspend-to-RAM CP Wake-Heal: Real-Silicon Proof & Promotion

**Status:** **PROVEN ON SILICON** (Promoted from Beta / Bench-Ready in Wave 24)
**Target:** Sony ILCE-7CM2 (a7C II), Firmware Ver. `2.01` — 100% Volatile RAM-Only (`0` NAND writes, `0` NVRAM writes)
**Modules:** `cp_wake_heal_c2_v1` (NTSC) · `cp_wake_heal_pal_c2_v1` (PAL)

---

## 1. Root Cause of the Earlier `receipt == 0` Issue & Coherent CP-Side Fix

### Why Direct AP-DMA Failed on Runtime Heap Slot `0x01d005d4`
1. On CP boot (`cpapp-b.bin @ 0x00bef54e`), Sony registers UIPC service `0x028a0770` via `0x5648f8`, allocating a 32-byte runtime heap node (`0x01d005c0`, referenced by `*(0x01a7eaac)`) whose dispatch callback pointer (`0x00bef5c3`) sits at `node + 0x14` (`0x01d005d4`).
2. `0x00bef5c2` dispatches all `0x928a0770` UIPC requests solely via `r0`:
   - `op 0/1` → `0x56dd6c` (`SenSlave CFLS/CINV`, `sen_control_cache_cp`)
   - `op 0x10` → `0x56dec0` (`SenSlave RD`, `sen_control_dmm_cp` mode `0`)
   - `op 0x11` → `0x56e000` (`SenSlave WR`, `sen_control_dmm_cp` mode `1`)
3. On-camera diagnostics proved that while AP DMA (`sen_dma_transfer`) wrote the 56-byte ARMv7 `ICIALLUIS + BPIALLIS` stub to cold cave `0x00c2ff00` cleanly (`icache_stub_rb = 1`), direct AP-DMA writes to runtime heap slot `0x01d005d4` did not land (`raw_after_write = 0x00bef5c3`, leaving `receipt = 0`).

### Coherent CP-Side DMM Copy (`SenSlave WR`) Solution
- `cp_dmm_write_block()` in `tools/src/cp_wake_heal_block.c` allocates a DMA-writable CP DMM staging buffer (`0x36900000`, permitted by `WH_CP_DMM_HI = 0x80000000UL`) via `sen_control_dmm_cp(1, 1, &buf, 16)` (`op 0x11` → `0x56e000`), DMA-writes the patched 16-byte window (`node + 0x14 = 0x00c2ff00`, preserving `+0x18..+0x23`), and commits via `sen_control_dmm_cp(1, 8, &dummy, 16)`.
- Inside `0x56e08e..0x56e0c2`, **CP's own Cortex-R5 CPU** executes `memcpy(0x01d005d4, 0x36900000, 16)` (`0x0061e60c`), updating CP L1D coherently.
- `cp_trigger_cache_clean(io, 0x00117380, 64)` invokes `WH_ICACHE_STUB @ 0x00c2ff00` (`DSB SY → ICIALLUIS → BPIALLIS → DSB SY → ISB SY → (*(0x00117380))++ → BX 0x00bef5c3`, preserving `r0`, `r4–r11`, `sp`, `lr`), after which `cp_dmm_write_block(..., restore=1)` atomically restores `0x01d005d4 = 0x00bef5c3` via CP CPU `memcpy`.

---

## 2. Real-Silicon Hardware Proof (`CT6_20261222T150639Z`)

Captured via read-only Level 36 telemetry after a real unplugged Power OFF→ON Suspend-to-RAM wake on physical Sony ILCE-7CM2 Ver. `2.01` hardware:

| Telemetry Field | Observed Hardware Value | Meaning |
| --- | --- | --- |
| `heal_ok_cnt` / `heal_fail_cnt` | **`1` / `0`** | Full wake-heal succeeded with zero failures |
| `last_err` | **`0` (`WH_ERR_OK`)** | Zero error codes |
| `last_heal_ms` | **`911 ms` (`0x038f`)** | Sub-second full CP restore + I-cache flush |
| `l16_spans_wrote` | **`92 / 92` (`0x5c`)** | All 92 pooled CP spans restored cleanly |
| `icache_step` / `icache_stub_rb` | **`10` / `1`** | Full I-cache flush sequence completed & verified |
| `dmm_used` / `dmm_buf` | **`1` / `0x36900000`** | Coherent CP-side `SenSlave WR` staging path active |
| `dmm_alloc_rc` / `dmm_commit_rc` | **`0` / `0`** | Allocation & commit both succeeded |
| `dmm_write_ok` / `dmm_dst_rb_ok` | **`1` / `1`** | Patched callback verified in CP heap |
| `dmm_receipt` / `icache_after` | **`4` / `11` (`0x0b`)** | Real Cortex-R5 execution of `WH_ICACHE_STUB` confirmed |
| `dmm_rest_ok` / `icache_fn_rb` | **`1` / `0x00bef5c3`** | Stock UIPC callback pointer restored bit-exact |
| `dmm_success` | **`1`** | End-to-end coherent wake-heal confirmed on silicon |

---

## 3. Binary, Pool & Cross-Module Verification Matrix

| Verification Gate | Result |
| --- | --- |
| **NTSC LZSS Pool (`cp_wake_heal_c2_v1`)** | `raw=13,496 B`, `lzss=9,354 B`, `crc=0xebd3eced`, `drv=0x8c0` — 100% bit-exact vs all 7 flagship CP modules |
| **PAL LZSS Pool (`cp_wake_heal_pal_c2_v1`)** | `raw=4,272 B`, `lzss=3,584 B`, `crc=0xc5b89765`, `drv=0x880` — 100% bit-exact vs all 7 PAL CP modules |
| **Host Pure-C Test Suite (`test_cp_wake_heal_v1.c`)** | **NTSC `1,924/1,924` PASS · PAL `1,594/1,594` PASS** (`0` failures) |
| **Peer Header & ABI Verification** | `6/6` exact match (`og_menu[_pal]`, `ff60p_menu`, `dsqmenu_v2`, `xpan_stills` `UXMB` v1 `+0x38/+0x3c` & `HEAL->STILLS`, `film_rolls` `2BMT`) |
| **Wave 23A–24 QEMU Visual UI CI** | `w23a_06` (Gold toast), `w23a_07` (`HEAL->STILLS` pill), `w23a_08` (Teal restored toast), `0 px` REC overlap, reverse Put-Back `cp_diff = 0 B` |
| **CP Cave Isolation (`0x00c2ff00..0x00c2ff3f`, `0x00117380`)** | `0` overlaps across all Waves 1–24 modules (including Wave 24 `af_spot_custom`, `og1080_hfr`, and `gate3_pal50_12b`) |
| **Cold-Boot Stock Reset Guarantee** | `0` NAND / `0` NVRAM writes — removing the battery for 10–15 s always returns executable RAM to 100% stock Sony Ver. `2.01` |

### Note on PAL Untouched-Menu Default
On PAL (`ff60p_base_c2_v1`), if the camera sleeps before `Cinema Lab` has been opened once in the session, `ff60_dw[9]` defaults safely to `0x46460000` (FF 50p Off) until toggled in Cinema Lab; once Cinema Lab has been visited, the active mode restores 1:1 across every wake. On NTSC, `0x00117000` initializes to `0x46460000` immediately on apply.
