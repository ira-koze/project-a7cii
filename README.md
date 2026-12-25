# Project a7C II — Open-Source Cinema Lab & Research Suite (`ILCE-7CM2`, Ver. `2.01`)

> **Live Research Monograph & Interactive Site:** [**`https://ira-koze.github.io/project-a7cii/`**](https://ira-koze.github.io/project-a7cii/) *(source in [`docs/site/`](docs/site/), auto-deployed via GitHub Pages)*
>
> **Flagship Desktop App — Cinema Lab Studio Hub (`v33.2`):** Download the standalone app from [GitHub Releases](https://github.com/ira-koze/project-a7cii/releases/latest) or run [`apps/studio_hub/launcher.py`](apps/studio_hub/) (zero external Python dependencies) for a calm 5-view production command center featuring **1-Click `BODYDATA.DAT` Visual Setup**, **26-Step Film & Stills Quick Mode**, **4-second Zero-Click Battery-Swap Auto-Restore**, **Movie-Still → 48 KB IPSX LUT Cloner + Look Forge + 6 Wratten B&W / Zone I–X LUTs**, **Post Bridge (Production Camera Reports, Blender 4.x / Nuke `.chan` VFX, Apple `.FCPXML` v1.10, `.CSV`/`.ALE`/`.EDL`, CinemaDNG 1.4)**, and **Forensics Doctor + Thermal Black-Box SVG Chart**.
>
> **Zero-Terminal or 3-Step Setup:** Point Studio Hub `v33.2`'s built-in **1-Click Setup Wizard** to Sony's official Ver. `2.01` `BODYDATA.DAT` — or follow [`docs/SETUP.md`](docs/SETUP.md) / run `python3 -B tools/setup_workspace.py --bodydata /path/to/BODYDATA.DAT` offline.
>
> **Full Engineering Roadmap (Waves 1 → 33.2 + Wave 34 RAW Blueprint):** Read [`ROADMAP.md`](ROADMAP.md), [`docs/FEATURE_TEST_PIPELINE.md`](docs/FEATURE_TEST_PIPELINE.md), or open [`docs/roadmap.html`](docs/roadmap.html).
>
> **Free Forever — Support the Project:** Project a7C II is 100% free & open-source (`GPL-3.0`) and will **always remain free** — no paywalls, no gated features, no paid tiers. If this unlocked your camera and you want to support ongoing reverse engineering and hardware testing, feel free to [**Sponsor on Ko-fi ↗**](https://ko-fi.com/hrntirakoze).

> [!WARNING]
> **Disclaimer — Use At Your Own Risk (Your Choice, Your Risk)**
>
> **Project a7C II** (`ira-koze/project-a7cii`) is an independent, unofficial open-source research project and is **not affiliated with, endorsed by, or supported by Sony Corporation**.
> **Using any tool, script, app, or runtime modification in this repository is entirely your own choice and strictly at your own risk.**
> **The author and contributors are NOT responsible or liable for anything that happens to your camera, lens, SD card, footage, accessories, data, or warranty** — including freezes, crashes, corrupted recordings, overheating, unexpected behavior, or hardware damage. All software and documentation are provided **"AS IS"** without warranty of any kind under the [GPL-3.0 License](LICENSE) (see [NOTICE.md](NOTICE.md) for upstream attributions).

---

## Why Volatile RAM + 911 ms Wake-Heal Beats NAND Flashing

Most camera mods overwrite permanent internal flash (NAND) partitions to survive a reboot. When something goes wrong on signed flash, recovery requires specialized hardware or a service center.

Project a7C II takes a fundamentally safer approach:

- **Zero permanent flash writes (`0` NAND, `0` mod NVRAM):** Every module loads over USB-C into temporary camera LPDDR4 RAM in a single session. Pull the NP-FZ100 battery for **10–15 seconds** and executable camera memory returns to **100% factory Sony Ver. `2.01`** — no computer required.
- **No battery-pull hassle on set (`911 ms` Suspend-to-RAM Wake-Heal + `v32.2` Resume Hardening):** Proven on physical a7C II silicon (`CT6_20261222T150639Z`: `911 ms`, `92/92` coprocessor spans, `0` errors) and hardened in `v32.2` against the `ExcMgr::run_exclusion` twin `INT_MIN` resume SEGV (`0x02470F4C` + `0x02470E4C`), DMYL DMM contention, early-resume CP boot timing, and Flagship I-Cache flush fallbacks — joined by **Universal Lab Wake-Heal (`cp_wake_heal_lab_c2_v1`)** covering `65` union hook spans across all `16` Lab/peer CP modules (`--lab-allfps`, `--lab-sq240p`, `--lab-scope120p`, `--lab-6k30p-scope`, etc.).
- **Optional battery-swap recovery (Zero-Click Auto-Restore Watch + SD Session Snapshot):** Save your Studio Hub profile (`/PRIVATE/CINEMALAB/PROFILE.JSON`) and Cinema Lab settings (`/PRIVATE/CINEMALAB/SESSION_STATE.BIN`, CRC-32, `0` camera NVRAM) to SD, then reconnect USB-C to Studio Hub `v33.2`, a `$15` Pi Zero 2 W Bridge, or unrooted Android OTG for **~4-second** reloads after battery swaps with `0` NAND writes.
- **Clean-room & ethical boundaries:** Zero proprietary Sony firmware, keys, compiled `.so`/`.exe` blobs, or backups live in this repository. All paid Sony commercial upgrade licenses (Custom Grid Lines, DCI 4K 24.00p, paid 4K 120p, C2PA Authenticity, Volume Photography B2B/B2C, MPEG HD) are **strictly excluded**. See [`SECURITY.md`](SECURITY.md) and [`CONTRIBUTING.md`](CONTRIBUTING.md).

### Volatile RAM + Wake-Heal + Auto-Restore vs. Persistent NAND Flash Patches

| Engineering Property | Project a7C II (Volatile RAM + Wake-Heal + Auto-Restore) | Persistent NAND Flash Patches |
| --- | --- | --- |
| **NAND Flash Writes** | **`0` bytes** (session LPDDR4 RAM only; signed partitions untouched) | Modified firmware partitions |
| **Hardware Debrick Board Required?** | **Never** — 10-second battery pull returns to factory Ver. `2.01` | Required if a flash build bootloops |
| **Power Switch & Auto-Sleep Survival** | **`911 ms` Suspend-to-RAM Wake-Heal** (+ Universal Lab Wake-Heal) | Persistent |
| **Battery-Swap Recovery** | **4-second Zero-Click USB Auto-Restore** (Studio Hub / `$15` Pi Bridge / Android OTG) | Persistent |
| **Source Transparency & Reproducibility** | **100% open-source GPL-3.0**, clean-room compiled locally from official Ver. `2.01` `BODYDATA.DAT` | Opaque pre-built binaries |
| **In-Camera Cinema Suite Depth** | **33 Cinema Lab tools across 2 overflow-proof groups** (`44` modules, `295` SHA-256 pins, `82` cold-clone builders) + Smart Proxy Auto-Gate + Setup Native Vertical Display, `0` live-menu leaks, 6K 30p 12-Bit CinemaScope, Pro Audio Lab + SMPTE LTC, Cinema Vitals + 48 °C Thermal Shield, 4-Point Cine FIZ, SD Session Snapshot, All-34 Language Unlock, Mobile Wi-Fi Remote + `$15` Pi Dongle, Cinema Look Forge, Apple `.fcpxml`, 14-bit CinemaDNG 1.4, and 60fps Browser Director's Monitor | Focused firmware patch set (varies by release) |

---

## Target Hardware & Firmware

| Parameter | Verified Value |
| --- | --- |
| **Camera Body** | Sony ILCE-7CM2 (a7C II) |
| **Required Firmware** | Official Ver. `2.01` (`BODYDATA.DAT`, `1,139,929,560` bytes) |
| **Official Update SHA-256** | `eb4943e6099754d64deaef5047942e9bfe258f232d0b7bc39fa23b3cd10e1e31` |
| **SoC / Sensor** | `CXD90057` BIONZ XR (AP Cortex-A53 + CP Cortex-R5 + Imola2 Codec DSP) / `IMX710` 33 MP Full-Frame (`7008×4672`) |
| **FDAT Model ID / Class** | `0x20030014` (`CXD90057_k8`) / `PRODUCT_MODEL_PP` ([`docs/PRODUCT_CLASS.md`](docs/PRODUCT_CLASS.md)) |

---

## What Your Camera Gains (Waves 1–32.2)

Every module stays safely dormant until you toggle it inside `MENU → Cinema Lab`. We explicitly separate **Proven on Real Silicon** (confirmed on physical ILCE-7CM2 Ver. `2.01` hardware), **Firmware/QEMU Verified · `v32.2` Fix Landed** (passing native C, WSL2 `qemu-aarch64-static`, ARMv7-R Oracle, and 1,425-leaf firmware CI gates after real-silicon forensic debugging), and **Opt-In Lab R&D** (positive-margin silicon modes and offline prototypes).

### 1. Video, Open Gate & Codec Mastering

| Feature | Status | What You Get |
| --- | --- | --- |
| **Smart Proxy Auto-Gate & Wake-Resume Crash Guard (`--no-proxy-autogate`) *(Wave 32.1 + v32.2)*** | **Proven on Silicon + v32.2 Hook 3** | Default-ON (`proxy_autogate_c2_v1`): automatically mutes Proxy upstream on `100p/120p/240p`, FF `4K 60p`, and 2-Core Lab modes while preserving `24p/25p` `5.7K/6.9K` Proxy playback (`PRX AUTO` badge), plus dual `ExcMgr::run_exclusion` `INT_MIN` resume crash guards (`0x02470F4C` + `v32.2` twin `0x02470E4C`) eliminating Suspend-to-RAM `WARMBOOT`. |
| **True `239.76p` 10× / `200p` 8× V-ROI S&Q (`--lab-sq240p`) *(Wave 32 + v32.2 Fix)*** | Lab R&D · `v32.2` REC Fix (`0E/0W` Oracle) | **Zero-overclock NTSC `1280×544 @ 239.76p` (`+0.56 ms`) & PAL `1280×720 @ 200.00p` (`+0.66 ms`)** + S&Q 10-bit 4:2:2 and `100%` **Universal Lab Wake-Heal** (`53` steps). `v32.2` fixes all 3 real-silicon REC-START bugs: CP S&Q capture FPS (`+0xe8`), Imola2 VCD `0x3006` 2CORE stripe height (`272`/`288` NTSC, `352` PAL), and all `41` XAVC S/S-I/HS descriptors. |
| **6K 30p 12-Bit CinemaScope (`--lab-6k30p-scope`) *(Wave 31)*** | Lab R&D (`0E/0W` Oracle) | **Unbinned 12-bit `5760×2400` 2.40:1 widescreen capture at NTSC `29.97p`** (`7008×2880` sensor readout, `+12.234 ms` timing margin, `414.30 MP/s` dual-core Imola2, `0` commercial licenses) with **Universal Lab Wake-Heal** (`55` steps). |
| **Unified All-FPS Open Gate (`--lab-allfps`) + Lab Wake-Heal** | Lab R&D (`0E/0W` Oracle) | **All four 3:2 Open Gate tiers in one live session** (`24p/25p` 12-bit 4K 3:2 + `30p` 11-bit 4K 3:2 + `50p/60p` 11-bit 4K 3:2 + `100p/120p` Winner A4 1080p 3:2) just by changing Sony's native frame rate — paired with **Universal Lab Wake-Heal** (`54` steps). |
| **6-Mode Live Open Gate** | **Proven on Silicon** | Switch live in-camera between `4K 3:2`, `4K 2.40:1`, `5.7K 3:2`, `5.7K 2.40:1`, `6.9K 2.40:1`, and `1080p 3:2` (plus Beyond-5.7K PAL) with auto-safe `16:9` fallback on `30/50/60/120p`, S&Q, and Time-Lapse. |
| **Full-Frame 4K 50p/60p (Gate 2G v2)** | **16:9 Proven · `3:2`/`2.4:1` v32.2 Fix** | 100% full-frame `4K 50p/60p` (`12.41 ms` 8-lane readout): **`16:9` proven on silicon** (`C4208.MP4`, 37.54 s, 0 drops); **`3:2 OG`** (`3840×2560`, 2-Core) gains `v32.2` HEVC `GopStrFlags` (`PF+0xc8`/`0xcc`) REC-freeze fix & live `SET REC FPS TO 60P` hint toast *(honest LiveView note: 16:9 LiveView appears 18.5% horizontally stretched unless De-Squeeze or 24p OG 4K 3:2 is enabled, while MP4 is undistorted 3:2)*; **`2.4:1 Scope`** (`3840×1600`, 1-Core) records clean 1:1 square-pixel scope with zero thermal penalty (pair with `Frame Guides → 2.39:1`). |
| **4K 3:2 & 2.40:1 at 29.97p** | Wave 29 Verified (`0E/0W` Oracle) | Capture NTSC `29.97p` full-frame `4K 3:2` Open Gate (`+20.96 ms` margin, zero V-ROI, Wave 29 `rec_ff+6=0x101b` `PAR_Q12=4096` + `orig_dp[0x0c]` NTSC/PAL + live `evffill` fix) or unbinned 12-bit `4K 2.40:1` CinemaScope (`+12.23 ms` margin) via opt-in flags. |
| **Pro 4K Bitrates & 10-Bit HEVC** | Proven on Silicon | Raise 4K rate-control bitrates to `200M / 280M` (built into 6-Mode OG or `--pro-bitrate`) and record NTSC `30p` (`--hevc30`) or PAL `25p` (`--hevc25`) in 10-bit 4:2:2 HEVC. |
| **Imola2 Cinema Mastering (`--imola-master`)** | Verified | Opt-in flat `16×16` quantization matrix (`SM_NONE`), disabled SAO smoothing, and softened deblocking (`-6`) to retain fine filmic texture with zero coprocessor touches (Wake-Heal safe). |
| **Universal Playback & Gyroflow** | Proven on Silicon | Play back `4K/1080p 3:2` clips natively in-camera, redirect `5.7K/6.9K` via cross-codec Proxy Playback v2 with per-clip de-squeeze, and keep `NonRealTimeMeta` intact for Gyroflow. |
| **Smart V30+ SD Unlock & UVC Guard** | Verified | Clears artificial V60/V90 card lockouts on capable V30+ SDXC/CFx media while keeping slow V10/FAT32 blocked, plus a 12-byte USB-C Webcam guard locking clean `16:9` output. |

### 2. Color, Film Looks & Computational Stills

| Feature | Status | What You Get |
| --- | --- | --- |
| **11 Spectral 20³ HW MLUTs + 16 RAM Slots** | **Proven + v32.2 Display LUT Fix** | Eleven instant zero-USB hardware 3D monitor LUTs (Kodak 2383 D65/D55, Fuji 3513DI, ARRI Reveal 709, CineStill 800T, Tri-X 400 + 5 classic stocks) plus 16 volatile `.cube` RAM slots and stock-ready `.cube` packs in [`luts/`](luts/). `v32.2` fixes Display LUT property polarity (`sid=0x7e7`, `0=ON/1=OFF`) and dispatches volatile `PID 0x4157` + `0x4154` + MPR `video_set_disp_lut` IPCs (`0` NAND/NVRAM). |
| **12 Photo==Movie Film Rolls** | Proven + v26 Fast | Twelve calibrated Fuji, Kodak, and Ricoh looks with `1.00×` Photo-to-Movie parity, `3.44×` faster `61 KB` bulk switching, and 6-slot Creative Look auto-restore. |
| **9 Atomic Film Recipes** | Proven + W24 | One-tap Fuji, Leica, and Kodak recipes combining Film Roll, volatile WB shift, Creative Look, and Stills FX — including CineStill 800T with automatic `3200K` Tungsten WB. |
| **Live NEON Film FX** | Verified | Preview wide-radius red-orange optical highlight halation and 24 fps 35mm band-pass grain live on EVF/LCD across 7 presets, composited strictly beneath guides and HUD. |
| **ARRI-Style Optical Cinema Textures** | Verified + `v32.2` UX Fix | Six decoupled luminance-NR and micro-contrast profiles (`Stock (Off)` default Row 0, 500T, Pro-Mist, Deep Contrast, S16 + `Restore Stock Now` returning cursor cleanly to Row 0) preserving factory chroma NR and EVF color untouched. |
| **XPAN Stills, Double Exposure & DCT FX** | Proven + W24 | Real cropped `65:24`, `2.35:1`, `2.40:1`, and `1:1` panoramic JPEGs, 33 MP in-camera double exposure, sub-second Direct-DCT 35mm grain (`0–9`), and optional `/DCIM/101CLEAN/` clean backup. |
| **Zero-NVRAM Pixel Shift (4/16-Shot)** | Verified | Unlocks native tripod 4-shot and 16-shot Pixel Shift Multi Shooting (18 intervals) with a fail-closed Zero-NVRAM guard neutralizing all 5 Backup keys. |
| **Motion & Time Lab** | Verified | In-camera ARM64 NEON Zero-ND Smooth Reflection water/cloud stacking (`8/16/32` frames), closed-loop Holy-Grail day-to-night exposure ramping timelapse, and focus-stepped HyperTL (menu-safe capture guard defers burst until Live View). |
| **14-Bit RAW NR v3 NEON + CinemaDNG 1.4 Seq *(Wave 32)*** | Wave 32 v3 NEON | Default-ON (`--no-raw-stack` opt-out) in-camera volatile RAM 14-bit Bayer engine (`raw_stack_c2_v1` v3 NEON — all 6 real-silicon fixes, **`+41.62 dB` motion-ghost suppression**, 14-bit NEON pack, async card flush, `SLAT`/`CSNP` sync): multi-frame RAW NR (`4 / 8 / 16f` + handheld `±16 px` `8f`, `+6/+9/+12 dB` SNR -> `/DCIM/103RAWN/`) **plus Row #5 `CinemaDNG Seq (14b)`** writing 31-tag uncompressed 14-bit linear Bayer CinemaDNG 1.4 sequences + SMPTE BCD timecode to `/DCIM/104CDNG/`, integrated with Studio Hub `v32.2`'s **1-Click CinemaDNG 1.4 Packager & Verifier** ([`tools/cinema_dng_packager.py`](tools/cinema_dng_packager.py)). |

### 3. Cinema Monitoring & Optics

| Feature | Status | What You Get |
| --- | --- | --- |
| **Pro Audio Lab & SMPTE LTC (`--no-pro-audio`) *(Wave 31)*** | Wave 31 Verified | Default-ON (`pro_audio_lab_c2_v1`, `G02 #16`): stereo VU peak-hold meters, L/R phase correlation, live audio scope, `1 kHz` `-20 dB` calibration tone (`/DCIM/106AUD/CAL_1KHZ.WAV`), and broadcast **SMPTE ST 12-1 80-bit LTC** WAV generator (`/DCIM/106AUD/LTC_NNNN.WAV` + JSON sidecar). |
| **Cinema Vitals + 48 °C Thermal Shield (`--no-cinema-vitals`) *(Wave 31)*** | Wave 31 Verified | Default-ON (`cinema_vitals_c2_v1`, `G02 #17`): live body vitals pill (temp/battery/SD), 2-axis cine level, automatic **48 °C Thermal Shield** (clears at `45 °C`), and `/PRIVATE/CINEMALAB/THERMAL_LOG.CSV` black-box logger visualized in Studio Hub Doctor's SVG chart. |
| **Continuity Ghost / Onion-Skin & Spot IRE Meter *(Wave 30)*** | Wave 30 Verified | Default-ON (`--no-ghost-overlay` opt-out, `ghost_overlay_c2_v1`, `G02 #15`): lock a live reference frame in volatile RAM (`< 1.5 MB` + optional `/DCIM/105REF/*.PPM`) for **30%/50% Onion-Skin**, **50/50 Split Wipe**, and real-time ARM64 NEON `uabd` **Edge-Diff Alignment**, plus a live center `16×16` **Spot IRE & S-Log3 Stop Meter** (`0..109% IRE`, `-4.0..+5.0 ST`) — 100% read-only DMA, `0` live-menu leaks. |
| **13-Mode 60 fps Scopes v4.1 (NEON + IPSX)** | **Proven + v32.2 Movie-Mode Fix** | Zero-latency hardware False Color, 15-stop EL Zone S-Log3, IRE Spectrum, and 650 nm Astro Red paired with 3-IPC persistent-DMM Waveform, Vectorscope, RGB Parade, Histogram, Traffic Light, and Zebra+Focus (`0` stock-menu leaks). `v32.2` fixes inverted `EmbedLUT` & `PictureProfile` getters, adds automatic same-tick Tier B Direct NEON OSD fallback (never legend-only in non-Log/Stills), adds 650 nm HUD crimson tint, ETTR active toast/redraw wake, and a 1.5 s suspend wake-settle guard. |
| **Live Auto-ETTR & 1-Click Snap** | Verified | Zero-DMA hardware luma histogram monitors highlight clipping headroom to `0.1 EV` across S-Log3/709/HLG with a standby-only 1-click Auto-ETTR exposure snap. |
| **Universal Anamorphic De-Squeeze** | Proven + W25 | Eleven de-squeeze ratios (`1.33×` to `2.0×` plus vertical) working seamlessly across OLED EVF, rear LCD, HDMI out, and playback while keeping AF tracking boxes aligned. |
| **12 Frame Guides, 6 Mattes & 23 Grids** | Proven on Silicon | Dual cinema/social framing guides, solid `100%` blackout edge mattes, a 23-grid fixed-point composition atlas, full-gate Sony Aspect Markers, and free Grid Lines `1–4`. |
| **"Never-Lost" Cinema HUD & UXMB Toasts** | Verified | Pure-stock `0 px` viewfinder when overrides are off; optional Pro HUD with ARRI-style Depth-of-Field Focus Tape, lens/thermal/voltage telemetry, priority toasts, and live `PRX!` Proxy-OFF warning. |
| **Rear LCD D65 Color Calibration** | Verified | Corrects the rear screen's factory shadow lift and green tint with D65 Studio and Warm Cinema 49-knot LUTs while leaving the OLED EVF 100% stock. |

### 4. Focus, Shutter & Ergonomics

| Feature | Status | What You Get |
| --- | --- | --- |
| **Shutter Angle v22** | Proven on Silicon | Closed-loop `180° ↔ 1/50` synchronization across 13 cinema angles (`5.6°–360°`) and 8 frame rates, isolated cleanly to Movie M/S/Flex-M modes. |
| **Dual-CPU True Cine EI v4** | Proven on Silicon | Locks directly to IMX710's dual conversion gain bases (`ISO 800` LCG / `ISO 3200` HCG) with clean ISO 800 Focus Peaking and zero `+5..+7 EV` display LUT banding. |
| **Focus Rack, 4-Point Cine FIZ (`--no-cine-fiz`), Hyperfocal & AF Limiter** | **Proven + v32.2 UX Fix** | Eased `A↔B` focus pulls with `v32.2` Row 0 `"Off (Standby)"` default, single-tap `1:1` Punch-In exit (`1:1 ON 4.0X · HALF-SHUTTER EXIT`), **4-Point Programmable Cinema FIZ (`cine_fiz_cue_c2_v1`, `G02 #18`)** storing A/B/C/D marks with cosine-eased multi-beat cues & manual ring abort, 1-click Hyperfocal Servo Lock, universal AF Focus Limiter `A–B`, and edge-to-edge `45/45` Focus Map. |
| **Hardware Cinema Control (`--no-hw-ctrl`) *(Wave 32)*** | Wave 32 Verified | Default-ON (`hw_cinema_ctrl_c2_v1`, `G01 #15`): **Front Physical REC Tally LED** (`slot=2`), **Auto Bokeh-Safe Hybrid Shutter** (`>1/2000 s`), **Thermal LCD Auto-Dim**, and **Force 120 Hz EVF** (`0 B` cave, `0` NVRAM). |
| **Native Vertical Display & NTSC/PAL Popup Skip (`--no-vertical-ntsc`) *(Wave 32)*** | **Proven on Silicon** | Default-ON (`vertical_ntsc_c2_v1`): unlocks Sony's native **Setup Tab 7 Vertical Display** (`7→8 <= 18`) with `0` NVRAM writes and skips the repetitive `'Running on NTSC.'` / `'Running on PAL.'` wake popup. |
| **2-Group Cinema Lab (33 Tools), Big6 & 14 Sleepers** | Proven + W32 | Overflow-safe 2-group `MENU → Cinema Lab` (`G01 Cinema Lab: Video` 15 incl. Session Snapshot `#14`, **Hardware Cinema Control `#15`** + `G02 Cinema Lab: Tools` 18 incl. RAW NR v3 `#14`, Continuity Ghost `#15`, Pro Audio `#16`, Cinema Vitals `#17`, 4-Point Cine FIZ `#18` = **33 tools**, strictly `<= 18` per group, zero truncation/SEGV, `0` live-menu leaks), FX3-style swipe-down Big6 Home screen, Main Control v2 tiles, FX3/Cinema Pro/Frontier packs, and 14 unlocked non-licensed sleepers. |
| **SD-Card Session Snapshot (`--no-session-snap`) *(Wave 31)*** | Wave 31 Verified | Default-ON (`session_snap_c2_v1`, `G01 #14`, `0` camera NVRAM): atomic CRC32 save/recall of your complete Cinema Lab configuration (Main + Slots A/B + Auto-Load on Boot) to `/PRIVATE/CINEMALAB/SESSION_*.BIN` + JSON sidecars for instant battery-swap restoration. |
| **Native CP Pre-Capture Timeshift** | Verified | Reclaimed volatile RAM pre-capture ring buffer (`0.3 s / 0.5 s / 1.0 s`) driven on S1 half-shutter or AF-ON using the live 500-node coprocessor queue. |
| **EVF `Auto:1` / `Auto:2` Anti-Chest Debounce** | Verified | Eliminates accidental hip-level EVF blackouts: `Auto:1` disables the EVF whenever the rear LCD is swung open, and `Auto:2` adds a `500 ms` eye-sensor debounce. |
| **Opt-In Real Spot `XS`/`XL` Custom AF (`--af-spot`)** | Verified | Reclaimed precision Spot `XS`, expanded Spot `XL`, and custom cinema AF windows scaling both the coprocessor AF engine and live viewfinder reticle in lockstep (pair with `--no-wake-heal`). |
| **All-34 Language Unlock & 1-Click Force-English (`--unlock-lang` / `--force-english`) *(Wave 31)*** | Wave 31 Verified | 100% volatile RAM-only regional language unlock for **Japanese (JP), South Korean (KR), and Asian (CN/APAC)** ILCE-7CM2 bodies (`0` NAND, `0` `Backup_write`/NVRAM, `0` paid licenses): `--unlock-lang` (`lang_unlock_c2_v1`) reveals all 34 built-in Ver. `2.01` UI languages in `Setup → Area/Date → Language`, while `--force-english` (`lang_force_en_c2_v1`) unlocks all 34 languages **and** switches live menus to English immediately from Studio Hub on **macOS, Windows, or Linux**. |
| **Third-Party Battery `%` Fix** | Proven on Silicon | Restores real battery percentage display and clears compatibility nags while keeping Sony's charging and thermal protection 100% stock. |

### 5. Audio, Persistence, Automation & Ecosystem

| Feature | Status | What You Get |
| --- | --- | --- |
| **Camera-Side BT Wireless Mic (`--bt-mic`) & Android App** | Wave 28 Verified (RFCOMM bench-ready) | Turn an Android phone into a 48 kHz wireless microphone (`apps/android-bt-mic/`) streaming over Bluetooth Classic SPP with IMA-ADPCM/PCM16, soft-knee limiting, and Wave 28 Page-0 relocated (`0x089020` / `BTAB 0x46BF00`) Wake-Heal-safe `av-cam` LPCM bridging. |
| **911 ms Wake-Heal + Lab Wake-Heal + 4s Auto-Restore** | **Proven + v32.2 Hardened** | Silicon-proven Suspend-to-RAM Wake-Heal (`911 ms`, Flagship) + **Universal Lab Wake-Heal (`65` union spans across `16` Lab CP modules)** hardened in `v32.2` (DMYL DMM yield, `5.0 s`/`3.0 s` early-resume retry, Flagship I-Cache fallback fix, backward clock detection, plus `ExcMgr` twin `0x02470E4C` Hook 3), complemented by **Zero-Click Auto-Restore Watch** (`~4 s` USB reload via Studio Hub `v32.2`, `$15` Pi Bridge, or Android OTG). |
| **2.0 s Digital TC Slate + Cinema Feel, SD Bench & Shutter-Close Guard** | Verified + W31 | Upgraded Wave 31 full-screen optical clapboard with **2.0 s crisp clap timing**, Cinema Feel visual polish, live SMPTE timecode, hardware sync beep, sensor hours/thermal JSON sidecars, in-camera sustained SD write benchmark, and 1-tap Shutter-Close-on-Power-Off toggle. |
| **Mobile Wi-Fi Director's Remote & `$15` Pi Zero 2 W Pocket Dongle *(Wave 31)*** | Wave 31 Verified | Zero-CDN mobile web remote (`apps/bridge/static/remote.html`, CSP + Bearer token auth, `install_pi_dongle.sh` + `a7cii-pocket-dongle.service`) for one-handed phone/tablet preset deploy, live vitals, slate updates, LUT push, screen grabs, and safe `--putback` over a laptop or `$15` Raspberry Pi Zero 2 W pocket dongle. |
| **Astro & Macro Lab** | Verified + W28 | Hardware-timed `>30 s` Bulb Intervalometer with automatic `45 °C` cooling gaps, menu-safe optical-DoF `A→B` macro Focus Stacker, and a pure-crimson `650 nm` Star HFR sharpness meter. |
| **Forensics Doctor (13 Signatures)** | Wave 28 Verified | Drop camera logs, `readcheck` dumps, or `AVCAM_ULOG` files into Studio Hub to detect **13** real fault signatures (adding `#13 PREFLIGHT_SITE_MISMATCH`) and export guaranteed zero-PII GitHub issue bundles. |
| **Studio Hub v32.2: Movie-Still LUT Cloner, Film & Stills Mode, Wratten B&W / Zone I–X & Blender/Nuke VFX Bridge** | **Proven + v32.2** | Calm 5-view Studio Hub `v32.2` (`26`-step **Film & Stills Quick Mode**, `44` modules / `295` pins / `82` builders, **Movie-Still → 48 KB IPSX LUT Cloner**, **6 Wratten B&W / Zone I–X / RAW Headroom LUTs**, **Production Camera Report HTML/ALE/CSV & Blender 4.x / Nuke `.chan` VFX Exporter**) + standalone Windows `.exe`, macOS `macos-15` Apple Silicon `.zip`, and Linux x64 builds: **Cinema Look Forge** (`33³` `.cube` + `48,128 B` IPSX push), **Apple Final Cut Pro `.fcpxml` v1.10**, DaVinci `.CSV`/`.ALE`/`.EDL`, Gyroflow PAR & CinemaDNG 1.4, **Doctor Thermal Black-Box SVG Chart**, zero-terminal **1-Click `BODYDATA.DAT` Visual Setup**, and **4s Zero-Click Auto-Restore Watch**. |

### 6. Opt-In Lab R&D Silicon Modes

> **Smart Proxy Auto-Gate (Default-ON since Wave 32.1):** `proxy_autogate_c2_v1` automatically mutes Proxy Recording upstream whenever a High-FPS Lab mode, FF 4K 60p, or 2-Core mode is active (while preserving 24p/25p `5.7K/6.9K` Proxy playback). Only set `Proxy Recording = Off` manually if you opt out with `--no-proxy-autogate`.

| Flag (`--mode menus-only ...`) | Status | What You Get |
| --- | --- | --- |
| **`--lab-sq240p`** | Lab R&D · `v32.2` REC Fix (`0E/0W` Oracle) | **True `239.76p` 10× NTSC (`1280×544`, `+0.56 ms`) / `200.00p` 8× PAL (`1280×720`, `+0.66 ms`) V-ROI S&Q** at `0%` sensor overclock + S&Q 10-bit 4:2:2 & `100%` **Universal Lab Wake-Heal** (`53` steps, `52` w/ `--no-wake-heal`). `v32.2` fixes CP S&Q capture FPS (`+0xe8`), Imola2 VCD `0x3006` 2CORE stripe height, and all `41` XAVC S/S-I/HS descriptors. |
| **`--lab-6k30p-scope`** | Lab R&D (`0E/0W` Oracle) | **6K (`5760×2400`) 12-Bit 2.40:1 CinemaScope at NTSC `29.97p`** (`7008×2880` unbinned sensor readout, `21.13 ms` readout, `+12.234 ms` margin, `414.30 MP/s` Imola2, paired w/ `play57proxy_c2_v2`, `0` commercial licenses) — with **Universal Lab Wake-Heal** (`cp_wake_heal_lab_c2_v1`, `55` steps, `54` w/ `--no-wake-heal`). |
| **`--lab-allfps`** | Lab R&D (`0E/0W` Oracle) | **Unified All-FPS 3:2 Open Gate in one live session!** Switches seamlessly via Sony's native frame rate across `24p/25p` 12-bit 4K 3:2, `30p` 11-bit 4K 3:2 (`+20.96 ms`), `50p/60p` 11-bit 4K 3:2 (`+4.27/+7.59 ms`), and `100p/120p` Winner `A4` 1080p 3:2 (`+0.487 ms` on free HD modes) — with **Universal Lab Wake-Heal** (`cp_wake_heal_lab_c2_v1`, `54` steps, `53` w/ `--no-wake-heal`). |
| **`--lab-og1080-120p`** | Lab R&D · W32 Dual-Geometry (`0E/0W` Oracle) | **Wave 32 Dual-Geometry v2 (0% Overclock)!** **`95.54%`-FF NTSC** (`2230×1486 → 1920×1280`, `+0.17 ms`) & **`100.00%`-FF PAL** (`2334×1554`, `+1.48 ms`) on FREE XAVC S HD 120p/100p (`53` steps w/ Lab Wake-Heal, `52` w/ `--no-wake-heal`). |
| **`--lab-og30p-4k`** | Lab R&D (`0E/0W` Oracle) | 100% Full-Frame `4K 3:2` Open Gate (`3840×2560`) at NTSC `29.97p` (`12.41 ms` readout, `+20.96 ms` margin, zero V-ROI, Wave 29 `rec_ff+6=0x101b` + `orig_dp[0x0c]` + live `evffill` fix, `23.98p` untouched, `53` steps w/ Lab Wake-Heal, `52` w/ `--no-wake-heal`). |
| **`--lab-scope30p-12b`** | Lab R&D (`0E/0W` Oracle) | Unbinned 12-bit Full-Frame `4K 2.40:1` CinemaScope (`7008×2880 → 3840×1600`) at NTSC `29.97p` (`21.13 ms` readout, `+12.23 ms` margin, Wave 29 `orig_dp[0x0c]` + live `evffill` fix, `53` steps w/ Lab Wake-Heal, `52` w/ `--no-wake-heal`). |
| **`--lab-og1080-hfr`** | Lab R&D (`0E/0W` Oracle) | `1080p 3:2` Open Gate (`1920×1280` + `2160×1440` Active IBIS) at `50p / 59.94p / 100p PAL` (`8.52 ms` readout, Wave 29 `fr=5/7/8` + `orig_dp[0x0c]` + live `evffill` fix, `119.88p NTSC` kept stock, `53` steps w/ Lab Wake-Heal, `52` w/ `--no-wake-heal`). |
| **`--pal --lab-gate3-pal50`** | Lab R&D (`0E/0W` Oracle) | Gate 3 Mode B unbinned 12-bit `92.1%`-FF `2.40:1` CinemaScope (`3840×1600`) at PAL `50p` (`19.28 ms < 20.0 ms`, `Normal2Core`, `53` steps w/ Lab Wake-Heal, `52` w/ `--no-wake-heal`). |
| **`--lab-scope120p`** | Lab R&D · `v32.2` REC Fix | Strictly upgrades **free** stock `XAVC S HD 120p/100p` (zero paid license touches) into `2×2`-binned FF `2.40:1` CinemaScope `3840×1600` (`7.94 ms` readout, `52` steps; `v32.2` fixes `libmpr.so` `fr=8/9` filter eliminating `CreateCh -1` REC-START hang and adds `scope120p` to the 65-span Lab Wake-Heal union pool). |

---

## Honest Silicon & Hardware Limits

We publish negative findings with the exact same engineering rigor as working features (see [`docs/HONEST_NO_GOS_AND_LIMITS.md`](docs/HONEST_NO_GOS_AND_LIMITS.md) and [`docs/WAVE23_SILICON_ENVELOPE.md`](docs/WAVE23_SILICON_ENVELOPE.md)):

| Boundary | Category | Honest Technical Reason |
| --- | --- | --- |
| **No 8K Video** | Sensor Geometry | `IMX710` active width is `7,008` horizontal photosites (`< 7,680` required for 8K). |
| **No 16-Bit External HDMI RAW** | Upstream Pipeline Wall *(CXD90057 Register Proof W29)* | Wave 29 proved the Synopsys `DWC_hdmi_tx` PHY (`0xF1280000`) supports 12-bit 4:2:2 + custom VSIF, but `VDF` RawOut bit (`0x010f54c4=0x07`), post-ISP `DISPOUT`, `DmmCfg.bin` (`0` RAW pools), and `IMX710` (`0` Movie RAW modes) block live HDMI RAW upstream. **Shipped Wave 29 solution:** In-camera 14-bit **CinemaDNG 1.4 sequences** (`raw_stack_c2_v1` v2 Row #5 + `tools/cinema_dng_packager.py`) alongside stock Clean 10-bit 4:2:2 HDMI + TC + REC ([`WAVE29_CXD90057_HDMI_RAW_AND_CINEMADNG.md`](docs/WAVE29_CXD90057_HDMI_RAW_AND_CINEMADNG.md)). |
| **No Paid Sony Commercial Upgrades** | Ethical Policy | Paid upgrade keys (Custom Grid Lines, DCI 4K 24.00p, paid 4K 120p, C2PA Authenticity, Volume Photography, MPEG HD) are strictly excluded everywhere. |
| **`1080p 3:2` @ `119.88p` NTSC (`3×3` Full Height NO-ROI)** | Silicon Floor *(Overturned via V-ROI in W28/W32)* | Full-height `3×3` NO-ROI (`1,722` rows at `H=356`) takes `8.515 ms` (`117.4 fps` max `< 119.88p`); **Wave 28/32 overturns this cleanly** via native `3×3` V-ROI Dual-Geometry (`--lab-og1080-120p`, **`95.54%`-FF NTSC** `2230×1486 → 1920×1280`, `+0.17 ms` and **`100.00%`-FF PAL** `2334×1554`, `+1.48 ms` at `0%` overclock, `0E/0W` Oracle PASS)! |
| **Chassis & Physical Hardware Ceilings** | Physical Hardware | `120 Hz` EVF panel (no `240 Hz`), `1/8000 s` e-shutter ceiling, no full mechanical front curtain, no dedicated rear REC tally lamp *(Wave 32 repurposes the front physical AF-assist LED as a REC tally!)*, no internal cooling fan, and `1080p` S&Q caps at `120p` *(Wave 32 unlocks true zero-overclock `239.76p` `1280×544` / `200p` `1280×720` V-ROI S&Q!)*.  |

*(Note: Early "No-Go" items where deeper Ver. `2.01` disassembly uncovered live hardware engines — **TRINITY Pixel Shift**, **CP Pre-Capture**, **EVF `Auto:1/2` Debounce**, **Real Spot `XS/XL` AF**, **In-Camera 14-Bit Composite RAW NR → `.DNG`**, and Wave 28/32's **`95.54%`-FF NTSC / `100.00%`-FF PAL `1080p 3:2 @ 119.88p/100p`** — were cleanly reclaimed in volatile RAM; HDMI Clean-Feed, Timecode, and REC Control are confirmed 100% stock-enabled on Ver. `2.01`.)*

---

## Honest Platform Support & Companion Caveats

| Platform / App | Direct USB-C? | Honest Notes & Caveats |
| --- | :---: | --- |
| **Desktop — Cinema Lab Studio Hub (`apps/studio_hub/`)** | **Yes** (Best Experience) | Windows 10/11, macOS 12+ (`macos-15` arm64), Linux. Zero pip UI dependencies; standalone binaries on [GitHub Releases](https://github.com/ira-koze/project-a7cii/releases/latest) with built-in **1-Click `BODYDATA.DAT` Visual Setup**, **4s Zero-Click Auto-Restore Watch**, and **60fps Browser Director's Monitor**. Windows requires a one-time Zadig `libusb` driver binding for Sony Service Mode (`054C:0336`). |
| **Desktop — Classic GUI Loader (`apps/desktop/`)** | **Yes** | Lightweight `tkinter` alternative sharing identical module/flag parity. |
| **Android USB-C OTG Loader (`apps/android/`)** | **Yes** (Unrooted) | Native Kotlin + Jetpack Compose (`Android 8+`). Requires user-built local `.so` payloads copied to phone storage (clean-room policy). |
| **Android BT Wireless Mic (`apps/android-bt-mic/`)** | Wireless (BT SPP) | Pairs with opt-in camera-side `--bt-mic` (Slot #24); offline audio pipeline verified, live RFCOMM bring-up on physical bodies ongoing. |
| **Local Wi-Fi Bridge (`apps/bridge/`)** | **Yes** (Host / `$15` Pi Zero 2 W) | Localhost-default HTTP+SSE bridge (opt-in `--lan` + 256-bit Bearer token) plus Wave 28 Headless USB Auto-Restore Watch for pocket battery-swap reloads. |
| **iOS / iPadOS Companion (`apps/ios-companion/`)** | **No** (Via Wi-Fi Bridge) | Honest Apple caveat: iOS sandboxing blocks arbitrary USB Mass Storage SCSI Service Mode commands (`iPadOS USBDriverKit` requires paid MFi/entitlements). Connects cleanly over Wi-Fi to `apps/bridge/` (laptop or Pi Zero 2 W). |

See [`apps/README.md`](apps/README.md) and [`docs/CROSS_PLATFORM_APPS.md`](docs/CROSS_PLATFORM_APPS.md) for the complete companion guide.

---

## Zero-Terminal Setup (Studio Hub v32.2) or 3-Step Fresh-Clone Build

Because this repository intentionally holds **zero** Sony firmware or precompiled `.so` binaries, build your local runtime artifacts once offline from Sony's official Ver. `2.01` `BODYDATA.DAT` (SHA-256 `eb4943e6…e1e31`) — either via **Studio Hub `v32.2`'s built-in 1-Click `BODYDATA.DAT` Visual Setup Wizard** (zero terminal!) or from the command line ([`docs/SETUP.md`](docs/SETUP.md)):

```bash
# 1. Clone the repository
git clone https://github.com/ira-koze/project-a7cii.git && cd project-a7cii

# 2. Unpack official Ver. 2.01 BODYDATA.DAT & compile all local helpers offline (or do this visually inside Studio Hub v32.2)
python3 -B tools/setup_workspace.py --bodydata /path/to/BODYDATA.DAT

# 3. Launch Cinema Lab Studio Hub v32.2
python3 -B apps/studio_hub/launcher.py
```

*(On Windows PowerShell, substitute `python -B` and backslashes `\`.)*

---

## CLI Quick-Start (1-Session USB Loader)

Prefer the command line over Studio Hub? Every selected module loads in **one single USB-C session**:

1. Cold-boot your a7C II, set the top dial to **STILLS**, set `Setup → USB → USB Connection Mode = Mass Storage`, and plug in USB-C.
2. Run `--selftest` offline first (`0` USB traffic), then swap to `--go`:

```powershell
# Windows PowerShell (v32.2 — 44 modular toggles, 33 Cinema Lab tools across 2 groups + Smart Proxy Auto-Gate + Vertical Display, 295 SHA-256 pins, 0 live-menu leaks)
$env:PYTHONDONTWRITEBYTECODE='1'
python -B tools\apply_a7cii_suite.py --mode multi --lab-ff60p-2f --selftest                   # Offline check (0 USB, 60 steps)
python -B tools\apply_a7cii_suite.py --mode multi --lab-ff60p-2f --go                         # Flagship NTSC + Hardened Wake-Heal + Proxy Auto-Gate (60 steps)
python -B tools\apply_a7cii_suite.py --mode multi --lab-ff60p-2f --imola-master --bt-mic --go # Flagship + Imola2 Master + BT Wireless Mic (63 steps)
python -B tools\apply_a7cii_suite.py --mode multi --pal --go                                  # Flagship PAL 25p/50p + Hardened PAL Wake-Heal (60 steps)
python -B tools\apply_a7cii_suite.py --mode menus-only --lab-sq240p --go                      # Wave 32.2 239.76p 10x / 200p 8x V-ROI S&Q + Lab Wake-Heal (53 steps)
python -B tools\apply_a7cii_suite.py --mode menus-only --lab-6k30p-scope --go                 # Wave 31 6K (5760x2400) 12-Bit 2.40:1 @ 30p + Proxy v2 + Lab Wake-Heal (55 steps)
python -B tools\apply_a7cii_suite.py --mode menus-only --lab-allfps --go                      # Wave 30 Unified All-FPS 3:2 Open Gate (24/30/60/120p) + Lab Wake-Heal (54 steps)
python -B tools\apply_a7cii_suite.py --mode menus-only --lab-og1080-120p --go                 # Wave 32 95.54%-FF NTSC / 100%-FF PAL 1080p 3:2 @ 120p/100p + Lab WH (53 steps)
python -B tools\apply_a7cii_suite.py --mode multi --lab-ff60p-2f --no-wake-heal --go          # Flagship with classic cold-boot reset (59 steps)
python -B tools\apply_a7cii_suite.py --mode multi --lab-ff60p-2f --putback --go                # Safe reverse RAM put-back (L38->L20->L17->L14->L6, 0 NAND)
python -B tools\apply_a7cii_suite.py --telemetry all --go                                     # Read-only status check (30 L36 menus, 0 RAM writes)
python -B tools\push_mlut_cube.py --cube luts\a7cii_kodak_2383_d65_33.cube --slot 1 --go      # Push .cube LUT to volatile RAM (0 flash)
```

```bash
# macOS / Linux (identical flags)
python3 -B tools/apply_a7cii_suite.py --mode multi --lab-ff60p-2f --selftest
python3 -B tools/apply_a7cii_suite.py --mode multi --lab-ff60p-2f --go
python3 -B tools/apply_a7cii_suite.py --mode multi --pal --go
python3 -B tools/apply_a7cii_suite.py --mode multi --lab-ff60p-2f --force-english --go
python3 -B tools/apply_a7cii_suite.py --mode menus-only --lab-6k30p-scope --go
python3 -B tools/apply_a7cii_suite.py --mode menus-only --lab-allfps --go
python3 -B tools/apply_a7cii_suite.py --mode menus-only --lab-og1080-120p --go
python3 -B tools/apply_a7cii_suite.py --mode menus-only --lab-og30p-4k --go
python3 -B tools/apply_a7cii_suite.py --telemetry all --go
```

<details>
<summary><strong>All CLI Opt-In &amp; Opt-Out Flags</strong></summary>

- **Opt-In Flags:** `--lab-sq240p` (Wave 32 True `239.76p` 10× NTSC / `200p` 8× PAL V-ROI S&Q at 0% overclock + S&Q 10-bit 4:2:2 + Universal Lab Wake-Heal; use with `--mode menus-only`), `--force-english` (Wave 31 JP/KR/CN 100% volatile RAM All-34 Language Unlock + immediate English UI; `0` NAND, `0` NVRAM, `0` paid licenses), `--unlock-lang` (Wave 31 volatile RAM All-34 Language Unlock in `Setup → Language`, mutually exclusive with `--force-english`), `--lab-6k30p-scope` (Wave 31 6K `5760×2400` 12-Bit 2.40:1 CinemaScope @ `29.97p` + Universal Lab Wake-Heal; use with `--mode menus-only`), `--lab-allfps` (Wave 30 Unified All-FPS 3:2 Open Gate `24p/30p/60p/120p` + Universal Lab Wake-Heal; use with `--mode menus-only`), `--lab-ff60p-2f` (Gate 2G v2 FF 4K 50p/60p), `--imola-master` (Imola2 Cinema Mastering, Wake-Heal safe), `--bt-mic` (Relocated Camera-Side BT Wireless Mic Page-0 `0x089020` / `BTAB 0x46BF00`, Wake-Heal safe), `--lab-og1080-120p` (Wave 32 Dual-Geometry `95.54%`-FF NTSC / `100.00%`-FF PAL `1080p 3:2 @ 119.88p/100p`), `--lab-og30p-4k` (FF 4K 3:2 @ 29.97p), `--lab-scope30p-12b` (12-bit FF 4K 2.40:1 @ 29.97p), `--af-spot` (Real Spot XS/XL Custom AF; pair with `--no-wake-heal`), `--lab-og1080-hfr` (`1080p 3:2` HFR OG), `--pal --lab-gate3-pal50` (Gate 3 PAL 50p 12-bit 2.40:1), `--lab-scope120p` (Lab R&D FF 2.40:1 120p/100p), `--pro-bitrate` (`4k`/`menus-only`), `--hevc30` (NTSC 30p 10-bit HEVC), `--hevc25` (PAL 25p HEVC), `--si-hevc` (`5.7k` All-Intra HEVC), `--pal --lab-pal50-ff`.
- **Opt-Out Flags (44 default-ON modules):** `--no-wake-heal`, `--no-proxy-autogate`, `--no-hw-ctrl`, `--no-vertical-ntsc`, `--no-pro-audio`, `--no-cinema-vitals`, `--no-cine-fiz`, `--no-session-snap`, `--no-ghost-overlay`, `--no-raw-stack`, `--no-motion-lab`, `--no-film-fx-live`, `--no-cinema-textures`, `--no-astro-macro`, `--no-digital-slate`, `--no-lcd-cal`, `--no-sd-unlock`, `--no-precap-timeshift`, `--no-evf-debounce`, `--no-pixel-shift`, `--no-frame-guides`, `--no-film-recipes`, `--no-mlut-ram`, `--no-focus-rack`, `--no-cinema-lab`, `--no-dsq`, `--no-focusmap-og`, `--no-markers-og`, `--no-film-rolls`, `--no-xpan`, `--no-stills-fx`, `--no-shutter`, `--no-fx3`, `--no-big6`, `--no-cineei`, `--no-main-ctrl`, `--no-sleepers`, `--no-battery`, `--no-big6-pro`, `--no-cinema-pro`, `--no-frontier`, `--no-scopes`, `--no-play2560`, `--no-play57proxy`, `--no-play-cinema`.

</details>

---

## Quick Troubleshooting & Instant Recovery

- **Return to 100% Factory Stock (10 Seconds):** If you enabled **Cine EI**, first switch `Log Shooting` back to `Off` or `Flexible ISO` (native Sony setting), power the camera **Off**, and remove the battery for **10–15 seconds**. Reinsert and boot — executable camera RAM is 100% factory Ver. `2.01`.
- **High-FPS Mode Stalls or Playback Won't Open:** Leave default-ON **Smart Proxy Auto-Gate** (`proxy_autogate_c2_v1`) enabled so Proxy automatically mutes on High-FPS / FF 4K 60p / 2-Core Lab modes (only toggle `Proxy Recording = Off` manually if using `--no-proxy-autogate`). In `v32.2`, zero Cinema Lab modules interfere with Sony Playback entry (prior Playback lockouts during high-FPS tests were symptoms of now-fixed REC-START hangs).
- **Camera Not Detected on USB-C:** Confirm the top dial is on **STILLS** (not Movie/S&Q), `USB Connection Mode` is **Mass Storage**, and on Windows that Sony Service Mode (`054C:0336`) is bound to `libusb` via Zadig.
- **Need Log Help?** Open the **Doctor** tab in Studio Hub and drop your log or paste terminal output — Forensics Doctor automatically identifies **13** known failure signatures (including `PREFLIGHT_SITE_MISMATCH`) and strips all serial numbers and file paths before generating a GitHub issue report. Full guide: [`docs/TROUBLESHOOTING_AND_PERSISTENCE.md`](docs/TROUBLESHOOTING_AND_PERSISTENCE.md).

---

<details>
<summary><strong>Wave-by-Wave Engineering History (Waves 1 → 33.2) &amp; Repository Map</strong></summary>

- **Wave 33.2 (`v33.2`, `325/325` SHA-256 pins across `92` builders, `39` L36 telemetry checks, 3-Group `G01=16 / G02=18 / G03=8` Cinema Lab):** Landed **12 real-silicon Round 3B hardened modules** (`0` NAND / `0` NVRAM / `0` unrelocated PIC ptrs across `47/47` `expected_pb_*.h`): strict 0-NAND eSOL PrFILE2 `libInfraFsys.so` `/dev/mmca`/`/dev/mmcb` SD I/O across 6 modules (`pro_audio_lab`, `stills_fx`, `ultra_hdr`, `ghost_overlay`, `cinema_vitals`, `digital_slate`); **Default-ON Cinema HUD** (`xpan_stills_c2_v1` renders across all `DISP` modes incl. `DISP=NO_INFO` with auto-unmute) + clean **Stage-1/2 Swipe** (`swipe_clean_ui_c2_v1` `1,276 B` cave syncing `PRM 0x0930/0x0937/0x093E` + `hideCpWidget`); **OG-flush `[0..240)` Ghost & Spot IRE** (`ghost_overlay_c2_v1`); real kernel **`upm.ko` Cinema Vitals sensors** (`qid=0x8092026F`) & 0-freeze Audio/Thermal isolation (`cinema_vitals_c2_v1` + `pro_audio_lab_c2_v1`); **`hideCpWidget` Digital Slate clarity** (`bot_guard=11%` + `Fsys_Remove`); opt-in **Camera Arcade upstream `onKeyEvent` key-swallow guard** (`arcade_optin_c2_v1` `232 B` cave `0x01655400`); **Hardware Cinema Control** master `0x07E54C20` Tally REC fix + 1-based Bokeh PRM `0x07E6F200/20` fix; **Pre-Capture 5-row inhibit unlock** (`0x5AABA10..CF0`); **Auto Subject AI `UNFOCUSING=4` fix** + live `PRM 0x68C/0x7C4` sync (`auto_recog_c2_v1`); and **Ultra HDR `SET RAW+JPEG` UX** + basename-safe `Fsys_Rename` (`ultra_hdr_c2_v1`). Also shipped **Beat-Fuji SOOC** (`stills_fx_c2_v1` Optical Black/White Mist HDF + Color Chrome + [`tools/sooc_recipe_studio.py`](tools/sooc_recipe_studio.py)), **Clean `Photos/` & `Videos/` SD Organizer** ([`tools/clean_media_organizer.py`](tools/clean_media_organizer.py)), **Ver. `2.01` BT HFP/A2DP Binary Truth Audit** ([`docs/WAVE33_BT_HEADSET_HFP_A2DP.md`](docs/WAVE33_BT_HEADSET_HFP_A2DP.md)), and the **Wave 34 Continuous 24p RAW Video Silicon Blueprint** ([`docs/WAVE34_CONTINUOUS_RAW_VIDEO_SILICON_RESEARCH.md`](docs/WAVE34_CONTINUOUS_RAW_VIDEO_SILICON_RESEARCH.md)).
- **Wave 32.1–32.2 (`v32.2`, `295/295` pins across `82` builders, `44` modular toggles, `60`-step Flagship / `26`-step Film & Stills / `53`-step `--lab-sq240p`, `30` L36 telemetry checks):** Added default-ON **Smart Proxy Auto-Gate & Dual `ExcMgr` Wake-Resume Crash Guard** (`proxy_autogate_c2_v1`, `340 B` cave: upstream Proxy auto-mute + `0x02470F4C` & twin `0x02470E4C` `INT_MIN` SEGV fix stopping Suspend-to-RAM `WARMBOOT`); hardened all 3 Wake-Heal engines (DMYL DMM yield, `5.0 s`/`3.0 s` early-resume retry, Flagship I-Cache fallback fix, backward clock detection, `65` union spans across `16` Lab CP modules); fixed Movie Mode **Scopes & Monitor LUT** (`mlut_ram` `sid=0x7e7` Display LUT polarity + volatile `PID 0x4157`/`0x4154`/`video_set_disp_lut` IPCs; `scope_osd` inverted `EmbedLUT` & `PictureProfile` fix, ironclad same-tick Tier B Direct NEON fallback, 650 nm HUD crimson tint, ETTR toast/redraw wake, 1.5 s suspend settle); fixed real-silicon REC-START bugs in **`--lab-scope120p`** (`libmpr` `fr=8/9`), **`--lab-sq240p`** (CP S&Q `+0xe8`, Imola2 VCD `0x3006` 2CORE stripe height, all `41` XAVC S/S-I/HS descriptors), and **`FF 4K 60p 3:2 OG`** (HEVC `PF+0xc8`/`0xcc` parity + live `SET REC FPS TO 60P` hint toast); refined **Focus Rack** (Row 0 `"Off (Standby)"`, instant single-tap `1:1` exit, accurate toast) and **Cinema Textures** (`"Stock (Off)"` default + Row 5 cursor return) with a confirmed zero-interference Playback audit; synced Studio Hub `v32.2` and GitHub Pages (`44` capabilities).
- **Wave 32 (`v32.0`, `292/292` pins across `81` builders, `43` modular toggles, `33` Cinema Lab tools `G01=15, G02=18` + Setup Vertical Display, `59`-step Flagship / `25`-step Film & Stills / `52`-step `--lab-sq240p`, `30` L36 telemetry checks, `28/28` C CI):** Shipped default-ON **Hardware Cinema Control** (`hw_cinema_ctrl_c2_v1`, `G01 #15`: Front Physical REC Tally LED, Auto Bokeh-Safe Hybrid Shutter, Thermal LCD Auto-Dim, Force 120 Hz EVF) and **Native Vertical Display (0 NVRAM, Tab 7 G06) + NTSC/PAL Wake-Resume Popup Skip** (`vertical_ntsc_c2_v1`); upgraded **`raw_stack_c2_v1` to v3 NEON** (`+41.62 dB` ghost suppression, 14-bit NEON pack, async flush, `SLAT`/`CSNP` sync); shipped opt-in **True `239.76p` 10× / `200p` 8× V-ROI S&Q** (`--lab-sq240p`, 0 overclock, 10-bit 4:2:2, `100%` Lab Wake-Heal) and Dual-Geometry **`95.54%`-FF NTSC / `100.00%`-FF PAL 1080p 3:2 @ 120p/100p** (`og1080_120p` v2); added pure-stdlib **Movie-Still → 48 KB IPSX LUT Cloner**, **6 optical Wratten B&W / Zone I–X / RAW Headroom `.cube` LUTs**, **1-Click Production Camera Report (HTML/ALE/CSV) & Blender 4.x / Nuke `.chan` VFX Exporter**, pure-C Pro DP Meters / Optical Craft / 14-Bit RAW HDR Merge cores, and **Studio Hub `v32.0`** with **Film & Stills Quick Mode** across all 6 companion apps.
- **Wave 31 (`v31.0`, `282/282` pins, `41` default-ON modules, `32` Cinema Lab tools across 2 overflow-proof groups `G01=14, G02=18`, `57`-step Flagship / `60` w/ `--imola-master --bt-mic` / `52`-step `--lab-6k30p-scope` / `51`-step `--lab-allfps`, `28` L36 telemetry checks):** Shipped **6K (`5760×2400`) 12-Bit 2.40:1 CinemaScope @ 30p** (`--mode menus-only --lab-6k30p-scope`, unbinned 12-bit `7008×2880`, `+12.234 ms` margin, `414.30 MP/s`, paired w/ `play57proxy_c2_v2` & Universal Lab Wake-Heal); added four default-ON Cinema Lab tools: **Pro Audio Lab + SMPTE ST 12-1 80-bit LTC** (`pro_audio_lab_c2_v1`, `G02 #16`, `--no-pro-audio`), **Cinema Vitals + 48 °C Thermal Shield + Black-Box Logger** (`cinema_vitals_c2_v1`, `G02 #17`, `--no-cinema-vitals`), **4-Point Programmable Cine FIZ Focus Cue Sequencer** (`cine_fiz_cue_c2_v1`, `G02 #18`, `--no-cine-fiz`), and **SD-Card Session Snapshot** (`session_snap_c2_v1`, `G01 #14`, `--no-session-snap`, `0` camera NVRAM); added opt-in volatile RAM **All-34 Language Unlock & 1-Click Force-English** for JP/KR/CN bodies (`--unlock-lang` / `--force-english`, `0` NAND/NVRAM); shipped **2.0 s Digital Slate + Cinema Feel**, **Mobile Wi-Fi Director's Remote + `$15` Pi Zero 2 W Pocket Dongle** (`apps/bridge/` + safe reverse `--putback`), and **Studio Hub `v31.0`** (**Cinema Look Forge** `33³` `.cube` & `48,128 B` IPSX push, **Apple Final Cut Pro `.fcpxml` v1.10**, and **Doctor Thermal Black-Box SVG Chart**) across all 6 companion apps + `macos-15` Release CI.
- **Wave 30 (`v30.0`, `260/260` pins, `37` default-ON modules, `28` Cinema Lab tools across 2 overflow-proof groups, `53`-step Flagship / `56` w/ `--imola-master --bt-mic` / `47`-step `--lab-allfps`):** Shipped **Unified All-FPS 3:2 Open Gate** (`--mode menus-only --lab-allfps` -> `dmmwb4688_c2_v1` + `og_allfps_cp_c2_v1` + `og_allfps_file_c2_v1`: `24p/25p` 12-bit + `30p` 11-bit + `50p/60p` 11-bit 4K 3:2 + `100p/120p` Winner A4 1080p 3:2 in one live session) + **Universal Lab Wake-Heal** (`cp_wake_heal_lab_c2_v1`, coherent SenSlave WR staging, `0` NAND writes); built in-camera **Continuity Ghost / Onion-Skin & Live Spot IRE / Stop Meter** (`ghost_overlay_c2_v1`, Cinema Lab `G02 #15`, default-ON `--no-ghost-overlay`, 7 dead-donor iconless rows: `Off`, `Grab Ref`, `Onion 30%/50%`, `Split Wipe 50/50`, NEON `uabd` `Edge Diff`, and center `16×16` `Spot IRE + Stop`); upgraded **Studio Hub `v30.0`** with zero-terminal **1-Click `BODYDATA.DAT` Visual Setup**, **4s Zero-Click Battery-Swap Auto-Restore Watch**, **60fps pure-browser Director's Monitor** (live UVC/HDMI + Waveform / RGB Parade / Vectorscope / EL Zone + 3D LUTs + Anamorphic De-Squeeze + Onion-Skin Wipe), and **1-Click CinemaDNG 1.4 Packager** in Post Bridge; and updated the zero-CDN GitHub Pages live showcase + `macos-15` release workflow with a calm Volatile-RAM-vs-NAND-Flash comparison.
- **Wave 29 (`v29.0`, `250/250` pins, `52`-step Flagship / `55` w/ `--imola-master --bt-mic`):** Zero-leak stock-menu rebuild of `scope_osd_c2_v1` & `ff60p_menu_c2_v1` on verified dead-owner `0x5AB4B08` (`0` leaks across all `962` live leaves / `4,146` stock rows) + permanent static (`audit_all_collisions.py`) & live QEMU (`audit_no_live_leaf_row_leaks()`) CI guards; CXD90057 `DWC_hdmi_tx` (`0xF1280000`) register-level HDMI RAW proof + in-camera 14-bit linear Bayer **CinemaDNG 1.4 Sequence Recorder** (`raw_stack_c2_v1` v2 Row #5 `/DCIM/104CDNG/`, 31 DNG 1.4 tags + SMPTE BCD TC, `0` new caves) + `tools/cinema_dng_packager.py`; real-silicon fixes for `og30p_4k` (`rec_ff+6=0x101b` `PAR_Q12=4096`), `scope30p_12b`, `og1080_120p` (`libmpr.so` `fr=8/9`), and `og1080_hfr` (`fr=5/7/8`, `orig_dp[0x0c]` NTSC/PAL gate, live `evffill` coupling, `0E/0W` Oracle + `31,360` resolver tests); overhauled interactive 5-view `#studio-hub` live showcase on GitHub Pages (`0` CDNs), Studio Hub `v29.0` polish across all 6 apps, and fixed `macos-15` Apple Silicon release CI.
- **Wave 28 (`v28.0`, `250/250` pins, `52`-step Flagship / `55` w/ `--imola-master --bt-mic`):** Overflow-safe 2-Group Cinema Lab (`G01 Video` 13 + `G02 Tools` 14 = 27 tools, `<= 18` limit + `audit_menu_list_bounds`), menu-safe Motion & Astro capture guards, Focus Rack `1:1` exit toast, Page-0 relocated BT Mic (`0x089020` / `BTAB 0x46BF00`) + Forensics Doctor `#13` (`PREFLIGHT_SITE_MISMATCH`), Winner `A4` `91.4%`-FF `1080p 3:2 @ 119.88p/100p` (`--lab-og1080-120p`, `+0.487 ms`, `0E/0W` Oracle PASS) + 5-layer `16-bit HDMI RAW` audit, default-ON in-camera 14-bit Composite RAW NR → Adobe `.DNG` 1.4 (`raw_stack_c2_v1`, `--no-raw-stack`), brick-free SD Profile Sync & USB Auto-Restore Watch, Studio Hub real-time tetrahedral 3D LUT Canvas (11 recipes incl. S-Log3 CST, ACEScct, Open Filmic, 2383 Neutral across `17³/33³/65³`), DaVinci/ALE/EDL/Gyroflow Post Bridge, calm 5-view Leica-grade Studio Hub v28.0, and scannable README + interactive site polish.
- **Wave 27 (`v27.0`):** Imola2 Cinema Mastering (`--imola-master`), 11-Stock Spectral 3D-MLUT v4 + LUT Lab, FF 4K 3:2 & 12-bit 2.40:1 @ `29.97p`, Motion & Time Lab (Slot #25), Camera-Side BT Wireless Mic (`--bt-mic`, Slot #24), Forensics Doctor, 1-command `setup_workspace.py` (`243/243` pins), and automated GitHub CI (`ci-verify.yml`).
- **Wave 26 (`v26.0`):** Live NEON Film FX (`#23`), 3-IPC persistent DMM Scopes v4.1 (`scope_dmm_yield`), `3.44×` faster `61 KB` Film Rolls, 6-app parity, PyInstaller Release CI, and Android BT Wireless Mic app.
- **Wave 25:** ARRI-Style Optical Cinema Textures (`#21`), Astro & Macro Lab (`#22`), Universal AF Focus Limiter A–B, in-camera SD Write Bench & Shutter-Close Guard, plus 6 deep polish upgrades.
- **Wave 24:** Silicon-proven `911 ms` Suspend-to-RAM CP Wake-Heal (`CT6_20261222T150639Z`), Hyperfocal Servo Lock, Live Auto-ETTR, Digital TC Slate, Rear LCD D65 Cal, Smart V30+ SD Unlock, CineStill 800T 3200K, Composable Grain `0–9`, Native Pre-Capture, EVF `Auto:1/2` Debounce, Real Spot `XS/XL` AF, plus `1080p 3:2 HFR` & `Gate 3 PAL 50p 12-bit`.
- **Waves 15–23:** "Never-Lost" Cinema UX + `UXMB` toast bus, Zero-Lag 60 fps HW IPSX + NEON Scopes v4, 28/28 IMX710 Silicon Envelope audit, Cinema Lab Hub, 23-Grid Atlas, 20³ HW 3D MLUTs, Focus Rack A↔B, silicon-proven Gate 2G FF 4K 60p (`C4208.MP4`), Zero-NVRAM TRINITY Pixel Shift, and concrete ARMv7-R Silicon Oracle (`cp_oracle.py`).
- **Waves 1–14:** Ver. `2.01` `PRODUCT_MODEL_PP` mapping, auto-safe 3-CPU 6-Mode Open Gate & universal playback, Shutter Angle v22, True Cine EI v4, Big6 v2, Main Control v2, De-Squeeze v2, Photo==Movie Film Rolls, XPAN, Direct-DCT Stills FX, Focus Map `45/45`, and WSL2 QEMU smoke CI.

See [`ROADMAP.md`](ROADMAP.md) and [`docs/roadmap.html`](docs/roadmap.html) for the full wave-by-wave engineering ledger.

```text
.github/workflows/   # ci-verify.yml (C/Python/Site/0-leak CI), pages.yml, release-studio-hub.yml
apps/                # studio_hub (v33.2 flagship), desktop, android, android-bt-mic, bridge, ios-companion
docs/                # site/ (GitHub Pages), SETUP.md, TROUBLESHOOTING_AND_PERSISTENCE.md, WAVE10..32 monographs
luts/                # Colorimetric 33^3 .cube film print stocks, CSTs & zero-patch stock False Color LUTs
tools/               # setup_workspace.py, apply_a7cii_suite.py, cinema_dng_packager.py, forensics_analyzer.py,
                     # lut_lab_generator.py, cinema_post_bridge.py, sd_profile_sync.py, push_mlut_cube.py,
                     # sooc_recipe_studio.py, clean_media_organizer.py, builders/, src/, tests/, qemu_smoke/
pilot-ap/            # Optional Advanced Tier: strictly AP-only Pilot SD bootstrap + bridge (0 CP NAND flash, offline builder)
scripts/ & evidence/ # Read-only BKID/feature-manager analysis scripts & sanitized Ver. 2.01 metadata JSONs
```

</details>

---

## Optional Advanced Tier: AP-Only Pilot SD Bootstrap (`pilot-ap/`)

Project a7C II's **default workflow remains 100% volatile RAM-only (`0` NAND writes, `0%` brick risk)**. For advanced users who explicitly accept a **one-time boot-critical AP NAND write** (`nflasha15:/lib/appFw.so` `DT_INIT` trampoline + `/usr/lib/pilot.so` + `/dev/nflasha5` WBI2 backup/zeroing; hardware USB-C/UART debrick board strongly recommended), [`pilot-ap/`](pilot-ap/) provides a strictly AP-only offline package generator and SD-card bridge:

- **Zero CP NAND flashing (`cp_patching_allowed: false`):** `cpapp-b.bin` / `nflasha8` is completely excluded; CP cinema modes still run strictly in volatile RAM via our 0-CP-NAND DMM/Wake-Heal path, so pulling the SD card or creating `/pilot/disable` reverts both AP and CP cleanly to stock on next boot.
- **Pre-`dlopen()` foreign-model rejection (`pilot-ap/patch/pilot_elf_preflight.c`):** Statically verifies `pilot_module_model_a7c2` and `pilot_module_init` in ELF64 `.dynsym` (and `PT_DYNAMIC` fallback) *before* `dlopen()` is ever called.
- **Offline build & rollback verification:** `python3 -B pilot-ap/tools/build_ap_package.py --appfw <official_2.01_appFw.so>` generates `pilot_a7c2.so`, `pilot_ap_flash_a7c2.so`, `project_a7cii_bridge.so`, `ap_plan.bin`, and `rollback_manifest.json` with zero camera touches. See [`pilot-ap/README.md`](pilot-ap/README.md).

---

## Support & Sponsors (Free Forever)

**Project a7C II is 100% free and open-source under `GPL-3.0`, and it will ALWAYS remain free** — zero paywalls, zero gated features, zero paid tiers. Every firmware discovery, Cinema Lab tool, Studio Hub build, and technical monograph ships openly for the entire community.

If this project unlocked your Sony a7C II and you want to support ongoing reverse engineering, real-silicon testing, and future waves, feel free to sponsor us on Ko-fi:

- [**Support Project a7C II on Ko-fi (`ko-fi.com/hrntirakoze`) ↗**](https://ko-fi.com/hrntirakoze)

---

## Credits & Acknowledgments

Project a7C II stands on the shoulders of the open-source Sony camera reverse-engineering community. Sincere gratitude to every researcher and project that laid the foundations for this work:

- [**ArcaneLantern (`ArcaneLantern/a7cii-open-gate-test`)**](https://github.com/ArcaneLantern/a7cii-open-gate-test) — Foundational a7C II RAM-only Open Gate architecture, one-session USB Jiritsu loader design, sensor/DMM/scaler groundwork, and De-Squeeze architecture.
- [**Léo Genot (`leogenot/sony-a7m4-custom-firmware-open-gate`)**](https://github.com/leogenot/sony-a7m4-custom-firmware-open-gate) & [**`sony-a7iv-feature-research`**](https://github.com/leogenot/sony-a7iv-feature-research) — Pioneering Sony 3:2 Open Gate research, ELF/BKID analysis methodology, MIT-licensed research template, and documentation clarity.
- [**QAQLeonard (`QAQLeonard/a7c2-tools`)**](https://github.com/QAQLeonard/a7c2-tools) — Custom Film Rolls and Creative Look color-table research on the a7C II platform inspiring our Photo==Movie photochemical color engine.
- [**chocotan (`chocotan/a7c2-qemu`)**](https://github.com/chocotan/a7c2-qemu) — Full-system Sony ILCE-7CM2 QEMU emulation research and Ver. `2.01` asset pinning powering our Layer 2 verification readiness.
- [**Himpq (`Himpq/Pilot`)**](https://github.com/Himpq/Pilot) & [**UzLung1435 (`UzLung1435/Pilot-a7c2`)**](https://github.com/UzLung1435/Pilot-a7c2) (`GPL-3.0`) — Modular Sony AP/SD bootstrap architecture (`368e58e4ee40`) and ILCE-7CM2 Ver. `2.01` AP startup map & cold-boot SD findings powering the optional AP-only `pilot-ap/` tier.
- [**xyzhangxin (`xyzhangxin/sony-a6700-powerful`)**](https://github.com/xyzhangxin/sony-a6700-powerful) (`GPL-3.0`) — Modern BIONZ XR reverse-engineering research and cross-body feature discoveries across Sony's latest mirrorless cameras.
- [**David Buchanan (`DavidBuchanan314/ILCE-7M4-RE`)**](https://github.com/DavidBuchanan314/ILCE-7M4-RE) & [**`fwtool.py`**](https://github.com/DavidBuchanan314/fwtool.py/tree/a7iv) — BIONZ XR low-level reverse engineering, recovery research, and modern Sony firmware extraction tooling.
- [**ma1co & Contributors (`ma1co/Sony-PMCA-RE`)**](https://github.com/ma1co/Sony-PMCA-RE) — Foundational Sony camera reverse-engineering ecosystem, USB Service Mode transport, Jiritsu tooling, and `fwtool.py`.
- [**solo-south / `a7c2unlocked`**](https://a7c2unlocked.com) — Community inspiration and shared exploration of what the Sony a7C II platform is capable of achieving.
- [**soralis0912 (`soralis0912/sony-a7cii-feature-research`)**](https://github.com/soralis0912/sony-a7cii-feature-research) — Initial ILCE-7CM2 Ver. `2.01` `PRODUCT_MODEL_PP` confirmation, BKID extraction, and `CXD90057_k8` `fwtool.py` support.
