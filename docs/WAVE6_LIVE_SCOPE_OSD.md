# Wave 6–12 — Live On-Screen 6-Mode Zero-Ghosting ARM64 NEON Cinema Scopes OSD (`scope_osd_c2_v1`)

**Target:** Sony ILCE-7CM2 (a7C II, Ver. 2.01)  
**Scope:** 100% volatile-RAM benign cinematography exposure scopes (0% flash/NAND/NVRAM writes, 0 `sen_dma_transfer(1, ...)` coprocessor writes, strictly excluding all commercial `LICENSE_TYPE_*` / DRM features).  
**Live-Silicon Telemetry Anchor:** `a7cii-open-gate-test/windows/camera_private/CT6_20261206T034613Z_level31_run_scope_probe_c2_v1/readcheck_result.txt`

---

## Executive Summary

Built, exhaustively host-tested, Capstone-audited, collision-verified across all 55 peer `appFw.so` headers, and byte-identically dual-deployed **`scope_osd_c2_v1`** (Levels **36** check, **37** apply, **38** graceful teardown & put-back — **Wave 9** upgraded with a **3-tier Hybrid Read-Only Uncompressed Movie YUV Source** (`VPH Ch0/Ch1` -> `AdamSequencer PRC` 4-slot ring `0x01211c90` -> `LC PRC` `0x0169d868`), contiguous multi-row DMA fast path (up to 6 rows/DMA), anti-zombie stale-frame wipe + partial-dirty False Color fix, native 16-bit `RGBA4444` blitter, lock-free atomic CAS `draw_state_B` UI wakeup, and full `dw[0..63]` Level 36 telemetry including `scope prc:`) — delivering **4 real-time on-screen cinema exposure scopes** controlled natively in-camera with zero code caves and zero permanent modifications:

| In-Camera Choice | Alias | Row VA (`appFw.so`) | Live OSD Output & Placement (`640×480` native `RGBA4444` `fmt=1` / `ABGR8888` `fmt=2`) |
|---|---:|---|---|
| **Off** *(default)* | `3166` | `0x59ea008` | **0 background DMA, 0 CPU overhead, 100% stock** |
| **Waveform** | `3167` | `0x59ea0c0` | Live `256×128` Luma Waveform Monitor (`0–100 IRE` + S-Log3 `41%` green / `94%` red graticules), translucent bottom-right `(376..631, 304..431)` above Sony HUD |
| **Vectorscope** | `1544` | `0x599e5f8` | Live `160×160` Chroma `Cb`/`Cr` Vectorscope with **123° Skin-Tone I-line** + 6 Rec.709 `75%` target boxes + `75%`/`100%` circles, bottom-right `(472..631, 272..431)` |
| **Histogram** | `1543` | `0x599e540` | Live `256×128` Luma Histogram with blue shadow-crush & red highlight-clip bars + S-Log3 `41%`/`94%` verticals, bottom-right `(376..631, 304..431)` |
| **False Color** | `1542` | `0x599e488` | **Wave 11 ARRI/CineAlta Exposure Key** (`640×196` → `640×392` `1:1` horiz, `2×` vert centered `y=44..435`): `<4%` Violet, `4–10%` Blue, `10–20%` Cyan, `38–44%` Emerald (18%/41% Grey), `51–57%` Salmon (+1 EV Skin), `78–87%` Yellow, `87–94%` Orange, `>=94%` Signal Red, **100% transparent neutral midtones (`alpha=0`)** so 60 fps live video passes through with zero lag + bottom-center **IRE Legend Bar** (`356×30`) |
| **IRE Spectrum** *(Wave 11)* | `1537` | `0x599e0f0` | **Full-Field 11-Band Stepped Topographic IRE Map** (`640×196` → `640×392`, zero continuous `y8` luma shimmer) + bottom-center **IRE Legend Bar**, HUD-underlay straight-alpha composited (`dst_hud OVER src_scope`) |

**Native On-Camera Access (Zero Collisions):**
- **Main Menu:** `MENU > Setup > Display Option > Cinema Scopes` — mounted on verified 100%-dead donor leaf `didx = 0x422` (`0x5a196d0`, `grp = 1045`, `sid = 0x7e9`, stock hidden `en9 = 0`), placed directly beneath `De-Squeeze Display` (`didx = 0x421`).
- **Custom Key Binding:** `MENU > Setup > Operation Customize > Custom Key/Dial Set. > Exposure/Color > Zebra Display` (`slot[2]` at `0x3e5f6f0`, count `0x3e5f4cc` `2 -> 3`, Stills+Movie key mask `[1,1,0,0,0,1,1,1,0,0,0,1,0,0]` matching `Zebra Display` & `dsqmenu`). Uses 100%-dead `en9 = 0` donor event pair `(0x021600db, 0x021600dc)` verified across **34 shooting-screen handler tables** (`0x50ef024..0x519f784`, `0x524..0x527`, `0x3..`) -> opens shooting-layer selector `0xd4`!

---

## 1. Live-Silicon Proof (`CT6_20261206T034613Z`) & 5 Mandatory Firmware Safety Audits

### 1.0 What Real a7C II Silicon Proved (`scope_probe_c2_v1`)
1. **`libObj.so` Pre-Swap Hook Exact Hit:** `libObj_base = 0x7f92cc9000`, `[*(libObj + 0x2ec900) + 0xc8] = 0x7f92e22d80` (`libObj_base + 0x159d80` — 100% exact).
2. **`OffBitmap` Exact Format & Dimensions (Wave 8 Binary + Silicon VMA Proof):** `magic = 0x00abcdef`, **`640 × 480`**, `rowpx = 640`, **`fmt = 1` = 16-bit `RGBA4444` (2 BPP, `R:4@12, G:4@8, B:4@4, A:4@0`, stride `rowpx * 2`, `614,400 B` inside `0x97000 = 618,496 B` VMA)**, `offbmp_virt = 0x7f61b5b100`, `offbmp_phys = 0x0438a16100`.
   - Verified in `libObj.so`: `BMP_PixelFormatToBytesPerPixel` (`0xf4494`, table `0x1f2ed0`) maps `fmt == 1 -> 2 BPP` and `fmt == 2 -> 4 BPP`; `0x1035c4..0x103640` & `libra::FormatInfo[7]` (`+0x27fab8`) confirm `fmt == 1` is `RGBA4444` (opaque Red `0xF00F` via `strh`) while `fmt == 2` is 32-bit `ABGR8888` (`0xFF0000FF` via `str`).
   - Wave 8 adds pure `wf_pack_rgba4444_from_abgr8888()` in `waveform_fc_core.{h,c}` and strict `fmt` dispatch in `blit_scope_to_offbitmap()` (`fmt == 1u` -> `u16 *` strictly bounded inside `w * h * 2 <= 614,400 B`; `fmt == 2u` -> `u32 *`; any other `fmt` cleanly refused with `offbmp_fail_reason = 9u` and `0` writes). Capstone confirms 15 `strh` stores in the compiled PIC block, eliminating the pre-Wave-8 `4 BPP` OOB `SIGSEGV` hazard completely.
3. **Uncompressed Live Video Frame (`VPH Ch0 @ 0x02269860`):** **`1440 × 1080`**, `wordlen = 0` (8-bit), **`DCD = 0` (100% UNCOMPRESSED)**, `y_phys = 0x083da80000` (`CP_DRAM_8G` -> CP `0x3da80000`), `output_dev = 2` (LCD), `dst = (40, 0, 640, 480)`, `+0x3c = 1`.
4. **Packed 8-Bit `UYVY` (`Cb, Y0, Cr, Y1`) Proven by Live `HEX y_sample64`:**
   `80 26 80 27 80 28 80 28 ... 80 29 80 2e 80 27 80 13`
   - Even bytes = `Cb`/`Cr` chroma (`0x80` = `128`, neutral); odd bytes = `Y` luma (`0x13..0x2e` = `19..46` = `7.5%..18.0%` IRE live dark-scene sensor values).
   - One uncompressed stream feeds **Luma Waveform + Chroma Vectorscope + Luma Histogram + False Color**!
5. **`appFw_sysmode = 4` = `USB / Mass Storage`** (not S&Q — fixed in `parse_scope_probe.py`), which pauses Movie Live View (`vph_cnt_delta = 0`). In Movie shooting (`sysmode == 3`), `VPH Ch0` updates at live framerate.

### 1.0b Wave 9 Live-Movie Uncompressed YUV Breakthrough & Anti-Zombie Render Fixes
Live telemetry on 10-bit Movie Live View proved why `VPH Ch0` alone stalled (`dcd=1, wordlen=1`, `DSTLV0` hardware DCD compression) and why Playback->Movie transitions froze stale False Color frames:
1. **3-Tier Hybrid Read-Only Video Source (`waveform_fc_core.{h,c}`, `scope_osd_block.c`):**
   - **Tier 1 (`VPH Ch0/Ch1`, `0x02269860`/`0x022698f8`):** Tried first whenever `dcd == 0` (exact post-ISP uncompressed `UYVY`).
   - **Tier 2 (`AdamSequencer PRC` 4-slot ring, `0x01211c90..0x01211e60`):** When `VPH` reports `DCD=1` in 10-bit Movie Live View, falls back cleanly to Sony's silicon-guaranteed uncompressed (`dcd=0`, `wordlen=0`, zero `PBL_DCE_IP`) 5-level `UYVY` pyramid (`widx` at `0x01211e50`, latest slot `(widx+3)&3`, `PRC_ADDR_TBL` `0x00cee6b0` uses identical 36-bit DRAM banks to VPH). Prefers **L1** (`320×180` 16:9 / `320×213` 3:2 Open Gate, exact `stride = canvas_w * 2 = 640 B`, zero padding) over **L0** (`640×360` / `640×426`, `1280 B` stride).
   - **Tier 3 (`LC PRC` descriptor, `0x0169d868`, `0x70 B`):** Identical 5×`0x10 B` level layout (`{u64 phys, u16 canvas_w, u16 h, u16 valid_w, u16 valid_h}`), with strict 64B-aligned bank/dimension validation before DMA.
2. **Contiguous Multi-Row DMA Fast Path:** Packs up to **`<= 3,840 B` per read-only DMA** (up to **6 contiguous rows/DMA** for `640 B/row` `PRC L1`), sampling all **180 rows** (16:9) in 30 DMAs or all **213 rows** (3:2 Open Gate) in 36 DMAs with `1 ms` yield every 4 DMAs — delivering 3×–6× sharper vertical detail in False Color and 57k+ pixel Waveform/Vectorscope with less IPC traffic than 32 rows of 1080p!
3. **Anti-Zombie Wipe & Partial-Dirty Double-Buffer Fix:**
   - On `consec_fail >= 3` (e.g., all sources refused), `active 1->0`, or mode change, atomically clears `ready_seq = 0, front_mode = 0, drawn_seq = 0`, arms `clear_ticks = 2`, and wakes UI so stale Playback/previous-mode buffers can NEVER be re-blitted over Live View.
   - `scope_hook_is_dirty` upgrades partial-dirty `stock != 0` redraws during False Color; `scope_hook_preswap` strictly gates on `active == 1 && rseq != 0 && fmode == cur_mode`; False Color uses translucent alpha `0xB0` (`a4 = 0xB` in `RGBA4444`) so underlying scene/HUD cues remain readable.

### 1.1 Audit 1 — `UYVY` Row Stride Verification (`cpapp-b.bin`)
- Disassembly of `VPH UpdateYuv` (`0x00bc5f18`), `VPH pack` (`0x00bc617e`), `0x006cfe7e`, `0x006e2f72`, `0x006d0294` confirmed the `0x98`-byte descriptor carries `(y_phys, width, height, dcd, wordlen)` with no explicit byte-stride field.
- `cpapp-b.bin @ 0x010f6048..0x010f62b0` display YC records show `(1440, 1080) -> (1472, 1080)` (`align_up(W*2, 128) = 2944 B`), whereas tightly packed 64B-aligned is `2880 B` and 256B-aligned is `3072 B`.
- **Zero-Guess Solution (`wf_detect_uyvy_row_stride`):** On the first textured frame for any `(width, wordlen)`, the worker reads ONE contiguous `<= 12 KB` block at `y_phys + 0` (row 0 always starts at offset 0) and computes adjacent-row vertical luma SAD across rows `0..2` for `{align64(W*2), align128(W*2), align256(W*2)}`. When separation exceeds `> 20%` and `>= width` margin, it locks the exact silicon stride (`stride_locked = 1`) and caches it in `state->detected_stride` (visible via Level 36 telemetry); on flat/capped frames it safely uses `align64(W*2)` and retries on textured frames.

### 1.2 Audit 2 — `libsencore.so` Thread-Safety, `u16` DMM Allocation Ceiling, & Latency Budget
- **`sen_dma_transfer` (`libsencore + 0x13d90`):** Disassembly confirmed 100% stateless, stack-local request struct, thread-safe OSAL `_Z20sen_control_cache_cpimj` + fresh `open("/dev/pcidma", O_RDWR)` -> `ioctl(0x40185001)` -> `close(fd)`. Safe on a detached background pthread!
- **Critical Hardware Limit & v2 Freeze-Proof Hardening (`_Z9dmm_allocjPj`, `libsencore + 0x00eda0`):**
  - Instruction `0x00ee88: strh w19, [x1, #0x14]` stores allocation size as **`u16`** (`<= 65,535 B`).
  - **v2 / Wave 7 Hardening (fixed live in-menu click freeze & live-view rendering):**
    1. `scope_commit` is 100% pure atomic (`s->mode = target; return 1u;` — Capstone-proven **0 `blr` / 0 `pthread_create` / 0 `dlsym` / 0 DMM / 0 syscalls** inside Sony's UI menu callback!).
    2. Worker spawns lazily ONLY inside `scope_hook_preswap` once the camera returns to Movie Live View (`is_live_scope_active() == 1`, `spawn_cooldown = 120` frames), explicitly setting **`PTHREAD_EXPLICIT_SCHED (1)` + `SCHED_OTHER (0)` + `sched_priority = 0`** (with automatic fallback to detached/default `pthread_create` + unconditional AArch64 `SYS_sched_setscheduler` `119` `SCHED_OTHER=0, prio=0` on worker entry) so it NEVER inherits Sony's real-time `SCHED_FIFO` UI thread priority and never fails to spawn.
    3. Direct prologue-guarded `libsencore.so` resolution (`_Z9dmm_allocjPj = 0x0000eda0`, `_Z8dmm_freej = 0x0000efa4`, `sen_dma_transfer = 0x00013d90` verified against 8-word prologues, falling back to `dlsym`) since `im.elf` / `appFw.so` lack `DT_NEEDED` on `libsencore.so`.
    4. Per-frame **`4,096 B` (`0x1000`)** DMM read buffer acquired and **released immediately before rendering/sleeping**, reading spans in `<= 3968 B` chunks (`worker_vph_read_chunk_ro`, Capstone-proven `dir == 0` READ-ONLY), with a Movie REC transition pause guard (`appFw + 0x7e54c38`: pauses & releases DMM cleanly during `rec_status in {1=START_PROCESSING, 3=STOP_PROCESSING, 4=START_PROCESSING_DELAY}`, running normally in steady `0=STANDBY` and `2=RECORDING`).
    5. **Zero `goto restart_worker` spin-loops**: gentle 16-row (WF/VS/Hist) or 32-row (False Color) DMA cadence with `1 ms` yield every 4 rows, `80–100 ms` inter-frame sleep, and `300–1000 ms` backoff on any transient DMM/IPC error.
- **Latency Budget (Zero UI Hitch):**
  - Background detached `SCHED_OTHER` worker runs completely off the 60fps UI thread.
  - Lock-free double-buffered `ABGR8888` `fb[2]` inside `1 MB` anonymous `state_mem` (`ui_reading_idx` guard + `dmb ish` release/acquire): the UI thread (`ops[+0x20]` / `ops[+0xc8]`) executes **0 DMA calls, 0 mutexes, 0 allocations** — only a **`< 0.15 ms`** write-only sequential store loop!

### 1.3 Audit 3 — `OffBitmap` Cache Coherency, Synchronous `GRM_gpermFinish`, & Wave 8 Lock-Free `draw_state_B` UI Wakeup (`libObj.so` + `appFw.so`)
- **Non-Cacheable `OffBitmap` Proven (`libObj + 0x108564..0x108570`):** `mov w0, #0x1002; movk w0, #0x10, lsl #16` -> `0x00101002 = O_RDWR | O_SYNC` passed to `open("/dev/mem")` (`0x0fee7c`) + `mmap(MAP_SHARED)` (`0x0feed4`). CPU stores (`u16` `RGBA4444` for `fmt=1` or `u32` `ABGR8888` for `fmt=2`) to `offbmp_virt` followed by `dsb sy` are **100% coherent with display hardware** with zero cache maintenance needed!
- **Zero-Arg Synchronous GPERM Fence Proven (`libObj + 0x1074c8`):** Calls `GpermMgr::getInstance()` (`0x106768`) -> `0x106ccc` (`GpermFinish(0, 0)`), blocking until all Sony UX GPERM hardware blits to `OffBitmap` complete before our write-only blit runs!
- **UI-Thread-Safe Static-Scene Dirty Hook & 2-FB Clean Wipe Proven (`libObj + 0x174de4..0x174e60`):**
  - `GraphicsEngine::drawFramebuffer` calls `0x163578` = `[*(libObj + 0x2ec900) + 0x20]` (stock `0x159c28`, `u32 fn(void)`). Returning `1` triggers `0x12e478` full-screen dirty redraw -> UX draw -> `0x1637bc` = `[*(libObj + 0x2ec900) + 0xc8]` (stock `0x159d80`, `void fn(void)` -> `PrepareSwap` -> `Fbrm::Swap`).
  - Hooking BOTH `ops[+0x20]` (`scope_hook_is_dirty`) AND `ops[+0xc8]` (`scope_hook_preswap`) guarantees live updates even on stationary/tripod scenes, zero flicker across double-buffered `OffBitmap`/`OnBitmap`, and a **`clear_ticks = 2`** 2-frame full-screen clean wipe erasing BOTH framebuffers when turning `Off`, switching scope modes, or opening Menu/Fn/Big6!
- **Wave 8 Lock-Free Atomic CAS `draw_state_B` UI Wakeup (`appFw.so` `0x179a148..0x179a464` & `0x1e4c4dc`):**
  - `appFw.so`'s UI thread (`0x179a4d4 -> 0x1799a04`) polls `osal_rcv_msg_tmo(..., 25ms)` (40 Hz) and enters `0x179a148`, skipping `0x1798f24 -> GraphicsEngine::drawFramebuffer` completely whenever `draw_state_A == 2` (`appFw + 0x5c1efe4`) && `draw_state_B == 3` (`appFw + 0x5c1efe0`) — starving `scope_hook_is_dirty` on quiet Movie Live View after the worker publishes `ready_seq = 1`.
  - `request_appfw_redraw()` validates all 7 instructions of `set_draw_state_B` (`appFw + 0x1e4c4dc`, ending in `ret`) and its GOT entry (`*(appFw + 0x5b884e0) == appFw + 0x5c1efe0`), then runs a **lock-free atomic CAS** lowering ONLY `draw_state_B` from `{2, 3} -> 1` (never overwriting `0`, never touching `> 3`, never touching `draw_state_A` so ScreenManager layout rebuild at `0x179a40c..0x179a428` is skipped and `0x1798f24 -> GraphicsEngine::drawFramebuffer` executes on the very next tick and resets `draw_state_B = 3` at `0x179a464`).
  - Called ONLY from `scope_worker_step` after publishing `ready_seq` when `!shutdown && !is_rec_transition() && is_live_scope_active(...)`, plus while `clear_ticks > 0` so 2-FB clean wipes drain immediately on Off/hide/L38 unload.

### 1.4 Audit 4 — Active-Screen Auto-Hide Guard (`appFw.so`) & Upgraded `dw[0..63]` Level 36 Telemetry
- `ScreenManager*` at `appFw + 0x75b1bb0` (verified from `GOT 0x5b54f38`), pure read-only mirror of `appFw + 0x1e4ba34` (prologue verified against 8-word Ver. 2.01 guard `G_SCRMGR`): checks layers `[+0x330/+0x338/+0x340]` -> active screen ID `[+0x348/+0x34c/+0x350]` (else `0x4b7`).
- Full Screen ID table audit (`appFw.so + 0x51f7810`, 1,208 descriptors, stride `0x60`): exactly 24 screens have `desc+0x30 != 0` (`1=LCD, 2=EVF`: `0..5, 7..20, 23..24, 225..226`). All 22 live-image screens (excluding only `7/8` For-Viewfinder Info) are covered by **`WF_LIVEVIEW_SID_MASK = 0x019FFE3Fu`** + `{225, 226}`, while `sid = 6` (`scr7286_0001`, Big6 Home) has `desc+0x30 = 0` (no live preview), confirming Big6 Home suppression is exact:
  - **ACTIVE (22 Movie LiveView screens):** `0..2` (`scr0132_*` All-Info), `3..5` (`scr7173_*` DISP), `9..11` (`scr7151_*` No-Info), `12..14` (`scr0077_*` Level/Hist), `15..20` (`scr0033_0002..4` & `_evf`), `23..24` (`scr7241_0001` & `_evf`), `225..226` (`scr7199_0001` & `_evf`) — **ONLY when `APPFW_SYSTEM_MODE == 3` (Movie)**.
  - **AUTO-HIDDEN (0 DMA, 0 blit, 2-FB wipe):** `6` (Big6 `scr7286_0001`), `7..8` (For-Viewfinder Info), `21..22` (`scr0075`), `147..151` (`scr7173_0006..8`), `177..180` (DISP menus), `486` (`scr7240_0001`), Menu (`0x2e1`/`0x2e5`), Custom Key Selector (`0xd4`), Playback, USB, Dialogs, `0x4b7`, plus Stills (`sysmode=2`), Playback (`1`), USB (`4`).
  - `scope_hook_is_dirty` also returns `1u` lazily whenever `active && worker_state == WORKER_STOPPED && spawn_cooldown == 0` so `PrepareSwap` fires immediately on Movie Live View entry even on a stationary scene, and continuously updates `last_sysmode`/`last_sid` telemetry whenever `cur_mode != OFF`.
- **Upgraded `dw[0..63]` Read-Only Level 36 Telemetry (Wave 9):** Preserves `dw[0..52]` verbatim (`scope telemetry:`, `scope worker:`, `scope diag:`) and appends `dw[53..63]` printed as **`scope prc:`** (`src`, `prc=WxH`, `phys`, `0x01a69c10` `cnt`, `0x01a6aeac` `mode`, `0x01761a34` `gate`, `cfail`, `wipes`, `rows`), all dumped by read-only Level 36 (`0 pwrite64`) as well as Level 37/38 `scope_osd_loader.c`.

### 1.5 Audit 5 — Zero-Collision Native Menu Leaf, Custom Key, & Safe Teardown / Cold-Boot
- **Donor Leaf:** `0x5a196d0` (`didx=0x422`, `grp=1045`, `sid=0x7e9`, `en9=0 -> 1`, `cnt=2 -> 5`, `scr1=0x4b7 -> 0xd4`, `ev=0x20000001 -> 0x021600db/dc`).
- **5 Choice Rows (all natively `icon=(0xffffffff, 0xffffffff)`):** Native `3166/3167` (`0x59ea008/0c0`) + free Angle donors `1544/1543/1542` (`0x599e5f8/540/488`, strictly disjoint from `og_menu`'s `1545` and `dsqmenu`'s `1546..1551`).
- **Runtime Labels (12 `kind=2` slots):** `"Cinema Scopes"`, `"Off"`, `"Waveform"`, `"Vectorscope"`, `"Histogram"`, `"False Color"` created lazily via guarded `libObj` `mktext` (`0x12459c`) + `inst` (`0x174f78`) + `impl` (`0x2ec9b8`), restored cleanly to stock `0x02xxxxxx` IDs on Level 38.
- **Level 38 Clean Teardown Order:** Signal `mode=0, shutdown=1, clear_ticks=2` -> poll `worker_state == 0` up to `500 ms` (worker unmaps & frees DMM and exits) -> sleep `50 ms` (2-FB OSD wipe) -> restore `libObj ops[+0xc8]` & `ops[+0x20]` -> sleep `50 ms` grace period -> reverse-restore `appFw` `pb_ds` (leaf count `5 -> 2` first!) -> `pb_ptr` -> `pb_trees` -> `pb_s0` (CK count `3 -> 2` first!) -> leave `code_mem`/`state_mem` mapped (0 UAF risk).
- **Power-Off / Unplug / Cold-Boot Safety:** 0 bytes written to flash/NAND/NVRAM; cold boot = 100% factory stock.

---

## 2. Deliverables, Verification Proofs & Exact SHA-256 Pins (Wave 9)

| Artifact | Verification / Audit Result | Size | Exact SHA-256 / Status |
|---|---|---:|---|
| `helper_c2/libJit_c2_level36_scope_osd_c2_v1.so` *(both `test` & `kit` identical)* | Level 36 Check: `DT_SONAME=libJit.so`, `.init_array=8 B`, `0` undef dynsyms, **Capstone-proven 0 `pwrite64` syscalls** (100% read-only + full `dw[0..63]` live telemetry incl. `scope prc:`!) | `32,704 B` *(<= 65,520 B)* | `1787bd61629302cf054b213339678cad8fa8efcf414394ce7c0afc55b7dc53cd` |
| `helper_c2/libJit_c2_level37_scope_osd_c2_v1.so` *(both `test` & `kit` identical)* | Level 37 Apply: atomic apply + read-back verify + full reverse rollback + `1 MB` `state_mem` (Wave 9 hybrid VPH/PRC Adam/LC, contiguous multi-row DMA, anti-zombie wipe, RGBA4444 + CAS `draw_state_B` wakeup + `dw[0..63]`) | `35,432 B` *(<= 65,520 B)* | `5619943f34a444a6e06209e23e70c0e75fb360f651b75f8b4e6f5bfa7e3b02dd` |
| `helper_c2/libJit_c2_level38_scope_osd_c2_v1.so` *(both `test` & `kit` identical)* | Level 38 Put-Back: graceful worker stop + 2-FB wipe + `libObj` restore + `50 ms` grace + reverse `appFw` restore | `35,576 B` *(<= 65,520 B)* | `f66625b822d7ab604a0212eacfd07083700db0bcbce76557dd89ef70f9fd8695` |
| Embedded PIC block (`pb_block` in `expected_pb_scope_osd_c2_v1.h`, both `helper_pp/`) | `18,152 B` (`17,220 B` code+tables + `920 B` rows; `0` ADRP, `0 B .data/.bss/.got`, `0` relocs, **Capstone-proven `sen_dma_transfer` `dir == 0` ONLY** on `worker_cp_read_ro` & `worker_vph_read_chunk_ro`, pure atomic `scope_commit`) | Wave 9 upgraded | Dual-deployed |
| `designs/scope_osd_c2_v1.json` *(both `test` & `kit` identical)* | Full machine-readable manifest (leaf, 5 rows, CK slot, `libObj` hooks, `draw_state_b_wakeup`, hybrid VPH/PRC, PIC entries, sites) | — | Dual-deployed |
| `waveform_fc_core.{h,c}` | 8-bit `UYVY` Waveform, Vectorscope (123° Skin-Tone + 6 Rec.709 targets), Histogram, False Color, `wf_pack_rgba4444_from_abgr8888()`, PRC Adam/LC descriptor parsers + bank/dim validators, stride verifier, `WF_LIVEVIEW_SID_MASK = 0x019FFE3Fu` + `225/226` | `0 B` `.data`/`.bss` | `0` undef syms; **164/164** host checks PASS (`test_waveform_fc_core.c`) |
| `scope_osd_block.c` + `test_scope_osd_v1.c` | Full host harness testing 3-tier VPH -> Adam PRC -> LC PRC fallback, contiguous multi-row DMA (180/213 rows), anti-zombie wipe (`consec_fail>=3`), partial-dirty False Color upgrade (`alpha=0xB0`), real `CT6_20261206T034613Z` VPH + `y_sample64`, canary-guarded `640×480×2` `RGBA4444` blit, lock-free CAS `draw_state_B` wakeup, `dw[0..63]` counters, pure atomic `scope_commit`, lazy `SCHED_OTHER` spawn, REC pause guard, 4 KB DMM cycle, auto-hide, L38 teardown | — | **169/169** host checks PASS (`-O2 -Wall -Wextra -Werror`) |
| `parse_scope_probe.py` | Fixed `sysmode=4 -> USB / Mass Storage`, `bpp=2/4`, UYVY luma/chroma split decoder, real CT6 fixture | — | **5/5** `--selftest` PASS + verified on live `CT6_20261206T034613Z` capture |
| `scope_osd_loader.c` + `build_scope_osd_v1.py` | End-to-end Ver. 2.01 stock verifier, host runner, PIC builder, Capstone & collision auditor, dual-deployer | — | **0 collisions across 55 peer `appFw.so` headers**; `audit_all_collisions.py` **16/16 profiles PASS** |

### Suite Integration Pins (Wave 12 — Zero-Ghosting `drain_wgt` `gx[0x310]` Fix + `PRC L1` Low-Latency RO DMA + ARM64 NEON Blit)
- **Wave 12 Root-Cause Ghosting & Latency Fixes (`libObj.so` + `scope_osd_block.c` + `waveform_fc_core.{h,c}`):**
  1. **100% Partial-Widget Ping-Pong Anti-Ghosting Fix (`0x167e18`/`0x173d50`/`0x173d6c`/`0x12e478`):** `Widget::invalidate` clears `gfxeng[0x310] = 0` without populating `DirtyRegion` until `drain_wgt` (`0x173d6c`) runs (previously allowing 82.4% of partial HUD widget frames to slip past `ops[+0x20]`). Wave 12 `gfxeng_drain_and_check_partial_dirty` drains `gx[0x310] == 0` BEFORE checking `DirtyRegion[cur_i].count`, upgrading 100% of partial widget updates to full `0x12e478` `640×480` `OffBitmap` clear, plus belt-and-suspenders `gfxeng_was_full_clear()` in `scope_hook_preswap`.
  2. **Low-Latency `PRC L1` RO DMA + ARM64 NEON Pipeline (`-O2 -fno-strict-aliasing -Wl,--gc-sections`):** Prefers `PRC L1` (`320×180`/`320×213`, `640 B/row` → **30–36 DMAs** for FC/Spectrum, **15–18 DMAs** for WF/VS/Hist — `3×–6×` fewer `/dev/pcidma` ioctls than `PRC L0`), `prc_cnt` duplicate-frame skip (`1` DMA), amortized VPH (`1/32`) & diag (`1/16`) probes, 128-bit NEON 64 B `scope_burst_copy`, 256-entry FC LUT, worker-thread NEON in-place `u16 RGBA4444` pre-pack (`vld4q_u8`/`vst2q_u8`), and 128-bit NEON `blit_vec8_rgba4444_under_hud` (`0` bus traffic on transparent midtones). Verified `test_waveform_fc_core` `462/462` + `test_scope_osd_v1` `181/181` (x86 + AArch64 Cortex-A53 NEON QEMU), `0` ADRP, `0` LSE, `dir=0` RO DMA, `dw[0..63]` preserved.

```python
    (36, "scope_osd_c2_v1"): "0a343b3bb321072e627b7478ec7dbfbab683e0e8457c7261877c59c8175392de",  # 59072 B
    (37, "scope_osd_c2_v1"): "7d8f742ba6fafad4d956ec554466f91b95aae647f8677f61e0cdb14a33e26353",  # 61824 B
    (38, "scope_osd_c2_v1"): "04ad87e64625d62dcb58286a5fb67a01eb7d82883d23ad10dd74f38579d0a7d1",  # 61960 B
```
