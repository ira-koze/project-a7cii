# Wave 23 Clean-Room Feature Reclamation Blueprints — Sony ILCE-7CM2 (`a7C II`, Ver. `2.01`)

> **100% Volatile RAM-Only | Zero NAND/NVRAM Writes | Zero `LICENSE_TYPE_*` Commercial License Touches | Zero Cosmetic Fakes**
>
> **Target Firmware**: Sony `ILCE-7CM2` Ver. `2.01` (`appFw.so` AArch64, `cpapp-b.bin` ARMv7 Thumb-2 @ `CP_BASE = 0x00108000`, `av-cam.bin` ISP/Video core, `libmpr.so`)
> **Audit Scope**: Deep binary reverse engineering beyond Sony's compiled-out stock IPC stubs for all 5 previously deferred feature groups. Every **TIER 1** and **TIER 2** blueprint below is backed by raw Ver. `2.01` disassembly, exact live hardware/DSP/API addresses, and collision-free RAM/cave layouts; every **TRUE HARD WALL** is proven down to the firmware/silicon boundary.

---

## 1. Executive Ranking Matrix

| # | Feature Group & Capability | Verdict | Real Hardware / Live API Mechanism | NVRAM / License Risk |
|---|---|---|---|---|
| **1** | **Spot: XS / Spot: XL & Custom Focus Area (`W × H`)** | **TIER 1 — BUILD NOW** | 4 surgical hooks in live `cpapp-b.bin` PDAF/CDAF ROI pipeline (`0x03a1eae`, `0x09a72e0`, `0x09a29b2`, `0x09fad10`) driven by volatile CP reg `0x00115840` + **1 hook** in `appFw.so` `0x251c34c` (`0x251c754`) scaling Sony's real white/green EVF/LCD/HDMI reticle & 52 touch/drag callers! | **0 NVRAM / 0 License** |
| **2** | **Finder / Monitor `Auto:1` / `Auto:2` + Anti-Chest-Trigger Debounce** | **TIER 1 — BUILD NOW** | **Major discovery**: `appFw.so` display decider `0x25fb690` (`0x48b1a10`) ALREADY contains distinct live `Auto:1` (`0x25fbb38`, LCD-open lock) and `Auto:2` (`0x25fbba8`, Always-Ready EVF) branches! Plus clean-room non-blocking 300–800 ms debounce hooking `EYE_CONTACT_ON` (`0x268cd88`) with raw sensor re-check (`0x2880d28`). | **0 NVRAM / 0 License** |
| **3A** | **Step Crop / Digital Teleconverter (`1.0×`–`2.0×` + Equiv-mm Badge)** | **TIER 1 — BUILD NOW** | Direct live Cetus IPC (`0x35358b8` -> `0x90030001`): `PID 0x40a2` (`SET_APSC_MODE`, lossless optical `1.5×` RAW+JPEG+Movie) + `PID 0x400f` (`SET_EZOOM_ON`) + `PID 0x408e` (`SET_DIRECT_ZOOM`) + `PID 0x409c` (`RESET_EZOOM`) for live `1.0×/1.25×/1.4×/1.5×/2.0×` Clear Image Zoom in Movie & JPEG/HEIF, plus live focal-length readback (`0x23d1e78`) for real-time equivalent-mm OSD badge. | **0 NVRAM / 0 License** |
| **3B** | **Product Showcase (Atomic AF Toggle + Auto-Restore)** | **TIER 1 — BUILD NOW** | Pure volatile RAM atomic preset via 6 100%-live Cetus IPC PIDs (`0x40e8`, `0x4102`, `0x4105`, `0x408c`, `0x4022/0x40f2`, `0x40b6`, `0x40a1`): Face/Eye Priority OFF + Wide/Center AF + Movie AF Speed `7` + AF Shift Sensitivity `5` with exact snapshot & restore on OFF (plus verified live `PID 0x4145`/`0x4067` Background Defocus hooks). | **0 NVRAM / 0 License** |
| **4** | **Pre-Capture / TimeShift (Native CP `TimeshiftQueueController`)** | **TIER 2 — HIGH-VALUE R&D** | **Major reclamation discovery**: Sony's ENTIRE native CP 500-node RAM ring-buffer engine (`0x01a444f4`/`0x01a45c70`), S1/AF-ON hooks (`TIMESHIFT_SETTING` `0x04b50c0`), async `RecStart/RecStop` (`0x0474fac`/`0x0475014`), RAM `[DELETE]`-before-SD dequeuer (`0x047a418`), and live Sequences `8/0xd/0xe/0xf` ARE 100% COMPILED & WIRED in `cpapp-b.bin`! Earlier `precap_cp_c2_v1` failed because it only flipped `[0x01a5317c]=1` while leaving config bytes `0x01a53495..0x01a53497` (`start_s1`, `start_af_on`, `mode`, `duration`) at `0`! Needs 1 bench test to verify `[0x01a53497]` units, 33MP DMM burst headroom, and AP callback hygiene. | **0 NVRAM / 0 License** |
| **5A-AP** | **Tripod Multi-Shot JPEG Stack NR (AP NEON via `stills_fx_core.h`)** | **TIER 2 — NICHE R&D** | Reuses proven Wave 19 multi-threaded NEON JPEG decode/encode pipeline hooked on `RecordStill` (`0x34d40f0`) for 4-frame static/tripod JPEG-only (M/S size or streaming tile) noise averaging. **NOT** handheld Composite RAW NR. | **0 NVRAM / 0 License** |
| **5A-CP** | **Composite RAW NR (CP Multi-Frame RAW Align & Merge)** | **TRUE HARD WALL** | Completely stripped from `cpapp-b.bin` & `av-cam.bin` (0 multi-frame RAW alignment/merge DSP code; only vestigial `MULTI_SHOT_NR_LEVEL` `[+0x318]` check at `0x0476e6a`). AP-side 14-bit `.ARW` multi-shot decode/align/merge/re-encode blocked by RAM (`264 MB–1.05 GB`), Sony ARW2/LJ92 codec, and Cortex-A53 CPU walls. | N/A — Hard Wall |
| **5B** | **16-bit HDMI RAW External Output** | **TRUE HARD WALL** | **5-Layer Compile-Time & Platform Wall**: (1) `PID 0x4092` deleted from `cpapp-b.bin` Cetus table `0x010fab8c`; (2) `VdfDisplayCmdSetRawOut` (`0x006c935c`) gated off by `[0x010f54c4] == 0x07` (bit 4 `0x10` = `0`); (3) `av-cam.bin` has **0** `SetRawOut`/`0x2001:0xf010`/HDMI-RAW packer code; (4) `HDMITX` driver lacks 16-bit RAW pixel encoding & Atomos/BMD VSIF TX; (5) `/usr/sabin/dcv_psf_table_movie_hdmiraw.bin` & DMM RAW-out pools absent. | N/A — Hard Wall |

---

## 2. Collision-Free Wave 23 Volatile Memory & Cave Budget

All Wave 23 hooks and registers respect the established Wave 15–22 Memory Map (`MEMORY_MAP_AND_VERIFICATION.md`):

### 2.1 `cpapp-b.bin` Volatile RW Registers & RX Cave
- **Existing used BOOT RAM**: `0x00115780` (`OG_MODE_REG`), `0x001157c0/d0` (`DSQ_REG`/`PB_ASPECT_REG`), `0x00115800` (`XPAN_REG`).
- **Free contiguous BOOT RAM (`1,984 B`, Normal Cacheable RW, `AP=Priv RW`)**: `0x00115840..0x00115fff`.
  - **`0x00115840..0x0011587f`** (64 B cache line): **`W23_AF_BOX_REG`** (Group 1 — Custom/XS/XL PDAF/CDAF ROI control block; clean with `sen_control_cache_cp(1, 0x00115840, 64)` after AP->CP DMA write; auto-replayed by `cp_wake_heal`).
  - **`0x00115880..0x001158bf`** (64 B cache line): **`W23_TIMESHIFT_REG`** (Group 4 R&D — desired `enable`, `start_s1`, `start_af_on`, `mode`, `pre_rec_val` shadow for wake-heal replay onto `0x01a5317c` & `0x01a53495..0x01a53497`).
- **Free `cpapp-b.bin` RX Cave**:
  - `0x00c2fef8..0x00c2ffab` (`180 B` FREE, always clear even when opt-in Lab `0x0820` drivers occupy `0x00c2f5c0`) — sufficient for Group 1's 4 compact Thumb-2 veneers (`~148 B` total!) or place in `0x00c2f5c0..0x00c2f700` when Lab `0x0820` is inactive.

### 2.2 `appFw.so` RX Cave & Level 37 Anonymous `mmap` PIC Blocks
- **Free `appFw.so` RX Cave (`0x1656500..0x16565ff`, `256 B` FREE)**:
  - `0x1656500..0x165654f` (`80 B`): Group 1 AF reticle override trampoline (`0x251c754` -> `0x1656500`, reads volatile shared `AF_OSD_REG` pointer in L37 PIC data block).
  - `0x1656550..0x165659f` (`80 B`): Group 2 Finder/Monitor decider hook (`0x25fbaf4` -> `0x1656550`, redirects `Auto`/`Auto:1`/`Auto:2`/override) + `EYE_CONTACT_ON` (`0x268cd88`) debounce trampoline (`0x16565a0..0x16565ef`, `80 B`).
- **Menu UI & Business Logic (`0 B` RX cave)**: All new Cinema Lab sub-menus (Group 1 Custom AF Area, Group 2 Finder/Monitor Pro, Group 3A Step Crop, Group 3B Product Showcase, Group 4 Pre-Capture Lab) run inside anonymous RWX `mmap` Level 37 PIC blocks mounted on unused `en9=0` donor menu leaves — identical to `cinema_lab_block.c` and `film_recipes_block.c`.

---

## 3. Group 1 — Spot: XS / Spot: XL & Custom Focus Area (`W × H`) — **TIER 1**

### 3.1 Why Earlier Audits Stopped Short — And What Is Really Live
Earlier audits stopped at `GetCustomW` (`0x099c782`) / `GetCustomH` (`0x099c792`) having 0 consumers and table `0x0165cf50` containing only `Zone`, `Spot L`, and `Spot M` (`Spot S = M >> 1`). Tracing every downstream consumer of `0x0165cf50` reveals the **actual live hardware PDAF/CDAF ROI programming pipeline** in `cpapp-b.bin` AND the **exact live reticle + touch-drag pipeline** in `appFw.so`.

### 3.2 Exact `cpapp-b.bin` AF DSP Coordinate Architecture (Verified)
- **Coordinate grid**: Signed `[-256, +256]` (`512 × 512` normalized frame).
- **Live RAM table `0x0165cf50`** (`0x44` B, initialized once by `0x0994ca0`, returned by `0x0994dcc`):
  - `+0x2c / +0x2e`: Zone (`75 × 104`)
  - `+0x30 / +0x32`: Spot L (`39 × 44`)
  - `+0x34 / +0x36`: Spot M (`23 × 31`)
  - Spot S = `Spot M >> 1` (`11 × 15`)
- **CRITICAL SAFETY INVARIANT — DO NOT BLINDLY MUTATE `0x0165cf50`!**
  - Disassembly of `0x098fef6` and `0x09f01f6` proves they compute `(L_W * L_H << 8) / M_W / M_H` (division by `M_W` & `M_H` — mutating `+0x34/+0x36` risks zero-divide or corrupted subject-size normalization!).
  - Furthermore, Zone/Center clamping at `0x09a0700`, `0x09a2aba`, and `0x09d80dc` directly reads `+0x30/+0x32` (`Spot L`).
  - **Safe Design**: Leave `0x0165cf50` 100% stock! Intercept only the 4 live Spot ROI computation chokepoints below, guarded by volatile CP register `W23_AF_BOX_REG @ 0x00115840`:

```c
typedef struct __attribute__((aligned(64))) {
    uint32_t magic;      /* 0x58424641 = 'AFBX' (0 = OFF, 100% stock passthrough) */
    uint16_t mode_mask;  /* bit 0: override Spot S, bit 1: Spot M, bit 2: Spot L */
    uint16_t flags;      /* bit 0: custom WxH active */
    uint16_t box_w;      /* CP 512-grid width, clamped to [6 .. 240] */
    uint16_t box_h;      /* CP 512-grid height, clamped to [6 .. 240] */
    uint16_t sat_w;      /* satellite plane width (default max(3, box_w / 2)) */
    uint16_t sat_h;      /* satellite plane height (default max(3, box_h / 2)) */
    uint32_t pad[12];
} w23_af_box_reg_t;      /* @ CP RAM 0x00115840 */
```

### 3.3 The 4 Exact `cpapp-b.bin` PDAF/CDAF Chokepoints

| # | CP VA | Live Function Role | Downstream Hardware Consumer | Exact Hook Behavior |
|---|---|---|---|---|
| **1** | **`0x03a1eae`** | 6-plane PDAF/CDAF Spot ROI builder (dispatches to `0x994e66` L / `0x995048` S / `0x3a25ec` M) | `0x9a741e..0x9a744c` copies Plane 1..3 `(W, H)` directly into live AF hardware eval block **`0x0165d1e8 + 0x88..0xa0`**; `0x9957dc` -> `0x3a3990` + `0x99581e` writes `u8` `(X, Y, W, H)` into **`0x01b1602c`** (clamped `<= 0xff` at `0x3a3ce0..0x3a3d46`)! | When `magic == 'AFBX'` and current Spot size matches `mode_mask`, substitute `(box_w, box_h)` for primary plane and `(sat_w, sat_h)` for satellite planes. Clamping `[6..240]` guarantees `u8` fit (`<= 255`) and non-zero satellite planes (`>= 3`). |
| **2** | **`0x09a72ee` / `0x09a732e`** | Center-coordinate edge clamp inside `0x09a72e0` (`[-255 + W/2, +255 - W/2]` & `[-252 + H/2, +252 - H/2]`) | Prevents PDAF/CDAF window from overflowing sensor bounds when user drags an XL or Wide/Tall bar to frame edges. | Substitute `max(L_W, box_w)` and `max(L_H, box_h)` into the half-width/half-height margin check. |
| **3** | **`0x09a2b1a`** | Subject/Face-in-Spot intersection filter inside `0x09a29b2` (converts 512-grid to `640×480` at `0x9a2b2a..0x9a2c48`) | Determines whether a detected face/eye/subject lies inside the user's Spot box. | Override `(r4, r0)` (`W, H`) with `(box_w, box_h)` when active so subject-in-spot matches the real AF box. |
| **4** | **`0x09fad10`** | Tracking lock containment tolerance (reads `0x01abbf16`, called by `0x9d9ec8`, `0x9db7f0`) | Controls initial Tracking-Spot capture radius when user activates Tracking Spot. | When `mode == 3` and `magic == 'AFBX'`, write `(box_w, box_h)` into `(*r5, *r0)`. |

### 3.4 Exact `appFw.so` Live Reticle & Touch-Bounds Matching (1 Single Hook!)
- **`0x251c34c`** (`model::get_focus_area_frame_offset_osd`) reads Sony's static OSD half-size table at **`0x48c1088`** (`3 aspects × 6 sizes × 10 s32`) and writes `halfW` to `*[x29, #0x78]` (`x4` arg) and `halfH` to `*[x29, #0x70]` (`x5` arg).
- **Bonus proof from `0x48c1088`**: Sony's Ver. `2.01` `appFw.so` ALREADY carries stock `XS` and `XL` half-pixel OSD entries (on `640×480` coordinate canvas):
  - Aspect 0 (`3:2`): `S = 19×19`, `M = 34×30`, `L = 49×41`, **`XS = 14×16`**, **`XL = 79×64`**!
  - Aspect 1/2 (`16:9`/`4:3`): `S = 19×17`, `M = 34×27`, `L = 49×37`, **`XS = 14×14`**, **`XL = 79×58`**!
- **`0x251c34c` has ONLY 2 callers in the entire 100 MB `appFw.so` binary**:
  1. **`0x251e148`** (`0x251e110` -> `0x251e1b8`, 52 UI touch/drag/clamp callers) — automatically updates touch-AF drag bounds!
  2. **`0x25cf028`** — writes `2 * halfW` to `0x288fcc4` (volatile prop `0x2246`) and `2 * halfH` to `0x288fcec` (volatile prop `0x2247`, via RAM property transaction `0x250bb00 -> 0x36830a8`, **0 BKID/NVRAM writes**!). These two properties are read directly by Sony's native live `AFFrame` widgets (`0x1e6bb2c`, `0x1f65800`, `0x1fea0c4`) on LCD, EVF, AND HDMI!
- **Hook Plan**: Single 4-byte branch at epilogue `0x251c754` -> `0x1656500` (`~56 B` in free RX cave). When `AF_OSD_REG.magic == 'AFBX'` and current focus area is Spot, overwrite `*out_halfW` and `*out_halfH` with `(osd_half_w, osd_half_h)` computed as `halfW = round(box_w * 320 / 512)`, `halfH = round(box_h * 240 / 512)` (clamped to `[10..200]` half-px). Trigger an immediate live reticle refresh by calling `0x25cf028`'s parent notifier or toggling Spot position ±0.

### 3.5 Ready-to-Ship Cinema Lab Presets (All True Hardware PDAF/CDAF + Reticle!)

| Preset | CP Grid (`W × H`, 512-grid) | Satellite (`W × H`) | OSD Reticle Half-Px (`640×480`) | Use Case |
|---|---|---|---|---|
| **Stock (OFF)** | Stock `S/M/L` (`11×15` / `23×31` / `39×44`) | Stock | Stock `19×19` / `34×30` / `49×41` | 100% factory behavior |
| **Spot: XS (Pinpoint)** | **`8 × 10`** | `4 × 5` | **`14 × 16`** (Sony stock XS!) | Macro, eyes behind glasses/branches |
| **Spot: XL (Large Zone)** | **`64 × 68`** | `32 × 34` | **`79 × 64`** (Sony stock XL!) | Fast action, birds, handheld video |
| **Tall Vertical Bar** | **`18 × 140`** | `9 × 70` | **`22 × 120`** | Portraits, standing subjects, gimbal pans |
| **Wide Cinema Bar** | **`160 × 22`** | `80 × 11` | **`160 × 22`** | Horizon/road tracking, anamorphic/scope |
| **Custom `W × H`** | User step `8..224` × `8..224` (step 8) | `max(4, W/2) × max(4, H/2)` | Scaled exact to sensor ROI | Full Sony a9 III / a1 II Custom Area parity! |

---

## 4. Group 2 — Finder / Monitor `Auto:1` / `Auto:2` & Eye-Sensor Pro — **TIER 1**

### 4.1 Major Correction to Earlier Audits — `Auto:2` IS ALREADY LIVE IN `appFw.so`!
Earlier audits only examined `0x2670edc` (jump table `0x48b1f48`, manual toggle sequence `FUNC_toggle_set_finder_monitor_sel_seq`), where indices `0/1/2` merge into `0x2670f2c`. Disassembling the **actual live display output decider** **`0x25fb690`** (jump table **`0x48b1a10`**, base `0x25fbb14`) proves that Sony left **BOTH** `Auto:1` and `Auto:2` completely implemented and distinct:

- **Inputs read by `0x25fb690`**:
  - `w25`: Current `finder_monitor` mode enum (`0 = Auto`, `1 = Auto:1`, `2 = Auto:2`, `6 = Viewfinder`, `7 = Monitor`).
  - `w20`: `0x2863954` (`prop 0x391` = `eye_contact_state`, `1` = eye at EVF).
  - `w22`: `0x289cc00` (`prop 0x3213` = `LCD_CLOSED` facing body).
  - `w21`: **`0x28638b4`** (`prop 0x38d` = **`vari_angle_LCD_open`**, non-zero when vari-angle screen is flipped out sideways!).
  - `w24`: `0x2862468` (camera state mask checked against `0x7ba`).
- **Live Jump Table `0x48b1a10` (`0x25fbaf4..0x25fbbc8`)**:
  - **Cases `0` (`Auto`) & `1` (`Auto:1`) -> `0x25fbb38`**:
    - If `w20 != 1` (no eye): `0x25fbb94` -> `'Enable LCD'` (returns `1`).
    - If `w22 == 1` (LCD closed): `0x25fbb48` -> `'Enable EVF'` (returns `0`).
    - **`0x25fbb74: cbnz w21, #0x25fbb94`**: When vari-angle LCD is flipped out (`w21 != 0`), forces `'Enable LCD'` (blocks EVF auto-switch!).
  - **Case `2` (`Auto:2`) -> `0x25fbba8` (DISTINCT LIVE CODE!)**:
    - `0x25fbba8: cmp w20, #1; b.ne #0x25fbb94; b #0x25fbb48`
    - Checks **ONLY** `eye_contact_state` (`w20`), completely ignoring `w21` (`vari_angle_LCD_open`) — switches to EVF immediately **even when the vari-angle LCD is flipped out**!
  - **Case `6` (`Viewfinder`) -> `0x25fbbb4`**: `w20 == 1 -> EVF`, else `None of display enabled` (`0x25fbbbc`).
  - **Case `7` (`Monitor`) -> `0x25fbb94`**: Always `'Enable LCD'`.

### 4.2 Exact Live Proximity & Vari-Angle Event Handlers
| Symbol / Role | `appFw.so` VA | Event / Prop ID | Behavior |
|---|---|---|---|
| `EYE_CONTACT_ON` wrapper / body | `0x268ce98` / **`0x268cd88`** | Event `0x3936` | Sets `0x2863954 = 1`, updates `PRM_display_output` (`0x287ffb8` `prop 0x1615`), calls **`0x268a554`** (`apply_display_switch`). |
| `EYE_CONTACT_OFF` wrapper / body | `0x268d024` / **`0x268cf14`** | Event `0x3937` | Sets `0x2863954 = 0`, calls `0x268a554`. |
| `PANEL_VALI_ANGLE` open / close | `0x268d0a0` (`0x268d144`) / `0x268d1c0` | Event `0x3938` | Updates `0x28638b4` (`prop 0x38d`), calls `0x268a554`. |
| Raw Hardware Eye Contact Getter | **`0x2880d28`** | `prop 0x166b` | Live unlatched hardware proximity state from CP `[EYESENSOR]`. |
| Raw Vari-Angle Switch Getters | `0x2880d78`, `0x2881d8c` | `prop 0x166d`, `0x16d4` | Live physical hinge/rotation switch states. |
| CP `[EYESENSOR]` Hardware Driver | `cpapp 0x0bc8d50..0x0bc9960` | `int_eye_det_gpio`, RAM `0x0226a04c..0x0226a0b0` | Hardware proximity interrupt & polling tick (`0x0bc98f6` mod `0x64`, threshold compare `0x0bc92a4..0x0bc92be` against `0x00e4e1c0`/`0x0112a880`). |

### 4.3 Clean-Room Implementation Architecture (Zero NVRAM, Zero Permanent-Lock Bug!)
We implement a **Finder / Monitor Pro** Cinema Lab leaf with **2 compact `appFw.so` hooks** (`160 B` total in free cave `0x1656550..0x16565ef`, **0 CP patches needed!**):

1. **Hook A — Display Decider Override (`0x25fbaf4` -> `0x1656550`)**:
   - Reads volatile `g_evf_mode` from our L37 PIC data block:
     - `0 = Stock (Auto:1 — LCD-Open Lock)`: Passthrough stock `w25` (`0x25fbb38` suppresses EVF when LCD is flipped out).
     - `1 = Auto:2 (Always-Ready EVF)`: Substitutes `w25 = 2` so `0x25fbaf4` dispatches directly to Sony's native `0x25fbba8` branch (EVF switches immediately even with LCD open!).
     - `2 = Anti-Chest-Trigger Debounce (300ms / 500ms / 800ms)`: Uses Hook B below (combinable with either Auto:1 or Auto:2!).
     - `3 = LCD-Only Lock (Disable Eye Sensor)`: Substitutes `w25 = 7` (instant one-click studio/gimbal lock without writing NVRAM or touching Sony Setup menus).
2. **Hook B — True Non-Blocking Edge-Trigger Debounce (`0x268cd88` `EYE_CONTACT_ON` + `0x268cf14` `EYE_CONTACT_OFF`)**:
   - **CRITICAL ENGINEERING RULE**: `0x268cd88` (`EYE_CONTACT_ON`) is **edge-triggered** (fires ONCE when an object approaches the EVF). Simply dropping `0x268cd88` without a timer would permanently prevent EVF activation until the user pulls away and retries!
   - **Correct Architecture**:
     - When `debounce_ms > 0` and `0x268cd88` fires: increment monotonic `g_eye_seq`, record `g_eye_pending = 1`, suppress the immediate call to `0x268a554` (`apply_display_switch`), and signal a lightweight sleeping worker thread in our L37 PIC block (1 `nanosleep(debounce_ms)` wakeup — zero CPU polling while idle!).
     - If `0x268cf14` (`EYE_CONTACT_OFF`) fires before `debounce_ms` elapses (accidental chest/strap brush!): increment `g_eye_seq`, clear `g_eye_pending = 0` — the timer wakes, sees sequence mismatch, and does nothing. **Rear LCD never flickers!**
     - If `debounce_ms` elapses with `g_eye_seq` unchanged AND live raw hardware sensor `*(uint32_t*)0x2880d28() == 1`: commit `eye_contact_state` (`0x2863954`) and invoke `0x268a554` (dispatched safely via `appFw.so` UI message queue / `0x268ce98` re-entry bypass flag so it executes strictly on Sony's main UI thread!).

---

## 5. Group 3 — Step Crop (`1.0×`–`2.0×`) & Product Showcase — **TIER 1**

Both features require **0 binary patches to `cpapp-b.bin`** and **0 RX cave bytes in `appFw.so`**! They run 100% from a Level 37 anonymous `mmap` PIC block using Sony's **verified live Cetus IPC dispatcher** `0x35358b8(0x90030001, pkt, 0xc, 0, 0, 0)` (the exact battle-tested transport already used in `film_recipes_block.c`, producing **0 NVRAM writes**).

### 5.1 Group 3A — Step Crop (Digital Teleconverter `1.0× / 1.25× / 1.4× / 1.5× / 2.0×`)

#### Verified Live Ver. `2.01` Zoom & Crop Cetus IPC APIs
While Sony's stock `MID 0x16d` (`Step Zoom Magnif.`) rows are disabled (`vis=0, enum=0xffffffff`), the **underlying live optical crop and Clear Image Zoom IPC handlers are 100% LIVE in BOTH `appFw.so` and `cpapp-b.bin`**:

| Cetus PID | Name | `appFw.so` Sender / Wrapper | `cpapp-b.bin` Live Handler & Check | Live CP Target State | Mode Coverage |
|---|---|---|---|---|---|
| **`0x40a2`** | `PID_SET_APSC_MODE` | `0x3545404` (param conv `0x3524abc`, `MID 0x0af` `fn80 0x1bf51dc` `prop 0x591`) | **`0x035858c`** (chk `0x036249c`) | Lossless optical **1.5× APS-C / Super35** sensor crop | **Stills RAW, RAW+JPEG, JPEG/HEIF, AND Movie!** |
| **`0x400f`** | `PID_SET_EZOOM_ON` | `0x34cd5c8` -> **`0x3541a54`** (conv `0x35281d0`) | **`0x0354d50`** (chk `0x035db28`) | Writes `ezoom_mode`, `ezoom_rate` to **`[0x0165a720 + 0xb10/b14/b15]`** | **Movie (all codecs) & Stills JPEG/HEIF** (`1.0×..2.0×` Clear Image Zoom; `1.0×..4.0×` Digital Zoom) |
| **`0x408e`** | `PID_SET_DIRECT_ZOOM` | `0x34ce2b0` -> **`0x353f174`** (`0x353f180`) | **`0x08db1f4`** (chk `0x0361950`) | Writes exact 32-bit zoom target to **`[0x0165a720 + 0xb4c]`** + bumps seq byte `[+0xb50]` | **Direct one-click exact step jumps** (`1.0× -> 1.25× -> 1.4× -> 1.5× -> 2.0×`)! |
| **`0x409c`** | `PID_SET_RESET_EZOOM_MAG` | `0x354331c` | Live in `0x10fab8c` | Resets Clear Image / Digital Zoom cleanly back to `1.0×` | Instant reset on `1.0×` or exit |

#### Exact Live Focal-Length Readback for Equivalent-mm OSD Badge
Disassembly of `translator_string_content_info_focal_length::translate` (`appFw.so` **`0x23d1e78..0x23d1fc4`**) proves exact live lens focal-length fields in `appFw`'s model struct (`x3`):
- **Interchangeable E-mount lens (`[x3 + 0x4360] == 0`)**:
  - Enable flag: `u8 [x3 + 0xbf4]`
  - Focal length numerator / denominator: `u32 [x3 + 0xbf8]` / `u32 [x3 + 0xbfc]` -> `focal_mm = num / den`
- **35mm-equivalent / Zoom lens (`[x3 + 0x4360] == 1`)**:
  - `u32 [x3 + 0x2da8]` / `u32 [x3 + 0x2dac]` (or `[x3 + 0x3278]` / `[x3 + 0x327c]` multiplied by `f64 [0x41af2f8]`).
- Our Cinema Lab Step Crop leaf multiplies live `focal_mm × effective_crop` and flashes a crisp 1.5s OSD badge via our Wave 23 Toast / `xpan_stills` OffBitmap compositor (e.g., on a 35mm prime: `35mm (1.0×)` -> `44mm (1.25×)` -> `49mm (1.4×)` -> `53mm (1.5× APS-C)` -> `70mm (2.0× CIZ)`!).

#### Honest Stills RAW vs Movie/JPEG Disclosure & Step Map
- **Movie & Stills JPEG/HEIF**: Full one-click hardware crop steps: `1.0×` (`Reset`) -> `1.25×` (CIZ) -> `1.4×` (CIZ) -> `1.5×` (`PID 0x40a2` optical APS-C, zero interpolation!) -> `2.0×` (CIZ) -> optional `3.0×` (`1.5× APS-C` + `2.0× CIZ`).
- **Stills RAW / RAW+JPEG**: Sony's CP Clear Image Zoom (`PID 0x400f`/`0x408e`) is strictly disabled by CP when RAW recording is active. Rather than faking it, our Step Crop leaf honestly detects RAW mode and provides: (a) **Genuine lossless optical `1.0× FF <-> 1.5× APS-C` RAW crop** via `PID 0x40a2` (`4608×3072` 14-bit `.ARW`!), plus (b) optional **transparent `1.4×` / `2.0×` framing crop lines** via `frame_guides` (explicitly labeled `GUIDE` in OSD so the shooter is never misled!).

---

### 5.2 Group 3B — Product Showcase (Atomic Volatile AF Mode + Auto-Restore)

#### Verified Live Ver. `2.01` AF Parameter Cetus IPC APIs
Every single AF parameter required for Sony's ZV-series Product Showcase behavior is **100% LIVE** in both `appFw.so` and `cpapp-b.bin`:

| Cetus PID | Name | `appFw.so` Live Sender | `cpapp-b.bin` Live Handler | Product Showcase ON Value | Snapshot & Restore on OFF |
|---|---|---|---|---|---|
| **`0x40e8`** | `PID_SET_FACE_AF_MODE` | `0x34cc330` -> **`0x35445cc`** | **`0x035907d`** | `0` (**Face/Subject Priority OFF**) | Restores exact prior `Face/Eye Priority` |
| **`0x4102`** | `PID_SET_EYE_AF_MODE` | **`0x353f04c`** | **`0x035a08d`** | `0` (**Stills Eye AF OFF**) | Restores exact prior Eye AF state |
| **`0x4105`** | `PID_SET_MOVIE_EYE_AF` | **`0x3543d2c`** | **`0x035a509`** | `0` (**Movie Eye AF OFF**) | Restores exact prior Movie Eye AF |
| **`0x408c`** | `PID_SET_FACE_PRIORITY_TRACKING_MODE` | **`0x3544358`** | **`0x0357f39`** | `0` (**Face Tracking Priority OFF**) | Restores exact prior Tracking mode |
| **`0x4022` / `0x40f2`** | `PID_SET_AF_AREA` / `WITH_CMP` | **`0x3540fdc`** / **`0x3540874`** | **`0x08daaa5`** / **`0x08dabfb`** | **Wide** (or **Center-Box** via Group 1 `W × H`!) | Restores exact prior Focus Area |
| **`0x40b6`** | `PID_SET_MOVIE_AF_DRIVE_SPEED` | `0x34ccfb0` -> **`0x3542b40`** (conv `0x3527178`) | **`0x0358bad`** | **`7` (Fastest AF Transition Speed)** | Restores exact prior speed (`1..7`) |
| **`0x40a1`** | `PID_SET_MOVIE_AF_SENSIBILITY` | `0x34cd2b0` -> **`0x3542010`** (conv `0x3527d7c`) | **`0x08db333`** | **`5` (Most Responsive Shift Sensitivity)** | Restores exact prior sensitivity (`1..5`) |

#### Bonus CP AF Findings (`NearestXhdAf` & Live Background Defocus PIDs)
- `cpapp-b.bin` ALSO retains **100% live** `PID 0x4145` (`SET_BACKGROUND_DEFOCUS_MODE`, `0x035becc` -> `[0x0165a720 + 0x3dc]`, consumed at `0x03320ea`) and `PID 0x4067` (`SET_BACKGROUND_DEFOCUS_CONTROL`, `0x0356ed0` -> `[0x0165a720 + 0x704]`, consumed at `0x07f20ee`/`0x07fd5d6`) — meaning one-click ZV-style **Background Defocus (Clear <-> Defocus)** can also be paired cleanly as an optional sub-toggle!
- Inside `cpapp-b.bin`'s PDAF selector, `NearestXhdAf` (`0x02ea514`) and `PriorityDefocusSubjectSelector` (`0x02c2598`) are live: once Face/Eye Priority (`0x40e8/0x4102/0x4105/0x408c`) is disabled, Sony's native Wide-AF PDAF engine automatically falls back to **nearest-subject priority** (`NearestXhdAf`), snapping instantly onto any product held up in front of the presenter's face and snapping back the moment it is lowered!
- Pairing **Product Showcase** with an optional Group 1 **Center-Showcase Box** (`120 × 120` CP grid) eliminates side-background distractions while keeping full face-to-product snap speed.
- **Volatile Snapshot / Restore Contract**: Before sending the 6 ON packets, the L37 PIC block reads current values from `appFw.so`'s RAM model getters into volatile RAM `g_showcase_saved`. Turning Product Showcase OFF atomically replays the exact saved values via the same 6 live Cetus PIDs (and rebooting always restores factory NVRAM automatically).

---

## 6. Group 4 — Pre-Capture / TimeShift (Native CP `TimeshiftQueueController`) — **TIER 2 (HIGH-VALUE R&D)**

### 6.1 Breakthrough Discovery: Sony's ENTIRE Native CP Pre-Capture Engine IS LIVE in Ver. `2.01`!
Earlier audits found that Cetus `PID 0x4172` (`0x008daa9d`) and `PID 0x4173` (`0x008daaa1`) are `movs r0, #1; bx lr` stubs and `precap_cp_c2_v1` failed when it only patched `[0x01a5317c] = 1`.
**Deep disassembly of `cpapp-b.bin` proves that Sony NEVER compiled out the underlying CP `TimeshiftManager::TimeshiftQueueController` ring-buffer engine — it is 100% present, initialized at boot, and end-to-end wired!**

#### Complete End-to-End Binary Wiring Proof (`cpapp-b.bin` Ver. `2.01`)
1. **Boot Initialization (`0x0b11cce`, registered in boot init table `0x00fff3d0`)**:
   - Allocates a **500-node linked list pool (`0x1f4`)** at **`0x01a444f4`** (`0x1770` bytes) and initializes the `TimeshiftQueueController` singleton at **`0x01a45c70`** (with semaphore `0x10` and 3-slot active queue at **`0x017208f0`**).
2. **Physical S1 (Half-Press) & AF-ON Button Wiring (`TIMESHIFT_SETTING` @ `0x04b50c0..0x04b5620`)**:
   - Already wired directly to camera S1 and AF-ON events!
   - Checks **`[0x01a5317c]` (`[0x01a53130 + 0x4c]`) != 0** (model support gate, also checked at `0x04b3f20`, `0x04b3f80`, `0x08dcdce`, `0x08ddb5e`).
   - Checks **`[0x01a53495]` (`[0x01a533a4 + 0xf1]`)** trigger bitmask:
     - **Bit 0 (`0x01`)**: `start_s1` (half-press shutter starts ring-buffer pre-capture!)
     - **Bit 6 (`0x40`)**: `start_af_on` (AF-ON button starts ring-buffer pre-capture!)
   - When triggered, calls **`0x0b22d9a -> 0x0ae2c1e`** (internal CP IPC `0x4038`, `byte[8]=0xd`, port `0x90040193`) AND **`0x0b22392`** (`0x0b223c0` posts async task **`Timeshift_RecStart` `0x0474fac|1`**!).
   - When released, calls **`0x0b22db2 -> 0x0ae2c76`** (internal CP IPC `0x4039`, `byte[8]=0xd`) AND **`0x0b223ee`** (`0x0b2241c` posts async task **`Timeshift_RecStop` `0x0475014|1`**!).
3. **Pre-Roll Duration / Frame-Count Configuration (`TimeshiftQueueCfg` @ `0x0b11d32`, called by `0x0b0da32 -> 0x0b11aee -> 0x0b11b30`)**:
   - Reads **`[0x01a53496]` (`[0x01a533a4 + 0xf2]`)** (`mode`):
     - `mode == 1`: time-based mode -> stores `0` at `[obj + 0x14]` and **`[0x01a53497] * 10`** at `[obj + 0x18]`.
     - `mode != 1`: frame-count mode -> stores `1` at `[obj + 0x14]` and **`[0x01a53497]`** at `[obj + 0x18]`.
   - Reads **`[0x01a53497]` (`[0x01a533a4 + 0xf3]`)**: pre-rec duration / max frame count!
   - Optional debug log bits live in **`[0x01a53494]` (`[0x01a533a4 + 0xf0]`)** (bit 0 = Start/Stop/Setting logs, bit 1 = Enque/Deque logs).
4. **Live Capture Sequences (`SelectSequence_Timeshift` @ `0x048335c`, 3 live callers: `0x4753fc`, `0x4764ba`, `0xb0d956`)**:
   - Looks up Sequence IDs **`8, 0xd, 0xe, 0xf`** from populated rodata table **`0x00e76b94`** (requires electronic/silent shutter per `0x0b198e0`).
   - Fetches 20-byte Sequence descriptors from **`0x01a4f334`** (initialized by **`0x0b1446a`**) — **ALL FOUR ARE FULL LIVE MULTI-STAGE STATE MACHINES** (NOT `0xb13faf` dummies!):
     - Seq `8` -> **`0x0483658`** (`0x487214`, `0x49a970`, `0x4875d0`, `0x49ae14`, `0x487e60`)
     - Seq `0xd` -> **`0x0483764`** (`0x487214`, `0x49a970`, `0x4875d0`, `0xb158ee`, `0x49ae14`, `0x487e60`)
     - Seq `0xe` -> **`0x0b13fda`** (`0xb15c36`, `0x49a970`, `0x487e60`)
     - Seq `0xf` -> **`0x0b13ff8`** (`0x49a970`, `0x487e60`)
5. **Zero-SD-Wear RAM Ring Buffer (`Timeshift_Entry` `0x047a0c4` -> `Timeshift_Enque` `0x047a168` -> `Timeshift_CheckNoNeedInstance` `0x047a2fc` -> `Timeshift_Deque` `0x047a418`)**:
   - Incoming silent-shutter frames are queued in CP DMM RAM (`0x047a168`).
   - Before S2 (full press), frames older than `[obj + 0x18]` are pruned in RAM with `[r4 + 0x6710] = 0` (`[DELETE]`) — **they NEVER touch the SD card!**
   - Upon S2 full press (`TimeshiftGetState` `0x0b11c62` called by `0x049aa3c`), queued pre-roll frames within the configured window are marked `[r4 + 0x6710] = 1` (`[REC   ]`) and flushed cleanly to SD through Sony's native recording pipeline!

### 6.2 Why Earlier `precap_cp_c2_v1` Failed — And Exact R&D Bring-Up Plan
Earlier `precap_cp_c2_v1` **ONLY wrote `[0x01a5317c] = 1`** while `0x01a53495..0x01a53497` (all in CP `.bss`) remained **`0x00, 0x00, 0x00`**! With `0x01a53495 == 0`, `TIMESHIFT_SETTING` rejected both S1 and AF-ON (`FW: Timeshift Setting StartTrig error`); with `0x01a53497 == 0`, `TimeshiftQueueCfg` set `max_frames = 0`.

**Minimal 1-Session Silicon Bench Test (Zero CP Code Patches Needed for Initial Proof!)**:
1. Put camera in **Silent Mode (Electronic Shutter)** + **Continuous Shooting: Hi/Mid** + **JPEG** (first test; then RAW).
2. Via volatile AP->CP DMA + `sen_control_cache_cp(1, ..., 64)`:
   - Write `[0x01a5317c] = 1` (Timeshift model enable)
   - Write `[0x01a53495] = 0x01` (`start_s1 = 1`; or `0x41` for S1 + AF-ON)
   - Write `[0x01a53496] = 0x00` (frame-count mode first — safest, deterministic!)
   - Write `[0x01a53497] = 0x05` (`5` pre-roll frames — tiny DMM footprint!)
3. Hold S1 (half-press) for 1.5s, release S1 WITHOUT pressing S2 -> verify **0 files written to SD** and clean return to Live View!
4. Hold S1 for 1.5s, wave hand/stopwatch, press S2 -> verify **5 pre-roll frames captured BEFORE S2 + S2 frame** saved cleanly!

**Why Tier 2 (Not Yet Tier 1)**: Before promoting to Tier 1, that bench test must confirm:
1. **DMM Still-Buffer Pool Headroom**: ILCE-7CM2's 33MP DMM buffer pool size under continuous silent-shutter pre-roll (cap `max_frames` conservatively in Cinema Lab, e.g. `5 / 10 / 15` JPEG or `5` cRAW, to guarantee zero DMM exhaustion).
2. **AP (`appFw.so`) Completion Hygiene**: Verify that when `Timeshift_Deque` marks pre-roll frames `[DELETE]` (never written to SD), `appFw.so`'s capture state machine (`RecordStill` / capture-complete event) does not stall or expect a matching file-write notification.
3. **Time-Mode Units**: Confirm whether `[0x01a53496] = 1` interprets `[0x01a53497] * 10` as milliseconds or frames/ticks.

### 6.3 Honest Comparison: Why NOT AP-Side Rolling Burst / SD Pruning?
An AP-side fallback that triggers continuous silent bursts on S1 into the SD card and deletes pre-roll files on S1 release or prunes old files on S2 is **strictly inferior and NOT recommended**:
- **Heavy SD card flash wear & UHS-II write stalls** (10 fps × 33MP RAW = 350–650 MB/s write thrashing during every half-press!).
- **DCF/ExFAT database corruption & race conditions**: Deleting files out from under `libmpr.so` / Sony's `AVF_INFO` media database (`db.bin`) causes `Unable to display` / `Recovering image database` prompts.
- **Verdict**: Native CP `TimeshiftQueueController` RAM ring-buffering (`0x01a45c70`) is the **only** clean, safe, zero-SD-wear Pre-Capture path on ILCE-7CM2.

---

## 7. Group 5 — Composite RAW NR & 16-bit HDMI RAW — **HONEST HARD-WALL PROOFS**

### 7.1 Group 5A — Composite RAW NR

#### CP / DSP Side (`cpapp-b.bin` & `av-cam.bin`) — **TRUE HARD WALL**
- Full-binary string and symbol audits across the entire `18.1 MB` `cpapp-b.bin` and `13.8 MB` `av-cam.bin` returned **ZERO hits** for `COMPRAW`, `COMP_RAW`, `MFNR`, `MULTI_FRAME`, `NR_SHOOT`, `RAW_MERGE`, `RAW_SYNTH`, `HANDHELD`, `TWILIGHT`, `RAW_HDR`, or `SYNTHESIS`.
- Unlike Sony's `TRINITY` Pixel Shift Multi Shooting (whose complete IBIS sub-pixel shift sequence WAS retained live in Ver. `2.01`!), Sony **completely stripped** both Composite RAW Shooting (`a9 III` / `a1 II`) and legacy Multi-Frame NR DSP synthesis from ILCE-7CM2 Ver. `2.01`.
- The lone surviving string `MULTI_SHOT_NR_LEVEL` (`0x0355c9c`) sits inside `PID 0x4029` (`SET_ISO_SPEED_RATE` @ `0x0355c20`, storing into `[0x0165a720 + 0x318]`) and has only a single vestigial frame-count check at `0x0476e6a` (`if (mode == 0x14 && [+0x318] == 1) count = 12 else 4`), with no live multi-frame alignment/merge ISP pipeline behind it.

#### AP Side (`appFw.so` `RecordStill` `0x34d40f0` / `0x357c9f0`) — **Honest Split Verdict**
1. **True Composite RAW NR (`.ARW` -> `.ARW`) — TRUE HARD WALL / IMPRACTICAL ON-CAMERA**:
   - Inspection of `0x357c9f0` (`mpr::recordStillInParam` consumer) confirms that when recording RAW (`[x19 + 0x40] == 6`), AP receives the **already-encoded `.ARW` bitstream** (not an uncompressed linear Bayer buffer).
   - Decoding, aligning, and merging 4–16× 33MP 14-bit Bayer `.ARW` frames in volatile AP RAM requires **`264 MB` (4 shots) to `1.05 GB` (16 shots)** of working RAM (exceeding safe AP `mmap` headroom alongside `appFw.so` + DMM), plus implementing a full Sony ARW2/Lossless-JPEG92 decoder, 2D CFA-preserving sub-pixel registration, and valid Sony `.ARW` Makernote re-encoder on 3× Cortex-A53 cores (multi-tens-of-seconds stall + OOM/thermal hazard).
2. **Tripod / Static Multi-Shot JPEG Stack NR — TIER 2 (NICHE R&D, JPEG-ONLY)**:
   - Wave 19's `stills_fx_core.h` ALREADY proves a working, crash-free 3-core NEON JPEG decoder + encoder hooked on `RecordStill` (`0x34d40f0`).
   - A clean-room Cinema Lab **Tripod Stack NR (JPEG M/S)** mode can capture a 4-frame burst and compute a streaming 2-frame/running-average YCbCr stack in NEON (`~48–84 MB` at `14MP/8MP` JPEG, or strip-based streaming for `33MP`), outputting a genuinely lower-noise JPEG with +2 EV shadow SNR gain. It must be honestly labeled **Tripod JPEG Stack NR (4×)** — NEVER marketed as handheld Composite RAW NR.

---

### 7.2 Group 5B — 16-bit HDMI RAW External Output — **TRUE HARD WALL (5-LAYER BINARY PROOF)**

Because `ILCE-7CM2` shares the CXD90064 / BIONZ XR SoC family with `FX3` / `a7S III` / `a7R V`, we traced **every single layer** from `appFw.so` -> Cetus IPC -> `cpapp-b.bin` VDF -> `av-cam.bin` ISP -> `HDMITX` driver -> `/usr/sabin/` assets. All **five independent layers** confirm a **TRUE HARD WALL** on ILCE-7CM2 Ver. `2.01`:

| Wall Layer | Binary / Path | Exact Ver. `2.01` Disassembly Proof | Why It Cannot Be Cleanly Reclaimed in RAM |
|---|---|---|---|
| **Layer 1: Cetus PID `0x4092` Deleted** | `appFw.so` (`0x5850f78`, `0x263a1c8`) & `cpapp-b.bin` (`0x010fab8c`) | `PID_SET_RAW_EXTERNAL_OUTPUT` = **`0x4092`**. In `appFw.so`, `0x263a1c8` only updates an internal property wrapper (`0x368312c`/`0x36eb3f0`) with **0 Cetus IPC sender**. In `cpapp-b.bin` Cetus table `0x010fab8c`, `idx 134 = 0x4091`, `idx 135 = 0x4093` — **`0x4092` was completely deleted at compile time**! | No CP parameter setter or RAW-external state machine entry exists. |
| **Layer 2: VDF Capability Bit Disabled** | `cpapp-b.bin` (`0x006c935c`, `0x006e5a88`, `0x010f5488`) | `VdfDisplayCmdSetRawOut::Exec` (`0x006c935c`) calls `0x006e5a88` -> loads `.rodata` capability word **`[0x010f5488 + 0x3c]` (`0x010f54c4`)** -> checks `tst.w r0, #0x10` (bit 4). On ILCE-7CM2 Ver. `2.01`, **`[0x010f54c4] == 0x00000007`** (bit 4 = `0`), immediately returning without sending VDF cmd `0x2001 / 0xf010`. | Even patching `[0x010f54c4] |= 0x10` hits Layer 3 immediately! |
| **Layer 3: `av-cam.bin` Lacks `SetRawOut` / HDMI-RAW Packer** | `av-cam.bin` (`13.8 MB` Video/HDMI ISP core) | Full scan of `av-cam.bin` yields **0 hits** for VDF cmd `0xf0102001` / `0x01222001`, `SetRawOut`, `HdmiRaw`, `HDMI_RAW`, or 16-bit Bayer-over-HDMI packing. (`srw_post_mode = 2:BAYER` at `0x43142c` is exclusively for internal `StillMP` `.ARW` recording `RawMemManager.cpp` / `Stage_BranchRaw`, NOT `HDMIVIDEO`!) | The Video ISP firmware running on the imaging DSP has **no code** to pack 16-bit linear RAW Bayer into HDMI 2.0 video frames. |
| **Layer 4: `HDMITX` Driver Lacks RAW Pixel Mode & Atomos/BMD VSIF** | `cpapp-b.bin` (`0x0570000..0x05a5000`, `0x0ff2065..0x0ff3680`) | `hdmitx reso` mode table (`0x0ff2f10..0x0ff3680`) contains ONLY `RGB 8Bit`, `YCC422 8/10/12Bit`, and `YCC420 8Bit`. `hdmitx vsif` (`0x0ff22bf`) supports ONLY `0 (HDMI_IOCTL_2D)` / `1 (HDMI_IOCTL_SONY_2D)` — **no Atomos Ninja / Blackmagic Video Assist RAW VSIF handshake**! The EDID strings `support_raw` (`0x0ff2c67`) and `support_raw_sink_vender` (`0x0ff2c42`) at `0x05912d8..0x05912f4` are unused shared-SDK diagnostic print fields with **0 writers/consumers** in `HDMITX`. | External recorders (Atomos / Blackmagic) will NEVER lock onto a Sony 16-bit RAW HDMI stream without Sony's proprietary RAW-in-12-bit-422 pixel packing + Vendor-Specific InfoFrame (VSIF) signaling. |
| **Layer 5: Missing DFE Calibration Asset & DMM RAW-Out Pools** | `nflasha15/sabin/` & `cpapp-b.bin` (`0x0922254`, `0x0492032`, `0x04920ca`, `0x0492af0`) | `/usr/sabin/dcv_psf_table_movie_hdmiraw.bin` (referenced by `0x0922254`) is **absent from `/usr/sabin/`**. `p_raw_out_dmm_info` (`0x0492032`), `p_raw_out_dmm_info_dfe` (`0x04920ca`), and `p_camlv_raw_out_dmm_info` (`0x0492af0`) error-exit (`0x49355c`) when RAW-out DMM descriptors are unpopulated. | Even forcing VDF would fault on missing DMM RAW-out buffers and uncalibrated DFE movie RAW readout paths. |

> **Important Anti-Red-Herring Note for Future Researchers**:
> `PID 0x4157` (`cpapp 0x08db56e` -> `[0x0165a720 + 0xaf8..0xb08]`) is checked by live `PID 0x4143` (`PID_SET_MOVIE_RAW_COLOR_GAMUT` @ `0x035bd80`, `cmp [r1, #0xafc], #3`). Disassembly of `0x08db5c2` (`0x0f7b7e1`) and `0x0366521` (`0x0f80e97..0x0f80fcb`) proves `PID 0x4157` is actually **`Set_Param_Base_Picture_Setting`** (`base_look`, `shooting_mode`, `input_gamut`, `color_gamut`, `target_display`) — NOT HDMI RAW output! Do not waste cycles chasing `[+0xafc]` for HDMI RAW.

---

## 8. Recommended Wave 23 Implementation Order & Staged Verification Plan

1. **Sprint A (Immediate Tier 1 — Zero CP Patches, 100% Pure `appFw.so` L37 PIC + 2 Tiny Hooks)**:
   - **Group 3B — Product Showcase** (0 hooks, pure Cetus IPC snapshot/toggle/restore)
   - **Group 3A — Step Crop (`1.0×`–`2.0×` + Live Equiv-mm OSD Badge)** (0 hooks, pure Cetus IPC + `0x23d1e78` focal-length readback)
   - **Group 2 — Finder / Monitor `Auto:1` / `Auto:2` + Anti-Chest-Trigger Debounce** (`0x25fbaf4` + `0x268cd88`/`0x268cf14`, `160 B` in free cave `0x1656550..0x16565ef`)
   - **Verification**: QEMU/AArch64 unit tests on Cetus packet builders + state snapshot/restore + debounce state machine, followed by single-session live camera test verifying 0 NVRAM diff across reboot.
2. **Sprint B (Tier 1 Hardware AF Upgrade — 4 Compact CP Hooks + 1 `appFw.so` Reticle Hook)**:
   - **Group 1 — Spot: XS / Spot: XL & Custom Focus Area (`W × H`)**: CP hooks at `0x03a1eae`, `0x09a72ee/32e`, `0x09a2b1a`, `0x09fad10` guarded by `W23_AF_BOX_REG @ 0x00115840` (`magic == 'AFBX'`, wake-heal replayed) + `appFw.so` reticle hook at `0x251c754` (`0x1656500`).
   - **Verification**: Validate PDAF focus-plane shift on a ruler/two-plane target (foreground toothpick at 40 cm vs background chart at 1.5 m) proving **Spot: XS (`8×10`)** genuinely focuses *through* gaps that Stock Spot S (`11×15`) locks onto, and **Tall Vertical Bar (`18×140`)** genuinely acquires off-center vertical subjects!
3. **Sprint C (Tier 2 Bench Experiment — Native CP Pre-Capture)**:
   - **Group 4 — Native CP `TimeshiftQueueController` Bench Proof**: Zero CP code patches for initial test — write `[0x01a5317c]=1`, `[0x01a53495]=0x01`, `[0x01a53496]=0`, `[0x01a53497]=5` in Silent/JPEG Hi-burst mode, test S1-release (0 SD files!) and S1->S2 (5 pre-roll frames!). If clean on silicon, wrap in a Cinema Lab **Pre-Capture** leaf with safe frame caps and wake-heal replay via `W23_TIMESHIFT_REG @ 0x00115880`.

---

## 9. Read-Only Analysis Scripts Included in `wave23_reclaim\`

All raw Ver. `2.01` findings above are 100% reproducible via the read-only Python/Capstone audit scripts (`wave23_reclaim/`):

- **Group 1 (Spot XS/XL & Custom AF)**: `g1_af_cpapp_trace.py`, `g1_af_deep_consumers.py`, `g1_af_dsp_and_reticle_proof.py`, `g1_verify_3a3990_and_reticle.py`, `g1_final_verify.py`
- **Group 2 (Finder/Monitor Auto:1/Auto:2 & Eye-Sensor)**: `g2_evf_proximity_audit.py`, `g2_evf_deep_trace.py`, `g2_evf_events_and_timers.py`, `g2_evf_final_proof.py`, `g2_table_and_props.py`, `g2_g3_polish.py`
- **Group 3 (Step Crop & Product Showcase)**: `g3_stepcrop_showcase_audit.py`, `g3_cetus_pid_and_live_apis.py`, `g3_deep_zoom_af.py`, `g3_exact_structs_and_nearaf.py`
- **Group 4 (Pre-Capture / TimeShift)**: `g4_precap_ring_audit.py`, `g4_timeshift_cp_disasm.py`, `g4_timeshift_liveness.py`, `g4_timeshift_wiring_proof.py`
- **Group 5 (Composite RAW NR & 16-bit HDMI RAW) & Cross-Checks**: `g5_compraw_and_hdmi_raw_audit.py`, `g5_hdmi_raw_and_mfnr_proof.py`, `g4_g5_deep_proof.py`, `final_deep_verify.py`, `final_surgical_proof.py`, `g4_g5_tieoff.py`, `g4_g5_smoking_gun.py`
