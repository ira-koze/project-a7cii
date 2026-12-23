# Wave 31 — Cinema Feel, Dual-Delivery Guides & Digital Slate 2.0 s UX Fix

**Target:** Sony ILCE-7CM2 (a7C II, Firmware Ver. `2.01`, AArch64 Cortex-A53 `im.elf`)  
**Modules:** `xpan_stills_c2_v1`, `frame_guides_c2_v1`, `digital_slate_c2_v1` (Levels `36` / `37` / `38`)  
**Safety Guarantee:** `100%` Volatile RAM-Only — `0` NVRAM writes, `0` NAND writes, `0` M4ROOT/`DATABASE.BIN` touches, `0` FP/SIMD in loaders (and `0` FP/SIMD in `xpan_stills` & `digital_slate` PIC blocks; `0` FP in `frame_guides` PIC block), `0` ADRP, `0` ARMv8.1 LSE, `0` `pwrite64` in Level 36, `DT_SONAME=libJit.so`, all `.so <= 65,520 B`.

---

## 1. Summary of Wave 31 Upgrades

### 1.1 `xpan_stills_c2_v1` — Cinema Feel HUD Engine & Wave 31 Peer Compositor Hub
- **ARRI-Style 3 px Crimson REC Tally Frame (`0xF22F` RGBA4444 / `0xFF2222FF` ABGR8888):**
  - Reads Ver. `2.01` live recording state (`0x0285C1E0 -> 0x07E54C38`, active when `st in {1, 2}`).
  - Draws a crisp `3 px` crimson inner perimeter with reinforced `6 × 28 px` ARRI corner brackets strictly inside the LiveView image band (`y = 48..431` on `640×480` LCD, proportional on EVF).
  - Strictly preserves existing opaque Sony HUD pixels (`alpha != 0`) and guarantees **`0 px` overlap** on Sony's top bar (`y < 48`) and bottom bar (`y >= 432`). Disappears immediately with a 2-FB clean wipe when recording stops.
- **Zero-Distraction REC-Calm `UXMB` v1 Toast Filter:**
  - While `rec_active != 0`, suppresses passive `UX_PRIO_INFO` chatter (`toast_rec_suppressed++`) and dismisses any active/pending `UX_PRIO_INFO` toast cleanly.
  - Passes direct user switches (`UX_PRIO_ACTION`) and critical safety alerts (`UX_PRIO_WARN` / `UX_PRIO_CRIT`, e.g., `48C Thermal Shield`, `Audio CLIP!`, `FIZ Abort`) immediately.
  - In Master Clean-View (`HUD = Off`) or `DISP = No Disp. Info`, restricts toasts strictly to `UX_PRIO_WARN` / `UX_PRIO_CRIT` only.
- **Master Clean-View (`Cinema HUD = Off`):**
  - Mutes floating informational overlays (REC Tally Frame, Audio VU, Vitals HUD, FIZ Track, Focus Tape, normal Zone A tags) while preserving critical safety warnings (`PRX!`, `>= 63 °C`, `< 6.8 V`, and `UX_PRIO_WARN`/`UX_PRIO_CRIT` toasts).
  - Switching `Cinema HUD` back restores all active peer overlays and REC Tally immediately on the next frame.
- **Verified Wave 31 Lock-Free Peer Compositor Probes (`0 B` new `appFw.so` RX caves):**
  - **`'AUDL'` (`0x4C445541`)** — `pro_audio_lab_c2_v1` @ donor leaf **`0x05AAEA10`** (`hdr.e_hook` `+0x34`)
  - **`'VITL'` (`0x4C544956`)** — `cinema_vitals_c2_v1` @ donor leaf **`0x05AAE590`** (`hdr.e_hook` `+0x34`)
  - **`'FIZC'` (`0x435A4946`)** — `cine_fiz_cue_c2_v1` @ donor leaf **`0x05AA76F0`** (`hdr.e_hook` `+0x34`)
  - All three also register `UXMB` v1 source IDs in `ux_toast_bus.h` (`UX_SRC_AUDIO = 27u`, `UX_SRC_VITALS = 28u`, `UX_SRC_FIZ = 29u`).

### 1.2 `frame_guides_c2_v1` — Simultaneous Dual-Delivery Creator Frame Guides
- **Row 4 (`alias 3213`, `"Dual 16:9 + 9:16"`):** Connects dashed cyan vertical `9:16` brackets with subtle continuous `33.3%` alpha (`0x9FF5` / `0x55FFF098`) vertical rails plus subtle `26.7%` alpha (`0xFFF4` / `0x45FFFFFF`) `90%` vertical Reels/TikTok UI-safe inner hairlines.
- **Row 5 (`alias 3214`, `"3:2 + 2.39 + 9:16"`):** Triple-delivery framing adding a subtle `33.3%` alpha `3:2` Open Gate outer reference hairline alongside the `2.39:1` primary box, `9:16` vertical rails, and `90%` vertical safe hairlines.
- **`fg_plot_dual_hairline()` HUD Protection:** Strictly never overwrites opaque Sony HUD, ARRI Crimson REC Tally (`0xF22F`), or Composition Grids; verified `5×` bit-identical across repeated OffBitmap passes with `0` collisions across peer headers.

### 1.3 `digital_slate_c2_v1` — Critical Menu-Exit Deferral & 2.0 s Optical Clapboard UX Fix
Resolves the user-reported 2-frame (~33 ms) instant-blink bug where triggering the slate inside Sony's Menu was eaten behind the opaque Menu screen:
1. **ScreenManager Menu-Exit Deferral (`!menu_open`):**
   - Uses Ver. `2.01`'s verified lock-free ScreenManager z-order resolver (`0x075B1BB0`, `0x01E4BA34`, `0x01E4BD4C`) and LiveView SID bitmasks (`0x00805A2D` LCD / `0x01002412` EVF + `225`/`226`).
   - Triggering Row 0 (`"Show Slate Card"`, alias `603`) while Sony's Menu is open (`is_menu_open() != 0`) sets `card_armed = 1u`, preserves `card_frames = 0u` and `take` unchanged, and emits the clear `UXMB` v1 instruction toast **`"SLATE ARMED — EXIT MENU TO CLAP"`**.
   - While `is_menu_open() != 0`, `slate_render_offbitmap()` strictly returns `0u` without consuming `card_armed` or `card_frames`.
   - On the very first LiveView frame after Menu exit (`!menu_open`), `slate_render_offbitmap()` atomically consumes `card_armed`, fires the hardware speaker sync beep (`0x034C7D98`, `BEEP_ID_RECSTART = 5`), captures exact clap-frame SMPTE timecode & telemetry, queues the isolated `/mnt/sd/PRIVATE/CINEMALAB/<CLIP>_SLATE.JSON` sidecar, bumps `take`, and renders the full `2.0 s` optical clapboard card.
   - Triggering Row 0 directly from LiveView (`!menu_open`, e.g., Custom Key) fires immediately without waiting.
2. **2.0 s (`120` Frames @ 60 fps) Readable Optical Clapboard + ~100 ms (`6` Frames) White Sync Flash:**
   - **Frames `1..6` (`~100 ms` @ 60 fps):** Bright `4 px` white outer flash rim, solid white optical sync flash top band (`"SYNC CLAP FLASH · OPTICAL MARK"`), gold sync divider, and gold `100%` bar for unambiguous NLE waveform/frame-step alignment.
   - **Frames `7..120` (`1.90 s`, total `2.0 s` @ 60 fps):** Classic 45° black-and-white diagonal clapperboard stripes, crisp `ROLL A  SC01  TK01` (cinema Roll letters `A..Z` for `1..26`, `27..99` above), large high-contrast gold `TC HH:MM:SS:FF` panel, clip/crop/log metadata, live lens/exposure telemetry, and a smooth bottom `2.0 s` countdown progress bar.
   - Strictly contained inside `y = 48..431` on `640×480` LCD (**`0 px` overlap** on Sony top/bottom HUD bars) and supports both `fmt == 1` (`RGBA4444`) and `fmt == 2` (`ABGR8888`).
3. **Clear `UXMB` v1 Status Toasts:**
   - `"SLATE ARMED — EXIT MENU TO CLAP"` (Row 0 inside Menu)
   - `"ROLL A SC01 TK01 · CLAP 2.0S + BEEP"` (on clap trigger)
   - `"SLATE AUTO-LOG: ON"` / `"SLATE AUTO-LOG: OFF"` (Row 1 toggle)
   - `"ROLL A SC01 TK02"`, `"ROLL A SC02 TK01"`, `"ROLL B SC01 TK01"` (Rows 2/3/4)
   - `"LOGGED: ROLL B SC01 TK01"` (on REC-stop auto-log)

---

## 2. Staged `.so` Binaries & SHA-256 Pins (All 9 `36/36` Selftest PASS)

| Module | Level | Binary | Bytes (`<= 65,520`) | ISA / Safety Audit | `c2_level_run --selftest` | SHA-256 |
| --- | :---: | --- | ---: | --- | :---: | --- |
| `xpan_stills_c2_v1` | `36` | `libJit_c2_level36_xpan_stills_c2_v1.so` | `62,904` | `DT_SONAME=libJit.so`, `0` FP/SIMD, `0` LSE, `0` `pwrite64`, `0` NVRAM | `36/36` | `4e142fa01fbeef41868d99a31ac3c4d1ca0979592198176d4fd1b9d7aa927654` |
| `xpan_stills_c2_v1` | `37` | `libJit_c2_level37_xpan_stills_c2_v1.so` | `65,184` | `DT_SONAME=libJit.so`, `0` FP/SIMD, `0` ADRP, `0` LSE, `0` NVRAM | `36/36` | `4b2bac47b336866b70bf96e12fc4ce0bdfe1036a58a596a105f6fb59b0525e6d` |
| `xpan_stills_c2_v1` | `38` | `libJit_c2_level38_xpan_stills_c2_v1.so` | `64,664` | `DT_SONAME=libJit.so`, `0` FP/SIMD, `0` LSE, `0` NVRAM | `36/36` | `e3d92ee1adb71591dde86f9183372346faaec623f282b76e8f0698115480da33` |
| `frame_guides_c2_v1` | `36` | `libJit_c2_level36_frame_guides_c2_v1.so` | `46,264` | `DT_SONAME=libJit.so`, `0` FP/SIMD, `0` LSE, `0` `pwrite64`, `0` NVRAM | `36/36` | `4dcac60dbb5cb1173bfa97f7a879adcc0b8f7aac33028342f3542d25d6897d78` |
| `frame_guides_c2_v1` | `37` | `libJit_c2_level37_frame_guides_c2_v1.so` | `48,568` | `DT_SONAME=libJit.so`, `0` FP/SIMD (loader), `0` FP/`0` ADRP/`0` LSE (PIC), `0` NVRAM | `36/36` | `57c8cd1d8dcbbd45bdd412e3bc73db5f885d0006703f4293691f171068f666fd` |
| `frame_guides_c2_v1` | `38` | `libJit_c2_level38_frame_guides_c2_v1.so` | `48,304` | `DT_SONAME=libJit.so`, `0` FP/SIMD, `0` LSE, `0` NVRAM | `36/36` | `fb01ca9b29eebbf4c6e0863560bbdfb27070c017306c4b34a9fceb7a872ba5fa` |
| `digital_slate_c2_v1` | `36` | `libJit_c2_level36_digital_slate_c2_v1.so` | `36,480` | `DT_SONAME=libJit.so`, `0` FP/SIMD, `0` LSE, `0` `pwrite64`, `0` NVRAM | `36/36` | `ab67a03d9637e53baebaea5c8e4a5810389e3dfd93c32c08e7101933724e1002` |
| `digital_slate_c2_v1` | `37` | `libJit_c2_level37_digital_slate_c2_v1.so` | `38,072` | `DT_SONAME=libJit.so`, `0` FP/SIMD, `0` ADRP, `0` LSE, `0` NVRAM | `36/36` | `5b7e94e8266e252c556adb33f9fb54d07c04da1fc66b047d0d38a1c7719477bf` |
| `digital_slate_c2_v1` | `38` | `libJit_c2_level38_digital_slate_c2_v1.so` | `37,912` | `DT_SONAME=libJit.so`, `0` FP/SIMD, `0` LSE, `0` NVRAM | `36/36` | `b25b47de63963c5331ba8c87e247942a4f05d8972eaefae8e8e845af5b16e2df` |

---

## 3. Verification Proof

### 3.1 Pure-C Unit Tests (`-O2 -Wall -Wextra -Werror`) — Host x86_64 & WSL2 QEMU AArch64 (`cortex_a53`)
| Module | Host x86_64 Assertions | WSL2 QEMU AArch64 Assertions | Notes |
| --- | ---: | ---: | --- |
| `xpan_stills_c2_v1` | `70,676 / 70,676` PASS | `70,676 / 70,676` PASS | REC Tally (`0` bar overlap), REC-calm filter, Clean-View mute/restore, `AUDL`/`VITL`/`FIZC` dispatch |
| `frame_guides_c2_v1` | `5,444 / 5,444` PASS | `5,444 / 5,444` PASS | Dual `16:9 + 9:16` (`0x9FF5`/`0xFFF4`), Triple `3:2 + 2.39 + 9:16`, `5×` bit-identical, `0` HUD/Tally overwrite |
| `digital_slate_c2_v1` | `430,494 / 430,494` PASS | `430,494 / 430,494` PASS | Menu-exit deferral (`menu_open == 1 -> 0`), `6`-frame white flash + `120`-frame `2.0 s` hold, `0` bar overlap, real JSON sidecars, `BENCH.TMP` unlinked |
| **Total** | **`506,614 / 506,614` PASS** | **`506,614 / 506,614` PASS** | `100%` parity between x86_64 and Cortex-A53 ARM64 |

### 3.2 Real ARM64 Visual PNG Verification (`renders/`, 640×480 RGBA4444 via `qemu-aarch64-static`)
| Render Artifact | Verified Pixel Metrics | Bar Overlap (`y < 48` / `y >= 432`) |
| --- | --- | :---: |
| `renders/xpan_rec_tally_frame.png` | `6,672` ARRI Crimson (`0xF22F`) tally px, Sony top/bottom HUD preserved | **`0 px`** |
| `renders/frame_guides_dual_16_9_9_16.png` | `456` `0x9FF5` (33% 9:16 rails), `992` `0xFFF4` (27% 90% safe rails), `6,672` REC Tally intact | **`0 px`** |
| `renders/frame_guides_triple_3_2_239_9_16.png` | `1,842` `0x9FF5` (3:2 OG + 9:16 rails), `1,004` `0xFFF4` (90% safe rails), 50% matte + HUD intact | **`0 px`** |
| `renders/digital_slate_clap_flash.png` | Frame 1/120: `215,040` px solid white optical flash header + `ROLL A SC01 TK01` + gold `TC` + `100%` bar | **`0 px`** |
| `renders/digital_slate_2s_hold.png` | Frame 30/120: `215,040` px 45° clapper stripes + `ROLL A SC01 TK01` + gold `TC` + `75%` countdown bar | **`0 px`** |

### 3.3 WSL2 Layer-1 QEMU Full Coexistence Proof (10-Module Wave 31 Stack)
Loaded and exercised together inside WSL2 Ubuntu `unshare -Ur -m` + `qemu-aarch64-static` + `guest_smoke_runner_aarch64`:
`cinema_lab_c2_v1` (L19/20) + `xpan_cp_c2_v1` (L16/17) + `scope_osd_c2_v1` (L36/37/38) + **`frame_guides_c2_v1`** (L36/37/38) + **`xpan_stills_c2_v1`** (L36/37/38) + **`digital_slate_c2_v1`** (L36/37/38) + `pro_audio_lab_c2_v1` (`0x05AAEA10`, L36/37/38) + `cinema_vitals_c2_v1` (`0x05AAE590`, L36/37/38) + `cine_fiz_cue_c2_v1` (`0x05AA76F0`, L36/37/38) + `cinema_lab_label_c2_v1` (L36/37/38):

- **`all_ok`:** `true`
- **Apply + Reapply Idempotency:** `10/10` PASS (`10/10` reapply OK)
- **Companion Level 36 Read-Only Checks:** `8/8` PASS (`APPLIED`)
- **Live AArch64 `pb_callbacks`:** `10/10` leaves (`90/90` row transitions, `mode_guard_ok = true` on all `10`)
- **`menu_walker.ok`:** `true` (`0` errors)
- **`menu_list_bounds.ok`:** `true` (`max_tab0_group_items = 15 <= 20`, `cont_008_children = 18 <= 20`, `max_visible_group_items = 16 <= 20`)
- **`live_leaf_row_leaks`:** **`0` leaks** across `1,425` leaves scanned (`962` stock-visible live leaves, `4,146` live rows)
- **Cross-Module Header Collision Audits:** **`0` overlaps** (`digital_slate`: `129` peer headers; `xpan_stills`: `93` peer headers; `frame_guides`: `42` peer headers)
- **Reverse-Order Putback (`putback_clean`):** `10/10` steps OK, `appfw_text_restored = true`, `cp_diff_bytes = 0`
