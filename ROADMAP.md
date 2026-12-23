# Project a7C II (`ILCE-7CM2`, Ver. `2.01`) — Roadmap & Architecture Hub

> **Live Web Monograph:** [**`https://ira-koze.github.io/project-a7cii/`**](https://ira-koze.github.io/project-a7cii/) *(source in [`docs/site/`](docs/site/))*  
> **Desktop Manager:** [**Cinema Lab Studio Hub**](apps/studio_hub/README.md) (`python -B apps/studio_hub/launcher.py`)  
> **Offline Interactive Edition:** Open [`docs/roadmap.html`](docs/roadmap.html) locally in any browser (zero external CDN dependencies).

---

## Executive Snapshot (Waves 1 → 27)

| Metric | Verified Value | Proof Layer |
| --- | --- | --- |
| **Target Camera & Firmware** | Sony ILCE-7CM2 (a7C II), Ver. `2.01` (`IMX710` 33 MP FF + `CXD90057` BIONZ XR) | Official `BODYDATA.DAT` SHA-256 `eb4943e6…e1e31` |
| **Persistence & Brick Safety** | **100% Volatile RAM-Only** (`0` NAND writes, `0` `/usr` writes, `0` mod NVRAM writes — fail-closed Zero-NVRAM Pixel Shift) | Battery pull (10–15 s) restores 100% stock executable RAM |
| **Paid License Policy** | **0 Paid Sony Licenses Touched** (`LICENSE_TYPE_*` strictly excluded, incl. `LICENSE_TYPE_4K120P`, `LICENSE_TYPE_GRIDLINE`) | Automated binary & builder audits |
| **Suspend-to-RAM Wake-Heal** | **PROVEN ON SILICON (`911 ms`, `92/92` spans, `dmm_success=1`, `0` errors)** — coherent CP `SenSlave WR` staging (`0x36900000`) | Real unplugged wake `CT6_20261222T150639Z` + `3,518` host tests ([Proof](docs/WAVE24_WAKE_HEAL_PROVEN.md)) |
| **Wave 24 Frontier & Parity** | **Hyperfocal Servo Lock, Live Auto-ETTR, Proxy-OFF Guard, Digital TC Slate + JSON Sidecar, Rear LCD D65 Cal, Smart V30+ SD Unlock, 800T 3200K, Composable Grain `0..9` + `/DCIM/101CLEAN/`** | `71,883` Frontier + `6,319` LCD + `504` Recipes + `67` SD QEMU tests + `1,425`-leaf Layer-1 walk |
| **Wave 24 Reclaims & Silicon** | **Native CP Pre-Capture (`0.3/0.5/1.0s`), EVF `Auto:1/2` (500 ms Debounce), Opt-In Real Spot `XS/XL` + Custom AF, `1080p 3:2 HFR OG` & `Gate 3 PAL 50p 12-Bit`** | `24/24` Spot AF + `11/11` Silicon Oracle A–P + `12/12` ARMv7-R sim + WSL2 QEMU AArch64 PASS |
| **Wave 25 Textures, Astro & Polish** | **ARRI-Style Optical Cinema Textures, Opt-In Imola2 `--tune-grain`, Astro & Macro Lab (`>30s` Bulb / DoF Stacker / 650 nm Star HFR), Universal AF Limiter A–B, SD Write Bench, Shutter-Close Guard & 6 Earlier-Wave Polish Upgrades** | `119` Tex + `32` Grain + `201` Astro + `319` Rack + `103` Slate + `70,637` XPAN + `684` Polish + Layer-1 QEMU PASS ([Details](docs/WAVE25_TEXTURES_ASTRO_AND_POLISH.md)) |
| **Wave 26 Live FX, 3-IPC Scopes, Packaging & BT Mic** | **Live NEON Film FX (`#23` Halation + 35mm Grain), 3-IPC Scopes v4.1 (`scope_dmm_yield`), `3.44×` Faster 61 KB Film Rolls, 6-App Parity, Automated Release Packaging CI & Android BT Wireless Mic + `BTM1` Core** | `163` Live FX + `830` Scopes v4.1 + `19,567` Film Rolls + `38,291` DSQ + `128` Tex + `70,649` XPAN + `176` BT Core + Layer-1 QEMU PASS ([Details](docs/WAVE26_LIVE_FX_SCOPES_AND_ECOSYSTEM.md)) |
| **Wave 27 Mastering, Spectral LUTs, 29.97p Silicon, Motion Lab, Camera BT Mic, Forensics Doctor & 1-Command Fresh Setup** | **26-Child Cinema Lab, Imola2 `--imola-master` (`SM_NONE` flat 16×16 + SAO=0 + DBF=-6), 11-Stock Spectral 3D-MLUT v4 + LUT Lab, FF 4K 3:2 (`+20.96 ms`, 0 V-ROI) & 12-Bit Scope (`+12.23 ms`) @ `29.97p`, Motion & Time Lab (`#25`), Opt-In Camera BT Mic (`#24`), Forensics Doctor, GitHub CI & `setup_workspace.py` (`243/243` pins)** | Cold fresh-clone `243/243` build + `7/7` Layer-1 QEMU + `1,425`-leaf walk + `22/22` telemetry + `0E/0W` Oracle + CIE ΔE<sub>00</sub> & CI PASS ([Imola2](docs/WAVE27_IMOLA2_MASTERING.md) · [Color](docs/WAVE27_COLOR_SCIENCE.md) · [30p/Motion](docs/WAVE27_SILICON_30P_AND_MOTION_LAB.md) · [BT Mic](docs/WAVE27_BT_MIC.md)) |
| **Desktop Manager & Pages** | **Cinema Lab Studio Hub v27.0** (`apps/studio_hub/`, 35 modules + Forensics Doctor + Spectral LUT Lab + standalone Win/macOS/Linux releases) + **GitHub Pages Monograph** (`docs/site/`, 28 capabilities) | Automated REST/SSE/CSRF tests + WCAG AA & 0-leak verifiers |
| **100% FF 4K 50p/60p + 3:2 OG** | **Gate 2G v2 Native-`0x0821` 8-Lane Dual-Core + Imola2 `2CORE_ESRAM_SPEED` (`0x46f`) & HEVC/AVC L6.0 (`0xB4`/`0x3C`)** | 16:9 60p PROVEN ON SILICON (`C4208.MP4`, 37.54 s, 0 drops) + `8/8` ARMv7-R Silicon Oracle |
| **Automated Visual UI CI** | **WSL2 `qemu-aarch64-static` end-to-end Menu + State-Machine + 640×480 OffBitmap Visual Regression CI** | Apply/Re-Apply/Put-Back (`cp_diff=0 B`), `301/301` safe-zone & `1,425`-leaf menu walker PASS |

---

## 3-CPU System Architecture

Every capability coordinates across all three processors inside Sony's `CXD90057` (BIONZ XR) platform strictly in volatile LPDDR4 RAM:

```mermaid
flowchart LR
    HOST["Studio Hub / CLI / Android OTG / Bridge / iOS"] -->|"1-Session USB Service Mode<br/>054C:0E8A -> 054C:0336 (Jiritsu)"| AP

    subgraph CAM["Sony ILCE-7CM2 (Ver. 2.01) — 100% Volatile RAM"]
        direction LR
        AP["AP — Cortex-A53 Linux (AArch64)<br/>appFw.so · libmpr.so · libObj.so<br/>26-Child Cinema Lab · UXMB v1 Toast Bus · DMYL Yield<br/>Cinema HUD · Scopes v4.1 · 11-Stock Spectral 3D MLUT v4<br/>Focus Rack · Textures · Live Film FX · Motion Lab · BT Mic · Astro/Macro · Slate · Film Rolls · Wake-Heal"]
        CP["CP — Cortex-R5 BIONZ XR (ARMv7-R)<br/>cpapp-b.bin (Base 0x00108000)<br/>IMX710 SPI · 8-Lane SLVS-EC · CamCore<br/>CamLrc · CamDev · Cine EI · Focus Map · XPAN · TRINITY"]
        IMOLA["Imola2 — Video Codec DSP<br/>av-cam.bin (VIPT Cache-Safe)<br/>2CORE_ESRAM_SPEED · HEVC/AVC L6.0<br/>4K/5.7K/6.9K Open Gate + Pro Bitrate + Proxy"]
        SENS["IMX710 33 MP Sensor<br/>7008x4672 (12-bit 24p/25p)<br/>3504x2336 (11-bit MODE_SEL=0x08 50p/60p)"]
    end

    AP <-->|"IPC / DMMCP DMA / RW Registers<br/>0x00115780 (OG) · 0x00117000 (FF60p)"| CP
    AP <-->|"libmpr.so MP4/PROF + 0x459f10 Aspect"| IMOLA
    CP <-->|"SLVS-EC 8-Lane + DMM 4336x2438"| IMOLA
    SENS -->|"SLVS-EC 8-Lane (T_ro = 12.41 ms @ 60p)"| CP
    AP -.->|"Proven Wake-Heal (default ON; --no-wake-heal opt-out)<br/>Auto-Restores 7 CP Modules on Resume (911 ms)"| CP
```

---

## Status Legend & Honest Engineering Bar

- **PROVEN ON SILICON** — Exercised and verified on physical ILCE-7CM2 Ver. `2.01` hardware (clips, stills, live USB telemetry, or OSD captures).
- **SOFTWARE-VERIFIED / BENCH-READY** — Passing static Capstone/ELF/0-NVRAM audits, pure-C host tests, ARMv7-R Concrete Silicon Oracle invariants (`A–P`), global collision audit, and WSL2 `qemu-aarch64` full apply/Put-Back + visual OffBitmap CI.
- **PROTOTYPED / FRONTIER BLUEPRINT** — Grounded in Ver. `2.01` binary disassembly, timing math, and/or host + AArch64 NEON PoCs ready for next build wave.
- **HONEST NO-GO / SILICON CEILING** — Proven impossible or compiled-out in Ver. `2.01` firmware with exact addresses and cycle math ([`docs/HONEST_NO_GOS_AND_LIMITS.md`](docs/HONEST_NO_GOS_AND_LIMITS.md)).

---

## Release Evolution Roadmap (Waves 1 → 27)

### Phase I — Foundations & Multi-Resolution Open Gate (Waves 1–4)

| Wave | Milestone | Status | Key Technical Breakthrough | Documentation |
| :---: | --- | --- | --- | --- |
| **W1–W2** | **ILCE-7CM2 Ver. `2.01` Mapping & Safe RAM Loader** | **PROVEN ON SILICON** | Confirmed `PRODUCT_MODEL_PP` (col `9`), inventoried `6,450` `BKID_APP_*` records, built zero-NAND Jiritsu loader (`<= 65,520 B`, `DT_SONAME=libJit.so`, `0` LSE). | [`PRODUCT_CLASS.md`](docs/PRODUCT_CLASS.md) · [`MEMORY_MAP_AND_VERIFICATION.md`](docs/MEMORY_MAP_AND_VERIFICATION.md) |
| **W3** | **Auto-Safe 3-CPU Open Gate (`4K 3:2`, `5.7K 3:2`, `6.9K 2.4:1`, `1080p 3:2`)** | **PROVEN ON SILICON** | Coordinated `cpapp` + `av-cam` + `libmpr` resolvers with automatic `16:9` fallback for `30/50/60/120p`, S&Q, Time-Lapse, and Proxy; preserved Gyroflow `NonRealTimeMeta`. | [`OPEN_GATE_ARCHITECTURE.md`](docs/OPEN_GATE_ARCHITECTURE.md) |
| **W4** | **Live 6-Mode In-Camera Switcher (`--mode multi`) + Beyond-5.7K PAL** | **PROVEN ON SILICON** | Live switching across `Off 16:9 / 4K 3:2 / 4K 2.4:1 / 5.7K 3:2 / 5.7K 2.4:1 / 6.9K 2.4:1` (`0` NVRAM), plus PAL `6.1K`/`6.5K`/`5.7K 4:3`. | [`WAVE6_OG_MENU_UX.md`](docs/WAVE6_OG_MENU_UX.md) |

### Phase II — Cinema Ergonomics, Live Scopes & Native Parity (Waves 5–14.1)

| Wave | Milestone | Status | Key Technical Breakthrough | Documentation |
| :---: | --- | --- | --- | --- |
| **W5** | **Cinema Pro Pack (11 Gem Groups) + Hardware Scope Probe** | **PROVEN ON SILICON** | Unlocked 11 hidden non-licensed Sony cinema groups (`Cam ID + Reel#`, 12-slot Playback Fn, Flex Exposure CKs, Speed Boost, 14 Sleepers) + zero-write L31 `VPH`/`OffBitmap` probe. | [`CINEMA_PRO_GEMS_WAVE5.md`](docs/CINEMA_PRO_GEMS_WAVE5.md) · [`WAVEFORM_OSD_WAVE5.md`](docs/WAVEFORM_OSD_WAVE5.md) |
| **W6–W9** | **Shutter Angle v22, True Cine EI v4, Big6 v2, Main Control v2, Live Scopes OSD** | **PROVEN ON SILICON** | True `ISO 800 / 3200` dual-CPU Cine EI (zero +7 EV MLUT banding, Peaking step-down), deterministic `180° -> 1/50` Shutter Angle, Big6 Home Screen, 4K Pro Bitrate & NTSC 30p HEVC, ARM64 NEON Scopes OSD. | [`CINEMA_FEATURES.md`](docs/CINEMA_FEATURES.md) · [`WAVE6_LIVE_SCOPE_OSD.md`](docs/WAVE6_LIVE_SCOPE_OSD.md) · [`WAVE6_SHUTTER_V22_REPORT.md`](docs/WAVE6_SHUTTER_V22_REPORT.md) |
| **W10–W12** | **De-Squeeze v2, Film Rolls, XPAN Stills, Stills FX & QEMU Harness** | **PROVEN ON SILICON** | Universal EVF/LCD/HDMI De-Squeeze + D-cache coherent per-clip PB aspect bridge (`0x459f10`), 12-look `Photo == Movie` Film Rolls, XPAN `65:24`/`2.35:1` stills + 60 fps OSD Toasts, 33 MP Double Exposure, WSL2 `qemu-aarch64` harness & 4-platform companion apps. | [`WAVE10_FEATURES_AND_QEMU.md`](docs/WAVE10_FEATURES_AND_QEMU.md) · [`CROSS_PLATFORM_APPS.md`](docs/CROSS_PLATFORM_APPS.md) |
| **W13–W14.1** | **Focus Map `45/45`, Full-Gate Markers, Cross-Codec Playback & Direct-DCT Grain** | **PROVEN ON SILICON** | 1-word `cpapp` Focus Map `3:2` fix (`0x00a45344`), full OG/Scope Shooting Markers & free Grid Lines `1..4`, Cave 2 cross-codec `MoviePlayer` reopen + `avdec_og_c2_v2` VIPT underflow grace, Direct-DCT 35mm grain (`~0.75 s`) + hybrid NEON halation. | [`WAVE10_FEATURES_AND_QEMU.md`](docs/WAVE10_FEATURES_AND_QEMU.md) · [`TROUBLESHOOTING_AND_PERSISTENCE.md`](docs/TROUBLESHOOTING_AND_PERSISTENCE.md) |

### Phase III — Cinema Lab Hub, 100% FF 4K 50p/60p, Volatile Pixel Shift & Self-Healing RAM (Waves 15–22)

| Wave | Milestone | Status | Key Technical Breakthrough | Documentation |
| :---: | --- | --- | --- | --- |
| **W15–W19** | **Cinema Lab Hub, 23-Grid Atlas, 20³ HW 3D MLUT v2, 11-Mode Scopes v3, Focus Rack & ARMv7-R Oracle** | **PROVEN ON SILICON** | Dedicated `MENU -> Cinema Lab` tab, 12 Dual-Aspect Frame Guides + 6 NEON Mattes + 23 Composition Grids, 9 Film Recipes, 5 zero-USB procedural `20³` IPSX HW 3D MLUTs + 16-slot `.cube` USB pusher, eased Focus Rack A↔B, 11-mode Scopes v3 (`EL Zone` + `650nm Astro Red`), and concrete ARMv7-R Silicon Oracle (`cp_oracle.py`). | [`WAVE15_CINEMA_LAB_AND_FF60P.md`](docs/WAVE15_CINEMA_LAB_AND_FF60P.md) |
| **W20–W21.2** | **Gate 2G v2 100.00% FF 4K 50p/60p + Imola2 `2CORE_ESRAM_SPEED` + RAM-Only CP Wake-Heal** | **16:9 60p & WAKE-HEAL PROVEN ON SILICON (`C4208.MP4` + `CT6_20261222T150639Z` `911 ms`) · 3:2 OG 60p Verified** | Solved RDC6 64-px alignment (`dw=-576`), native 8-lane `MODE_SEL=0x08` (`T_ro = 12.41 ms`), bounded 4-VD `0x01210F4A` pulse, Imola2 `2CORE_ESRAM_SPEED` (`0x46f`) + HEVC/AVC Level 6.0 (`0xB4`/`0x3C`) for `3840×2560 @ 60p`, and silicon-proven Wake-Heal LZSS pool (default ON; `--no-wake-heal` opt-out) restoring all 7 CP modules in `911 ms` across Suspend-to-RAM. | [`WAVE15_CINEMA_LAB_AND_FF60P.md`](docs/WAVE15_CINEMA_LAB_AND_FF60P.md) · [`WAVE24_WAKE_HEAL_PROVEN.md`](docs/WAVE24_WAKE_HEAL_PROVEN.md) |
| **W21.3** | **100% Volatile Zero-NVRAM Native Sony Pixel Shift (`TRINITY` `PID 0x40ee`)** | **SOFTWARE-VERIFIED / BENCH-READY** | Unlocks stock live `TRINITY` (`MID 0x130`, 4/16-shot + 18 intervals, `0` `LICENSE_TYPE_*`) with fail-closed Zero-NVRAM neutralization across `10/10` Backup hash maps + `20/20` RB-trees. | [`HONEST_NO_GOS_AND_LIMITS.md`](docs/HONEST_NO_GOS_AND_LIMITS.md) · `tools/src/pixel_shift_block.c` |
| **W22** | **Opt-In Lab R&D: Non-Licensed 100% FF `2.40:1` CinemaScope `3840×1600 @ 120p/100p`** | **OPT-IN LAB R&D (SILICON DEBUG)** | Upgrades FREE stock `XAVC S HD 120p/100p` (`0` `LICENSE_TYPE_4K120P`) via IMX710 `3504×1460` V-ROI (`T_ro = 7.94 ms`) -> `4336×1806` LRC -> `3840×1600` Imola2 `2CORE_ESRAM_SPEED` AVC High L6.0. | `tools/src/scope120p_cp_drv.c` · `tools/builders/verify_scope120p_v1.py` |

### Phase IV — Wave 23: Cinema Craft, Automated Visual CI, Low-Latency Scopes, Studio Hub & Public Release

| Track | Milestone | Status | Key Technical Breakthrough | Documentation |
| :---: | --- | --- | --- | --- |
| **W23A** | **"Never Lost" Cinema UX, `UXMB` v1, `Cinema HUD` (`0x281`), 16-Child Lab & `W23-P1` Fix** | **VERIFIED IN AARCH64 VISUAL CI (`14/14` + `301/301` + `41/41`)** | Pure-Stock 0 px rule, 64-glyph UTF-8 font (+14 glyphs), 4-slot CAS `UXMB` v1 toast bus (`+0xDA0`), physical-meter 4-dock Focus Rack (`C0..C3`, `0 px` scope/legend overlap), Zone D3 ARRI Focus Tape, FF60 v2 & Wake-Heal accent fixes, `W23-P1` 4-word prologue fix (`10/10` Film Recipes + `ST->FL` Auto-Activate with `fx3_pack` active), F-11 dynamic compaction. | [`WAVE23_CINEMA_UX_CRAFT.md`](docs/WAVE23_CINEMA_UX_CRAFT.md) · [`WAVE23_QEMU_UI_CI.md`](docs/WAVE23_QEMU_UI_CI.md) |
| **W23B** | **Zero-Lag 60fps Scopes v4 & Waves 1–20 Polish** | **SHIPPED & VERIFIED IN AARCH64 CI (UPGRADED TO 3-IPC v4.1 IN WAVE 26)** | Diagnosed full ~500 ms motion lag chain; deployed `waveform_fc_core_v4.{h,c}` (`1.91×–3.47×` Cortex-A53 NEON speedup, `0` diffs) + `mlut_scope_peer_v3.h` (Tier A 0.0 ms 60fps HW IPSX False Color/IRE/ELZ/Astro Red + Tier B 15× fewer DMAs + `DRAW_STATE_B=0`) + fixes for vertical anamorphic guides, Shutter P/A/iAuto guard, `4:3`/`hev1` proxy, and Scope icon dedup. | [`WAVE23_LOWLAT_SCOPES_AND_POLISH.md`](docs/WAVE23_LOWLAT_SCOPES_AND_POLISH.md) · `tools/src/waveform_fc_core_v4.c` |
| **W23-Env** | **28/28 Concrete IMX710 Silicon Envelope & High-FPS Roadmap** | **COMPLETE (28/28 EVALUATED)** | Proved `1080p 3:2 Open Gate` @ `50p / 59.94p / 100p PAL` are Strong Go (`+1.48..+11.48 ms` positive margin, `ZAF_ALT`-clean); quantified PAL 50p 12-bit 28-block (`+0.72 ms`) vs 29-block (`+0.054 ms`) and NTSC `29.97p` tight timing envelopes. | [`WAVE23_SILICON_ENVELOPE.md`](docs/WAVE23_SILICON_ENVELOPE.md) |
| **W23-Grain** | **Live Video Organic Grain & 4.89 ms ARM64 NEON Halation PoC** | **PROTOTYPED & QEMU-BENCHMARKED** | Mapped full BIONZ XR `MBL_ISP0..3` / `CAMHEAD NADD` / `CamNrv` / `Imola2 --tune grain` registers + built 494-instruction freestanding ARM64 NEON LiveView halation & grain PoC (`4.89 ms/frame` in QEMU, `tools/src/live_halation_neon.{h,c}`). | [`WAVE23_LIVE_VIDEO_GRAIN_HALATION.md`](docs/WAVE23_LIVE_VIDEO_GRAIN_HALATION.md) · `tools/src/live_halation_neon.c` |
| **W23-Reclaim & Frontier** | **No-Go Reclaim, Parity Gems & Top 6 Zero-Cave Frontiers** | **BLUEPRINTS COMPLETE (BINARY-PROVEN)** | Reclaimed live CP `TimeshiftQueueController` (Pre-Capture), `Spot XS/XL` / Custom AF window hooks, and `Auto:1/2` eye-sensor debounce; mapped FX3/a7V/Fujifilm parity gems + 6 zero-cave frontiers (Hardware Bulb Intervalometer, Optical Focus Stacker, ARRI Textures, SD Speed Bench, Cinema Slate + TC, 1-Tap ETTR). | [`WAVE23_RECLAIM_BLUEPRINTS.md`](docs/WAVE23_RECLAIM_BLUEPRINTS.md) · [`WAVE23_PARITY_GEMS.md`](docs/WAVE23_PARITY_GEMS.md) · [`WAVE23_UNHEARD_OF_FRONTIER.md`](docs/WAVE23_UNHEARD_OF_FRONTIER.md) |
| **W23-Release** | **Cinema Lab Studio Hub + GitHub Pages Monograph (`ira-koze/project-a7cii`)** | **SHIPPED** | Launched zero-dependency **Cinema Lab Studio Hub** installer app (`apps/studio_hub/`) with modular toggles & Proven Wake-Heal (default ON / `--no-wake-heal` opt-out), plus the editorial GitHub Pages monograph (`docs/site/`) with interactive Studio Hub configurator, SVG diagrams, and prominent community credits. | [`apps/studio_hub/README.md`](apps/studio_hub/README.md) · [`docs/site/`](docs/site/) |

### Phase V — Wave 24: Proven Wake-Heal, Frontier Cinema Tools, Reclaimed No-Gos, Tier-1 Parity & New Silicon Modes

| Track | Milestone | Status | Key Technical Breakthrough | Documentation |
| :---: | --- | --- | --- | --- |
| **W24-WakeHeal** | **Suspend-to-RAM CP Wake-Heal Promotion (`911 ms`, `92/92` spans)** | **PROVEN ON SILICON** | Forensic proof on physical Ver. `2.01` hardware (`CT6_20261222T150639Z`): coherent CP-side `SenSlave WR` staging (`0x36900000`) executes `WH_ICACHE_STUB`, restores `0x00bef5c3`, and recovers all 7 pooled CP modules with `dmm_success=1`, `0` errors, `0` NAND. | [`WAVE24_WAKE_HEAL_PROVEN.md`](docs/WAVE24_WAKE_HEAL_PROVEN.md) |
| **W24-Frontier** | **Hyperfocal Lock, Live Auto-ETTR, Proxy-OFF Guard & Digital TC Slate** | **VERIFIED (HOST + QEMU + LAYER-1 FIRMWARE)** | 1-click Hyperfocal Servo Lock + Zone D3 Near/Far DoF bar; Zero-DMA Live Auto-ETTR (`0.1 EV` + Standby snap); Live `BKID 0x0276` `PRX!` Proxy-OFF warning; `0 B` cave Digital TC Slate + HW sync beep + `/mnt/sd/PRIVATE/CINEMALAB/<CLIP>_SLATE.JSON` (`71,883` QEMU assertions + `1,425`-leaf menu walk PASS). | [`WAVE24_FRONTIER_AND_SILICON.md`](docs/WAVE24_FRONTIER_AND_SILICON.md) |
| **W24-Parity** | **Rear LCD D65 Cal, Smart V30+ SD Unlock, 800T 3200K, Composable Grain & UVC Guard** | **VERIFIED (HOST + QEMU + ARMV7-R SIM)** | Disjoint `panel_idx=0` Rear LCD D65/Warm Cinema LUTs (`0 B` EVF touched, `6,319/6,319` PASS); Smart `>=240 Mbps` V30+ SD V60/V90 unlock (`67/67` QEMU PASS); CineStill 800T `3200K` Tungsten WB (`504/504`); Per-Stock Grain `0..9` + `/DCIM/101CLEAN/` clean backup; 12-byte Thumb-2 UVC Webcam guard (`40/40` ARMv7-R PASS). | [`WAVE24_PARITY_AND_RECLAIM.md`](docs/WAVE24_PARITY_AND_RECLAIM.md) |
| **W24-Reclaim** | **Native CP Pre-Capture, EVF `Auto:1/2` Debounce & Real Spot `XS`/`XL` Custom AF** | **VERIFIED (HOST + QEMU + ARMV7-R ORACLE)** | Overturned 3 early No-Gos cleanly in volatile RAM: live 500-node CP `TimeshiftQueueController` Pre-Capture (`0.3s/0.5s/1.0s`, S1/AF-ON, `0 B` cave); EVF `Auto:1` LCD-Open Lock & `Auto:2` 500 ms anti-chest debounce (`148 B` AP cave); opt-in Real Spot `XS/XL` + Custom Cinema AF (`--af-spot`, 5 CP hooks + AP reticle, `24/24` Oracle + `44/44` QEMU PASS). | [`WAVE24_PARITY_AND_RECLAIM.md`](docs/WAVE24_PARITY_AND_RECLAIM.md) |
| **W24-Silicon** | **`1080p 3:2 HFR OG` (50/59.94/100p PAL) & `Gate 3 PAL 50p 12-Bit 2.40:1`** | **VERIFIED (4-STAGE ORACLE + QEMU)** | Opt-in positive-margin IMX710 modes: `--lab-og1080-hfr` (`T_ro=8.52 ms`, 10-bit 4:2:2 `100p PAL` YC pool, `119.88p NTSC` stock) & `--lab-gate3-pal50` (`7008×2688` 28-block 12-bit unbinned → `3840×1600 @ 50p`, `T_ro=19.281 ms`, `Normal2Core`; `11/11` Oracle A–P, `12/12` ARMv7-R, `330+163` resolver PASS). | [`WAVE24_FRONTIER_AND_SILICON.md`](docs/WAVE24_FRONTIER_AND_SILICON.md) |

### Phase VI — Wave 25: Optical Cinema Textures, Imola2 `--tune-grain`, Astro & Macro Lab, Field Utilities & Deep Earlier-Wave Polish

| Track | Milestone | Status | Key Technical Breakthrough | Documentation |
| :---: | --- | --- | --- | --- |
| **W25-A** | **ARRI-Style Optical Cinema Textures (`#21`) + Opt-In Imola2 `--tune-grain`** | **VERIFIED (HOST + QEMU + LAYER-1 FIRMWARE)** | `cinema_textures_c2_v1` (`0x0454/0x059C1C90`, `0 B` cave): 6 decoupled YKNR/CAMNRS/LFNR/YAP curves keeping CCNR (`0x018aa114`) & EVF (`0x0227ad94`) 0 B touched (`119/119` PASS). Opt-in `imola_tune_grain_c2_v1` (`--tune-grain`, L19/20 VIPT `av-cam.bin` `HevcSaoMode=0, DbfAlpha/Beta=-6`, 100% Wake-Heal safe, `32/32` PASS). | [`WAVE25_TEXTURES_ASTRO_AND_POLISH.md`](docs/WAVE25_TEXTURES_ASTRO_AND_POLISH.md) |
| **W25-B** | **Astro & Macro Lab (`#22`: `>30s` Bulb, Optical Focus Stacker & 650 nm Star HFR)** | **VERIFIED (HOST + QEMU + LAYER-1 FIRMWARE)** | `astro_macro_lab_c2_v1` (`0x0057/0x05AE7018`, 8 native rows `362..369`, `0 B` cave): native `PID 0x4159` `>30s` Bulb Intervalometer w/ 45 °C cooling gap, Optical-DoF `A→B` Focus Stacker via live `PID 0x40CE` Silent E-Shutter, and pure-integer `isqrt64` 650 nm crimson Star HFR/FWHM Meter (`201/201` PASS). | [`WAVE25_TEXTURES_ASTRO_AND_POLISH.md`](docs/WAVE25_TEXTURES_ASTRO_AND_POLISH.md) |
| **W25-C** | **Universal AF Limiter A–B, Sensor Hours/SD Bench/Shutter-Close Guard & 23-Child Hub** | **VERIFIED (HOST + QEMU + LAYER-1 FIRMWARE)** | `focus_rack` Row 13 universal 50 Hz AF Limiter A–B + `[AF LIM]` HUD (`319/319`); `digital_slate` clean-room `"a7cii.slate.v1"` + Sensor Hours/Thermal/Pitch JSON + Row 6 SD Write Bench + Row 7 Shutter-Close Guard (`103/103`); 23-child `cinema_lab` + `xpan_stills` Astro peer OffBitmap hook (`70,637/70,637`). | [`WAVE25_TEXTURES_ASTRO_AND_POLISH.md`](docs/WAVE25_TEXTURES_ASTRO_AND_POLISH.md) |
| **W25-D** | **Deep Earlier-Wave Polish (`[P2-01/03/04]`, `[P3-01/02]`, `[AP-UVC]`)** | **VERIFIED (HOST + QEMU NTSC/PAL + 684/684 SELFTEST)** | `dsqmenu_c2_v2` Playback toggle + 3-DMA cached preflight (`38,231`); `stills_fx` 250 ms burst retry & zero-leak drain; `film_rolls` 6-slot real Ver. `2.01` CL auto-restore (`18,057`); `cineei_ui_c2_v4` full ISO 800 Focus Peaking; `big6_home_c2_v2` Movie/Stills gate; `og_menu[_pal]` live `usb_streaming_mode` UVC 16:9 safe guard. | [`WAVE25_TEXTURES_ASTRO_AND_POLISH.md`](docs/WAVE25_TEXTURES_ASTRO_AND_POLISH.md) |

### Phase VII — Wave 26: Live NEON Film FX, 3-IPC Scopes v4.1, Fast Bulk Film Rolls, Full Companion Parity, Release Packaging & Android BT Wireless Mic

| Track | Milestone | Status | Key Technical Breakthrough | Documentation |
| :---: | --- | --- | --- | --- |
| **W26-A** | **Scopes v4.1 (`3-IPC` Persistent DMM + `scope_dmm_yield`) & `3.44×` Faster 61 KB Film Rolls** | **VERIFIED (HOST + QEMU + LAYER-1 FIRMWARE)** | `scope_dmm_yield.h` Dekker `DMYL @ dp+0x17F080` wired across all 5 Unit `0x192` peers (`scope_osd` `35 → 3` CP IPCs/frame = `11.7×` reduction, `551+279+11` PASS); `film_rolls_c2_v1` `61,440 B` bulk 4-cluster DMA cuts switches `62 → 18` DMAs (`3.44×` faster, `19,567/19,567` PASS); `dsqmenu` (`38,291`) & `cinema_textures` (`128`) yield-safe. | [`WAVE26_LIVE_FX_SCOPES_AND_ECOSYSTEM.md`](docs/WAVE26_LIVE_FX_SCOPES_AND_ECOSYSTEM.md) |
| **W26-B** | **Live Film FX (`#23`: Real-Time NEON Halation + 35mm Grain) & 24-Child Hub** | **VERIFIED (HOST + QEMU NEON + LAYER-1 FIRMWARE)** | `film_fx_live_c2_v1` (exclusive donor `0x0110/0x05ADDAD8`, 7 presets, `0 B` cave, `100%` RO DMA, `15,136 B` PIC, `163/163` Host+QEMU NEON `0` pixel diffs); 24-child `cinema_lab` (`103/103`) + `xpan_stills` Porter-Duff UNDER compositing (`70,649/70,649`) strictly beneath bars/guides/HUD & yielding to full-field scopes. | [`WAVE26_LIVE_FX_SCOPES_AND_ECOSYSTEM.md`](docs/WAVE26_LIVE_FX_SCOPES_AND_ECOSYSTEM.md) |
| **W26-C** | **6-App `v26.0` Parity & Automated Cross-Platform Release Packaging** | **VERIFIED & SHIPPED** | Synced `studio_hub` (`17/17`), `desktop` (`23/23`), `bridge` (`15/15`), `android` OTG, and `ios-companion` to `v26.0` (`34` toggles, `50`-step Flagship); added `.github/workflows/release-studio-hub.yml` (Win `.exe` / macOS `.app.zip` / Linux + `SHA256SUMS.txt`) + live-tested Windows `.exe`. | [`WAVE26_LIVE_FX_SCOPES_AND_ECOSYSTEM.md`](docs/WAVE26_LIVE_FX_SCOPES_AND_ECOSYSTEM.md) · [`apps/README.md`](apps/README.md) |
| **W26-D** | **Android Bluetooth Wireless Mic Companion & Camera `BTM1` Audio Core** | **OFFLINE-VERIFIED (HOST + QEMU + CAPSTONE) · SILICON PROBE READY** | Complete Kotlin Compose app (`apps/android-bt-mic/`: 48 kHz capture, limiter, `IMA-ADPCM 195k`/`PCM16`, foreground service, stale-bond reconnect) + freestanding `7,620 B` PIC `bt_mic_core.{h,c}` (`176/176` Host+QEMU, bit-exact C↔Kotlin vectors) grounded in Ver. `2.01` `libbsa.so` & `av-cam.bin` `CdLpcmPinSender` (`0x082fd8`). | [`WAVE26_BT_MIC_ARCHITECTURE.md`](docs/WAVE26_BT_MIC_ARCHITECTURE.md) |

### Phase VIII — Wave 27: Imola2 Cinema Mastering, Spectral 3D-MLUT v4 + LUT Lab, 29.97p Silicon Modes, Motion & Time Lab, Camera-Side BT Mic, Forensics Doctor & 1-Command Fresh-Clone Setup

| Track | Milestone | Status | Key Technical Breakthrough | Documentation |
| :---: | --- | --- | --- | --- |
| **W27-A** | **Imola2 Hardware Cinema Mastering (`--imola-master`)** | **VERIFIED (HOST + QEMU + LAYER-1 FIRMWARE)** | `imola_cinema_master_c2_v1` (L19/20 VIPT `av-cam.bin`, 0 CP touches, Wake-Heal safe): flat 16×16 `ScalingListMode=SM_NONE` + `HevcSaoMode=0` + `DbfAlpha/Beta=-6` verified against MIPS32 `vcd_firmware_imola2.bin`; supersedes legacy `--tune-grain`. | [`WAVE27_IMOLA2_MASTERING.md`](docs/WAVE27_IMOLA2_MASTERING.md) |
| **W27-B** | **11-Stock Spectral 3D-MLUT v4 & Parametric LUT Lab** | **VERIFIED (CIE ΔE<sub>00</sub> + HOST + QEMU + LAYER-1)** | Upgraded `mlut_ram_c2_v1` to v4 (11 instant zero-USB `20³` IPSX print stocks in Q28 fixed-point: Kodak 2383 D65/D55, Fuji 3513DI, ARRI Reveal 709, CineStill 800T, Tri-X 400 + 5 classic stocks) + 7× `33³` `.cube` stock pack in `luts/` + Studio Hub Spectral LUT Lab (`tools/lut_lab_generator.py`). | [`WAVE27_COLOR_SCIENCE.md`](docs/WAVE27_COLOR_SCIENCE.md) |
| **W27-C** | **FF 4K 3:2 & 12-Bit Scope @ `29.97p` + Motion & Time Lab (`#25`)** | **VERIFIED (`0E/0W` ORACLE + HOST + QEMU + LAYER-1)** | `--lab-og30p-4k` (11-bit 8-lane `3504×2328`, `T_ro=12.411 ms`, `+20.96 ms`, 0 V-ROI, 21 `f8==2` profiles), `--lab-scope30p-12b` (12-bit unbinned 30-block V-ROI `7008×2880 → 3840×1600`, `+12.23 ms`), and default-ON `motion_lab_c2_v1` (Slot `#25`, `0 B` cave: Smooth Reflection NEON stacker + Holy-Grail exposure-ramping timelapse + Focus HyperTL). | [`WAVE27_SILICON_30P_AND_MOTION_LAB.md`](docs/WAVE27_SILICON_30P_AND_MOTION_LAB.md) |
| **W27-D** | **Camera-Side Bluetooth Wireless Mic (`--bt-mic`, `#24`)** | **OFFLINE-VERIFIED (HOST + QEMU + LAYER-1) · OPT-IN** | Opt-in `avcam_bt_audio_c2_v1` (L19/20) + `bt_mic_c2_v1` (L36/37/38, Slot `#24`, `0 B` AP cave, `0 B` CP, Wake-Heal safe) bridging Broadcom `libbsa.so` SPP/`BSA_SecRemoveDevice` and `av-cam.bin` `CdLpcmPinSender` via lock-free `BTAB` shared memory, bit-exact with `apps/android-bt-mic/`. | [`WAVE27_BT_MIC.md`](docs/WAVE27_BT_MIC.md) |
| **W27-E** | **Forensics Doctor, 4 QEMU Renders & GitHub CI (`ci-verify.yml`)** | **VERIFIED & SHIPPED** | Zero-dependency 12-signature `tools/forensics_analyzer.py` + Studio Hub `/api/doctor/{analyze,export-bundle}` (forced PII redaction), 4 real compiled-binary 640×480 QEMU PNG renders + swatch matrix in `docs/site/`, and `.github/workflows/ci-verify.yml` running 8 native C suites + Python/App/Site/PNG/clean-room audits. | [`docs/site/`](docs/site/) · [`tools/forensics_analyzer.py`](tools/forensics_analyzer.py) |
| **W27-F** | **1-Command Fresh-Clone Workspace Bootstrapper (`243/243` pins)** | **VERIFIED (COLD FRESH-CLONE END-TO-END)** | `tools/setup_workspace.py` builds 100% of `v27.0` `CUSTOM_PINS` (`67` builders, `108` unique designs, `243/243` pins) from a fresh clone + user-supplied Sony Ver. `2.01` `BODYDATA.DAT` with full 6-app `v27.0` parity and Studio Hub First-Run Workspace Card. | [`docs/SETUP.md`](docs/SETUP.md) |

---

## 5-Layer Safety & Verification Pyramid

1. **Layer 0 — Binary & Policy Static Audits:** `DT_SONAME=libJit.so`, `.so <= 65,520 B`, `0` ARMv8.1 LSE atomics, `0` `ADRP` in PIC caves, `0` non-stack Thumb-2 `ldrd/strd`, `0` forbidden NVRAM writes, `0` `LICENSE_TYPE_*` tokens, `0` personal paths/secrets/binaries in public git history.
2. **Layer 1 — Pure-C Unit Tests & ARMv7-R Concrete Silicon Oracle:** Native `-O2 -Wall -Wextra -Werror` host suites + `cp_oracle.py` executing real Ver. `2.01` `cpapp-b.bin` ARMv7-R code across Invariants `A–P` and live state transitions.
3. **Layer 2 — Global Collision & ASLR Audit (`tools/audit_all_collisions.py`):** Verifies all mode profiles against Ver. `2.01` stock bytes (`appFw.so`, `cpapp-b.bin`, `av-cam.bin`, `libmpr.so`), runtime CP DMA spans, and `.rela.dyn` ASLR tables (`0` overlaps).
4. **Layer 3 — Automated WSL2 `qemu-aarch64` Menu, State-Machine & Visual OffBitmap CI (`docs/WAVE23_QEMU_UI_CI.md`):** Executes real AArch64 payloads through full Apply → Re-Apply → Live Interactive Transitions → 640×480 OffBitmap Visual Judgment (`0 px` HUD clash) → Reverse Put-Back (`CP diff = 0`).
5. **Layer 4 — Non-Destructive Real-Silicon Telemetry (`--telemetry all`, `screen_grab_c2_v1`):** Read-only L31/L36 inspection (`0` RAM writes) with instant 10–15 s battery-pull return to 100% stock.

---

## Master Documentation Directory

| Category | Documents | Scope |
| --- | --- | --- |
| **Hub, Monograph & Apps** | [`README.md`](README.md) · [`ROADMAP.md`](ROADMAP.md) · [`docs/site/`](docs/site/) · [`apps/studio_hub/README.md`](apps/studio_hub/README.md) · [`apps/README.md`](apps/README.md) | Project overview, live GitHub Pages monograph, Cinema Lab Studio Hub v27.0, cross-platform loaders |
| **Wave 27 Mastering, Color, 30p, Motion & BT Mic** | [`WAVE27_IMOLA2_MASTERING.md`](docs/WAVE27_IMOLA2_MASTERING.md) · [`WAVE27_COLOR_SCIENCE.md`](docs/WAVE27_COLOR_SCIENCE.md) · [`WAVE27_SILICON_30P_AND_MOTION_LAB.md`](docs/WAVE27_SILICON_30P_AND_MOTION_LAB.md) · [`WAVE27_BT_MIC.md`](docs/WAVE27_BT_MIC.md) · [`SETUP.md`](docs/SETUP.md) | Imola2 Cinema Master, 11-Stock Spectral 3D-MLUT v4 + LUT Lab, 29.97p Silicon Modes, Motion Lab, Camera BT Mic & 1-Command Fresh Setup |
| **Wave 26 Live FX, Scopes & BT Mic** | [`WAVE26_LIVE_FX_SCOPES_AND_ECOSYSTEM.md`](docs/WAVE26_LIVE_FX_SCOPES_AND_ECOSYSTEM.md) · [`WAVE26_BT_MIC_ARCHITECTURE.md`](docs/WAVE26_BT_MIC_ARCHITECTURE.md) | Live NEON Film FX, 3-IPC Scopes v4.1, 61 KB Film Rolls, `v26.0` App Parity, Release Packaging & Android BT Wireless Mic |
| **Wave 25 Textures, Astro & Polish** | [`WAVE25_TEXTURES_ASTRO_AND_POLISH.md`](docs/WAVE25_TEXTURES_ASTRO_AND_POLISH.md) | Optical Cinema Textures, Imola2 `--tune-grain`, Astro & Macro Lab, AF Limiter, SD Bench, Shutter-Close Guard & Track D Polish |
| **Wave 24 Releases & Proofs** | [`WAVE24_WAKE_HEAL_PROVEN.md`](docs/WAVE24_WAKE_HEAL_PROVEN.md) · [`WAVE24_PARITY_AND_RECLAIM.md`](docs/WAVE24_PARITY_AND_RECLAIM.md) · [`WAVE24_FRONTIER_AND_SILICON.md`](docs/WAVE24_FRONTIER_AND_SILICON.md) | Real-silicon Wake-Heal proof (`911 ms`), Tier-1 Parity Gems, Reclaimed No-Gos, Frontier Tools & Silicon Lab Modes |
| **Wave 23 Research & CI** | [`WAVE23_CINEMA_UX_CRAFT.md`](docs/WAVE23_CINEMA_UX_CRAFT.md) · [`WAVE23_QEMU_UI_CI.md`](docs/WAVE23_QEMU_UI_CI.md) · [`WAVE23_LOWLAT_SCOPES_AND_POLISH.md`](docs/WAVE23_LOWLAT_SCOPES_AND_POLISH.md) · [`WAVE23_SILICON_ENVELOPE.md`](docs/WAVE23_SILICON_ENVELOPE.md) | "Never Lost" UX, Automated Visual UI CI, Zero-Lag Scopes v4, 28/28 IMX710 silicon envelope |
| **Wave 23 Frontier & Film** | [`WAVE23_LIVE_VIDEO_GRAIN_HALATION.md`](docs/WAVE23_LIVE_VIDEO_GRAIN_HALATION.md) · [`WAVE23_RECLAIM_BLUEPRINTS.md`](docs/WAVE23_RECLAIM_BLUEPRINTS.md) · [`WAVE23_PARITY_GEMS.md`](docs/WAVE23_PARITY_GEMS.md) · [`WAVE23_UNHEARD_OF_FRONTIER.md`](docs/WAVE23_UNHEARD_OF_FRONTIER.md) | Live NEON halation/grain, No-Go reclaim (Pre-Capture/Spot XS), parity gems, Top 6 zero-cave frontiers |
| **Cinema Lab & FF 60p** | [`WAVE15_CINEMA_LAB_AND_FF60P.md`](docs/WAVE15_CINEMA_LAB_AND_FF60P.md) · [`OPEN_GATE_ARCHITECTURE.md`](docs/OPEN_GATE_ARCHITECTURE.md) · [`WAVE6_OG_MENU_UX.md`](docs/WAVE6_OG_MENU_UX.md) | Cinema Lab Hub, 23-Grid Atlas, HW 3D MLUTs, Focus Rack, Gate 2G FF 4K 60p, 3-CPU Open Gate |
| **Cinema Features & Scopes** | [`CINEMA_FEATURES.md`](docs/CINEMA_FEATURES.md) · [`WAVE6_LIVE_SCOPE_OSD.md`](docs/WAVE6_LIVE_SCOPE_OSD.md) · [`WAVE6_SHUTTER_V22_REPORT.md`](docs/WAVE6_SHUTTER_V22_REPORT.md) · [`CINEMA_PRO_GEMS_WAVE5.md`](docs/CINEMA_PRO_GEMS_WAVE5.md) | Shutter Angle v22, Dual-CPU Cine EI v4, NEON Scopes, Big6, Main Control v2, Cinema Pro & Frontier |
| **Wave 10–14 & Safety** | [`WAVE10_FEATURES_AND_QEMU.md`](docs/WAVE10_FEATURES_AND_QEMU.md) · [`HONEST_NO_GOS_AND_LIMITS.md`](docs/HONEST_NO_GOS_AND_LIMITS.md) · [`MEMORY_MAP_AND_VERIFICATION.md`](docs/MEMORY_MAP_AND_VERIFICATION.md) · [`TROUBLESHOOTING_AND_PERSISTENCE.md`](docs/TROUBLESHOOTING_AND_PERSISTENCE.md) | De-Squeeze v2, Film Rolls, XPAN, Stills FX, Honest No-Gos, Cave Maps, NVRAM matrix & recovery |
| **Firmware & Platform Prep** | [`SETUP.md`](docs/SETUP.md) · [`FIRMWARE_EXTRACTION.md`](docs/FIRMWARE_EXTRACTION.md) · [`PRODUCT_CLASS.md`](docs/PRODUCT_CLASS.md) · [`SLEEPERS_AND_UTILITIES.md`](docs/SLEEPERS_AND_UTILITIES.md) · [`luts/README.md`](luts/README.md) | Ver. `2.01` unpacking, `PRODUCT_MODEL_PP`, Service Mode, Sleepers, 60fps False Color `.cube` LUTs |
