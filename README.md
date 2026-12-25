<div align="center">

<!-- Replace with your custom hero poster at docs/assets/hero.png -->
<img src="docs/site/assets/renders/live_halation_clean_hud.png" alt="Project a7C II — Cinema Lab Live View on Sony ILCE-7CM2" width="760" />

# Project a7C II

**Open-source cinema & film toolkit for the Sony a7C II (`ILCE-7CM2`, Firmware Ver. `2.01`) — runs in temporary RAM with zero permanent flash writes.**

[![License: GPL-3.0](https://img.shields.io/badge/License-GPL--3.0-2563eb.svg)](LICENSE)
[![Camera: Sony ILCE-7CM2 Ver. 2.01](https://img.shields.io/badge/Sony%20ILCE--7CM2-Ver.%202.01-1c1f26.svg)](#target-hardware--firmware)
[![Default: Volatile RAM · 0 NAND](https://img.shields.io/badge/Default-Volatile%20RAM%20%C2%B7%200%20NAND-059669.svg)](#why-volatile-ram--911-ms-wake-heal-beats-nand-flashing)
[![Release v38.0](https://img.shields.io/badge/Release-v38.0-b25119.svg)](https://github.com/ira-koze/project-a7cii/releases/latest)
[![Self-Enforcing CI](https://github.com/ira-koze/project-a7cii/actions/workflows/ci-verify.yml/badge.svg)](https://github.com/ira-koze/project-a7cii/actions/workflows/ci-verify.yml)

[Quick Start](#quick-start) · [What It Unlocks](#what-it-unlocks) · [Real-Silicon Proof Playbook](docs/FEATURE_TEST_PIPELINE.md) · [Safety & Pilot](#why-volatile-ram--911-ms-wake-heal-beats-nand-flashing) · [FAQ](#frequently-asked-questions) · [Roadmap](ROADMAP.md) · [Interactive Site ↗](https://ira-koze.github.io/project-a7cii/)

</div>

<br />

| Live NEON 800T Halation & Grain | 60 fps Scopes & Focus Rack | Cinema HUD, Guides & REC Tally |
| :---: | :---: | :---: |
| <img src="docs/site/assets/renders/live_halation_800t_hud.png" alt="Live NEON 800T Halation and 35mm grain preview under Sony HUD" width="260" /> | <img src="docs/site/assets/renders/compare_skyline_waveform.png" alt="Live pixel-computed waveform and A to B focus rack" width="260" /> | <img src="docs/site/assets/renders/compare_cinema_hud_tally.png" alt="Cinema HUD with REC tally border, dual guides, and DoF tape" width="260" /> |

> **Live Project Site:** [**`https://ira-koze.github.io/project-a7cii/`**](https://ira-koze.github.io/project-a7cii/) *(source in [`docs/site/`](docs/site/))*
>
> **Desktop Companion — Cinema Lab Studio Hub (`v38.0`):** Download the standalone app from [GitHub Releases](https://github.com/ira-koze/project-a7cii/releases/latest) or run [`apps/studio_hub/launcher.py`](apps/studio_hub/) (zero external Python packages), or deploy directly from Chrome/Android OTG with the zero-install [`tools/webusb_loader/`](tools/webusb_loader/README.md). Includes **1-Click `BODYDATA.DAT` Visual Setup** (`361` SHA-256 pinned `.so` modules), **Cinema Flagship / Film & Stills / Custom Pick**, **Waves 35–38 Opt-In Frontier Toggles** (Real-Tone Melanin Cinema Lab `--melanin-lab`, AF Pro & Melanin-Safe Face-AE `--af-pro`, Authentic 1993 DOOM E1M1 `--arcade-optin`, BT A2DP Headphones, Direct AirPods/WF-1000XM5 Earbud Mic, Field Triggers, Vintage Lens Bank, PIN-Gated 5 GHz Wi-Fi Browser Gallery, Full-Frame Apple Live Photo, Face-AF Hold & Burst Throttle, `5760×2400` 12-bit PAL 50p / FF 3.5K HD, 24p Internal RAW Video), **Clean `Photos/` & `Videos/` SD Card Organizer**, **12-Preset SOOC Recipe Studio** (8 classic + 4 Real-Tone Melanin), **4-second Battery-Swap Auto-Restore**, **Director's Monitor + Movie-Still → 48 KB IPSX LUT Cloner + Look Forge**, **Post Bridge** (Production Reports, Blender 4.x / Nuke `.chan`, Apple `.fcpxml` v1.10, `.csv`/`.ale`/`.edl`, CinemaDNG 1.4), and **Forensics Doctor**.

> [!WARNING]
> **Disclaimer — Use At Your Own Risk (Your Choice, Your Risk)**
>
> **Project a7C II** (`ira-koze/project-a7cii`) is an independent, unofficial open-source research project and is **not affiliated with, endorsed by, or supported by Sony Corporation**.
> **Using any tool, script, app, or runtime modification in this repository is entirely your own choice and strictly at your own risk.**
> **The author and contributors are NOT responsible or liable for anything that happens to your camera, lens, SD card, footage, accessories, data, or warranty** — including freezes, crashes, corrupted recordings, overheating, unexpected behavior, or hardware damage. All software and documentation are provided **"AS IS"** without warranty of any kind under the [GPL-3.0 License](LICENSE) (see [NOTICE.md](NOTICE.md) for upstream attributions).

---

## Quick Start

You don't need to learn 42 cinema tools just to shoot uncropped 4K 60p or Fuji-inspired film looks. Pick the workflow that fits how you shoot — **everything runs in temporary camera RAM (`0` flash writes)** and stays off until you switch it on inside `MENU → Cinema Lab` (or its dedicated opt-in menu leaf):

| Path in Studio Hub `v38.0` | Time | What Your Sony a7C II Gets |
| --- | :---: | --- |
| **1. Full Cinema Lab Flagship** *(Recommended)* | **~58 s** | **Everything ready in one click (`67` steps):** 6-Mode Movie-Only Open Gate (`4K/5.7K/6.9K`), Uncropped Full-Frame 4K 50p/60p, Smart Proxy Auto-Gate, **42 Cinema Lab tools across 3 clean groups**, 60 fps Scopes, 11 Spectral MLUTs, Dual Physical Front+Rear REC Tally LEDs, Pro Audio + SMPTE LTC, Cinema Vitals + 48 °C Thermal Shield, Pre-Capture, **Pixel Shift Prerequisite Guard** (`CaptureManager.cpp:2082` fix), Auto Subject AI, **9-Ratio Custom Crop + Leica M11 Automatic Upright XMP**, In-Camera 3-Shot RAW HDR & 4-Shot Pixel Shift Merge, Beat-Fuji Mist/Color Chrome, **60 fps Zero-Division NEON Pro-Mist Glow & Halation** & **911 ms Wake-Heal**. |
| **2. Fuji-Style Film & Stills** *(Quick Mode)* | **~22 s** | **Tactile SOOC stills, stock 16:9 video:** 12 Photo==Movie Film Rolls, 9 Atomic Recipes, **Optical Black/White Mist (HDF) & Color Chrome**, **9-Ratio Custom Crop (`65:24 XPAN`, `2.35:1`, `2.40:1`, `16:9`, `1:1`, `4:5`, `9:16`, `5:4`, `7:6`) + Leica M11 Automatic Upright RAW XMP sidecars**, 33 MP Double Exposure, Direct-DCT 35mm grain, Live E-Shutter Capture Sounds, Pre-Capture, In-Camera RAW NR / 3-Shot HDR / 4-Shot Pixel Shift Merge, plus Studio Hub's **Clean `Photos/` & `Videos/` SD Organizer** & **12-Preset SOOC Recipe Studio** (8 classic + 4 Real-Tone Melanin). |
| **3. Custom Pick & Waves 35–38 Frontier Pack** *(Zero Clutter)* | **Custom** | **Only want uncropped Full-Frame 4K 50p/60p** (with Proxy safety + Wake-Heal), or want to add **Waves 35–38 opt-in modules** (**Real-Tone Melanin Cinema Lab `--melanin-lab`**, **AF Pro & Melanin-Safe Face-AE `--af-pro`**, **Authentic 1993 DOOM E1M1 `--arcade-optin`**, Wireless BT A2DP Headphones, Direct AirPods/WF-1000XM5 Earbud Mic, Trap/Motion/Lightning/Clap Triggers, Vintage Manual Lens Sharpness & IBIS Bank, PIN-Gated 5 GHz Wi-Fi Browser Gallery, Full-Frame Apple Live Photo, Face-Only Video AF Hold & Burst Throttle)? Toggle only what you want in Studio Hub → **Custom Modules** or load directly from Chrome/Android OTG via [`tools/webusb_loader/`](tools/webusb_loader/README.md). |

### 3-Step Install (No Terminal Needed)

1. **Download Studio Hub `v38.0`** for Windows, macOS Apple Silicon, or Linux from [GitHub Releases](https://github.com/ira-koze/project-a7cii/releases/latest) *(or run `python3 -B apps/studio_hub/launcher.py`, or open [`tools/webusb_loader/`](tools/webusb_loader/README.md) in desktop/Android Chrome)*.
2. **Point Studio Hub to Sony's Official Ver. `2.01` `BODYDATA.DAT` Once** inside the built-in **1-Click Setup Wizard** — it checks the official SHA-256 fingerprint and compiles all `361` SHA-256 pinned `.so` modules offline on your computer.
3. **Connect Your Camera in Stills Mode & Click Apply** — set `Setup → USB → USB Connection Mode = Mass Storage`, plug in USB-C, and click **Apply**. Disconnect and shoot. **Pull the battery for 10 seconds anytime** to return camera memory to **100% factory Sony Ver. `2.01`**.

> **Want to verify every feature on physical camera hardware?** Follow the 4-session [**Real-Silicon Verification & Proof Playbook (`v38.0`)**](docs/FEATURE_TEST_PIPELINE.md) with exact USB commands, menu paths, safety probes, and evidence checklist.

### Everyday Field Tips

- **Clean UI Touch Swipe (True 2-Stage Full CP-Widget Hide):** Confirm `Setup → Touch Operation = On` and exit `MENU` to LCD Live View. **Swipe Right once** hides Cinema Lab HUD overlays; **Swipe Right twice** hides Sony's Histogram, Top/Bottom bars, and remaining CP exposure/battery widgets (`hideCpWidget(1)`) for a pure frameless monitor; **Swipe Left** (or opening Menu/Playback) restores every Sony widget unconditionally.
- **9-Ratio Custom Crop & Leica M11 Automatic Upright XMP:** Pick `65:24 XPAN`, `2.35:1`, `2.40:1`, `16:9`, `1:1`, `4:5`, `9:16`, `5:4`, or `7:6` in `XPAN / Custom Crop`. Alongside your cropped JPEG, the camera latches live Ver. `2.01` IMU pitch/roll/35mm-eq focal length and writes an Adobe `crs:` `.xmp` sidecar with `crs:HasCrop="True"` plus `crs:PerspectiveVertical` / `crs:PerspectiveRotate` / `crs:UprightVersion` next to your untouched 33 MP `.ARW`.
- **Pixel Shift Prerequisite Guard (`CaptureManager.cpp:2082` Semi-Crash Fix):** Before enabling 4-shot or 16-shot Pixel Shift, set all 5 Ver. `2.01` prerequisites: **Stills P/A/S/M + Electronic/Silent Shutter + RAW/RAW+JPG/HEIF + Single Drive + Flash Off**. Illegal states are refused fail-closed with actionable toasts so Pixel Shift never semi-crashes.
- **Real-Tone Melanin Cinema Lab (`--melanin-lab`) & AF Pro (`--af-pro`):** Turn `Log Shooting → Embed LUT File = Off` before engaging `MST 1–10` False Color (the built-in guard refuses upload if Embed LUT is ON). In `AF Pro & Face-AE`, select `Melanin-Safe AE+AF` to turn `Face Priority in Multi = Off` while keeping Eye-AF ON and DRO at Lv2.
- **Live E-Shutter Capture Sounds:** In **Stills** mode with **Electronic Shutter**, `Audio Signals = On`, and `Silent Mode = Off`, choose Leica M, Contax G2, Film SLR, Hasselblad Leaf, Soft Studio, or your own `/PRIVATE/CINEMALAB/SHUTTER.WAV` — every real shutter press plays immediately and auto-mutes during Movie REC or Timelapse.
- **Pre-Capture (`0.3 s – 1.0 s` before full press):** Set **Stills** → **Electronic Shutter** → **Continuous Drive (`Lo/Mid/Hi/Hi+`)** → pick `0.3 s / 0.5 s / 1.0 s` in `MENU → Cinema Lab: Tools → Pre-Capture` → exit MENU, **half-press (`S1`)** until you see `PRE-CAP BUFFERING`, then **full-press (`S2`)** to save frames captured *before* you clicked.
- **In-Camera 14-Bit RAW NR, 3-Shot RAW HDR, 4-Shot Pixel Shift Merge & Ultra HDR:**
  - For **Ultra HDR**: set `File Format = RAW & JPEG` (writes ISO 21496-1 Gain Map JPEGs to `/DCIM/105UHDR/`).
  - For **14-Bit RAW NR**, **3-Shot RAW HDR Merge** (`+9.06 dB` 16-bit Linear DNG), **4-Shot Pixel Shift True-RGB Merge** (`/DCIM/109PXSH/`), and **CinemaDNG 1.4**: stay in **Stills** mode with **`RAW File Type = Uncompressed`**. *(Sony's in-camera Playback hides `.DNG` files — view `/DCIM/103RAWN/`, `/DCIM/104CDNG/`, and `/DCIM/109PXSH/` on your computer or in Studio Hub Post Bridge.)*
- **Direct Phone Gallery & Full-Frame Apple Live Photos (Waves 36–37):** Load `--wifi-gallery` to browse/download full RAWs/MP4s and stage volatile `.cube` LUTs over 5 GHz Wi-Fi at `http://<camera-ip>:8088` behind a CSPRNG 6-digit PIN (zero phone app), or load `--apple-live-photo` to save paired full-frame JPEG + 15 fps QuickTime `.MOV` Live Photos into `/DCIM/100LIVE_` for native Apple Photos import.

---

## Why Volatile RAM + 911 ms Wake-Heal Beats NAND Flashing

Most camera mods overwrite permanent internal flash (NAND) partitions so changes survive a cold boot. If something goes wrong on signed flash, recovering the camera takes specialized hardware or a service center.

Project a7C II takes a safer default path:

- **Zero permanent flash writes (`0` NAND, `0` mod NVRAM):** Every module loads over USB-C into temporary camera LPDDR4 RAM in a single session. Pull the NP-FZ100 battery for **10–15 seconds** and executable camera memory returns to **100% factory Sony Ver. `2.01`** — no computer required.
- **Stays alive across sleep and power switches (`911 ms` Wake-Heal):** Proven on physical a7C II silicon (`CT6_20261222T150639Z`: `911 ms`, `92/92` coprocessor spans, `0` errors) and hardened against `ExcMgr::run_exclusion` resume crashes, DMM contention, and early-resume CP timing — paired with **Universal Lab Wake-Heal** covering opt-in Lab CP modes.
- **Fast battery-swap recovery (4-second USB Auto-Restore + SD Session Snapshot + WebUSB):** Save your Cinema Lab settings (`/PRIVATE/CINEMALAB/SESSION_STATE.BIN`, CRC-32, `0` camera NVRAM) to SD, then plug briefly into Studio Hub `v38.0`, a `$15` Pi Zero 2 W Bridge, unrooted Android OTG, or Chrome WebUSB (`tools/webusb_loader/`) for **~4-second** reloads after battery swaps with `0` NAND writes.
- **Clean-room & ethical boundaries:** Zero proprietary Sony firmware, keys, compiled `.so`/`.exe` blobs, or dumps live in this repository. All paid Sony commercial upgrade licenses (Custom Grid Lines, DCI 4K 24.00p, paid 4K 120p, C2PA Authenticity, Volume Photography, MPEG HD) are **strictly excluded**. See [`SECURITY.md`](SECURITY.md) and [`CONTRIBUTING.md`](CONTRIBUTING.md).

> **Optional Cold-Boot SD Tier (`pilot-ap/`):** Want cold-boot SD persistence across battery pulls and comfortable with one-time AP flash risk? Advanced users can check out our strictly AP-only [`pilot-ap/`](pilot-ap/README.md) tier, built on upstream [Himpq/Pilot](https://github.com/Himpq/Pilot) and [UzLung1435/Pilot-a7c2](https://github.com/UzLung1435/Pilot-a7c2) (`0` CP NAND writes, verified WBI2/`appFw.so` rollback).

### Volatile RAM + Wake-Heal + Auto-Restore vs. Persistent NAND Flash Patches

| Engineering Property | Project a7C II (Volatile RAM + Wake-Heal + Auto-Restore) | Persistent NAND Flash Patches |
| --- | --- | --- |
| **NAND Flash Writes** | **`0` bytes** (session LPDDR4 RAM only; signed partitions untouched) | Modified firmware partitions |
| **Hardware Debrick Board Required?** | **Never** — 10-second battery pull returns to factory Ver. `2.01` | Required if a flash build bootloops |
| **Power Switch & Auto-Sleep Survival** | **`911 ms` Suspend-to-RAM Wake-Heal** (+ Universal Lab Wake-Heal) | Persistent |
| **Battery-Swap Recovery** | **4-second Zero-Click USB Auto-Restore** (Studio Hub / `$15` Pi Bridge / Android OTG / WebUSB) | Persistent |
| **Source Transparency & Reproducibility** | **100% open-source GPL-3.0**, `361` SHA-256 pinned `.so` modules compiled locally from official Ver. `2.01` `BODYDATA.DAT` + `42` GCC `-Werror` C test suites | Often opaque pre-built binaries |
| **In-Camera Suite Depth (`v38.0`)** | **42 Cinema Lab tools across 3 overflow-proof groups** (`G01=16 / G02=18 / G03=8`, `0` live-menu leaks) + **Waves 35–38 Frontier Modules** (Real-Tone Melanin Cinema Lab, AF Pro & Melanin-Safe Face-AE, 1993 DOOM E1M1, BT A2DP Headphones, Direct AirPods/WF-1000XM5 Earbud Mic, Field Triggers, Vintage Lens Bank, PIN-Gated 5 GHz Wi-Fi Browser Gallery, Apple Live Photo, Face-AF Hold & Burst Throttle, `5760×2400` 12-bit PAL 50p / FF 3.5K HD, 24p Internal RAW Video Lab) | Focused firmware patch set (varies by release) |

---

## Target Hardware & Firmware

| Parameter | Verified Value |
| --- | --- |
| **Camera Body** | Every regional Sony ILCE-7CM2 (a7C II — US, EU, JP, KR, CN, APAC) |
| **Required Firmware** | Official Ver. `2.01` (`BODYDATA.DAT`, `1,139,929,560` bytes) |
| **Official Update SHA-256** | `eb4943e6099754d64deaef5047942e9bfe258f232d0b7bc39fa23b3cd10e1e31` |
| **SoC / Sensor** | `CXD90057` BIONZ XR (AP Cortex-A53 + CP Cortex-R5 + Imola2 Codec DSP) / `IMX710` 33 MP Full-Frame (`7008×4672`) |
| **FDAT Model ID / Class** | `0x20030014` (`CXD90057_k8`) / `PRODUCT_MODEL_PP` ([`docs/PRODUCT_CLASS.md`](docs/PRODUCT_CLASS.md)) |
| **Release Integrity (`v38.0`)** | **`361`** SHA-256 pinned `.so` modules · **Waves `1 → 38`** · **`42`** GCC `-Werror` C test suites · **`59`** tracked capabilities |

---

## What It Unlocks

Every tool stays safely off until you toggle it inside `MENU → Cinema Lab` (or its dedicated opt-in menu leaf). Below we separate **Proven on Real Silicon** (`22`, confirmed on physical Sony a7C II Ver. `2.01` hardware), **Verified on Firmware / QEMU** (`27`, passing native `-Werror` C suites, WSL2 `qemu-aarch64-static`, ARMv7-R Silicon Oracle, and 1,425-leaf firmware CI gates), and **Lab / R&D** (`10`, opt-in positive-margin silicon modes and wireless hardware bring-up builds).

### Wave 38 (`v38.0`) Highlights

- **Real-Tone Melanin Cinema Lab (`--melanin-lab`, `melanin_tone_c2_v1`):** World-first in-camera **`MST 1–10` Melanin-Calibrated False Color** (0 ms hardware IPSX MLUT for Rec.709 & S-Log3 with an Embed-LUT recording guard refusing upload if Embed LUT is ON), **4 integer spectral `33³` Melanin MLUTs** (`Melanin Luminous 500T`, `Deep Umber Portra`, `Mixed-Tone Balanced`, `Studio Velvet No-Ash`) paired with 4 matching SOOC Recipes (bringing `tools/sooc_recipe_studio.py` to **12** presets), and a live **Sheen + Shadow Spot Meter** ([`WAVE38_MELANIN_CINEMA_AND_UPRIGHT.md`](docs/WAVE38_MELANIN_CINEMA_AND_UPRIGHT.md)).
- **Leica M11 Automatic Upright XMP (`xpan_stills_c2_v1`):** Latches live Ver. `2.01` IMU pitch (`PRM 0x0F93`), roll (`PRM 0x0F92`), and normalized 35mm-eq focal length at shutter release and writes Lightroom `crs:PerspectiveVertical` / `crs:PerspectiveRotate` / `crs:UprightVersion` tags alongside `crs:HasCrop="True"` strictly over 0-NAND `libInfraFsys.so` ([`WAVE38_MELANIN_CINEMA_AND_UPRIGHT.md`](docs/WAVE38_MELANIN_CINEMA_AND_UPRIGHT.md)).
- **AF Pro & Melanin-Safe Face-AE Tuning (`--af-pro`, `af_pro_tune_c2_v1`) + Quantitative AF Eval Harness (`tools/af_bench/af_eval_harness.py`):** 6 Ver. `2.01` disassembly-verified volatile AF/AE presets decoupling `PID 0x40E9` (Face Priority in Multi) from `PID 0x40E8/0x408C` (Eye-AF) + `PID 0x4010` DRO Lv2/Lv3 + `frame_info_holder` dual-read lock telemetry + 180° inverted overhead compensation + bit-exact `Off`/L38 rollback — paired with a 5-scenario offline AF harness (`5/5` PASS) and honest cross-camera R&D (`cjryrx/a7c2-precapture`, `Gothenburg-R-D-Team/x2dii-afc-extension`, CXD90057 vs Hasselblad X2D II native ARM64 runner) ([`WAVE38_AF_SILICON_AND_ECOSYSTEM_RD.md`](docs/WAVE38_AF_SILICON_AND_ECOSYSTEM_RD.md)).
- **Pixel Shift Prerequisite Guard (`CaptureManager.cpp:2082` Semi-Crash Fix):** Enforces Sony's exact Ver. `2.01` CP prerequisites (**Stills P/A/S/M + Electronic/Silent Shutter + RAW/RAW+JPG/HEIF + Single Drive + Flash Off**) fail-closed in both `ps_set()` and `ps_commit()` with actionable toasts so Pixel Shift never semi-crashes ([`WAVE38_PIXELSHIFT_AND_GLOW_RCA.md`](docs/WAVE38_PIXELSHIFT_AND_GLOW_RCA.md)).
- **Live Film FX 60 fps Zero-Division NEON Upgrade (`film_fx_live_c2_v1`):** Primary 60 fps `LC PRC` (`0x0169d840`) frame tap + `20 → 0` `udiv/sdiv` eliminated (`872` NEON ops, up to `2.64×` faster blits) fixing Pro-Mist Glow & Halation panning lag on LCD and EVF ([`WAVE38_PIXELSHIFT_AND_GLOW_RCA.md`](docs/WAVE38_PIXELSHIFT_AND_GLOW_RCA.md)).
- **Authentic 1993 DOOM E1M1 Engine (`--arcade-optin`, `arcade_optin_c2_v1`):** 5 procedural E1M1 wall textures (`STARTAN`, `STONE`, `COMPUTER`, parting hazard `DOOR`, `EXIT`), distance fog, animated z-buffered Imps/Zombiemen + fireballs, classic metallic `STBAR` + Doomguy face, Shotgun with muzzle flash, sliding hazard blast doors, `DISP` automap, and gated Ver. `2.01` speaker SFX ([`WAVE38_DOOM_POLISH.md`](docs/WAVE38_DOOM_POLISH.md)).

### Waves 35–37 Foundation Highlights

- **Wave 35 — All 6 Real-Silicon Fixes + Custom Crop XMP + In-Camera Merges + BT A2DP + `5760×2400` 12-Bit PAL 50p / FF 3.5K HD:**
  - Zero-lag 60 fps persistent-DMM NEON Halation (`film_fx_live_c2_v1`), true 2-stage Clean Swipe hiding Histogram + Top/Bottom bars + CP widgets (`swipe_clean_ui_c2_v1`), un-greyed `EVF Auto & Debounce` & `Pixel Shift` menus, Movie-only `Open Gate` menu, and audible live Electronic Shutter capture sounds (`shutter_sound_c2_v1`).
  - 9-Ratio Custom Crop + non-destructive Adobe `crs:` RAW XMP sidecars (`xpan_stills_c2_v1`), `Fsys` 3-Shot RAW HDR Merge (`+9.06 dB`) & 4-Shot Pixel Shift True-RGB Merge (`raw_stack_c2_v1`), Wireless BT `A2DP` Headphone Monitoring (`--bt-a2dp`), and exact IMX710 **`5760×2400` 12-bit unbinned PAL 50p (`T_ro = 18.942 ms < 20.0 ms`, `0E/0W` Oracle) + Full-Frame 3.5K oversampled 1080p 50/59.94p** (`--lab-58k-50p`).
- **Wave 36 — Direct BT Earbuds Wireless Mic, Field Auto-Triggers, Vintage Lens Bank, PIN-Gated 5 GHz Wi-Fi Gallery & Zero-Install WebUSB:**
  - **Direct AirPods / WF-1000XM5 BT Earbuds Wireless Mic (`--bt-earbud-mic`):** Approach B live in-RAM `bsa_server` H4/eSCO sidecar hook + stock `BSA_Ag*` HFP 1.6 WBS + pure-integer 16 kHz mSBC (`69.22 dB`) / 8 kHz CVSD -> `BTAB` (`0` custom kernel, includes zero-patch Phase-0 `BCM4339 SCO Probe (5s)`).
  - **Field Auto-Triggers (`--field-triggers`):** Trap Focus (Single / Burst `<= 20`), tripod Motion Auto-Capture, `10 ms` Lightning Flash Trigger, and Audio Clap Trigger (Stills S2 / Movie REC).
  - **Vintage Manual Lens Bank (`--vintage-lens`):** 8-slot non-CPU lens bank + SD `LENSES.CFG`, instant volatile IBIS focal-length switching (`47` Ver. `2.01` steps, `0` NVRAM), and live 20 Hz center sharpness bar.
  - **PIN-Gated 5 GHz Wi-Fi Browser Gallery (`--wifi-gallery`):** Direct on-camera `:8088` HTTP/1.1 gallery & volatile `.cube` LUT uploader behind CSPRNG 6-digit PIN + 5-strike lockout + strict 0-NAND `libInfraFsys.so` SD I/O (zero phone app).
  - **Zero-Install WebUSB Browser RAM Loader (`tools/webusb_loader/`):** Offline, zero-CDN (`connect-src 'none'`) browser loader for Chrome/Edge & unrooted Android OTG with WebCrypto SHA-256 refusal gates and built-in dry-run self-test.
- **Wave 37 — Full-Frame Apple Live Photo & Face-Only Video AF Hold / Smart Burst Throttle:**
  - **Full-Frame Apple Live Photo (`--apple-live-photo`):** Saves paired full-frame 33 MP JPEG (100% lossless Sony EXIF + Apple `ContentIdentifier` UUID XMP) + 15 fps QuickTime `.MOV` (`1.5 s + 1.5 s`, `1.0 s + 1.0 s`, or `HQ 15fps`) in `DCIM/100LIVE_` for native iPhone/iPad/Mac Photos playback.
  - **Face-Only Video AF Hold & Smart Burst Buffer Throttle (`--face-af-burst`):** Holds focus (`PID 0x406F`, `0` NVRAM) when a tracked face/eye steps out of frame (`0.5 s`/`1.5 s`/`1.0 s` grace) so video never hunts to the background; adds a live Stills burst buffer gauge + soft cadence pacing (`PID 0x4008`, `0` NVRAM) before buffer lockup.

### 1. Video, Open Gate & Codec Mastering

| Feature | Status | What You Get |
| --- | --- | --- |
| **Full-Frame 4K 50p/60p (Gate 2G v2)** | **16:9 Proven · `3:2`/`2.4:1` Verified** | 100% uncropped full-frame `4K 50p/60p` (`12.41 ms` 8-lane readout): **`16:9` proven on real silicon** (`C4208.MP4`, 37.54 s, 0 drops); **`3:2 OG`** (`3840×2560`, 2-Core) with HEVC fix & `SET REC FPS TO 60P` cue; **`2.4:1 Scope`** (`3840×1600`, 1-Core) records clean 1:1 square-pixel scope with zero thermal penalty. |
| **6-Mode Live Open Gate (Movie-Only Menu) & Universal Playback** | **Proven on Real Silicon** | Switch live in Movie mode between `4K 3:2`, `4K 2.40:1`, `5.7K 3:2`, `5.7K 2.40:1`, `6.9K 2.40:1`, and `1080p 3:2` (plus Beyond-5.7K PAL) with native/proxy playback, per-clip de-squeeze, auto-safe `16:9` fallback on `30/50/60/120p`/S&Q/TL, intact Gyroflow metadata, and Movie-only visibility (hidden cleanly in Stills). |
| **No 30-Minute Recording Limit (Stock + 48 °C Thermal Shield)** | **Proven on Real Silicon** | The a7C II ships with zero 30-minute video recording limit; Project a7C II pairs continuous recording with **Cinema Vitals + automatic 48 °C Thermal Shield**, **Stealth LCD Auto-Dim**, and black-box thermal logging for sustained long takes. |
| **Smart Proxy Auto-Gate & Wake-Resume Crash Guard** | **Proven on Real Silicon** | Default-ON (`--no-proxy-autogate`): automatically mutes Proxy upstream on `100p/120p/240p`, FF `4K 60p`, and 2-Core Lab modes while preserving `24p/25p` `5.7K/6.9K` Proxy playback (`PRX AUTO` badge), plus dual `ExcMgr::run_exclusion` resume crash guards. |
| **Pro 4K Bitrates, 10-Bit HEVC & Imola2 Mastering** | **Proven / Verified** | Raise 4K bitrates to `200M / 280M` (built into 6-Mode OG or `--pro-bitrate`), record NTSC `30p` (`--hevc30`) or PAL `25p` (`--hevc25`) in 10-bit 4:2:2 HEVC, and opt into `--imola-master` (flat `16×16` quantization, SAO off, softened deblocking `-6`, Wake-Heal safe). |
| **Smart V30+ SD Unlock & UVC Webcam Guard** | **Verified on Firmware / QEMU** | Clears artificial V60/V90 card lockouts on capable V30+ SDXC/CFx media while keeping slow V10/FAT32 blocked, plus a 12-byte USB-C Webcam guard locking clean `16:9` output with live Film Looks. |

### 2. Color, Film Looks & Computational Stills

| Feature | Status | What You Get |
| --- | --- | --- |
| **9-Ratio Custom Crop + Leica M11 Upright XMP, 33 MP Double Exposure & Direct-DCT Grain** | **Proven on Real Silicon** | Full 9-ratio Custom Crop (`65:24 XPAN`, `2.35:1`, `2.40:1`, `16:9`, `1:1`, `4:5`, `9:16`, `5:4`, `7:6`) writing cropped JPEGs **plus non-destructive Adobe `crs:` `.xmp` sidecars with Wave 38 Leica M11 Automatic Upright tags** (live Ver. `2.01` IMU pitch/roll/35mm-eq focal length → `crs:PerspectiveVertical` / `crs:PerspectiveRotate` / `crs:UprightVersion`) next to untouched 33 MP `.ARW` files over strict 0-NAND `libInfraFsys.so` SD I/O — alongside 33 MP double exposure, Direct-DCT 35mm grain (`0–9`), and `/DCIM/101CLEAN/` clean backups. |
| **Full-Frame Apple Live Photo (`--apple-live-photo`, Wave 37)** | **Verified on Firmware / QEMU** | Captures paired full-frame 33 MP JPEG (lossless Sony `APP1 Exif` preserved + Apple `ContentIdentifier` UUID XMP) + 15 fps QuickTime `.MOV` (`1.5 s + 1.5 s`, `1.0 s + 1.0 s`, or `HQ 15fps`) in `DCIM/100LIVE_` over strict 0-NAND `libInfraFsys.so` — imports directly as Live Photos in iPhone/iPad/Mac Photos. |
| **Field Auto-Triggers (`--field-triggers`, Wave 36)** | **Verified on Firmware / QEMU** | Hands-free **Trap Focus** (Single & Burst `<= 20`), tripod **Motion Auto-Capture**, `10 ms` **Lightning Flash Trigger**, and **Audio Clap Trigger** (fires Stills S2 or Movie REC toggle), strictly read-only on LiveView DMA (`0` NVRAM). |
| **Live NEON Film FX (Wave 38 60 fps Zero-Div) & ARRI-Style Optical Textures** | **Proven on Real Silicon** | Preview Pro-Mist Glow, red-orange 800T highlight halation, and 24 fps 35mm grain live on EVF/LCD beneath HUD/guides — upgraded in Wave 38 with primary 60 fps `LC PRC` (`0x0169d840`) + `20 → 0` `udiv/sdiv` eliminated (`872` NEON ops, up to `2.64×` faster blits) — plus 6 decoupled ARRI-style optical texture profiles (`Stock (Off)` default, 500T, Pro-Mist, Deep Contrast, S16). |
| **11 Spectral 20³ HW MLUTs + 16 Volatile RAM Slots** | **Proven on Real Silicon** | Eleven instant zero-USB hardware 3D monitor LUTs (Kodak 2383 D65/D55, Fuji 3513DI, ARRI Reveal 709, CineStill 800T, Tri-X 400 + 5 classic stocks) with pure-volatile Display LUT IPCs plus 16 volatile `.cube` RAM slots and stock-ready `.cube` packs in [`luts/`](luts/). |
| **12 Photo==Movie Film Rolls & 9 Atomic Recipes** | **Proven on Real Silicon** | Twelve calibrated Fuji, Kodak, and Ricoh looks with `1.00×` Photo-to-Movie parity (`3.44×` faster `61 KB` bulk switching) + 9 one-tap atomic recipes (including CineStill 800T with automatic `3200K` Tungsten WB). |
| **Beat-Fuji SOOC: Optical Mist (HDF), Color Chrome & 12-Preset Recipe Studio** | **Verified on Firmware / QEMU** | In-camera **Optical Black Mist (`1/8`, `1/4`)**, **White Mist HDF**, and Fuji-style **Color Chrome (`Weak` / `Strong`)** in `stills_fx_c2_v1` (strict 0-NAND `libInfraFsys.so` removable-SD writes), paired with Studio Hub's **12-preset SOOC Recipe Studio** (8 classic + 4 Wave 38 Real-Tone Melanin presets) generating `.cube` + `48 KB` IPSX hardware LUTs. |
| **In-Camera 14-Bit RAW NR, 3-Shot RAW HDR, 4-Shot Pixel Shift Merge & CinemaDNG 1.4** | **Verified on Firmware / QEMU** | Default-ON (`--no-raw-stack`) volatile RAM 14-bit Bayer engine over strict 0-NAND `libInfraFsys.so` SD I/O: **`4/8/16f` + handheld `8f` RAW NR** (`+41.62 dB` ghost guard), **3-Shot RAW HDR Merge** (`+9.06 dB` → 16-bit Linear DNG in `/DCIM/103RAWN/`), **4-Shot Pixel Shift True-RGB Merge** (33 MP True-RGB 16-bit DNG in `/DCIM/109PXSH/`), and **CinemaDNG 1.4 Seq** (`/DCIM/104CDNG/`). |
| **Zero-NVRAM Pixel Shift (Wave 38 Guard), Focus Stack, Ultra HDR & Motion/Astro Labs** | **Verified on Firmware / QEMU** | Native 4/16-shot Pixel Shift (`0` NVRAM) hardened with Wave 38's fail-closed 5-prerequisite guard fixing `CaptureManager.cpp:2082` semi-crashes, **In-Camera Optical-DoF `A→B` Focus Stack** + `>30 s` Bulb Intervalometer + `650 nm` Star HFR meter, ISO 21496-1 Ultra HDR Gain Map (`RAW & JPEG` → `/DCIM/105UHDR/`), and Zero-ND Smooth Reflection + Holy-Grail timelapse + HyperTL. |

### 3. Cinema Monitoring, Audio & Optics

| Feature | Status | What You Get |
| --- | --- | --- |
| **Real-Tone Melanin Cinema Lab (`--melanin-lab`, Wave 38)** | **Verified on Firmware / QEMU** | World-first in-camera **`MST 1–10` Melanin-Calibrated False Color** (0 ms HW IPSX MLUT for Rec.709 & S-Log3 + Embed-LUT guard), **4 spectral `33³` Melanin MLUTs** (`Melanin Luminous 500T`, `Deep Umber Portra`, `Mixed-Tone Balanced`, `Studio Velvet No-Ash`), and live **Sheen + Shadow Spot Meter** (`melanin_tone_c2_v1`, leaf `0x002A`, 0 NAND/NVRAM). |
| **13-Mode 60 fps Scopes v4.1 & Live Auto-ETTR** | **Proven on Real Silicon** | Zero-latency hardware False Color, 15-stop EL Zone S-Log3, IRE Spectrum, and 650 nm Astro Red (with automatic same-tick Direct NEON fallback so overlays never go legend-only in non-Log/Stills), plus 3-IPC Waveform, Vectorscope, RGB Parade, Histogram, and 1-click Auto-ETTR (`0` stock-menu leaks). |
| **Continuity Ghost / Onion-Skin & Spot IRE Meter** | **Proven on Real Silicon** | OG-flush `[0..240)` reference frame capture in volatile RAM (`< 1.5 MB` + optional `/DCIM/105REF/*.PPM`) for **30%/50% Onion-Skin**, **50/50 Split Wipe**, NEON **Edge-Diff Alignment**, and live center `16×16` **Spot IRE & S-Log3 Stop Meter**. |
| **Pro Audio Lab & SMPTE LTC (`--no-pro-audio`)** | **Proven on Real Silicon** | Stereo VU peak-hold meters, L/R phase correlation, live audio scope, `1 kHz -20 dB` calibration tone (`/DCIM/106AUD/CAL_1KHZ.WAV`), and broadcast **SMPTE ST 12-1 80-bit LTC** WAV generator (0-freeze strict 0-NAND `libInfraFsys.so` export). |
| **Cinema Vitals + 48 °C Thermal Shield (`--no-cinema-vitals`)** | **Proven on Real Silicon** | Real kernel `upm.ko` live temperature/voltage/battery pill + SD free space, 2-axis cine level, automatic **48 °C Thermal Shield** (clears at `45 °C`) protecting long unlimited-duration takes, and `/PRIVATE/CINEMALAB/THERMAL_LOG.CSV` black-box logger plotted in Studio Hub Doctor. |
| **Anamorphic De-Squeeze, 12 Guides, 6 Mattes, 23 Grids & Rear LCD D65** | **Proven / Verified** | Eleven de-squeeze ratios (`1.33×–2.0×` + vertical) across EVF/LCD/HDMI/playback, 12 dual-aspect guides, 6 solid blackout mattes, 23 grids, full-gate Sony Aspect Markers, and Rear LCD D65 calibration (EVF 100% stock). |
| **2.0 s Digital TC Slate (`hideCpWidget` Clarity) & SD Bench** | **Verified on Firmware / QEMU** | Full-screen optical clapboard hiding Sony CP exposure digits during the 2.0 s clap, live SMPTE TC, sync beep, sensor hours/thermal JSON sidecars, in-camera sustained SD write benchmark, and Shutter-Close Guard. |

### 4. Focus, Shutter, Hardware & Ergonomics

| Feature | Status | What You Get |
| --- | --- | --- |
| **AF Pro & Melanin-Safe Face-AE Tuning (`--af-pro`, Wave 38) + AF Eval Harness** | **Verified on Firmware / QEMU** | 6 live volatile Ver. `2.01` AF/AE presets decoupling `PID 0x40E9` (Face Priority in Multi = OFF) from `PID 0x40E8/0x408C` (Eye-AF = ON) + `PID 0x4010` DRO Lv2/3, `frame_info_holder` dual-read lock telemetry, 180° overhead compensation, and bit-exact `Off`/L38 restore — paired with `tools/af_bench/af_eval_harness.py` (`5/5` scenarios PASS). |
| **Face-Only Video AF Hold & Smart Burst Buffer Throttle (`--face-af-burst`, Wave 37)** | **Verified on Firmware / QEMU** | Holds Movie AF (`PID 0x406F`, `0` NVRAM) when a tracked face/eye leaves frame (`0.5 s / 1.5 s / 1.0 s` grace) so focus never hunts to the background, releasing on re-entry; adds live Stills burst buffer gauge (`PRM 0x225`) + soft cadence throttling (`PID 0x4008`, `0` NVRAM) with automatic drive restoration. |
| **Vintage Manual Lens Bank & Live Sharpness Bar (`--vintage-lens`, Wave 36)** | **Verified on Firmware / QEMU** | 8-slot non-CPU manual lens bank (`28mm`–`200mm` + SD `/PRIVATE/CINEMALAB/LENSES.CFG`), instant volatile IBIS focal-length switching (`PID 0x40CA/40CB`, all `47` Ver. `2.01` focal steps, `0` NVRAM), and live 20 Hz center `64×64` Tenengrad/Sobel sharpness gauge. |
| **Hardware Cinema Control (`--no-hw-ctrl`)** | **Proven on Real Silicon** | **Dual Physical Front+Rear REC Tally LEDs** (steady/1Hz/front/rear/pulse test), **Auto Bokeh-Safe Hybrid Shutter** (`1/1000 s` EFCS↔E-Shutter in Stills), **Stealth & Thermal LCD Auto-Dim**, and **Force 120 Hz EVF**. |
| **Cinema Lab Pro: Auto Subject AI, Focus-Hold Pro, Bad-Pixel DDX, IBIS Assist, Clean Swipe, Shutter Sounds & Camera Arcade** | **Proven on Real Silicon** | Automatic Subject AI recognition (`auto_recog_c2_v1`), Focus-Hold Pro AF Lock & Smart Trigger, Bad-Pixel DDX remapper, IBIS Stability Box (`<= 1/15 s`) + focal-length pill, **True 2-Stage `hideCpWidget` Clean Swipe**, **Audible Live E-Shutter Capture Sounds** (`S2` capture + SD WAV), default-ON 43-icon Menu UX, and opt-in **Wave 38 Authentic 1993 DOOM E1M1 Camera Arcade** (`--arcade-optin`: 5 procedural textures, distance fog, animated Imps/Zombiemen + fireballs, metallic `STBAR` + Doomguy face, Shotgun with muzzle flash, sliding doors, automap & gated speaker SFX). |
| **3-Group 42-Tool Cinema Lab, Big6, Main1 & Battery %** | **Proven on Real Silicon** | Overflow-proof 3-group `MENU → Cinema Lab` (`G01 Video` 16 + `G02 Tools` 18 + `G03 Pro Lab` 8 = **42 tools**, strictly `<= 18`/group, `0` live-menu leaks), FX3-style **Big6** & **Main1** (clean battery-corner spacing), 14 unlocked sleepers, and real third-party battery `%`. |
| **Shutter Angle v22, True Cine EI v4, Focus Rack & 4-Point Cine FIZ** | **Proven / Verified** | Closed-loop `180° ↔ 1/50` Shutter Angle, Dual Native ISO `800 / 3200` True Cine EI, eased `A↔B` Focus Rack (`Off (Standby)` default, 1-tap `1:1` exit), **4-Point Programmable Cine FIZ** (A/B/C/D cosine cues), Hyperfocal Lock, AF Limiter A–B, and `45/45` Focus Map. |
| **Native Vertical Display (0 NVRAM), EVF Debounce (Un-Greyed) & Pre-Capture** | **Proven / Verified** | **0-NVRAM Native Vertical Display + NTSC/PAL popup skip** (`vertical_ntsc_c2_v1`), **un-greyed EVF `Auto:1/2` 500 ms Anti-Chest Debounce**, and reclaimed volatile RAM **Pre-Capture Timeshift** (`0.3 s / 0.5 s / 1.0 s`) with live `PRE-CAP BUFFERING` cues. |
| **All-34 Language Unlock & 1-Click Force-English (`--unlock-lang` / `--force-english`)** | **Verified on Firmware / QEMU** | 100% volatile RAM-only regional language unlock for **JP, KR, and CN/APAC** a7C II bodies (`0` NAND, `0` NVRAM, `0` paid licenses) revealing all 34 built-in Ver. `2.01` UI languages or switching menus straight to English from macOS, Windows, or Linux. |

### 5. Remote Control, Wireless Gallery, WebUSB & Studio Hub `v38.0`

| Feature | Status | What You Get |
| --- | --- | --- |
| **PIN-Gated 5 GHz On-Camera Wi-Fi Browser Gallery & Volatile `.cube` Uploader (`--wifi-gallery`, Wave 36)** | **Verified on Firmware / QEMU** | Direct on-camera HTTP/1.1 browser gallery on TCP port `:8088` over 5 GHz Wi-Fi — **zero companion app required**. CSPRNG 6-digit PIN + 5-strike 300 s lockout + `HttpOnly; SameSite=Strict` cookies, strict 0-NAND `libInfraFsys.so` browsing/streaming downloads (HTTP `206` ranges, anti-XSS sandbox), and authenticated volatile RAM `.cube` LUT staging (`<= 256 KB`, `0` NAND). |
| **Zero-Install WebUSB Browser RAM Loader (`tools/webusb_loader/`, Wave 36)** | **Verified on Firmware / QEMU** | Standalone zero-dependency, zero-CDN (`connect-src 'none'`) browser app for desktop Chrome/Edge and unrooted Android Chrome over USB-C OTG — WebCrypto pre-flight SHA-256 refusal gate, wire-level 4-path `ServicePacketGuard` (blocking NVRAM/NOR), and built-in hardware-free Dry-Run Self-Test. |
| **Remote Control Ecosystem (Mobile Wi-Fi Remote, `$15` Pi Zero 2 W, Studio Hub, Android & iOS)** | **Proven / Verified** | Full remote workflow across **Mobile Wi-Fi Director's Remote** (`apps/bridge/static/remote.html`, Bearer auth, safe `--putback`), **`$15` Pi Zero 2 W pocket dongle** with headless 4 s USB Auto-Restore, **Studio Hub `v38.0`** 60 fps Browser Director's Monitor (over UVC/HDMI), unrooted **Android USB-C OTG** loader, and **iOS / iPadOS Wi-Fi Companion** (`apps/ios-companion/`). |
| **Cinema Lab Studio Hub `v38.0` Desktop App** | **Proven on Real Silicon** | Clean 5-view standalone app (`apps/studio_hub/`, Windows `.exe`, macOS Apple Silicon `.app.zip`, Linux): **1-Click `BODYDATA.DAT` Setup** (`361` pins), **Cinema Flagship / Film & Stills / Custom Pick + Waves 35–38 Frontier Toggles** (`--melanin-lab`, `--af-pro`, `--arcade-optin`), **Director's Monitor** (collapsible drawers for Look Forge, Still-to-LUT Cloner, 12-Preset SOOC Recipe Studio, Overlays & RAM LUT uploader), **Post Bridge** (Clean Media Organizer, Production Reports, Blender/Nuke `.chan`, Apple `.fcpxml` v1.10, `.csv`/`.ale`/`.edl`, CinemaDNG 1.4), **4 s Auto-Restore Watch**, and **Forensics Doctor**. |
| **Clean `Photos/` & `Videos/` SD Card Organizer** | **Verified on Firmware / QEMU** | Strictly read-only on your SD card (`tools/clean_media_organizer.py` + Studio Hub Post Bridge): sorts Sony's `DCIM/` and `PRIVATE/M4ROOT/CLIP/` maze cleanly into `Photos/` (JPEG/RAW/UltraHDR/Clean Originals), `Videos/` (auto-pairing Gyroflow `M01.XML` sidecars, separating Proxies), `CinemaDNG/`, and `Slate_Logs/` with streaming SHA-256 verification. |
| **SD-Card Session Snapshot (`SESSION_STATE.BIN`)** | **Verified on Firmware / QEMU** | Atomic CRC-32 SD snapshots (`/PRIVATE/CINEMALAB/SESSION_STATE.BIN`, Slots Main/A/B, `0` camera NVRAM) so all modes, looks, focus marks, and slate counters recall automatically on reconnect. |

### 6. Opt-In Lab / R&D Silicon & Wireless Modes

> **Smart Proxy Auto-Gate (Default-ON):** `proxy_autogate_c2_v1` automatically mutes Proxy Recording upstream whenever a High-FPS Lab mode, FF 4K 60p, or 2-Core mode is active (while preserving 24p/25p `5.7K/6.9K` Proxy playback). Only set `Proxy Recording = Off` manually if you opt out with `--no-proxy-autogate`.

| Flag (`--mode menus-only ...` or `--mode multi ...`) | Status | What You Get |
| --- | --- | --- |
| **`--bt-earbud-mic` *(Wave 36)*** | **Lab / R&D (`3,714` Host+QEMU + Cave-Exec PASS)** | **Direct AirPods / WF-1000XM5 BT Earbuds Wireless Mic (`bt_earbud_mic_c2_v1`):** Approach B live in-RAM `bsa_server` H4 `0x03` SCO sidecar hook + stock `BSA_Ag*` HFP 1.6 WBS + pure-integer 16 kHz mSBC (`69.22 dB`) / 8 kHz CVSD -> `BTAB` (`0` custom kernel, `0` NAND). Run **Row 1 (`BCM4339 SCO Probe (5s)`)** first on hardware (`0` `bsa_server` patches) before live pairing! |
| **`--bt-a2dp` *(Wave 35)*** | **Lab / R&D (`libbsa.so` + QEMU PASS)** | **Wireless Bluetooth A2DP Headphone Monitoring (`bt_a2dp_mon_c2_v1`):** Pairs Bluetooth earbuds/headphones directly to Ver. `2.01` `libbsa.so` `BSA_Av*` + `SBC_Encoder` + `UIPC_CH_ID_AV_0` for `48 kHz` stereo live monitoring and `1 kHz` test tone (`0` NAND, `0` NVRAM, clean teardown on Off/L38). |
| **`--lab-58k-50p` *(Wave 35)*** | **Lab / R&D (`0E/0W` Concrete Oracle)** | **`5760×2400` 12-Bit Unbinned PAL 50p (`0x0821`, `7008×2640` 27-block V-ROI, `T_ro = 18.942 ms < 20.0 ms`, `+1.058 ms / +156L` margin, `691.20 MP/s` Imola2 `+30.5%` headroom) + Full-Frame 3.5K Oversampled 1080p 50p/59.94p (`0x0B20→0x0B21`, `3504×1972 → 1920×1080`, `T_ro = 12.411 ms`, 10-bit 4:2:2)** + Universal Lab Wake-Heal. |
| **`--lab-raw-video` *(Wave 34)*** | **Lab / R&D (Host + QEMU NEON PASS)** | **Continuous 24p Internal Bayer RAW Video (`.MLV` v2.0 → DaVinci Resolve CinemaDNG 1.4):** Taps live `CAM0 L0 AIF_RawOut` over zero-CP-CPU `/dev/pcidma` (`800–3,200 MB/s`) with ARM64 NEON lossless LJ92 (`Silicon Probe (1f)`, `2.3K OG 12b 24p`, `2.3K 16:9 12b 24p`, `3.5K LJ92 24p`), writing strictly to removable SD (`/DCIM/107RAWV/`, 0 NAND) + [`tools/mlv_to_cinemadng.py`](tools/mlv_to_cinemadng.py). |
| **`--lab-sq240p`** | Lab / R&D (`0E/0W` Oracle) | **True `239.76p` 10× NTSC (`1280×544`, `+0.56 ms`) / `200.00p` 8× PAL (`1280×720`, `+0.66 ms`) V-ROI S&Q** at `0%` sensor overclock + S&Q 10-bit 4:2:2 & Universal Lab Wake-Heal. |
| **`--lab-6k30p-scope`** | Lab / R&D (`0E/0W` Oracle) | **6K (`5760×2400`) 12-Bit 2.40:1 CinemaScope at NTSC `29.97p`** (`7008×2880` unbinned, `+12.234 ms` margin, `414.30 MP/s`) with Universal Lab Wake-Heal. |
| **`--lab-allfps`** | Lab / R&D (`0E/0W` Oracle) | **Unified All-FPS 3:2 Open Gate in one live session:** switches seamlessly via Sony's native frame rate across `24p/25p` 12-bit 4K 3:2, `30p` 11-bit 4K 3:2, `50p/60p` 11-bit 4K 3:2, and `100p/120p` Winner `A4` 1080p 3:2 + Universal Lab Wake-Heal. |
| **`--lab-og1080-120p`** | Lab / R&D (`0E/0W` Oracle) | **Dual-Geometry v2 (`0%` Overclock):** `95.54%`-FF NTSC (`2230×1486 → 1920×1280`, `+0.17 ms`) & `100.00%`-FF PAL (`2334×1554`, `+1.48 ms`) on free XAVC S HD 120p/100p + Lab Wake-Heal. |
| **`--lab-og30p-4k` / `--lab-scope30p-12b`** | Lab / R&D (`0E/0W` Oracle) | Full-Frame `4K 3:2` Open Gate @ `29.97p` (`+20.96 ms`, 0 V-ROI) or unbinned 12-bit `4K 2.40:1` CinemaScope @ `29.97p` (`+12.23 ms`) + Lab Wake-Heal. |
| **`--lab-og1080-hfr` / `--pal --lab-gate3-pal50` / `--lab-scope120p`** | Lab / R&D (`0E/0W` Oracle) | `1080p 3:2` HFR (`50/59.94/100p PAL`), Gate 3 unbinned 12-bit PAL `50p` `2.40:1`, and non-licensed FF `2.40:1` `3840×1600` on free HD `120p/100p` + Lab Wake-Heal. |
| **`--bt-mic`** | Lab / R&D (RFCOMM bench) | Camera-side Bluetooth Classic SPP wireless audio bridge pairing with [`apps/android-bt-mic/`](apps/android-bt-mic/) (`48 kHz`, IMA-ADPCM/PCM16, Wake-Heal safe). |

---

## Frequently Asked Questions

### 1. Which Sony a7C II models and regional bodies are compatible?
- Works on **every regional Sony a7C II (`ILCE-7CM2`)** — **US, EU, Japan (JP), South Korea (KR), China (CN), and APAC** hardware revisions — running official Sony Firmware **Ver. `2.01`** (`BODYDATA.DAT` SHA-256 `eb4943e6…e1e31`, verified automatically by Studio Hub).
- **Japanese / Korean / Asian bodies:** Includes 100% volatile RAM-only **All-34 Language Unlock (`--unlock-lang`)** and **1-Click Force-English (`--force-english`)** directly from Studio Hub on **macOS, Windows, or Linux** (`0` NAND writes, `0` NVRAM writes, `0` paid licenses).
- Other Sony models (`a7 IV`, `a7CR`, `a6700`, `ZV-E1`) and other firmware versions (`Ver. 1.0x`, `2.00`) are safely refused before a single byte is sent.

### 2. What if something freezes or stops responding? (Recovery Beyond Battery Pull)
1. **10-Second Battery Pull (Always Restores 100% Factory Stock):** Power OFF, unplug USB-C, remove the **NP-FZ100 battery for 10–15 seconds**, reinsert, and boot. Because `0` bytes ever hit internal flash, executable camera RAM returns immediately to 100% factory Sony Ver. `2.01`. *(If you enabled **Cine EI**, flip `Log Shooting` back to `Off` or `Flexible ISO` before shooting unpatched stock.)*
2. **Automatic Windows `libusb-win32` Stale-MSC Port-Reset Recovery:** If Windows Mass Storage (`054C:0E8A`) goes stale after sleep or an interrupted plug-in, Studio Hub and `apply_a7cii_suite.py` automatically issue a clean USB port reset and SCSI INQUIRY check before sending anything — aborting cleanly with `0` bytes written if a quick battery pull is needed. *(If an interrupted session left a stale result file in `/tmp`, `--clear-result <sha256>` or a battery pull clears it.)*
3. **Safe Live Unload Without Rebooting (`--putback`):** Return the dial to **Stills** (with modes/looks at their default positions) and run `--putback --go` (or Studio Hub's Put-Back action) to cleanly unwind every RAM patch in exact reverse order (`L38 → L20 → L17 → L14 → L6`) in one USB session.
4. **Built-In Forensics Doctor & Read-Only Crash Log Capture:** Run `python3 -B tools/apply_a7cii_suite.py --telemetry all --go` (strictly read-only, `0` RAM writes) or drop terminal / `readcheck` logs into Studio Hub's **Doctor** tab to diagnose **13** known fault signatures and export a guaranteed zero-PII issue bundle (serials and file paths stripped automatically). Full guide: [`docs/TROUBLESHOOTING_AND_PERSISTENCE.md`](docs/TROUBLESHOOTING_AND_PERSISTENCE.md).

### 3. How can I safely test new or experimental flags?
- **Verify 100% Offline First (`0` USB traffic):** Click **Offline Check** in Studio Hub or run `python3 -B tools/apply_a7cii_suite.py --strict-pins --selftest` to validate all `361` SHA-256 pins, ELF headers, and simulated session steps before plugging in your camera. Contributors can also run the offline Layer-1 QEMU coexistence smoke suite (`tools/qemu_smoke/run_wave10_smoke.py`) against real Ver. `2.01` libraries.
- **Test Live Knowing `0` Bytes Hit Internal Flash:** Every opt-in flag (`--melanin-lab`, `--af-pro`, `--bt-a2dp`, `--bt-earbud-mic`, `--field-triggers`, `--vintage-lens`, `--wifi-gallery`, `--apple-live-photo`, `--face-af-burst`, `--lab-58k-50p`, `--lab-raw-video`, `--lab-allfps`, `--lab-6k30p-scope`, `--lab-sq240p`, `--lab-og1080-120p`, `--unfilter-lens`, `--arcade-optin`) loads strictly in volatile RAM and stays completely dormant until enabled in the camera menu. `--bt-earbud-mic` includes a zero-patch **Row 1 `BCM4339 SCO Probe (5s)`**, and `--lab-raw-video` includes a **Row 1 `Silicon Probe (1f)`** so you verify hardware behavior safely before engaging continuous modes.
- **Follow the 4-Session Hardware Playbook:** [`docs/FEATURE_TEST_PIPELINE.md`](docs/FEATURE_TEST_PIPELINE.md) walks through every feature in safe, isolated sessions. Unload cleanly anytime with `--putback --go` or a 10-second battery pull.

### 4. What is the optional advanced tier (`pilot-ap/`) — concrete risks & rollback?
- **99% of users should stay on the default `0`-NAND volatile RAM tier.** With `911 ms` Wake-Heal (survives sleep & power switches), SD Session Snapshot, and `~4 s` USB Auto-Restore (Studio Hub, `$15` Pi Zero 2 W, Android OTG, or Chrome WebUSB), permanent flash modification is unnecessary for almost everyone.
- **What `pilot-ap/` actually writes:** For experienced users who explicitly accept permanent flash risk so SD-card modules autoload at cold boot, [`pilot-ap/`](pilot-ap/README.md) provides an offline builder (derived from [Himpq/Pilot](https://github.com/Himpq/Pilot) and [UzLung1435/Pilot-a7c2](https://github.com/UzLung1435/Pilot-a7c2)) for a **one-time, boot-critical AP-only NAND write** to `nflasha15:/lib/appFw.so` (`DT_INIT` trampoline), `/usr/lib/pilot.so`, and `/dev/nflasha5` (WBI2 header backup/zeroing). It performs **`0` CP NAND writes** (`cpapp-b.bin` / `nflasha8` is strictly excluded; CP modes remain volatile RAM via DMM/Wake-Heal), rejects foreign-model `.so` files before `dlopen()`, and reverts both AP and CP cleanly on next boot if you pull the SD card or create `/pilot/disable`.
- **Concrete Boot-Critical Risk:** Unlike the default 0-NAND workflow, interrupting an AP NAND flash (power loss, bad cable, or corrupted image) can prevent USB Service Mode from starting — requiring a **hardware USB-C / UART debrick board** or Sony service recovery.
- **Exact Verified Rollback Steps:** Always generate and verify packages offline first (`python3 -B pilot-ap/tools/build_ap_package.py --appfw <official_2.01_appFw.so>`), archive your backed-up stock `appFw.so` and `/dev/nflasha5` WBI2 header (`pilot_wbi_hdr.bak`), and verify rollback backup integrity offline with **`python3 -B pilot-ap/tools/verify_rollback_backup.py`** before touching hardware. See [`pilot-ap/README.md`](pilot-ap/README.md).

### 5. How do I contribute modules, fixes, or bug reports?
1. **Fork & Branch:** Fork `ira-koze/project-a7cii`, create a focused branch, and open a Pull Request against protected `main` (`@ira-koze` CODEOWNER review required; direct pushes are blocked).
2. **Run Local CI Gates Before Opening a PR:**
   - `python3 -B docs/site/verify_site.py` (HTML5, WCAG AA Dark+Light, JS syntax, 0-CDN, 0-leak)
   - `python3 -B tools/audit_all_collisions.py` (0 cave/row/live-leaf overlaps, Section 1B PIC check across all 57 `expected_pb_*.h` headers)
   - `python3 -B apps/studio_hub/test_studio_hub.py`, `python3 -B tools/tests/test_webusb_loader.py` (+ `apps/desktop` & `apps/bridge` suites)
   - All `42` strict `-O2 -Wall -Wextra -Werror` C host/QEMU unit test suites matching `.github/workflows/ci-verify.yml`.
3. **Mandatory Clean-Room Rules:** **`0` proprietary Sony binaries/keys/`.so`/`.bin`/`.exe`/`.pyc`**, **`0` NAND/NVRAM writes** in the default suite, **`0` paid Sony commercial upgrade bypasses**, and **`0` personal paths or camera serials**. See [`CONTRIBUTING.md`](CONTRIBUTING.md).
4. **Submitting Bug Reports:** Drop your logs into Studio Hub's **Doctor** tab and attach the automatically redacted, **zero-PII Forensics Doctor bundle** to your GitHub Issue.

---

## Honest Silicon & Hardware Limits

We document negative findings with the same rigor as working features (see [`docs/HONEST_NO_GOS_AND_LIMITS.md`](docs/HONEST_NO_GOS_AND_LIMITS.md) and [`docs/WAVE23_SILICON_ENVELOPE.md`](docs/WAVE23_SILICON_ENVELOPE.md)):

| Boundary | Category | Honest Technical Reason |
| --- | --- | --- |
| **No 8K Video** | Sensor Geometry | `IMX710` active width is `7,008` horizontal photosites (`< 7,680` required for 8K). |
| **No Full-Height 16:9 5.8K @ 50p** | IMX710 Readout Ceiling | Reading `3,240+156 = 3,396` active+overhead rows takes `23.031 ms > 20.0 ms` in 12-bit (and exceeds the `12.41 Gbps` SLVS-EC link in 11-bit). **Shipped silicon-legal solution (`--lab-58k-50p`):** **`5760×2400` 12-bit unbinned PAL 50p** (`T_ro = 18.942 ms < 20.0 ms`, `0E/0W` Oracle) + **Full-Frame 3.5K oversampled 1080p 50/59.94p** ([`WAVE35_58K_50P_AND_35K_HD_SILICON.md`](docs/WAVE35_58K_50P_AND_35K_HD_SILICON.md)). |
| **No Stock Atomos/Ninja 16-Bit External HDMI RAW** | Upstream Pipeline Wall | AP `CAMERA_SCN_EXTERNAL_RAW_RECORD.so` is stubbed and Atomos/Video Assist reject non-Sony VSIFs. **Shipped alternatives:** In-camera 14-bit **CinemaDNG 1.4 sequences** (`raw_stack_c2_v1` + `cinema_dng_packager.py`), **Opt-In Continuous 24p Internal Bayer RAW Video** (`--lab-raw-video` `.MLV` → CinemaDNG 1.4), plus stock Clean 10-bit 4:2:2 HDMI + TC + REC ([`WAVE34_CONTINUOUS_RAW_VIDEO_SILICON_RESEARCH.md`](docs/WAVE34_CONTINUOUS_RAW_VIDEO_SILICON_RESEARCH.md)). |
| **No Paid Sony Commercial Upgrades** | Ethical Policy | Paid upgrade keys (Custom Grid Lines, DCI 4K 24.00p, paid 4K 120p, C2PA Authenticity, Volume Photography, MPEG HD) are strictly excluded everywhere. |
| **Bluetooth HFP Earbud Mic (Overturned via Approach B Lab)** | Conditional Silicon Bring-Up | Stock `bsa_server` stubs `BTM_CreateSco` (`mov w0,#3`), **but** Wave 36 proved non-PIE `bsa_server` compiles live H4 `0x03` SCO RX/TX, GKI Pool 6, `0x0428`/`0x043D`, and `BSA_Ag*` HFP 1.6 WBS ([`WAVE36_BT_OWN_HFP_ESCO_RESEARCH.md`](docs/WAVE36_BT_OWN_HFP_ESCO_RESEARCH.md)). `--bt-earbud-mic` hooks `bsa_server` cleanly in RAM (verify `BCM4339` `0xFC1C` HCI SCO routing via Row 1 zero-patch Probe first); `--bt-mic` (SPP Android) and `--bt-a2dp` (headphones) remain available in parallel. |
| **`1080p 3:2` @ `119.88p` NTSC (`3×3` Full Height NO-ROI)** | Silicon Floor *(Overturned via V-ROI)* | Full-height `3×3` NO-ROI floors at `117.4 fps`; overturned cleanly via native `3×3` V-ROI Dual-Geometry (`--lab-og1080-120p`: **`95.54%`-FF NTSC** / **`100.00%`-FF PAL** at `0%` overclock). |
| **No Full X11 / XFCE Desktop on CXD90057** | Linux 4.9 Display Wall | Unlike Hasselblad X2D II (DJI Eagle 2 Android Linux + 1 TB NVMe), Ver. `2.01` runs `Linux 4.9.337-scel+ aarch64` with **zero `/dev/fb*` and zero DRM/KMS/Wayland userspace** (proprietary `grm_ma.ko` compositor). Full XFCE is impractical/not recommended; a bounded 0-NAND static ARM64 runner via `tmpfs` + `SCHED_IDLE` is feasible with guardrails ([`WAVE38_AF_SILICON_AND_ECOSYSTEM_RD.md`](docs/WAVE38_AF_SILICON_AND_ECOSYSTEM_RD.md)). |
| **Chassis & Physical Hardware Ceilings** | Physical Hardware | `120 Hz` EVF panel, `1/8000 s` e-shutter ceiling, no full mechanical front curtain, no internal cooling fan *(front + rear LEDs repurposed as Dual REC Tally; 48 °C Thermal Shield protects unlimited-duration takes; V-ROI S&Q reaches `239.76p`/`200p` at `0%` overclock)*. |

---

## Platform Support & Companion Caveats

| Platform / App | Direct USB-C? | Honest Notes & Caveats |
| --- | :---: | --- |
| **Desktop — Cinema Lab Studio Hub `v38.0` (`apps/studio_hub/`)** | **Yes** *(Best Experience)* | Windows 10/11, macOS 12+ (`macos-15` arm64), Linux. Zero pip UI dependencies; standalone binaries on [GitHub Releases](https://github.com/ira-koze/project-a7cii/releases/latest) with **1-Click `BODYDATA.DAT` Visual Setup** (`361` pins), **Waves 35–38 Frontier Toggles** (`--melanin-lab`, `--af-pro`, `--arcade-optin`), **Clean `Photos/`/`Videos/` Organizer**, **12-Preset SOOC Recipe Studio**, **4 s Auto-Restore Watch**, and **60 fps Browser Director's Monitor**. Windows requires a one-time Zadig `libusb` driver binding for Sony Service Mode (`054C:0336`). |
| **Zero-Install WebUSB Browser Loader (`tools/webusb_loader/`)** | **Yes** *(Chrome / Edge / Android OTG)* | Standalone offline HTML/JS loader (`connect-src 'none'`, WebCrypto SHA-256 refusal gate, built-in Dry-Run Self-Test). Requires secure context (`https://` or `http://127.0.0.1`) and Chrome/Edge WebUSB. |
| **Desktop — Classic GUI Loader (`apps/desktop/`)** | **Yes** | Lightweight `tkinter` alternative sharing full `v38.0` module/flag parity. |
| **Android USB-C OTG Loader (`apps/android/`)** | **Yes** *(Unrooted)* | Native Kotlin + Jetpack Compose (`Android 8+`). Requires user-built local `.so` payloads copied to phone storage (clean-room policy). |
| **Android BT Wireless Mic (`apps/android-bt-mic/`)** | Wireless (BT SPP) | Pairs with opt-in camera-side `--bt-mic`; offline audio pipeline verified, live RFCOMM bring-up on physical bodies ongoing. |
| **Local Wi-Fi Bridge & Mobile Remote (`apps/bridge/`)** | **Yes** *(Host / `$15` Pi Zero 2 W)* | Localhost-default HTTP+SSE bridge (opt-in `--lan` + 256-bit Bearer token), mobile Wi-Fi Director's Remote, and Headless USB Auto-Restore Watch for pocket battery-swap reloads. |
| **iOS / iPadOS Companion (`apps/ios-companion/`)** | **No** *(Via Wi-Fi Bridge or `--wifi-gallery`)* | Honest Apple caveat: iOS sandboxing blocks arbitrary USB Mass Storage SCSI Service Mode commands (`iPadOS USBDriverKit` requires paid MFi/entitlements). Connects cleanly over Wi-Fi to `apps/bridge/` (laptop or Pi Zero 2 W), or directly to the camera's Wave 36 `--wifi-gallery` browser UI on port `:8088`. |

See [`apps/README.md`](apps/README.md) and [`docs/CROSS_PLATFORM_APPS.md`](docs/CROSS_PLATFORM_APPS.md) for the complete companion guide.

---

## Fresh-Clone CLI Build & Quick-Start (Power Users)

Prefer the command line over Studio Hub's 1-Click Setup? Build all `361` local clean-room modules once offline from Sony's official Ver. `2.01` `BODYDATA.DAT` ([`docs/SETUP.md`](docs/SETUP.md)):

```bash
# 1. Clone the repository
git clone https://github.com/ira-koze/project-a7cii.git && cd project-a7cii

# 2. Unpack official Ver. 2.01 BODYDATA.DAT & compile all 361 local helpers offline
python3 -B tools/setup_workspace.py --bodydata /path/to/BODYDATA.DAT

# 3. Launch Cinema Lab Studio Hub v38.0
python3 -B apps/studio_hub/launcher.py
```

Or load directly in **one USB-C session** (cold-boot in **STILLS** mode, `USB Connection Mode = Mass Storage`; run `--selftest` offline first):

```powershell
# Windows PowerShell (v38.0 — 361 SHA-256 pinned modules, 0 NAND writes)
$env:PYTHONDONTWRITEBYTECODE='1'
python -B tools\apply_a7cii_suite.py --mode multi --lab-ff60p-2f --strict-pins --selftest   # Offline check (0 USB)
python -B tools\apply_a7cii_suite.py --mode multi --lab-ff60p-2f --go                       # Flagship NTSC + Wake-Heal + Proxy Auto-Gate
python -B tools\apply_a7cii_suite.py --mode multi --pal --go                                # Flagship PAL 25p/50p + PAL Wake-Heal

# Waves 35-38 AP Frontier Pack (78 steps, 1 combined USB session, 0 CP risk):
python -B tools\apply_a7cii_suite.py --mode multi --bt-a2dp --bt-earbud-mic --field-triggers --vintage-lens --wifi-gallery --apple-live-photo --face-af-burst --melanin-lab --af-pro --arcade-optin --go

# Isolated Lab Silicon Video Modes (test one mode at a time):
python -B tools\apply_a7cii_suite.py --mode menus-only --pal --lab-58k-50p --go             # Wave 35: 5760x2400 12-bit PAL 50p + FF 3.5K HD
python -B tools\apply_a7cii_suite.py --mode menus-only --lab-raw-video --go                 # Wave 34: Opt-In 24p Internal RAW Video (.MLV)
python -B tools\apply_a7cii_suite.py --mode multi --lab-ff60p-2f --force-english --go       # Flagship + JP/KR/CN 1-Click Force-English
python -B tools\apply_a7cii_suite.py --mode multi --lab-ff60p-2f --putback --go             # Safe reverse RAM put-back (L38->L6, 0 NAND)
python -B tools\apply_a7cii_suite.py --telemetry all --go                                   # Read-only status check (0 RAM writes)
```

```bash
# macOS / Linux (identical flags — plus standalone utilities & WebUSB server)
python3 -B tools/apply_a7cii_suite.py --mode multi --lab-ff60p-2f --selftest
python3 -B tools/apply_a7cii_suite.py --mode multi --lab-ff60p-2f --go
python3 -B -m http.server 8000 --bind 127.0.0.1 --directory tools/webusb_loader
python3 -B tools/clean_media_organizer.py --source /Volumes/SDCARD --dest ~/Pictures/a7CII_Clean --dry-run
python3 -B tools/sooc_recipe_studio.py list
python3 -B tools/af_bench/af_eval_harness.py --suite default
python3 -B tools/mlv_to_cinemadng.py --help
```

<details>
<summary><strong>All CLI Opt-In &amp; Opt-Out Flags (Power-User Reference)</strong></summary>

- **Opt-In Flags:** `--melanin-lab` (Wave 38 Real-Tone Melanin Cinema Lab: `MST 1–10` False Color + 4 spectral `33³` Melanin MLUTs + Sheen/Shadow Spot Meter), `--af-pro` (Wave 38 AF Pro & Melanin-Safe Face-AE Tuning + Dual-Read Lock Telemetry), `--bt-a2dp` (Wave 35 Wireless Bluetooth A2DP Headphone Monitoring), `--lab-58k-50p` (Wave 35 `5760×2400` 12-Bit Unbinned PAL 50p & Full-Frame 3.5K Oversampled 1080p 50/59.94p), `--bt-earbud-mic` (Wave 36 Direct AirPods/WF-1000XM5 BT Earbuds Wireless Mic via Approach B `bsa_server` H4/eSCO hook -> `BTAB`), `--field-triggers` (Wave 36 Trap/Motion/Lightning/Audio Clap Triggers), `--vintage-lens` (Wave 36 Vintage Manual Lens Sharpness Bar & 8-Slot Auto-IBIS Bank), `--wifi-gallery` (Wave 36 PIN-Gated 5 GHz On-Camera Wi-Fi Browser Gallery & Volatile `.cube` Uploader), `--apple-live-photo` (Wave 37 Full-Frame Apple Live Photo `DCIM/100LIVE_`), `--face-af-burst` (Wave 37 Face-Only Video AF Hold & Smart Burst Buffer Throttle), `--lab-raw-video` (Wave 34 Continuous 24p Internal Bayer RAW Video `.MLV` → CinemaDNG 1.4), `--arcade-optin` (Wave 38 Authentic 1993 DOOM E1M1 Full-Screen Camera Arcade), `--lab-sq240p` (True `239.76p` 10× NTSC / `200p` 8× PAL V-ROI S&Q + Lab Wake-Heal), `--lab-6k30p-scope` (6K `5760×2400` 12-Bit 2.40:1 @ `29.97p`), `--lab-allfps` (Unified All-FPS 3:2 Open Gate `24/30/60/120p`), `--lab-ff60p-2f` (Gate 2G v2 FF 4K 50p/60p), `--force-english` / `--unlock-lang` (JP/KR/CN All-34 Language Unlock, mutually exclusive), `--imola-master` (Imola2 Cinema Mastering), `--bt-mic` (Camera-Side BT Classic SPP Android Wireless Mic), `--unfilter-lens` (Opt-In 3rd-Party Lens & 12-Bit Burst Lab), `--lab-og1080-120p` (`95.54%`-FF NTSC / `100%`-FF PAL 1080p 3:2 @ 120p/100p), `--lab-og30p-4k`, `--lab-scope30p-12b`, `--lab-og1080-hfr`, `--pal --lab-gate3-pal50`, `--lab-scope120p`, `--af-spot` (pair with `--no-wake-heal`), `--pro-bitrate` (`4k`/`menus-only`), `--hevc30`, `--hevc25`, `--si-hevc`.
- **Opt-Out Flags (Default-ON Modular Toggles):** `--no-wake-heal`, `--no-proxy-autogate`, `--no-swipe-clean-ui`, `--no-hw-ctrl`, `--no-shutter-sound`, `--no-vertical-ntsc`, `--no-ddx`, `--no-auto-recog`, `--no-focus-hold`, `--no-ultra-hdr`, `--no-ibis-assist`, `--no-menu-icons`, `--no-pro-audio`, `--no-cinema-vitals`, `--no-cine-fiz`, `--no-session-snap`, `--no-ghost-overlay`, `--no-raw-stack`, `--no-motion-lab`, `--no-film-fx-live`, `--no-cinema-textures`, `--no-astro-macro`, `--no-digital-slate`, `--no-lcd-cal`, `--no-sd-unlock`, `--no-precap-timeshift`, `--no-evf-debounce`, `--no-pixel-shift`, `--no-frame-guides`, `--no-film-recipes`, `--no-mlut-ram`, `--no-focus-rack`, `--no-cinema-lab`, `--no-dsq`, `--no-focusmap-og`, `--no-markers-og`, `--no-film-rolls`, `--no-xpan`, `--no-stills-fx`, `--no-shutter`, `--no-fx3`, `--no-big6`, `--no-cineei`, `--no-main-ctrl`, `--no-sleepers`, `--no-battery`, `--no-big6-pro`, `--no-cinema-pro`, `--no-frontier`, `--no-scopes`, `--no-play2560`, `--no-play57proxy`, `--no-play-cinema`.

</details>

---

<details>
<summary><strong>Wave-by-Wave Engineering History (Waves 1 → 38.0 + Wave 39+ Preview) &amp; Repository Map</strong></summary>

- **Wave 38 (`v38.0`, `361` SHA-256 pins, `59` tracked capabilities — `22` Proven on Real Silicon, `27` Verified on Firmware/QEMU, `10` Lab/R&D, `42` GCC `-Werror` C test suites):** Shipped **Real-Tone Melanin Cinema Lab (`--melanin-lab`)** (`melanin_tone_c2_v1`: world-first in-camera `MST 1–10` False Color at 0 ms HW IPSX with Embed-LUT guard, 4 integer spectral `33³` Melanin MLUTs + 4 matching SOOC Recipes bringing total presets to 12, and live Sheen + Shadow Spot Meter); upgraded `xpan_stills_c2_v1` with **Leica M11 Automatic Upright XMP** (live Ver. `2.01` IMU pitch/roll/35mm-eq focal length → Lightroom `crs:PerspectiveVertical` / `crs:PerspectiveRotate` / `crs:UprightVersion`); shipped **AF Pro & Melanin-Safe Face-AE Tuning (`--af-pro`)** (`af_pro_tune_c2_v1` decoupling `PID 0x40E9` Face-AE from Eye-AF + `frame_info_holder` dual-read lock telemetry + 180° overhead gate) paired with the 5-scenario **Quantitative AF Evaluation Harness** (`tools/af_bench/af_eval_harness.py`) and honest cross-camera R&D; eliminated **Pixel Shift** semi-crashes (`CaptureManager.cpp:2082`) via a fail-closed 5-prerequisite guard; upgraded **Live Film FX** to primary 60 fps `LC PRC` (`0x0169d840`) + `20 → 0` `udiv/sdiv` elimination (`872` NEON ops, up to `2.64×` faster blits); and upgraded **Camera Arcade (`--arcade-optin`)** with an authentic 1993 **DOOM E1M1** engine.
- **Wave 37 (`v37.0`, `355` SHA-256 pins, `57` tracked capabilities — `22` Proven on Real Silicon, `25` Verified on Firmware/QEMU, `10` Lab/R&D, `40` GCC `-Werror` C test suites):** Shipped **Full-Frame Apple Live Photo (`--apple-live-photo`)** (`apple_live_photo_c2_v1`: `DCIM/100LIVE_` paired 33 MP JPEG with lossless Sony `APP1 Exif` + Apple Content Identifier UUID XMP + 15 fps QuickTime `.MOV` over RO `/dev/mem` DMA & strict 0-NAND `libInfraFsys.so`) and **Face-Only Video AF Hold & Smart Burst Buffer Throttle (`--face-af-burst`)** (`face_af_burst_c2_v1`: volatile `PID 0x406F` face-exit AF hold + `PRM 0x225` live burst gauge & `PID 0x4008` soft cadence throttle); unified Waves 34–37 across all companion apps, CI (`40` C suites + WebUSB), GitHub Pages, and the 4-Session Real-Silicon Proof Playbook; and published the **Wave 38+ R&D Scouting Report** documenting 4 dormant Ver. `2.01` silicon stacks (`libsrt`/`RTMP`/`WebRTC`, USB-C Host `snd-usb-audio.ko`/`ipheth.ko`/`libcurl`/`libqrencode.so`, 2-axis `GyroPIDOUT_Gain_0/1` Anamorphic IBIS, `BTA_GATTC*` + unsigned `default.nab`).
- **Wave 36:** Shipped **Direct AirPods / WF-1000XM5 BT Earbuds Wireless Mic (`--bt-earbud-mic`, Approach B `bsa_server` H4/eSCO cave + pure-integer 16 kHz mSBC / 8 kHz CVSD -> `BTAB`, zero custom kernel, `3,714` Host+QEMU+Cave-Exec tests)**, **Field Auto-Triggers (`--field-triggers`: Trap/Motion/Lightning/Audio Clap)**, **Vintage Manual Lens Bank & Sharpness Bar (`--vintage-lens`: 8 slots + SD `LENSES.CFG` + 47-step volatile IBIS)**, **PIN-Gated 5 GHz On-Camera Wi-Fi Browser Gallery & Volatile `.cube` Uploader (`--wifi-gallery`, `:8088`, `153` live QEMU loopback TCP/HTTP security tests)**, and the **Zero-Install WebUSB Browser RAM Loader (`tools/webusb_loader/`)**.
- **Wave 35:** Fixed all 6 field-reported real-silicon bugs (`film_fx_live` zero-lag 60 fps NEON halation, `swipe_clean_ui` true 2-stage Clean Swipe hiding Histogram + Top/Bottom bars + CP widgets, un-greyed `evf_auto_debounce` & `pixel_shift`, Movie-only `og_menu`, and audible live E-Shutter `S2` sounds in `shutter_sound`); upgraded `xpan_stills` with 9-Ratio Custom Crop + Adobe `crs:` RAW XMP and `raw_stack` with strict 0-NAND `libInfraFsys.so` + 3-Shot RAW HDR Merge & 4-Shot Pixel Shift Merge; shipped opt-in **Wireless BT `A2DP` Headphone Monitoring (`--bt-a2dp`)** and exact IMX710 **`5760×2400` 12-bit unbinned PAL 50p (`T_ro = 18.942 ms < 20.0 ms`, `0E/0W` Oracle) + Full-Frame 3.5K oversampled 1080p 50/59.94p (`--lab-58k-50p`)**.
- **Wave 34:** Shipped opt-in **Continuous 24p Internal Bayer RAW Video** (`--lab-raw-video`: `raw_video_cp_c2_v1` + `raw_video_c2_v1` + `tools/mlv_to_cinemadng.py`: `CAM0 L0 AIF_RawOut` + `/dev/pcidma` ring + ARM64 NEON lossless LJ92 `.MLV` v2.0 + strict 0-NAND `libInfraFsys.so` + safe 1-frame Silicon Probe); landed real-silicon fixes across Camera Arcade, Main1/Big6 battery corner spacing, default-ON 43-icon Menu UX, and Pre-Capture buffering cues; wired Clean Media Organizer & 8-Preset SOOC Recipe Studio into Studio Hub.
- **Wave 33.0–33.2:** 3-Group 42-tool Cinema Lab (`G01=16 / G02=18 / G03=8`), 12 Round 3B hardened modules (strict 0-NAND `libInfraFsys.so`, Default-ON HUD, OG-flush Ghost & Spot IRE, real `upm.ko` Vitals, Arcade `onKeyEvent` key-swallow guard, Auto Subject AI, Ultra HDR, Beat-Fuji Mist/Color Chrome, Clean `Photos/`/`Videos/` Organizer, optional AP-only `pilot-ap/` tier).
- **Waves 24–32.2:** Smart Proxy Auto-Gate + Dual `ExcMgr` Wake-Resume Guard, Hardware Cinema Control (Dual REC Tally LEDs, Hybrid Shutter, Stealth Dim, 120 Hz EVF), 0-NVRAM Vertical Display + NTSC/PAL Skip, True `239.76p`/`200p` V-ROI S&Q, Dual-Geometry `95.54%`-FF 120p OG v2, 6K 30p 12-Bit CinemaScope, Pro Audio + LTC, Cinema Vitals + 48 °C Thermal Shield, 4-Point Cine FIZ, SD Session Snapshot, All-34 Language Unlock, Unified All-FPS OG + Universal Lab Wake-Heal, Continuity Ghost & Spot IRE, Zero-Leak Stock Menus + 14-Bit CinemaDNG 1.4, 14-Bit RAW NR, Imola2 Mastering, 11-Stock Spectral MLUT v4, Live NEON Film FX, ARRI-Style Textures, Astro/Macro & Motion Labs, silicon-proven `911 ms` Wake-Heal, Pre-Capture, EVF Debounce, Spot XS/XL AF, Forensics Doctor & `setup_workspace.py`.
- **Waves 1–23:** Ver. `2.01` `PRODUCT_MODEL_PP` mapping, auto-safe 3-CPU 6-Mode Open Gate & universal playback, silicon-proven Gate 2G FF 4K 60p (`C4208.MP4`), Shutter Angle v22, True Cine EI v4, 60 fps Scopes v4, Cinema Lab Hub, 23-Grid Atlas, Focus Rack, Photo==Movie Film Rolls, XPAN, Direct-DCT Stills FX, Zero-NVRAM Pixel Shift & WSL2 QEMU UI CI.

See [`ROADMAP.md`](ROADMAP.md) (including the **Wave 39+ Dormant Silicon & Top-10 R&D Roadmap**) and [`docs/roadmap.html`](docs/roadmap.html) for the complete engineering ledger.

```text
.github/workflows/   # ci-verify.yml (42 C suites/Python/WebUSB/Site/0-leak CI), pages.yml, release-studio-hub.yml
apps/                # studio_hub (v38.0 flagship), desktop, android, android-bt-mic, bridge, ios-companion
docs/                # site/ (GitHub Pages), SETUP.md, TROUBLESHOOTING_AND_PERSISTENCE.md, FEATURE_TEST_PIPELINE.md, WAVE10..38 monographs
luts/                # Colorimetric 33^3 .cube film print stocks, CSTs, Wratten B&W / Zone I-X & zero-patch False Color LUTs
tools/               # setup_workspace.py, apply_a7cii_suite.py, mlv_to_cinemadng.py, cinema_dng_packager.py, forensics_analyzer.py,
                     # lut_lab_generator.py, cinema_post_bridge.py, sd_profile_sync.py, push_mlut_cube.py,
                     # sooc_recipe_studio.py, clean_media_organizer.py, af_bench/, webusb_loader/, builders/, src/, tests/, qemu_smoke/
pilot-ap/            # Optional Advanced Tier: strictly AP-only Pilot SD bootstrap + bridge (0 CP NAND flash, offline builder & rollback verifier)
scripts/ & evidence/ # Read-only BKID/feature-manager analysis scripts & sanitized Ver. 2.01 metadata JSONs
```

</details>

---

## Credits & Acknowledgments

Project a7C II stands on the shoulders of the open-source Sony camera reverse-engineering community. Sincere thanks to every researcher and project whose work made this possible:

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

---

<sub>Project a7C II is free and open-source (`GPL-3.0`) forever — no paywalls, no paid tiers. Optional tip jar for hardware testing: [Ko-fi](https://ko-fi.com/hrntirakoze).</sub>
