# Wave 6 Open Gate Menu UX & Switching Architecture Report — Sony ILCE-7CM2 (a7C II Ver. 2.01)

**Author:** `og-menu-ux-architect`  
**Target Firmware:** Sony ILCE-7CM2 (a7C II) Ver. 2.01 (`appFw.so`, `cpapp-b.bin`, `av-cam.bin`, `libmpr.so`, `image_02_32_IPSX.uxc`)  
**Deliverables Ready for `@wave5-verifier` Audit & Coordinator Integration:**
1. **`og_menu_c2_v1`** (NTSC 23.98p, `MODE_ID=0x8c0`, Levels 36/37/38) — updated with truthful `0x3975` caution dialog, Stills Fn Menu entry, and Stills Custom Key entry (preserving all Wave 5 RT-03 `dsqmenu` mutual-exclusion & RT-12 rollback fixes)
2. **`og_menu_pal_c2_v1`** (PAL 25p, `MODE_ID=0x880`, Levels 36/37/38) — identical Wave 6 UX upgrades for PAL

> [!NOTE]
> **Wave 12 update:** the switcher has **6 modes** (`4K 2.4:1` `3840×1600`, centered `1:1` `2.4:1` crop, stock `16M` 10-bit HEVC L4.1 Proxy, L5.2 `200M` `4:2:0`, `XAVC S-I` Imola2 decoder fix, `pending_alias` coalescing), **zero runtime `.text` writes** (dropped `0x001f9154` Line B patching — coherent D-cache RW LiveView/Playback aspect routing now lives in `evffill_c2_v1` + `dsqmenu_c2_v2` `0x459f10` bridge), and **mode-independent `5.7K`/`6.9K` MP4 parsing**. See [Section 6](#6-wave-10--wave-12-update-6-mode-menu-coherent-aspect-routing--playback-fixes). The Wave 9 pins in Section 5 are superseded.

---

## 1. Root Cause & Binary-Proven Fix: Misleading `"Rec Frame Rate 24p"` Caution Dialog

### Live-Camera Bug
When the user clicked greyed-out **`Open Gate`** (`MENU > Shooting > Image Quality/Rec`, donor leaf `didx = 0x09a`, `0x5a43bc8`) while in Movie mode (24p), Sony's menu displayed:
> *"This operation or setting is not available as follows: Rec Frame Rate 24p"*

### Exact Ver. 2.01 `appFw.so` Root Cause
1. Menu leaf structs in `appFw.so` are **`0xC0` bytes (`192 B`)**.
2. Clicking a greyed-out leaf invokes `util_instance::vfn[76]` (`0x1b64644`, vtable `0x597d578`):
   - `vfn[347]` (`0x1b6d648`) checks a small switch `{1..4, 0xb0, 0x10b, 0x1a6, 0x1f2, 0x319}`; for `mid = 0x09a (154)` it returns `0`.
   - `vfn[244]` (`0x1b6dce4 -> 0x1b6f3ec`, container `0x7602fd0` initialized from 112-entry array `0x51df1c8..0x51df8c8`) does not contain `0x09a` and returns `NULL`.
   - Control branches to `0x1b646bc`, loads the leaf `0x5a43bc8` (`mid = 0x09a`), and compares **`[leaf + 0xb8]` (`0x5a43c80`)** against stock sentinel **`0x4946`**:
     ```arm64
     0x01b646d4: mov  w0, #0x4946
     0x01b646d8: ldr  w2, [x1, #0xb8]       ; [leaf + 0xb8] = 0x5a43c80
     0x01b646dc: cmp  w2, w0
     0x01b646e0: b.eq #0x1b646f8            ; stock 0x4946 -> g_caution_mgr->vtable[0](&leaf->+0x64)
     0x01b646e4: ldr  x0, [x19]             ; g_caution_mgr
     0x01b646e8: add  x1, x1, #0xb8         ; &leaf->+0xb8 (direct caution ID!)
     0x01b646ec: ldr  x2, [x0]
     0x01b646f0: ldr  x2, [x2, #0x10]       ; show_caution_by_direct_cid (0x1883ba4)
     0x01b646f4: b    #0x1b646a8
     ```
   - Stock leaf `0x09a` (`4K angle of view Priority`) has `[leaf + 0xb8] == 0x4946`, so Sony falls through to `g_caution_mgr->vtable[0]` (`0x18839cc`, `show_caution_by_setting_id`), querying HAITA exclusion rules for stock `setting_id = 0x0584` (`hidx = 0x0b4d`, 18 rules — including `prop 0x1a3..0x1b0`, rule `220` = `"Rec Frame Rate / 24p"`).
3. Similarly, clicking a greyed-out row invokes `util_instance::vfn[77]` (`0x1b5cb6c`), which performs the identical `0x4946` check on **`[row + 0xa8]`** and dispatches `!= 0x4946` to `g_caution_mgr->vtable[+0x10](mgr, &row->+0xa8)` (`0x1883ba4`).

### Exact Ver. 2.01 Fix: Direct Caution ID `0x00003975` (`hidx = 0x0cca`)
Exhaustive simulation of `0x246efe8` (`op in {0, 6, 7} && tgt == hidx`) across all 1,115 direct caution IDs (`0x41d9f18..0x41dc1e8`) and all 876 caution rules (`0x58f03a8`, stride `0xa0`, count `876` @ `0x37766b0`), plus verification against the 144-byte remap table (`0x4b97df8..0x4b97e88`, 36 `u32`s — `0x3975` is **NOT** remapped) and mode filter `0x1882f98` (`0x5c1cbd8`), proves **`CID = 0x00003975`** is mathematically exact for a Stills-only menu item:
- Only 3 HAITA properties (`0x11e`, `0x14f`, `0x262`); `0x11e` and `0x262` have **zero** entries across all 876 caution rules, and `0x3975` has **zero** direct `p08`/`p20` entries.
- `prop 0x014f` (`Shoot Mode`, values `0x174d..0x1751`) triggers (`op in {0, 6, 7}`) on **EXACTLY `{0x174f Movie, 0x1750 S&Q Motion, 0x1751 Time-lapse}`** and **NEVER `0x174e` (Still Images)**:
  - **Movie mode:** Rule `19` (prio 244, enabled in Shooting + Menu) -> *"This operation or setting is not available as follows: Shoot Mode / Movie"*
  - **S&Q mode:** Rule `20` (prio 245, enabled in Shooting + Menu) -> *"This operation or setting is not available as follows: Shoot Mode / S&Q Motion"*
  - **Time-lapse mode:** Rule `21` (prio 246, enabled in Shooting + Menu) -> *"This operation or setting is not available as follows: Shoot Mode / Time-lapse"*
  - **Playback / USB:** Fallback rule `875` (`0x36b`) -> *"This function is currently disabled."*

**Patched Sites (`PT_GNU_RELRO`, 0 relocations, mirrored into `pb_block` contiguous rows):**
- `LEAF_VA + 0xb8` (`0x5a43c80`): `0x00004946 -> 0x00003975` (4 B)
- Row `577` (`0x5a1c660`), Row `578` (`0x5a1c718`), Row `579` (`0x5a1c7d0`), Row `1545` (`0x599e758`) `+0xa8`: `0x00004946 -> 0x00003975` (4 B each)

---

## 2. Hard Silicon Verdict: Movie Standby vs Stills-Only Switching (Posted `#118`)

Disassembly of Ver. 2.01 `cpapp-b.bin` and `av-cam.bin` proves **Stills-only switching (`sysmode == 2`) is strictly mandatory for 100% crash-proof silicon safety**:

1. **Per-frame Movie Standby Live View Execution (`cpapp-b.bin`):**
   - `ALL::VD_Pre` (`0x4d9796`) calls `SyncRCCalc` (`0x4d4298`, hooking our `0x00115780` mode register) on every Live View frame (`24/25 Hz`) in Movie Standby (`REC == 0`).
   - `ImagingMain.cpp` (`0xb2903a`, `0xb2926c`) and `SeqHS_CAM_2FrameFlow.cpp` (`0x4c2716`) call `ImageParam_Sync` (`0x4bdf88`), actively holding DMM write-buffer pools (`0x43e`, `0x2d9`/`0x43f`) sized to the current resolution (`3840x2560`, `5760x3840`, or `6912x2880`).
   - `CamCore: ImgModeDefaultParam()` (`0x7742b2..0x774a08`, `0x264962`), `DrvParam` (`0x18aeb8c -> +0x684`), and 11 active sensor sites (`0x10fe908`, `0xee036c`, `0xee0d3a`, etc.) actively drive sensor readout mode `0x8c0`/`0x880` during Movie Standby.
   - Switching `OG (non-3:2 dsqmenu) -> Off` also restores Thumb-2 `.text` Line B (`0x1f9154..5b`) without `ICIMVAU` across a running Movie pipeline.
2. **Encoder/Muxer Tables (`av-cam.bin`):**
   - `ImolaCreateCh` (`0x21b86c -> 0x222960`) reads descriptor table `0x39188c` at recording setup; no synchronous quiesce/teardown IPC exists from UI `og_commit()`.
3. **Coordinated UX Outcome (`#118` + `#119`):**
   - `og_menu_block.c` keeps its strict Stills-only guard (`og_avail() = (sysmode() == 2u) ? 0u : 1u`, re-verified inside `og_commit()`).
   - `@main2-big6-ux-fixer` filled Main 1 `(1,16)` next to `(1,15) Display LUT` with **`Cinema Scopes` (`0x415`)** (plus `Stills Main 1 (1,19)` with **`Open Gate` (`0x09a`)**) (strictly paired with Movie Log-ON) rather than a permanently greyed Movie tile.
   - Instead, **`og_menu_c2_v1` / `og_menu_pal_c2_v1`** now exposes **`Open Gate`** natively in **BOTH Stills Fn Menu AND Stills Custom Key** for instant 1-button switching in Stills mode:
     > **Flip to Stills -> 1 button press (Custom Key or Fn tile) -> Pick `Off 16:9` / `4K 3:2` / `5.7K 3:2` / `6.9K 2.4:1` -> Flip to Movie!**

---

## 3. Stills Fn Menu & Stills Custom Key Architecture (Ver. 2.01 Binary-Verified)

### A. Stills Fn Menu (`0x3e1a71c`, `Shooting > Image Quality/Rec`, Stills-Only)
- Sony's Fn Menu table (`0x3e1a1c0`, stride `0x40`: `4 B didx` + `20 cols x 3 B (Still, Movie, PB)`) **already contains `didx = 0x09a` at entry `[21]` (`0x3e1a71c`)** inside `Tab 0 Grp 0 (Image Quality/Rec)`.
- `vfn[257]` (`is_valid_fn_item`, `0x1b6e62c`) calls `vfn[351]` (`0x1b5d914` -> `leaf+0x70` = `og_cond()` -> returns `1`), then reads `*(u8*)(entry + 4 + col*3)` for Stills Fn (`0x1b`), `+5` for Movie Fn (`0x1c`), `+6` for Playback Fn (`0x1d`).
- **1-byte `pb_s0` patch:** `0x3e1a73b: 0x00 -> 0x01` (with 4 B guard on `0x3e1a71c == 0x09a`).
  - Enabled in **Stills Fn (`0x1b`) ONLY**; Movie Fn (`0x1c` @ `0x3e1a73c`) and Playback Fn (`0x1d` @ `0x3e1a73d`) stay `0x00`.
- **Non-Blank `70x60` Icon Verified:** Because our 4 rows have `0xffffffff` row icons (clean text-only menu rows), Fn Menu icon lookup `vfn[48]` (`0x1b6bc34`) checks `cmn w0, #1` and falls back via `0x1b6afe4 -> vfn[36] (0x1b638fc -> 0x1b63950)` to `LEAF_VA + 0x60 = 0x02004b57`. Verified directly in `image_02_32_IPSX.uxc` as a genuine **`70x60` (`flg=0xc0000000`, `1,706 B`)** Sony resource!

### B. Stills Custom Key (`0x3e3b0c4`, `Shooting > Image Quality/Rec`, Stills-Only)
- **Zero-Payload Custom Key Slot Donor (`Tab 0 Grp 0 slot[15]` @ `0x3e3b0c4`, stock `didx = 0x055`):**
  - `didx = 0x055` (`S&Q Frame Rate`) is hidden across all 20 body columns; its Custom Key slot at `0x3e3b0c4` has `didx = 0x055` followed by **268 consecutive zero bytes** (unused on every Sony camera model).
- **33-Screen-Registered Event Pair Donor (`mid = 0x04a = 74`, leaf `0x5a288a8`, `col9 = 0`):**
  - On a7C II Ver. 2.01, pressing an assigned Custom Key in Stills Live View only fires if the event ID is registered in Sony's shooting-screen handler tables (`0x50d0000..0x51a6cff`, identical to stock Stills `RAW File Type` `0x021600d7`, `dsqmenu` `0x021600a4`, and `shutter_mode` `0x021600c7`).
  - Donor `mid = 0x04a` (`74`, leaf `0x5a288a8`, hidden on a7C II `col9 = 0`, 0 refs across all Wave 1–6 modules) owns event pair **`(0x021600d9, 0x021600da)`** (`34996441`, `34996442`), which is **natively wired across all 33 shooting-screen handler tables** (`0x50df004 -> 0x524`, `0x50df69c -> 0x525`, `0x50dfd34 -> 0x526`, `0x50e03cc -> 0x527`, `0x50e9274 -> 0x3`, ... — literally 16 bytes after stock Stills `RAW File Type` `0x021600d7`!). Outside those 33 screen tables, `0x021600d9`/`0x021600da` appear ONLY in `event_array` (`0x3de0358/360 -> 74`), name table (`0x5849a40/50`), and dead leaf `0x5a288a8`.
- **Exact Custom Key Patches (Race-Free Apply & Reverse Putback):**
  - `pb_s0` guards: `0x3e3a0b8` (4 B, CK table header `== 6`), `0x3e3a0c8` (12 B, `Tab 0 Grp 0` header: `mgrp=0, title=0x200606e, cnt=28`).
  - `pb_s0` write #1: `0x3e3b0c4` (`0x00000055 -> 0x0000009a`, 4 B) — written **before** `col9` during apply (and restored **after** `col9` during reverse putback in `readcheck.c`), so `0x055` is never transiently enabled.
  - `pb_s0` write #2: `0x3e3b146` (`0x3e3b0c4 + 0x82`, 14 B): `00..00 -> 01 01 00 00 00 01 00 00 00 00 00 00 00 00` — enables Stills Custom Key types `{8, 9, 0xd}` **ONLY** (verified via `vfn[254]` `0x1b6e1c4`; Movie `{0xe, 0xf, 0x13}` & Playback stay `0`).
  - `pb_ds` write: `LEAF_VA + 0x18` (`0x5a43be0`, 8 B): `(0x20000001, 0x20000001) -> (0x021600d9, 0x021600da)` (existing `LEAF_VA + 0x10` guard shortened `16 B -> 8 B` for strict disjointness).
  - `pb_trees`: `(0x7603030, 34996441, 74, 154)` and `(0x7603030, 34996442, 74, 154)` alongside `(0x7602f70, 1545, 417, 154)`.
  - **Popup Screen `0xd4` Already Stock:** `LEAF_VA + 0x24 == 0x000000d4` (shooting-layer selector popup) and `LEAF_VA + 0xa0 == 0` (no callback override), verified via `vfn[34]` (`0x1b639f0`), `vfn[136]` (`0x1b64730`), `vfn[140]` (`0x1b5edc0`), and `vfn[73]` (`0x1b63ad4`).

---

## 4. Part 3 Feasibility: Adding More Open Gate Modes (e.g., 4:3 Anamorphic `5760x4224` or S35 4.6K `4608x3072`)

**Wave 6 Decision:** Keep the **4 silicon-proven, rock-solid modes** (`Off 16:9`, `4K 3:2`, `5.7K 3:2`, `6.9K 2.4:1`) in Wave 6, and preserve full headroom for Wave 7 once `@frontier-cinema-miner`'s Wave 7 sensor blueprints (`S35 4.6K 3:2 12-bit Open Gate 4608x3072` on IMX710 `col 13` and `NTSC 5.7K 4:3 Anamorphic 5760x4224 @ 23.98p` — see `WAVE6_FRONTIER_BREAKTHROUGHS.md` / `#127`) are built and silicon-verified (note also `#126`: `og_menu`'s `OG_AV_TBL` overlaps 58 byte spans of opt-in `bitrate_4k_pro_c2_v1`, so `--pro-bitrate` stays strictly gated to `--mode 4k` / `--mode menus-only`):

| Resource | Current Wave 6 Usage | Limit | Headroom | Expansion Capacity |
|---|---|---|---|---|
| `og_menu` L37 `.so` size | `51,776 B` (NTSC) / `51,784 B` (PAL) | `65,520 B` USB cap | `~13,736 B` | **+3 to +4 extra modes** (~3.4 KB/mode for split0/split1/av runs + 184 B row) |
| `og_menu` `pb_s0 / pb_ds / pb_ptr / pb_trees` | `7 / 32 / 12 / 3` | `PB_MAX = 64` | `57 / 32 / 52 / 61` | **+5 extra modes** (each extra Angle donor row `1544, 1543, ...` uses `+5 ds, +2 ptr, +1 tree`, strictly disjoint from `dsqmenu`'s `1551..1546`) |
| `og_multi_cp` Thumb-2 cave (`0xc2f400..0xc30000`) | `0xc2fe24` end (+ guard `0xc2ff00`) | `3,072 B` | `220 B` contiguous | **+2 extra modes** in `SyncRCCalc` / `YC pool` / `scaler_4u` |
| `og_multi_file` `libmpr.so` cave (`0x2e4700..0x2e4ab0`) | `864 B` | `944 B` (before `play57proxy @ 0x2e4ac0`) | `80 B` | Tightest bottleneck — switching `og_multi_resolver_v1.c` from chained `if/else` to a compact table fits **+2 extra modes** inside the existing 944 B cave |

---

## 5. Verification, Tests, & Dual-Deployed Artifact Checksums

### Verification Matrix (Wave 9 Hardened: Lock-Free RAM-Only `og_get`, CAS `og_commit` + DMM Retry, `0x02e1` Main Menu List, `dw[0..17]` Telemetry, 0 NVRAM)
| Check | `og_menu_c2_v1` (NTSC `0x8c0`) | `og_menu_pal_c2_v1` (PAL `0x880`) |
|---|---|---|
| **Wave 9 Lock-Free RAM-Only `og_get()` (0 DMM, 0 `/dev/mem`, 0 PCIe DMA)** | Donor `0x09a` (`LEAF+0x2a=1`) sits on Sony's MenuCache poll list (`~10 Hz`), previously storming DMM unit `0x192` (`count=1`, non-blocking) `22,420×` and returning `99 -> fallback 1` (`4K 3:2`). Wave 9 caches `libmpr_base` + `libsencore_base` once per boot and reads `*(const volatile u32 *)(lm_base + 0x459f00)` lock-free (`dmb ish`) in ~5 ns/call (**0 DMM/DMA**), while keeping full 2-register (`cpapp 0x00115780 == libmpr +0x459f00`) verification inside `do_switch_inner()` on `og_commit()`. | Identical |
| **Wave 9 Serialized `og_commit()` + DMM Unit `0x192` Retry Backoff** | Atomic Cortex-A53 ARMv8.0 LL/SC CAS (`__atomic_exchange_n(&d->busy, 1u, __ATOMIC_ACQUIRE)` / release; `0` ARMv8.1 LSE insns) prevents re-entrant switches (`busy_skip`), and `run_with_io()` retries `dmm_alloc(4096, &handle)` up to **15×** with `20 ms` `SYS_nanosleep` (max `300 ms`), tracking `dmm_retry` & `dmm_fail`. | Identical |
| **Wave 9 Main Menu Screen Fix (`LEAF_VA+0x20` `0x5a43be8`: `0x00d4 -> 0x02e1`)** | Splits `LEAF_VA+0x20` into a 4 B write (`0x000000d4 -> 0x000002e1`, `scr7001_1006_controller` standard ENTER-to-commit list screen, matching 57 stock Sony Stills leaves — eliminating scroll-tick live-commit thrash and cancel-revert!) + 4 B guard at `LEAF_VA+0x24` (`0x000000d4`, preserving Stills Main 1 `(1,19)` / Custom Key / Fn selector). | Identical |
| **Wave 9 Full Level 36 Telemetry (`-DPB_DATA_WORDS=18`)** | Preserves `dw[0..5]` (`staged, gets, commits, last, label, label_id`) and exposes `dw[6..17]` (`err, last_sm, last_alias, last_target, ok_cnt, fail_cnt, dmm_retry, dmm_fail, cp_raw, lm_raw, busy, busy_skip`) before `libmpr_base (+0x48)` / `libsencore_base (+0x50)` / `rec[] (+0x58)`, enforced by 21 `_Static_assert`s. | Identical |
| **Zero-NVRAM Guarantee (`0x02cf195c` `{0,1,2}` Limit Fix)** | **0 NVRAM writes!** Completely stripped `nvram_save()`, `OG_BKID_MODE` (`0x02cf195c`), `APPFW_BK_WRITE` (`0x165eb40`), `APPFW_BK_SYNC` (`0x35aa8c0`), `G_BK_WRITE`, `G_BK_SYNC`, and `"nvram_bkid"`. Verified 0 occurrences (text, LE/BE u32, and Capstone disasm of all 27 funcs / 2,120 insns) across all artifacts. Stock Ver. 2.01's `0x7e4d260` exclusion map (`VA 0x041d79a0`) only defines `count = 3` values `{0, 1, 2}` for `sid = 0x0584` (`0x02cf195c`); writing `3` (`6.9K`) causes a stock cold-boot SEGV in `run_exclusion` (`appFw + 0x2470f58`) on P/A/S/M/Auto! | Identical |
| Stills Visibility Proof (`appFw.so` `0x1b5e250`) | `LEAF_VA+0x28` (`0x5a43bf0: 0->1`) + rows `577/578/579` `+0x1c` (`0x5a1c5d4/68c/744: 0->1`) in RELRO `pb_ds` & embedded `block_rows` (`+0x20..+0x47` proven `u16 model_enable[20]` untouched) | Identical |
| CP `0x00115780` Cache Coherency & `libsencore.so` Resolution | SOLID `"BOOT"` `[3]` `L2=0x41f` Write-Back Cacheable RW -> `cached=1` post-DMA `sen_control_cache_cp(1, 0x00115780, 64)` mandatory + direct 8-word prologue-guarded `libsencore.so` (`0x00eda0/0x00efa4/0x13b9c/0x13d90`, `dlsym` fallback, `cc != NULL` required) | Identical |
| Host C Unit Tests (`test_og_menu_v1.c`, `-O2 -Wall -Wextra -Werror`) | **PASS** (6/6 suites: 16 transitions + 9 dsq ratios + 9 foreign refusals + 24 rollbacks + 100× zero-DMM/zero-DMA `og_get()`, CAS `busy_skip`, 5-retry transient & 15-retry exhausted `dmm_alloc`, full `dw[6..17]` telemetry) | **PASS** (6/6 suites) |
| PIC Block (`og_menu_block.c`, `-Oz -mcmodel=tiny -fPIE`, `0` ADRP, 0 `.data`/`.bss`/`.got`/`.rela`) | `22,880 B` (`22,138 B` code+tables + `736 B` rows; 27 funcs / 2,120 insns Capstone-audited: **0 NVRAM refs**, **0 ARMv8.1 LSE insns**), 4/4 `block_rows` `+0x1c=1, +0x1d=1, +0x32=1, +0xa8=0x3975` | `22,880 B`, 4/4 `block_rows` verified |
| PB Table Sizes (`<= PB_MAX 64`) | `s0=7, ds=37, ptr=12, tree=3` | `s0=7, ds=37, ptr=12, tree=3` |
| Real Ver. 2.01 `appFw.so` Stock Byte & `.rela.dyn` Audit | **100% stock match, 0 reloc overlaps** | **100% stock match, 0 reloc overlaps** |
| UXC `70x60` Icon Audit (`LEAF_VA+0x60 = 0x02004b57`) | **PASS** (`image_02_32_IPSX.uxc`, `flg=0xc0000000`, `70x60`, `1,706 B`) | **PASS** |
| `verify_og_multi_wave4.py` (17 `.so`s + stock + reloc + cross-suite + hygiene) | **100% PASS** | **100% PASS** |
| Exhaustive `appFw.so` Collision Audit (ALL 16 mode profiles) | **0 collisions** (W-W, W-G, G-W, Tree) | **0 collisions** (W-W, W-G, G-W, Tree) |
| USB ELF Cap (`<= 65,520 B`) & Dual-Deploy Bit-Identical Parity | **PASS** (max `52,304 B`, 100% identical) | **PASS** (max `52,304 B`, 100% identical) |

### Built Headers & Dual-Deployed `.so` Binaries (Wave 9 Pins — superseded by Section 6)

Headers (bit-identical in BOTH `a7cii-open-gate-test` and `a7cii-open-gate-kit-v1` `helper_pp/`):
- `expected_pb_og_menu_c2_v1.h` (`PB_N_S0=7, PB_N_DS=37, PB_N_PTR=12, PB_N_TREE=3, PB_MAX=64`)
- `expected_pb_og_menu_pal_c2_v1.h` (`PB_N_S0=7, PB_N_DS=37, PB_N_PTR=12, PB_N_TREE=3, PB_MAX=64`)

Design JSONs (updated in BOTH `designs/` dirs):
- `og_menu_c2_v1.json`, `og_menu_pal_c2_v1.json`

Dual-deployed identically to BOTH `a7cii-open-gate-test\...\helper_c2\` and `a7cii-open-gate-kit-v1\...\helper_c2\`:

| Binary | Size (B) | SHA-256 |
|---|---:|---|
| `libJit_c2_level36_og_menu_c2_v1.so` | `48120` | `75083514fa885aeda3eaef5217d97bff0a94081887eb65c369f37b9e15013f34` |
| `libJit_c2_level37_og_menu_c2_v1.so` | `52304` | `1d58c885f9f8b6f0d40a8da715b9f08427f40af2162794c4b65104080402f996` |
| `libJit_c2_level38_og_menu_c2_v1.so` | `50888` | `8b956900d7b899a830ee6e9a568c87a0ab32133c710d45a2adc66603a448f223` |
| `libJit_c2_level36_og_menu_pal_c2_v1.so` | `48120` | `c56a872f068ef74ee38583059b9832d6012bc35a5c776da0ef4f3f2fd6edb204` |
| `libJit_c2_level37_og_menu_pal_c2_v1.so` | `52304` | `95802c5bde400246cec1c1d0768896c7d92729edd0e59f4e729752dee4e3f8c3` |
| `libJit_c2_level38_og_menu_pal_c2_v1.so` | `50896` | `f20bfc9f103118513c2d5245b14e5a46d31160cc988048c9c369ed1e225593cf` |

### Source Files (in `tools/`)
- `tools/builders/build_og_menu_v1.py`, `tools/src/og_menu_block.c` (Wave 9 lock-free `og_get` + CAS `og_commit` + DMM retry + `dw[0..17]` + 0 NVRAM), `tools/tests/test_og_menu_v1.c` (6 suites intact); `og_menu_pool_ntsc.h` & `og_menu_pool_pal.h` are generated locally by `build_og_menu_v1.py` from your unpacked Ver. 2.01 firmware.

---

## 6. Wave 10 – Wave 12 Update: 6-Mode Menu, Coherent Aspect Routing & Playback Fixes

**Menu (`MENU > Shooting > Image Quality/Rec > Open Gate`, Stills; same Stills Main 1 / Fn / Custom Key shortcuts):**

| Visual row | Angle row | Label | Mode value | Raster & Framing |
| ---: | ---: | --- | --- | --- |
| 0 | `577` | `Off 16:9` | `0` | Stock `3840×2160` (`16:9`) |
| 1 | `578` | `4K 3:2` | `1` | `3840×2560` (`3:2`, native playback incl. `XAVC S-I`) |
| 2 | **`1538`** (`0x599e1a8`, Wave 11 exclusive donor) | **`4K 2.4:1`** | **`5`** | **`3840×1600`** (centered `1:1` FF/S35 crop, `2.4:1` LCD/EVF/HDMI framing, native Imola2 playback even w/ Proxy=OFF!) |
| 3 | `579` | `5.7K 3:2` | `2` | `5760×3840` (`3:2`, `300M`/`190M` + stock `16M` Proxy playback) |
| 4 | `1541` (`0x599e3d0`) | `5.7K 2.4:1` | `4` | `5760×2400` (centered `1:1` `2.4:1` crop + `2.4:1` framing + stock `16M` Proxy playback) |
| 5 | `1545` | `6.9K 2.4:1` | `3` | `6912×2880` (centered `1:1` `2.4:1` crop + `2.4:1` framing + stock `16M` Proxy playback) |

- **Wave 11 Playback & CinemaScope Fixes:**
  1. Restored **100% stock Sony `16.00M` 10-bit HEVC L4.1 (`0x7b`) Proxy** (`av-cam.bin` `0x3cf61c..0x3d041c`) so all `>4K` modes play back cleanly via `play57proxy_c2_v2` without violating `libmpr.so` L4.1 `hvcC`.
  2. Upgraded `200M` `XAVC HS 4K 4:2:0 10-bit` profiles (`0x3c341c`, `0x3c351c`) to **HEVC L5.2 High Tier (`0x9c`, max `240 Mbps`)** and matched `libmpr.so` `GetProfileId_HEVC` (`0x21f038`, `0x21f05c -> mov w0, #0x9c`) in `play2560_c2_v2`.
  3. Patched `avdec_og_c2_v2` `entry[1] @ 0xbfe2dc -> 4096×2560` so `XAVC S-I` All-Intra `4K 3:2` plays back natively.
  4. Added Stage-2 centered `1:1` square-pixel `2.4:1` crop in `og_multi_cp` (`0x4d4db0 -> 0x00c2ff10`, `156 B`, FF `7008×2920` & S35 `4608×1920`) and 3-family LiveView framing (`16:9` / `3:2` / `2.4:1`) in `og_menu_block.c` (`T=(0,90,640,300)`).
  5. Added atomic **`pending_alias` coalescing** inside `og_commit()` so rapid scrolling past `Off 16:9` (`577`) on `0x00d4` Fn/Custom Key popups never drops the final click.
- **Wave 9/10 invariants kept:** lock-free RAM-only `og_get()`, CAS `og_commit()` + 15×20 ms DMM retry, `0x02e1` ENTER-to-commit screen, `CID 0x3975`, `dw[0..17]` Level 36 telemetry, `0` ADRP, `0` LSE, **0 NVRAM writes**.

- **Wave 12 Coherent Aspect & Mode-Independent Playback Fixes:**
  1. **Zero Runtime `.text` Writes (`og_menu[_pal]_c2_v1`):** Dropped Stage 8 `.text` Line B (`0x001f9154`) writes completely because `sen_control_cache_cp(1, ...)` only invalidates D-cache + PL310 L2 (not CPAPP L1 I-cache). All LiveView (`OG_MODE_REG_CP 0x00115780`) and per-clip Playback (`PB_ASPECT_REG 0x001157d0`) aspect dispatch now runs coherently in `evffill_c2_v1` + `dsqmenu_c2_v2` `0x459f10` bridge (`play57proxy_c2_v2` probes every clip and resets `16:9` on `SetDecCloseParam`).
  2. **Mode-Independent `5.7K`/`6.9K` MP4 Parsing (`og_multi_file[_pal]_c2_v1`):** `og_tramp_stsd_w` (`0x220868`) & `og_tramp_prof_w` (`0x22247c`) accept `{7680, 6912, 5760}` unconditionally across all OG modes (even when `og_menu` is set to Mode 0, 1, or 5), paired with `play2560_c2_v2` `chk_h6` + `L6.0` HEVC + `Mp4Valid_4K` aspect and `play57proxy_c2_v2` width gates.

**Wave 12 pins (verify against `CUSTOM_PINS` in `apply_a7cii_suite.py`):**

| Level | `og_menu_c2_v1` (NTSC) | `og_menu_pal_c2_v1` (PAL) |
| ---: | --- | --- |
| 36 | `a787fad1223e80a2ea4efd9c0dcee718b9e16b13c4ec0fb2bf4c15daf58bebaa` (57,992 B) | `062f31d3573a0c50d7376dc9ebe2fa273d1388ed28b66902b7369fdb9eea728b` (57,992 B) |
| 37 | `c52a4abb04936f29265232f6f2db173468d5a04dbb97b09acaae874e39f29842` (62,648 B) | `473883a138b8dd3dbff27717711d009de127d9cda2b75a1e04ce9d7015ec8022` (62,648 B) |
| 38 | `1f413e7a281b0b60c8ab40fafcc64ff99f74c657807089ff40ed6297e8f6a113` (61,176 B) | `3d0975eb34857a44a70cbab5bd21934b00dac6c0a42cfbd6783d64c3a8b9982c` (61,176 B) |

**Verification:** `test_og_menu_v1.c` (NTSC & PAL) covers 6/6 suites (36 transitions + 19-step fault injection, 0 writes to `0x001f9140` forward & rollback). `audit_all_collisions.py` passes all 17 profiles. The QEMU smoke harness runs all 6 commits live + `0x459f10` PB aspect bridge + `0x3df8d40` walker invariant. Suite-wide numbers: [`WAVE10_FEATURES_AND_QEMU.md`](WAVE10_FEATURES_AND_QEMU.md#5-verification-summary-wave-12).
