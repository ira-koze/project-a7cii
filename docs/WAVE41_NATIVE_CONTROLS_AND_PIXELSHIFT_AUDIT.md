# Wave 41 (`v41.0`) — Native Camera Craft, Unified `NATV` Interactive Controls, Clean Glass Wipe, Anamorphic IBIS / Focus Hold Fixes, `?` Help Audit & Honest Pixel Shift CP Disassembly

> **Release:** `v41.0` — *"Native Camera Craft & Interactive Controls"*  
> **Target:** Sony **ILCE-7CM2 (a7C II)**, Official Firmware Ver. `2.01` (`100%` Volatile RAM · `0` NAND · `0` mod NVRAM)  
> **Scope:** `24` rebuilt modules (`373` SHA-256 pinned `.so` modules) · **`65` Tracked Capabilities** (`27` Proven on Real Silicon / `28` Verified on Firmware & QEMU / `10` Opt-In Lab R&D)

---

## 1. Executive Summary

Wave 41 upgrades **19 Flagship & Frontier modules** from blind menu toggles into genuine on-screen Sony-style interactive controls powered by a single lock-free shared bus (`NATV` v1), delivers a true **100% Zero-Icon Clean Glass Double-Swipe**, resolves two high-priority field bugs (**P0 Anamorphic IBIS CP crash** and **P1 Focus Hold Row 5 AF-C Snap Focus**), promotes **Electronic Shutter Sound & Dial Switch SFX (`shutter_sound_c2_v1`)** to **Proven on Real Silicon** (`26 → 27` Proven / `29 → 28` Verified / `10` Lab = `65`), audits Sony's native `?` In-Camera Guide architecture, and publishes an exhaustive optical-flow + Cortex-R5 `cpapp-b.bin` disassembly proof of Sony's `TrinityShot` Pixel Shift implementation on ILCE-7CM2.

| Wave 41 Pillar | Modules Updated | Headline Engineering Result |
| --- | --- | --- |
| **Unified `NATV` Interactive Control & Key-Input Engine** | `menu_icons_ux_c2_v1` + **19+ peer modules** (`natv_card_bus.h`) | Single `768 B` lock-free bus at `H.data + 0x0800`: scannable V1–V4 QR cards, interactive modal cards, viewfinder reticles, live stereo L/R audio bars (`-6 dB` tick), 0-thread 3 s Film Recipe 9-pip confirmation strip, Focus Rack A↔B ruler, 4-slot stacked corner pills, right-edge EL Zone / False Color / IRE legends, and clean-UI-guarded read-only `InfraInput` hardware key routing. |
| **True 100% Zero-Icon Clean Glass Double-Swipe** | `xpan_stills_c2_v1` + `swipe_clean_ui_c2_v1` | Post-`GRM_gpermFinish()` `OffBitmap` zero-wipe clears 100% of Sony's stubborn Movie & Stills bars (Audio, AF, STBY/REC, Format, SD/Time, Battery, MM, ISO/WB) — even with 0 active overlays — while preserving Menus, Fn, Playback, Caution dialogs, P0 alerts, and `NATV_F_HOLD_IN_CLEAN` cards. |
| **P0 Anamorphic IBIS CP Crash Fix** | `anamorphic_ibis_c2_v1` | Relocated 52 B Thumb-2 hook from `XN=1` `"BOOT"` (`0x00115900`) to verified executable SOLID `.text` cache line `0x00C2FF40..0x00C2FF7F` (`b.w` `78 F1 21 BA`) + replaced mid-swap `ccache` with `cp_wake_heal`'s receipt-verified `rawpoke` I-cache flush (`0x00C2FF00`). |
| **P1 Focus Hold Row 5 AF-C Snap Focus Fix** | `focus_hold_c2_v1` | Sanitizes AF-C `0xFFFFFFFF` distance sentinel (`appFw 0x02DDF7F8`), defers `PID 0x4023`/`0x4020` until `ScreenManager` LiveView settles (`100 ms`), wakes `NID_FOCUS_POS_DISP` (`0x07E829D8`) via bounded zero-net `±2` MF steps, and restores AF cleanly on non-ring-touch aborts. |
| **Electronic Shutter Sound Promotion** | `shutter_sound_c2_v1` | **Promoted to Proven on Real Silicon** (`27` Proven / `28` Verified / `10` Lab = `65`). |
| **Honest `TrinityShot` Pixel Shift CP Audit** | `pixel_shift_c2_v1` *(kept in `Verified`)* | Real-silicon 4/16-shot 14-bit uncompressed `.ARW` sequencer + genuine MakerNote `0x202F`/`0x203C` proven; optical flow `(+0.06, -0.05) px` + exhaustive `cpapp-b.bin` disassembly prove Sony compiled out the IBIS piezo `(dx, dy)` step command on ILCE-7CM2 (queued for Wave 42 custom BIS Hall target-offset R&D). |
| **Ver. `2.01` Sony Native `?` Help Audit** | `MenuDataMgr` / `appFw.so` | Proved Screen `0x253` (`No38_helpguide`) resolves UXC bank `0xE3` via static article tree `appFw+0x05213D10` (`4,386` refs); safely omitted global short-header hook in favor of inline `NATV` key hints (`0` `libObj` leaks). |

---

## 2. Unified `NATV` v1 Interactive Control Engine (`tools/src/natv_card_bus.h`)

### 2.1 Bus Architecture & Memory Layout
`struct natv_bus` (`768 B = 0x300 B`, `_Static_assert` verified) resides inside `menu_icons_ux_c2_v1`'s 4 KB RW volatile data page at `H.data + 0x0800..+0x0AFF` (leaving `0x0B00..0x0FFF` free). Every peer Level 37 module discovers the bus lock-free through `menu_icons_ux_c2_v1`'s donor leaf `0x05A98018` (`+0xA8`, header magic `'UXER'` v1) using ARMv8.0 LL/SC atomics (`0` LSE, `0` ADRP, `0` FP/SIMD, `0` libc):

- **Header & Key Action Mailbox (`+0x000..+0x03F`, `64 B`):** `magic='NATV'`, `version=1`, spinlock, monotonic `card_seq` / `pill_seq` / `action_seq`, `action_src`, `action_key`, and telemetry counters (`render_draws`, `keys_routed`, `active_kind`, `active_pills`).
- **Primary Interactive Card (`+0x040..+0x23F`, `512 B`):** Supports four native layouts:
  - `NATV_KIND_CARD_CENTER` (`1`): Centered modal card (e.g., Interactive Digital Slate, status cards).
  - `NATV_KIND_CARD_QR` (`2`): Pairing / Crew card with crisp 2-module white quiet zone and integer-scaled `4×4..6×6 px/module` ISO/IEC 18004 V1–V4 QR bitmap (`qr_dim <= 33`, `qr_bits[144]`).
  - `NATV_KIND_RETICLE_METER` (`3`): Center optical corner-bracket viewfinder reticle + live `meter_l` signal bar and `meter_aux` threshold tick.
  - `NATV_KIND_STRIP_BOTTOM` (`4`): Compact bottom strip supporting `NATV_F_DUAL_METERS` (stereo L/R bars + `-6 dB` headroom tick), `NATV_F_RULER_MODE` (`A 1.2m --●-- B 3.8m` optical ruler), and segmented 9-pip Film Recipe confirmation strips.
- **Passive Corner Pill Ring (`+0x240..+0x2FF`, `4 × 48 B = 192 B`):** Up to 4 simultaneous stacked status pills (`<= 19` pure 7-bit ASCII chars, `*` mapped to middle dot) with optional micro progress bars (`NATV_PF_SHOW_PROG`), REC persistence (`NATV_PF_SHOW_REC`), automatic shift left of right-edge scope legends, and strict suppression in Swipe Clean View (`swipe_mute`) and Astro Night Red 650 nm (`scope_mode == 10`).
- **Right-Edge Vertical Scale Legends:** Automatically drawn by `uxer_render_offbitmap` when `scope_osd` EL Zone (`mode == 9`, `EV +6..0..-6`), False Color (`mode == 4`, `FC 100..0`), or IRE Spectrum (`mode == 5`, `IRE 100..0`) is active, yielding cleanly to Clean View.
- **Read-Only `InfraInput` Hardware Key Router:** When an active card is displayed on LiveView (`is_liveview && !rec_active`), `menu_icons_ux_c2_v1` polls Sony's read-only `InfraInput` singleton (`libObj + 0x002EB6F8`, using Ver. `2.01` physical key codes `CENTER=0x1AC`, `LEFT=0x15`, `RIGHT=0x1AF`, `UP=0x03`, `DOWN=0x30`, `MENU=0x1AB`, `TRASH/C2=0x1F8`) with opening-key seeding and `120 ms` debounce, pushing events via `natv_push_action()`. `menu_icons_ux_cave.S` (`0x01E79E88`, `360 B <= 512 B`, `0` collision with `arcade_optin @ 0x0179A20C`, `0` regression to `2x ISO`) safely neutralizes logical directional/center events while a visible `NATV` card captures them — sharing the exact same `clean_ui` guard (`is_clean_sid || swipe_mute || hud_off`) as `uxer_render_offbitmap` so hidden cards in Clean Glass, `HUD=Off`, or `DISP=No Disp. Info` NEVER swallow physical buttons, while `ttl_ms` still auto-expires cleanly while hidden (`562/562` assertions PASS).

### 2.2 Upgraded Flagship & Frontier Modules

Every upgraded module clears BOTH its interactive card (`natv_clear_card`) and passive corner pill (`natv_clear_pill`) cleanly on Row 0 `Off` and during Level 38 put-back/teardown:

| Module | `NATV` Source ID | Interactive Control / Visual Upgrade | Live Hardware Key Actions |
| --- | :---: | --- | --- |
| **`wifi_gallery_c2_v1`** | `42` | `CARD_QR` (V1–V3 RS QR of `http://<ip>:<port>/?pin=<pin>`, URL/PIN/iface/clients) + `WIFI :<port>` pill | `[CTR]` rotate PIN + QR live · `[MENU]` minimize to pill |
| **`srt_stream_c2_v1`** | `43` | `CARD_QR` (V2 RS QR of `srt://<ip>:9000`, HTTP `:8089` PIN, bitrate/120 ms/clients) + `SRT LIVE :9000` pill | `[CTR]` loopback self-test · `[MENU]` minimize to pill |
| **`qr_labs_c2_v1`** | `44` | `CARD_QR` (Crew QR cards w/ direct-OSD fallback) + `RETICLE_METER` Scanner lock reticle | `[L/R]` cycle Timecode / Slate / Wi-Fi / Recipe · `[MENU]` hide |
| **`field_triggers_c2_v1`** | `45` | `RETICLE_METER` (`TRAP`/`MOTION`/`LIGHTNING`/`CLAP`, live signal + threshold tick + shots) + `TRIG ARMED` pill | `[L/R]` tune sensitivity live · `[MENU]` minimize to pill |
| **`usb_audio_mic_c2_v1`** | `46` | `STRIP_BOTTOM` (`DUAL_METERS` stereo L/R + `-6 dB` tick, route/rate) + `USB-C 48K` pill | `[MENU]` minimize to pill |
| **`bt_earbud_mic_c2_v1`** | `47` | `STRIP_BOTTOM` (`DUAL_METERS` + `-6 dB` tick, `mSBC 16KHZ` / `CVSD 8KHZ`) + `BT MIC SCO` pill | `[MENU]` minimize to pill |
| **`bt_a2dp_mon_c2_v1`** | `48` | `STRIP_BOTTOM` (`DUAL_METERS` stereo L/R + `-6 dB` tick, `SBC 48KHZ`) + `BT A2DP` pill | `[MENU]` minimize to pill |
| **`melanin_tone_c2_v1`** | `49` | Passive corner pill only: `MST <band> · <ire> IRE` live spot updates | Passive (zero modal clutter) |
| **`apple_live_photo_c2_v1`** | `50` | Passive corner pill: `LIVE 3S` armed + live `NATV_PF_SHOW_PROG` save bar (`LIVE ... SAVE`) | Passive (zero modal clutter) |
| **`face_af_burst_c2_v1`** | `51` | Passive corner pill: `FACE HOLD` / `BURST <pct>%` with live buffer fill bar (`GOLD`/`WARN`) | Passive (zero modal clutter) |
| **`vintage_lens_c2_v1`** | `52` | Passive corner pill: `<focal>MM F<ap> IBIS` synced to bank & SD `LENSES.CFG` | Passive (zero modal clutter) |
| **`anamorphic_ibis_c2_v1`** | `53` | Passive corner pill: `ANAM IBIS 1.33X..2.0X` / `VERT 90 IBIS ...` | Passive (zero modal clutter) |
| **`focus_hold_c2_v1`** | `54` | Passive corner pill: `SNAP 2.5M`..`AF-LOCK` / `FOCUS HOLD` (`0 .data.rel.ro`) | Passive (zero modal clutter) |
| **`digital_slate_c2_v1`** | `16` | `CARD_CENTER` (`ROLL R01 · SC 01 · TK 01`, live SMPTE TC, Auto-Log) + `SLATE R01 S01 T01` pill | `[CTR]` Clap+Beep · `[R]` Take+1 · `[L]` Scene+1 · `[MENU]` hide |
| **`film_recipes_c2_v1`** | `4` | `STRIP_BOTTOM` (0-thread `3 s` confirmation strip `row/9` pips, `ACTIVE · 9 FILM LOOKS`) + `<RECIPE>` pill | `[MENU]` OK (0 LiveView key capture; 0 threads) |
| **`focus_rack_c2_v1`** | `6` | `STRIP_BOTTOM` (`RULER_MODE` live `A 1.2m --●-- B 3.8m` optical pull ruler) | `[MENU]` dismiss |
| **`ghost_overlay_c2_v1`** | `26` | `STRIP_BOTTOM` + live `SPOT <ire> IRE · Z<n>` / `GHOST <pct>%` pill | `[UP/DOWN]` nudge Ghost opacity `20% / 35% / 50% / 65%` live |
| **`raw_stack_c2_v1`** | `25` | Passive corner pill: `RAW STACK 4F/8F/16F` / `RAW HDR 3F` / `CINEMADNG 14B` (`NATV_PF_SHOW_PROG`) | Passive (live capture/DNG progress) |
| **`pixel_shift_c2_v1`** | `7` | Passive corner pill: `PSHIFT 4-SHOT` / `PSHIFT 16-SHOT` (parent + sub-interval commits) | Passive (0 NVRAM preserved) |
| **`pro_audio_lab_c2_v1`** | `27` | `STRIP_BOTTOM` (`DUAL_METERS` live stereo bars) + `AUDIO LTC` pill | `[MENU]` minimize to pill |
| **`astro_macro_lab_c2_v1`** | `21` | Passive corner pill: `ASTRO NPF` / `MACRO STACK` (strictly suppressed in Astro Night Red `mode==10`) | Passive (0 non-red glare) |

---

## 3. Compiled-C `640×480` NATV Visual Verification Renders

All six previews below were rendered directly by the compiled C `uxer_render_offbitmap` NATV renderer (zero mockups, zero metadata chunks):

| Wi-Fi Gallery V3 QR Card & Pills | Interactive Digital Slate Card | Field Triggers Reticle + EL Zone Legend |
| :---: | :---: | :---: |
| ![Wi-Fi Gallery QR Card](site/assets/renders/natv_wifi_qr.png) | ![Digital Slate Interactive Card](site/assets/renders/natv_slate_card.png) | ![Field Triggers Reticle and EL Zone Legend](site/assets/renders/natv_field_reticle.png) |

| USB-C Audio L/R Strip (`-6 dB` Tick) | Film Recipe Confirmation Strip + False Color Legend | True 100% Zero-Icon Clean Glass Wipe |
| :---: | :---: | :---: |
| ![USB-C Audio Stereo L/R Strip](site/assets/renders/natv_audio_strip.png) | ![Film Recipe 3-Second Confirmation Strip and False Color Scale](site/assets/renders/natv_film_scrubber.png) | ![True Zero-Icon Clean Glass Double-Swipe](site/assets/renders/natv_clean_glass.png) |

---

## 4. True 100% Zero-Icon Clean Glass Double-Swipe (`xpan_stills_c2_v1` + `swipe_clean_ui_c2_v1`)

In Sony ILCE-7CM2 Ver. `2.01`, Movie and Stills modes keep several native HUD widgets painted even when `DISP` PRMs are toggled (Audio meters, AF indicator, STBY/REC, File Format, SD/Time, Battery, MM exposure bar, ISO/WB box). Wave 41 solves this cleanly at the compositor boundary:

- **`xpan_stills_block.c` (`xpan_wipe_offbitmap`):** When `is_liveview && swipe_mute != 0 && !arcade_active && !is_clean_disp`, forces `active = 1` and `force_full_rect = 1`, then **immediately after `GRM_gpermFinish()`** zeros the entire `OffBitmap` (`0x0000` for `RGBA4444` `fmt==1`, `0x00000000` for `ABGR8888` `fmt==2`, 0 FP/SIMD). Critical P0 alerts, the 1.4 s swipe confirmation pill (`CLEAN VIEW · SWIPE SHOW`), Digital Slate, and explicit `NATV_F_HOLD_IN_CLEAN` modal cards still paint cleanly on top.
- **Unconditional UI Safety:** Whenever `!is_liveview` (Menus, Fn, Playback, Caution dialogs), the wipe NEVER executes. Exiting Clean Glass (`swipe_mute → 0`, Swipe Left, Menu, or Playback) sets `clear_ticks = 2` so Sony's full HUD repaints cleanly on the very next frame.
- **Zero-Overlay Support (`swipe_clean_ui_cave.S`, `1,488 B <= 2,048 B`):** Removed the `XPAN_SWIPE_OV_OFF == 0` gate so Movie and Stills shooters with zero active Cinema Lab overlays can double-swipe right to enter Stage 2 Clean Glass Wipe.
- **Footprint Discipline:** Deduplicating 7 peer-block discovery helpers into `resolve_peer_blk_avail` shrank `xpan_stills_c2_v1` L37 from `65,448 B` → **`65,224 B`** (`296 B` headroom under `65,520 B`), with zero struct offset shifts (`d->last_bar_h` bit 31).

---

## 5. P0 Anamorphic IBIS CP Crash Fix & P1 Focus Hold AF-C Snap Fix

### 5.1 P0 Fix: `anamorphic_ibis_c2_v1` (`0x00C2FF40` + Receipt-Verified I-Cache Flush)
Two root causes were identified and fixed simultaneously:
1. **Bug A — Non-Executable `"BOOT"` Region (`0x00115900`):** `0x00115900` resides inside SOLID `"BOOT"` (`0x00108000..0x00127FFF`), which Cortex-R5 MPU remaps `XN=1` (data-only). Executing the 52 B Thumb-2 directional gain hook triggered an instant CP prefetch abort. Wave 41 relocates `ANIBIS_CP_HOOK_CAVE_VA` to **`0x00C2FF40..0x00C2FF7F`** — a 64 B-aligned, 100%-all-zero executable SOLID `.text` cache line strictly disjoint from the `0x00C2FF00..0x00C2FF3F` I-cache flush stub and `0`-collision across all 4 Frontier profiles (`multi`, `pal`, `menus-only-lab-58k-50p`, `lab-raw-video`). The Capstone-verified 4 B Thumb-2 `b.w` patch at `0x00AB7AFA → 0x00C2FF40` is **`78 F1 21 BA`**; the 64 B RW data mailbox remains at `0x001158C0`.
2. **Bug B — Unsafe Mid-Swap CP I-Cache Flush:** Replaced `an_try_cp_icache_flush()` (which called `ccache` mid-swap and unverified-zeroed `0x00C2FF00`) with `cp_wake_heal_block.c`'s exact receipt-verified `an_cp_poke_raw32` flow: verifies `uipc_node+0x14 == 0x00BEF5C3` and `0x00C2FF00 == 0`, writes + readback-verifies the 56 B `ICIALLUIS+BPIALLIS+receipt` stub, raw-pokes `fn_slot = 0x00C2FF00` (**0 `ccache(0)` mid-swap**), polls `r_after > r_before` (`0x00117380`), raw-poke restores `0x00BEF5C3` + dual readback verifies, and **ONLY zeros `0x00C2FF00` after `final_rb == 0x00BEF5C3` is verified** (rolling back cleanly on `ANIBIS_ERR_ICACHE`).

### 5.2 P1 Fix: `focus_hold_c2_v1` Row 5 AF-C Snap Focus (`dist_mm=0xFFFFFFFF, pid_calls=0`)
Session 1 field telemetry showed Row 5 (`Snap Focus / Lock`) failing to drive focus when engaged from AF-C inside the menu (`dist_mm=0xFFFFFFFF`, `pid_calls=0`). Wave 41 fixes all four links in the chain:
1. **`fh_sanitize_dist_mm()`:** Maps Sony Ver. `2.01`'s AF-C hidden-distance sentinel `0xFFFFFFFF` (`-1`, from `appFw 0x02DDF7F8`) cleanly to `0u` while preserving `0x7FFFFFFF = INF`.
2. **ScreenManager LiveView Deferral:** Uses lock-free `hw_is_liveview_active()` (`APPFW_SCRMGR_PTR 0x075B1BB0`, `0x01E4BA34`, `0x01E4BD4C`) plus a 2-tick (`100 ms`) LiveView settle so `PID 0x4023(6)` and `PID 0x4020` never fire or stall while Sony's Menu is still open.
3. **AF-C → MF `NID_FOCUS_POS_DISP` Wake-Up:** When sanitized `meas_dist_mm == 0u`, `fh_snap_ctrl_step()` waits up to `16` ticks (`800 ms`), retries `PID 0x4023(6)` if still in AF, and emits up to 4 bounded zero-net alternating `±2` MF wake steps (`FH_SNAP_CMD_MF_STEP`) to wake CP distance telemetry (`0x07E829D8`) without tripping false ring-touch aborts — then converges cleanly across `2.5m → 5.0m → Hyperfocal → 1.5m → AF-Lock`.
4. **Safe Abort Restore:** Non-ring-touch aborts (`UNENCODED` / `NO_LENS` / `STALL` / `TIMEOUT`) restore the saved AF mode via `fh_snap_restore_if_saved()` so the shooter is never stranded in MF (deliberate `RING_TOUCH` intentionally stays in MF).

---

## 6. Honest Real-Silicon & CP Disassembly Audit — `TrinityShot` Pixel Shift (`pixel_shift_c2_v1`)

> **Transparency Principle:** Project a7C II never overclaims hardware behavior. `pixel_shift_c2_v1` remains honestly in the **`Verified`** tier (NOT falsely promoted to 1-pixel piezo `Proven`) with the exact split between what IS proven on real silicon and what Sony compiled out of ILCE-7CM2 Ver. `2.01`.

### 6.1 What IS Proven on Physical ILCE-7CM2 Ver. `2.01` Silicon
Physical testing on Sony ILCE-7CM2 Ver. `2.01` (`DSC09732..35`, `DSC09736..39`, `DSC09728..30`) confirmed:
- Zero-NVRAM 4-shot and 16-shot **14-bit uncompressed `.ARW` capture sequencer** (`Shortest`..`30s`, accepted cleanly in Manual `M == 4` and P/A/S, zero `CaptureManager.cpp:2082` semi-crashes, zero camera NVRAM writes).
- Emits genuine Sony **MakerNote `0x202F`** (`GroupID`, `1/4..4/4` shot index/count) and **`0x203C` UUID** tags — saving individual `.ARW` frames identical in format to the a7R V / a1 / a7CR (ready for Sony Imaging Edge Desktop or PixelShift2DNG) and functioning today as a zero-motion multi-frame 14-bit RAW noise-reduction burst.

### 6.2 What Sony Compiled Out of ILCE-7CM2 `cpapp-b.bin` (Optical-Flow + Disassembly Proof)
Stationary tripod optical flow between consecutive 4-shot frames (`DSC09729 2/4` vs `DSC09730 3/4`) measured **`(+0.06, -0.05) px`** rather than the expected **`±1.00 px` (`5.14 µm`)** piezo sensor shift. Exhaustive read-only ARMv7-R disassembly of Ver. `2.01` `cpapp-b.bin` proved why:

1. **Present & Live in `cpapp-b.bin`:**
   - `PID 0x40EE` (`0x00359E88`, `SET_TRINITY_MODE`) writes `mode` (`0=Off, 1=4-shot, 2=16-shot`) to `*(u32*)0x0165A8A0`.
   - `cap_mode == 0x17` (`0x00475AF0..0x00475BDC` → `0x00473C10` `ImageParam_Capture`) drives the multi-frame sequence; `0x00472880..0x00472902` (`WriteExifMakerNoteData_Public_TrinityShot`) writes `GroupID` (`[r2,#0x5a8c]`), `shot_idx+1`, and `total_shots` into MakerNote `0x202F`.
   - Per-shot counter `trinity_idx` (`*(u8*)0x01AD4630`) is updated via `0x0048F1E4 → BL 0x00B1C5D6` (`(shot_idx + 1) % total_shots`) and propagated `0x01AD4630 → [+0x261] → [+0x15c]` (`0x00329C00..18`, `0x008B6704..10`); bracket index is `*(u8*)0x01AD462F → [+0x260] → [+0x15b]`.
2. **Compiled Out — `0` IBIS Piezo Step Actuator References:**
   - Every AE/AWB/SteadyShot freeze lock reading `0x01AD4630` / `0x0165A8A0` (`0x0031E542`, `0x0032047A`, `0x008C23C4`, `0x008C453E`, `0x008C58C2`, `0x008B01E2`, `0x0033E180`, `0x0033E2C6`) checks ONLY boolean `([+0x574] != 0 && [+0x261] != 0)` to freeze exposure/WB/SteadyShot-enable (`0x01AD4682`) across shots 2..N.
   - The BIS/SteadyShot parameter builder (`0x0033E214..0x0033E31B`) checks `0x00A96D5C()` (`*(u32*)0x01107178 == 1`), `[r4,#0x15b]`, and `EnterCapturing` (`0x00B0885C`), and **clamps `[r4,#0x15c]` to boolean `0` or `1`** (`0x0033E296` / `0x0033E318`) — never dispatching an `(X, Y)` piezo step index.
   - `0x004638E2..FA → 0x00AF1196 → 0x0045F86C` maps `[r5,#0x15c]` via `0x00AEC634` (`0→0, 1→1, >=2→2`) only into `[r5,#0x314] → [fp,#0xac]` (SDF sensor capture parameter, not a BIS actuator).
   - **Both IBIS actuator drivers — CXD90057 BIS DSP (`0x0041B000..0x00424500`, `0x0041CE32`) AND External SPI IBIS Servo MCU (`0x00A60000..0x00AC2000`, `0x00A6ACD8`) — contain `0` references** to `0x01AD4630`, `0x01AD462F`, `0x01AD4682`, `0x0165A8A0`, or `0x01A3ABxx` *(note: `0x0041E9C8` reads `[*(0x01A03CDC)+0x15b]`, which is the Lens-Mount LIF BL struct per `0x00408F16`/`0x0040C21C`)*.

**Conclusion & Wave 42 Queue:** This is NOT a SteadyShot setting or single model-flag gate — Sony shipped the shared `CapMgr` multi-frame sequencer and MakerNote writer on ILCE-7CM2 while omitting the IBIS piezo `(dx, dy)` step command and step table from `cpapp-b.bin`. True physical `±1.00 px` sensor stepping on ILCE-7CM2 requires injecting a custom BIS Hall target-offset command into the CXD90057 BIS DSP / SPI IBIS servo packet — cleanly queued for **Wave 42 R&D**.

---

## 7. Ver. `2.01` Sony Native `?` (Trash) Menu Help Audit (`MenuDataMgr` / `appFw.so`)

Wave 41 audited `appFw.so`'s `MenuDataMgr` vtable (`0x0597D570`) to evaluate hooking Sony's native `?` (Trash button) In-Camera Guide for Cinema Lab & Frontier leaves:

- `vt[+0x080]` (`0x01B636FC`): returns the primary leaf title (`leaf+0x00/+0x08`).
- `vt[+0x0E0]` (`0x01B638AC`): returns the short secondary header (`leaf+0x0C`, already patched per module with `mktext`).
- `vt[+0x0F8]` (`0x01B59EC4`): returns `leaf+0x10` (`0xFFFFFFFF` on ISO and donor leaves).
- `vt[+0x130/+0x138/+0x140]`: row-level text getters.
- **Full `?` In-Camera Guide Path:** `EVENT_INPUT_TACT_DELETE_ON` (`0x02030001`) → `EVENT_FUNC_CUSTOM_IN_CAMERA_GUIDE_ON` (`0x02040001`) → Screen `0x253` (`No38_helpguide`), which resolves multi-paragraph descriptions from UXC bank `0xE3` (`string_english_f.uxc`, `0x021C6000..0x021C7FFF`) through a static category/article tree rooted at `appFw+0x05213D10` (`4,386` references) — **not** a single-`u32` leaf `mid` getter.

**Engineering Decision:** Do **not** hook `0x01B638AC` inside `menu_icons_ux_cave.S`: globally altering `vt[+0x0E0]` corrupts short headers across stock menus, and dynamically registering 26+ `mktext` help records leaks `libObj` entries during Level 38 put-back. Instead, the unified `NATV` cards present crisp, context-aware inline key hints (`[CTR]`, `[L/R]`, `[UP/DOWN]`, `[MENU]`) directly on LiveView with zero `libObj` leaks.

---

## 8. Electronic Shutter Sound Promotion & Verification Summary

- **Promoted to Proven on Real Silicon (`26 → 27` Proven / `29 → 28` Verified / `10` Lab = `65`):** `shutter_sound_c2_v1` (5 integer-DSP presets + SD `/PRIVATE/CINEMALAB/SHUTTER.WAV` + real e-shutter capture trigger `0x07E5BB38` + independent Row 6 `Dial Switch SFX` Movie↔Stills chime `0x07E5D5F0`) confirmed working cleanly on physical ILCE-7CM2 Ver. `2.01` hardware.
- **Zero-Regression Safety Bar Across All 24 Rebuilt Wave 41 Modules:** Every `.so <= 65,520 B`, `0 ADRP`, `0` ARMv8.1 LSE, `0` FP/SIMD, `0` NVRAM, `0` NAND, `0` unrelocated Section 1B PIC pointers, macOS `aarch64-macos` Mach-O clean (`#if !defined(HOST_TEST) && !defined(__APPLE__)`), full Host GCC `-Werror` + WSL2 QEMU AArch64 + Layer-1 Coexistence (`0/962` live-leaf leaks, `CP diff = 0 B`), and `373/373` SHA-256 pinned parity.
