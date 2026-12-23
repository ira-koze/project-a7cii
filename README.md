# Project a7C II — Open-Source Cinema Lab & Research Suite (`ILCE-7CM2`, Ver. `2.01`)

> **Live Research Monograph & Interactive Architecture Site:** [**`https://ira-koze.github.io/project-a7cii/`**](https://ira-koze.github.io/project-a7cii/) *(source in [`docs/site/`](docs/site/), auto-deployed via GitHub Actions Pages)*
>
> **Flagship Desktop App — Cinema Lab Studio Hub (`v27.0`):** Download the one-click standalone executable from [GitHub Releases](https://github.com/ira-koze/project-a7cii/releases/latest) or launch [`apps/studio_hub/launcher.py`](apps/studio_hub/) (zero external Python dependencies) for live USB camera status (`054C:0E8A` / `054C:0336`), modular Wave 1–27 feature toggles (`35` modules + opt-in `--imola-master`, `--bt-mic`, `--lab-og30p-4k`, `--lab-scope30p-12b`, `--af-spot`), **Forensics Doctor**, **Spectral LUT Lab**, **First-Run Workspace Setup Card**, **Silicon-Proven No-Battery-Pull Suspend-to-RAM CP Wake-Heal (`911 ms`, `0` NAND)**, live SSE terminal logs, 640×480 screen capture, and drag-and-drop `.cube` 3D MLUT pushing!
>
> **1-Command Fresh-Clone Build:** Read [`docs/SETUP.md`](docs/SETUP.md) or run `python3 -B tools/setup_workspace.py --bodydata /path/to/BODYDATA.DAT` to reproduce all **243/243** verified `v27.0` module pins locally from official Ver. `2.01` firmware.
>
> **Full Waves 1 → 27 Roadmap:** Read [`ROADMAP.md`](ROADMAP.md) or open the offline interactive hub [`docs/roadmap.html`](docs/roadmap.html).

> [!WARNING]
> **Disclaimer — Use At Your Own Risk (Your Choice, Your Risk)**
>
> **Project a7C II** (`ira-koze/project-a7cii`) is an independent, unofficial open-source research project and is **not affiliated with, endorsed by, or supported by Sony Corporation**.
> **Using any tool, script, app, or runtime modification in this repository is entirely your own choice and strictly at your own risk.**
> **The author and contributors are NOT responsible or liable for anything that happens to your camera, lens, SD card, footage, accessories, data, or warranty** — including freezes, crashes, corrupted recordings, overheating, unexpected behavior, or hardware damage. All software and documentation are provided **"AS IS"** without warranty of any kind under the [MIT License](LICENSE).

> **Clean-Room Policy & Architectural Safety Boundaries**
>
> **Project a7C II** is **100% educational, reproducible open-source research and original tooling** for the Sony **ILCE-7CM2 (a7C II)** running official firmware **Ver. 2.01**.
>
> - **Zero proprietary Sony assets:** This repository intentionally contains **no** Sony firmware (`BODYDATA.DAT`), decrypted binaries, decryption keys, compiled `.so`/`.exe`/`.o` blobs, firmware-derived headers, camera backups, or serial numbers. Obtain Sony's official Ver. `2.01` update file yourself and generate all local runtime artifacts offline.
> - **100% volatile RAM-only (`0` NAND flash writes, `0` NVRAM mod writes):** Every runtime module runs strictly in volatile camera LPDDR4 RAM via USB Service Mode — **zero NAND writes, zero `/usr/data` writes, zero mod NVRAM writes** (including fail-closed Zero-NVRAM Pixel Shift). Pulling the NP-FZ100 battery for 10–15 seconds returns executable camera memory to 100% stock.
> - **Strict zero paid Sony commercial license exclusion (`0` `LICENSE_TYPE_*` bypasses):** All Sony commercial paid upgrade licenses (Custom Grid Line `LICENSE_TYPE_GRIDLINE`, DCI 4K 24.00p, paid 4K 120p `LICENSE_TYPE_4K120P`, Authenticity/C2PA `LICENSE_TYPE_AUTHENTICITY`, Volume Photography B2B/B2C, MPEG HD) are **strictly excluded** from research, documentation, and tooling.
> - **Repository Governance & Security:** See [`SECURITY.md`](SECURITY.md) and [`CONTRIBUTING.md`](CONTRIBUTING.md). The `main` branch is protected against unauthorized pushes, merges, force-pushes, and deletions (`CODEOWNERS` review by `@ira-koze` required).

---

## Target Hardware & Firmware

| Parameter | Verified Value |
| --- | --- |
| **Model** | Sony ILCE-7CM2 (a7C II) |
| **Firmware** | Ver. `2.01` (`BODYDATA.DAT`, `1,139,929,560` bytes) |
| **Official Update SHA-256** | `eb4943e6099754d64deaef5047942e9bfe258f232d0b7bc39fa23b3cd10e1e31` |
| **SoC / Sensor** | `CXD90057` (BIONZ XR: AP Cortex-A53 + CP Cortex-R5 + Imola2 Codec DSP) / `IMX710` 33 MP Full-Frame (`7008×4672`) |
| **FDAT Model ID / Crypter** | `0x20030014` / `CXD90057_k8` |
| **Product Class** | `PRODUCT_MODEL_PP` (menu visibility column `9`; see [`docs/PRODUCT_CLASS.md`](docs/PRODUCT_CLASS.md)) |

---

## Fresh-Clone Setup (3 Honest Steps — Zero Binaries in Git)

This repository intentionally stores **zero** compiled Sony binaries, keys, or `.so` blobs. To build all **243/243** verified `v27.0` runtime modules locally from Sony's official Ver. `2.01` `BODYDATA.DAT` (SHA-256 `eb4943e6…e1e31`) — see [`docs/SETUP.md`](docs/SETUP.md) for full details:

```bash
# 1. Clone the repository
git clone https://github.com/ira-koze/project-a7cii.git && cd project-a7cii

# 2. Unpack your official Ver. 2.01 BODYDATA.DAT & compile all local helpers (243/243 pins)
python3 -B tools/setup_workspace.py --bodydata /path/to/BODYDATA.DAT

# 3. Launch Cinema Lab Studio Hub v27.0
python3 -B apps/studio_hub/launcher.py
```

## Cinema Lab Studio Hub — Modular Desktop Installer (`apps/studio_hub/`)

The fastest way to configure, verify, diagnose, and run Project a7C II is [**Cinema Lab Studio Hub v27.0**](apps/studio_hub/README.md) — a dark-cinema, loopback-only (`127.0.0.1`), zero-external-dependency local web/native desktop manager built purely on Python 3.10+ standard library:

```bash
python3 -B apps/studio_hub/launcher.py
```

```powershell
python -B apps\studio_hub\launcher.py
```

- **Modular Unlocks & Presets:** Choose **Cinema Flagship**, **Proven Baseline**, **Menus & Tools Only**, or **Custom Build** with categorized toggles across *Sensor & Video*, *Cinema Ergonomics*, *Monitoring & Optics*, and *Color & Stills* (`35` default-ON modules + opt-in `--imola-master`, `--bt-mic`, `--lab-og30p-4k`, `--lab-scope30p-12b`, `--af-spot`) + automatic conflict guards.
- **Wave 27 Built-In Tools:** **Forensics Doctor** (drop camera logs or analyze the active job for 12 fault signatures + guaranteed zero-PII GitHub issue bundle export), **Spectral LUT Lab** (parametric generator for Kodak 2383 D65/D55, Fuji 3513DI, ARRI Reveal 709, CineStill 800T, Tri-X 400 & Mono Clip Check), and **First-Run Workspace Setup Card**.
- **Proven "No-Battery-Pull" CP Wake-Heal (default ON on Flagship NTSC/PAL; `--no-wake-heal` opt-out):** **Proven on real ILCE-7CM2 silicon** (`CT6_20261222T150639Z`: `911 ms`, `92/92` CP spans, `dmm_success=1`, `0` errors) — keeps Open Gate, FF 4K 60p, De-Squeeze, Cine EI, and XPAN alive across Power OFF→ON and Auto-Sleep without writing to NAND, or pass `--no-wake-heal` (toggle OFF) for classic cold-boot reset behavior.
- **One-Click Actions + Synced CLI:** Offline Selftest (`0 USB`), 1-Session USB Apply, Read-Only L36 Telemetry Check (`22` menus), Safe Put-Back, Live `640×480` Camera Screen Grabber, and drag-and-drop `17³`/`33³` `.cube` 3D MLUT USB Pusher (`0` flash writes).
- **Additional Platforms:** Also includes an unrooted **Android USB-C OTG** Kotlin loader (`apps/android/`), an **Android Bluetooth Wireless Mic Companion** (`apps/android-bt-mic/`), a lightweight **Desktop GUI** (`apps/desktop/`), a **Local Wi-Fi USB Bridge** (incl. \$15 Pi Zero 2 W, `apps/bridge/`), and a **SwiftUI iOS/iPadOS** companion (`apps/ios-companion/`) — all synced to `v27.0` parity; see [`apps/README.md`](apps/README.md).

---

## Master Feature Matrix (Waves 1–27)

### Working, Hardware-Proven & Software-Verified Capabilities

| Feature | Status | Modules (`cpapp` / `av-cam` / `libmpr` / `appFw`) | Camera Navigation / Technical Summary |
| --- | --- | --- | --- |
| **Wave 27 Imola2 Cinema Mastering (`--imola-master`), 11-Stock Spectral 3D-MLUT v4 + LUT Lab, FF 4K 3:2 & 12-Bit Scope @ `29.97p`, Motion & Time Lab (`#25`), Camera-Side BT Wireless Mic (`#24`), Forensics Doctor & 1-Command Fresh Setup (`243/243` pins)** | **Verified in Host + WSL2 QEMU AArch64 + ARMv7-R Silicon Oracle + Cold Fresh-Clone Build + Layer-1 Ver. `2.01` Firmware CI (`7/7` QEMU profiles, `1,425`-leaf menu walk, `22/22` telemetry, `0` collisions)** | `imola_cinema_master_c2_v1`, `mlut_ram_c2_v1` v4, `og30p_4k_{cp,file}_c2_v1`, `scope30p_12b_{cp,file}_c2_v1`, `motion_lab_c2_v1`, `avcam_bt_audio_c2_v1`, `bt_mic_c2_v1`, `cinema_lab[_label]_c2_v1` (26 slots), `tools/setup_workspace.py`, `tools/forensics_analyzer.py`, `tools/lut_lab_generator.py` | **26-Child Cinema Lab Hub (`51`-step Flagship, `54` with `--imola-master --bt-mic`)**: **Imola2 Cinema Mastering** (`--imola-master`: `SM_NONE` flat 16×16 + `HevcSaoMode=0` + `DbfAlpha/Beta=-6`, 0 CP touches, Wake-Heal safe); **11-Stock Spectral 3D-MLUT v4** (Q28 CIE ΔE<sub>00</sub>-verified Kodak 2383 D65/D55, Fuji 3513DI, ARRI Reveal 709, CineStill 800T, Tri-X 400 + 5 classic stocks + 7× `33³` `.cube` pack in `luts/` + Studio Hub LUT Lab); **29.97p Silicon Modes** (`--lab-og30p-4k` +20.96 ms 0 V-ROI `0E/0W` Oracle & `--lab-scope30p-12b` 12-bit +12.23 ms); **Motion & Time Lab** (`#25`: Smooth Reflection NEON stacker + Holy-Grail exposure-ramping timelapse + Focus HyperTL, `0 B` cave); **Camera-Side BT Wireless Mic** (`--bt-mic`, `#24`: BSA SPP + `av-cam` `CdLpcmPinSender` LPCM bridge, `0 B` cave, Wake-Heal safe); **Forensics Doctor** + 4 compiled QEMU renders + `.github/workflows/ci-verify.yml` + **1-Command Fresh Setup** (`243/243` pins). ([Imola2 Master](docs/WAVE27_IMOLA2_MASTERING.md) · [Color Science](docs/WAVE27_COLOR_SCIENCE.md) · [30p & Motion Lab](docs/WAVE27_SILICON_30P_AND_MOTION_LAB.md) · [BT Mic](docs/WAVE27_BT_MIC.md) · [Setup](docs/SETUP.md)) |
| **Wave 26 Live NEON Film FX (`#23`), 3-IPC Scopes v4.1 (`scope_dmm_yield`), `3.44×` Faster 61 KB Film Rolls, Full `v26.0` Companion Parity, One-Click Packaging & Android BT Wireless Mic Companion** | **Verified in Host + WSL2 QEMU AArch64 NEON + Layer-1 Ver. `2.01` Firmware CI (`163` Live FX + `830` Scopes v4.1 + `19,567` Film Rolls + `38,291` DSQ + `128` Textures + `70,649` XPAN + `176` BT Core PASS)** | `film_fx_live_c2_v1`, `scope_osd_c2_v1` v4.1, `film_rolls_c2_v1`, `dsqmenu_c2_v2`, `cinema_textures_c2_v1`, `cinema_lab[_label]_c2_v1`, `xpan_stills_c2_v1`, `tools/src/bt_mic_core.{h,c}`, `apps/android-bt-mic/` | **24-Child Cinema Lab Hub**: **Live Film FX** (`#23`, donor `0x0110/0x05ADDAD8`, `0 B` cave: real-time Cortex-A53 NEON wide-radius red-orange halation + 35mm band-pass grain preview across 7 presets, `100%` RO DMA, Porter-Duff UNDER compositing strictly beneath guides/HUD, yields to full-field scopes); **Scopes v4.1** persistent `61,440 B` DMM + Dekker `scope_dmm_yield` (`DMYL @ dp+0x17F080`, `3` CP IPCs/frame = `11.7×` reduction vs v3); **Fast Bulk Film Rolls** (`62 → 18` DMAs/switch = `3.44×` faster); **6-app `v26.0` parity** + automated Windows/macOS/Linux PyInstaller Release CI + **Android BT Wireless Mic** (`apps/android-bt-mic/` + `7,620 B` PIC `bt_mic_core.{h,c}`). ([Wave 26 Details](docs/WAVE26_LIVE_FX_SCOPES_AND_ECOSYSTEM.md) · [BT Mic Architecture](docs/WAVE26_BT_MIC_ARCHITECTURE.md)) |
| **Wave 25 ARRI-Style Optical Cinema Textures, Opt-In Imola2 `--tune-grain`, Astro & Macro Lab, Universal AF Limiter, SD Speed Bench, Shutter-Close Guard & Deep Polish (`[P2/P3/AP-UVC]`)** | **Verified in Host + WSL2 QEMU AArch64 + Layer-1 Ver. `2.01` Firmware CI (`119` Tex + `32` Grain + `201` Astro + `319` Rack + `103` Slate + `70,637` XPAN + `684` Polish PASS)** | `cinema_textures_c2_v1`, `imola_tune_grain_c2_v1`, `astro_macro_lab_c2_v1`, `focus_rack_c2_v1`, `digital_slate_c2_v1`, `cinema_lab[_label]_c2_v1`, `xpan_stills_c2_v1`, `dsqmenu_c2_v2`, `stills_fx_c2_v1`, `film_rolls_c2_v1`, `cineei_ui_c2_v4`, `big6_home_c2_v2`, `og_menu[_pal]_c2_v1` | **23-Child Cinema Lab Hub**: **Optical Cinema Textures** (`#21`, 6 decoupled YKNR/CAMNRS/LFNR/YAP curves keeping CCNR & EVF `0 B` touched, `0 B` cave); opt-in **`--tune-grain`** (`av-cam.bin` `HevcSaoMode=0`, `DbfAlpha/Beta=-6`, 100% Wake-Heal compatible); **Astro & Macro Lab** (`#22`: native `PID 0x4159` `>30s` Bulb w/ 45 °C cooling, Optical-DoF `A→B` Focus Stacker via live `PID 0x40CE` Silent E-Shutter, 650 nm pure-crimson `isqrt64` Star HFR/FWHM Meter); **Universal AF Focus Limiter A–B** (`focus_rack` Row 13 + `[AF LIM]` HUD); **Sensor Hours/Thermal/Pitch JSON + In-Camera SD Write Benchmark + 1-Tap Shutter-Close Guard** (`digital_slate` Rows 6–7); plus **6 earlier-wave polish upgrades** (Playback De-Squeeze + 3-DMA cached preflight, 250 ms burst retry & zero-leak drain, 6-slot Creative Look auto-restore, clean ISO 800 Focus Peaking, Movie/Stills-gated Big6 home clear, live `usb_streaming_mode` UVC 16:9 safe guard). ([Wave 25 Details](docs/WAVE25_TEXTURES_ASTRO_AND_POLISH.md)) |
| **Wave 24 Suspend-to-RAM CP Wake-Heal (default ON; `--no-wake-heal` opt-out)** | **PROVEN ON SILICON (`CT6_20261222T150639Z`: `911 ms`, `92/92` spans, `dmm_success=1`, `0` errors)** | `cp_wake_heal[_pal]_c2_v1` | Promoted from Beta to **Proven on Silicon**: coherent CP-side `SenSlave WR` staging (`0x36900000`) restores all 7 pooled CP modules + executes Cortex-R5 I-cache flush stub (`0x00c2ff00`) cleanly across Power OFF→ON and Auto-Sleep with `0` NAND writes (`1,924/1,924` NTSC · `1,594/1,594` PAL host tests). ([Wake-Heal Proof](docs/WAVE24_WAKE_HEAL_PROVEN.md)) |
| **Wave 24 Frontier Cinema Suite (Hyperfocal Servo Lock, Live Auto-ETTR, On-Camera Proxy-OFF Guard & Digital TC Slate)** | **Verified in Host + WSL2 QEMU AArch64 + Layer-1 Ver. `2.01` Firmware CI (`71,883` assertions, `1,425` leaves, `0` errors)** | `focus_rack_c2_v1`, `scope_osd_c2_v1`, `xpan_stills_c2_v1`, `digital_slate_c2_v1`, `cinema_lab[_label]_c2_v1` | **Hyperfocal Servo Lock** (`H=f²/(N·CoC)+f`, 1-click snap + volatile MF + Zone D3 `[HYP LOCK]` Near/Far DoF bar); **Zero-DMA Live Auto-ETTR** (`0.1 EV` clip margin + Standby-only 1-click snap); **On-Camera Proxy-OFF Warning** (`PRX!` pill + priority toast before high-FPS REC); **Digital TC Slate** (full-screen optical clapboard, live SMPTE TC, HW speaker sync beep, detached `/mnt/sd/PRIVATE/CINEMALAB/<CLIP>_SLATE.JSON` sidecar, `0 B` cave, `0` `M4ROOT` touches). ([Wave 24 Frontier & Silicon](docs/WAVE24_FRONTIER_AND_SILICON.md)) |
| **Wave 24 Tier-1 Parity Gems (Rear LCD D65 Cal, Smart V30+ SD V60/V90 Unlock, CineStill 800T 3200K, Composable Grain `0..9` + Clean Copy & 12B UVC Guard)** | **Verified in Host + WSL2 QEMU AArch64 + ARMv7-R Sim (`6,319` LCD + `67` SD + `504` Recipes + `40` UVC PASS)** | `lcd_d65_cal_c2_v1`, `sd_speed_unlock_c2_v1`, `film_recipes_c2_v1`, `stills_fx_c2_v1` | **Rear LCD D65 Cal** (`0 B` cave, disjoint `panel_idx=0` 49-knot LUTs fixing `+43.8%` shadow lift while OLED EVF stays `100%` stock); **SD V60/V90 Unlock** (smart `>=240 Mbps` V30+ SDXC/CFx floor keeping V10/FAT32 blocked & runtime write safety stock); **CineStill 800T** auto-Tungsten `3200K` WB; **Stills FX** per-stock composable grain `0..9` + `/DCIM/101CLEAN/` side-by-side clean copy; verified **12-byte Thumb-2 USB-C Webcam guard**. ([Wave 24 Parity & Reclaim](docs/WAVE24_PARITY_AND_RECLAIM.md)) |
| **Wave 24 Reclaimed Former No-Gos (Native CP Pre-Capture, EVF `Auto:1/2` + 500 ms Debounce & Opt-In Real Spot `XS`/`XL` Custom AF)** | **Verified in Host + WSL2 QEMU AArch64 + ARMv7-R Concrete Oracle (`24/24` Spot AF + `36/36` EVF + `35/35` Pre-Cap PASS)** | `precap_timeshift_c2_v1`, `evf_auto_debounce_c2_v1`, `af_spot_custom_{cp,reticle,_}_c2_v1` | **Native CP Pre-Capture** (`0 B` cave, live 500-node `TimeshiftQueueController`, `0.3s/0.5s/1.0s` on S1 Half-Press or AF-ON); **EVF `Auto:1` (LCD-Open Lock) / `Auto:2` (500 ms anti-chest debounce)** (`148 B` AP cave); opt-in **Real Spot `XS`/`XL` & Custom Cinema AF** (`--af-spot`, 5 CP AF window hooks + synchronized AP reticle, `0x0165cf50` & Wake-Heal stub untouched). ([Wave 24 Parity & Reclaim](docs/WAVE24_PARITY_AND_RECLAIM.md)) |
| **Wave 24 New IMX710 Positive-Margin Silicon Lab Modes (`1080p 3:2 HFR OG` & `Gate 3 PAL 50p 12-Bit 2.40:1`)** | **Verified in 4-Stage Silicon Oracle (`11/11` A–P, `12/12` ARMv7-R, `330+163` Resolver, QEMU PASS)** | `og1080_hfr_{cp,file}_c2_v1`, `gate3_pal50_12b_{cp,file}_c2_v1` | Standalone opt-in Lab R&D profiles: **`--lab-og1080-hfr`** (`1080p 3:2 OG @ 50p/59.94p/100p PAL`, `T_ro=8.52 ms`, 10-bit 4:2:2 `100p PAL` YC pool, `119.88p NTSC` kept stock) and **`--lab-gate3-pal50`** (`Gate 3 Mode B PAL 50p 28-Blk 12-bit unbinned 7008×2688 → 3840×1600`, `T_ro=19.281 ms`, `Normal2Core`). ([Wave 24 Frontier & Silicon](docs/WAVE24_FRONTIER_AND_SILICON.md)) |
| **Wave 23A `"Never Lost"` Cinema UX + Expanded Cinema Lab Hub + `UXMB` v1 + `W23-P1` Fix** | **Verified in Automated AArch64 Visual UI CI (`14/14` visual, `301/301` safe-zone)** | `xpan_stills_c2_v1`, `cinema_lab_label_c2_v1`, `focus_rack_c2_v1`, `ff60p_menu_c2_v1`, `cp_wake_heal[_pal]_c2_v1`, `pixel_shift_c2_v1`, `mlut_ram_c2_v1`, `film_recipes_c2_v1`, `film_rolls_c2_v1` | **Pure-Stock 0 px rule** when overrides are OFF; dedicated **`Cinema HUD`** leaf (`didx=0x281`: `Active Mods` / `Mods + Optics` / `Full Pro HUD` w/ Zone D3 ARRI Focus Tape / `Toasts Only` / `Off`); **64-glyph UTF-8 font** + **4-slot CAS priority `UXMB` v1 toast bus**; **4-dock non-overlapping Focus Rack (`C0..C3`) with physical meters (`1.2M..3.8M`)**; **`W23-P1` 4-word prologue fix** restoring `10/10` Film Recipes & `ST->FL` Film Roll Auto-Activate alongside `fx3_pack_c2_v3`. ([Wave 23 UX Craft](docs/WAVE23_CINEMA_UX_CRAFT.md) · [Wave 23 UI CI](docs/WAVE23_QEMU_UI_CI.md)) |
| **Gate 2G v2 100.00% Full-Frame 4K 50p/60p (`16:9` / `3:2 OG` / `2.40:1`) + Imola2 `2CORE_ESRAM_SPEED`** | **16:9 60p PROVEN ON SILICON (`C4208.MP4`: 37.54 s, 2,250 fr, 0 drops) · 3:2 OG 60p Verified** | `ff60p_2f_8lane_c2_v1`, `ff60p_menu_c2_v1`, `og_multi_cp[_pal]_w15_c2_v1`, `og_multi_file[_pal]_w15_c2_v1` | Native-`0x0821` 8-lane Dual-Core 100.00% FF 4K 50p/60p (`3504×1972` 16:9 / `3504×2328` 3:2 OG / `2.40:1`, `T_ro = 12.41 ms`, RDC6 64-px aligned `dw = -576`, Stock `0x0880` CamDev `4336×2438`, Default-OFF until toggled in Cinema Lab), Imola2 `2CORE_ESRAM_SPEED` (`0x46f`) + HEVC/AVC Level 6.0 (`0xB4`/`0x3C`) for `3840×2560 @ 60p`. ([Wave 15–21 Details](docs/WAVE15_CINEMA_LAB_AND_FF60P.md)) |
| **100% Volatile Zero-NVRAM Native Sony Pixel Shift Multi Shooting (`4/16-Shot`)** | **Software-Verified / Bench-Ready (Wave 21.3)** | `pixel_shift_c2_v1` *(L36/37/38, `--no-pixel-shift`)* | Unlocks native stock `TRINITY` (`PID 0x40ee`, `cap_mode=0x17`, `0` `LICENSE_TYPE_*`) `Pixel Shift Multi Shoot.` (`MID 0x130`, 4/16-shot + 18 intervals) in both `Drive Mode` and `Cinema Lab` slot #15 with fail-closed Zero-NVRAM guard neutralizing all 5 Backup keys across `10/10` hash maps + `20/20` RB-trees. |
| **Wave 22 Opt-In Lab R&D: Non-Licensed 100% FF `2×2`-Binned `2.40:1` CinemaScope `3840×1600 @ 119.88p / 100.00p` (`--mode menus-only --lab-scope120p`)** | **Opt-In Lab R&D (33 steps, actively under silicon debug)** | `scope120p_cp_c2_v1`, `scope120p_file_c2_v1` | Strictly upgrades **FREE** stock `XAVC S HD 120p/100p` (**0 `LICENSE_TYPE_4K120P`** touches) into `3504×1460` V-ROI (`T_ro = 7.94 ms` NTSC / `7.92 ms` PAL) -> `4336×1806` LRC -> `3840×1600` Imola2 `2CORE_ESRAM_SPEED` AVC High L6.0. Leaves S35 HD `60p` 100% stock (`4/4` Oracle `A–P`, `33/33` QEMU). |
| **Wave 23B Zero-Lag 60fps Cinema Scopes v4 + Hardware 3D MLUTs v3 + Waves 1–20 Polish (`[P1-01..04]`)** | **Verified in Automated AArch64 Visual UI CI (`16/16` visual, `15/15` state-machine, `41/41` NTSC/PAL)** | `scope_osd_c2_v1` v4, `mlut_ram_c2_v1` v3, `frame_guides_c2_v1`, `shutter_dial_c2_v22`, `play57proxy_c2_v2`, `main_control_c2_v2` | **Tier A `0.0 ms` IPSX hardware scopes** (False Color, IRE Spectrum, EL Zone S-Log3, Astro 650nm Night Red `8,000/8,000 G=B=0` via `MLSP` peer bus with automatic `EmbedLUT=1` fallback) + **Tier B `1.91×–3.47×` NEON Direct-to-RGBA4444** Waveform/Vectorscope/Parade; **`[P1-01]`** `FG_MATTE_100` (`100.0%` black), `1.33x..2.00x V` pillarbox & `DRAW_STATE_B` CAS; **`[P1-02]`** Shutter Angle `M/S/Flex-M` vs `P/A/iAuto` exit fix; **`[P1-03]`** `4:3`/`2.00:1`/`hev1` playback + `2048 B` straddle; **`[P1-04]`** unique Cinema Scopes Main Control icon (`16/16` Cinema Lab icons distinct). ([Wave 23B Details](docs/WAVE23_LOWLAT_SCOPES_AND_POLISH.md)) |
| **Wave 23 Research Blueprints & Clean-Room Prototypes** | **Audited & Prototyped (Wave 23)** | [`tools/src/live_halation_neon.{h,c}`](tools/src/live_halation_neon.c), [`tools/src/waveform_fc_core_v4.{h,c}`](tools/src/waveform_fc_core_v4.c), [`tools/src/mlut_scope_peer_v3.h`](tools/src/mlut_scope_peer_v3.h) | **(1)** **28/28 IMX710 Silicon Envelope** proving `1080p 3:2 @ 50/60/100p PAL` Strong Go ([`WAVE23_SILICON_ENVELOPE.md`](docs/WAVE23_SILICON_ENVELOPE.md)); **(2)** **Live Video Grain & NEON Halation** (`4.89 ms` 494-insn ARM64 NEON PoC + BIONZ XR `MBL`/`NADD`/`Imola2 --tune grain` map, [`WAVE23_LIVE_VIDEO_GRAIN_HALATION.md`](docs/WAVE23_LIVE_VIDEO_GRAIN_HALATION.md)); **(3)** **No-Go Reclaim** (live CP `TimeshiftQueueController`, `Spot XS/XL`, `Auto:1/2`, [`WAVE23_RECLAIM_BLUEPRINTS.md`](docs/WAVE23_RECLAIM_BLUEPRINTS.md)); **(4)** **FX3/a7V/Fujifilm Parity Gems** ([`WAVE23_PARITY_GEMS.md`](docs/WAVE23_PARITY_GEMS.md)); **(5)** **6 Zero-Cave Frontier Blueprints** (Hardware Bulb Intervalometer, Optical Focus Stacker, ARRI Textures, SD Speed Bench, Cinema Slate + TC, 1-Tap ETTR, [`WAVE23_UNHEARD_OF_FRONTIER.md`](docs/WAVE23_UNHEARD_OF_FRONTIER.md)). |
| **11-Mode Zero-Ghosting ARM64 NEON Cinema Scopes OSD v3 + Dual-Aspect Frame Guides, NEON Matte & 23-Grid Composition Atlas** | **PROVEN ON SILICON (Wave 19)** | `scope_osd_c2_v1` v3, `frame_guides_c2_v1` v3, `xpan_stills_c2_v1` | `Cinema Lab -> Cinema Scopes` (`Off / Waveform / Vectorscope / Histogram / False Color / IRE Spectrum / RGB Parade / Traffic Light / Zebra+Focus / EL Zone S-Log3 / 650nm Astro Night Red`, `0 px` HUD collision), 12 Frame Guides, 6 NEON Mattes, 23 fixed-point Composition Grids (`didx=0x166`), and `Cinema HUD` optics/telemetry (paid Sony Custom Grid Lines `5..8` strictly untouched). |
| **Zero-Lag 60fps Hardware 3D-MLUT v2 (5 Procedural IPSX LUTs + 16-Slot Volatile RAM `.cube` Pool)** | **PROVEN ON SILICON (Wave 19)** | `mlut_ram_c2_v1` v2 + `tools/push_mlut_cube.py` & `tools/ipsx_cube_compiler.py` | `Cinema Lab -> Monitor LUT` (`didx=0x263`): **5 zero-USB instant procedural `20³` IPSX hardware 3D MLUTs** (`EL Zone S-Log3`, `ARRI False Color`, `Kodak 2383 D65`, `Clean Cine 709`, `Tri-X B&W`) + 16-slot volatile `mmap` `33³` `.cube` pool (`0` `/usr/data/lut` flash writes, `0` NVRAM) + SD import & USB push. |
| **9 Atomic Fuji/Leica/Kodak Film Recipes & 12-Look Photo==Movie Film Rolls** | **PROVEN ON SILICON (Wave 14–23A)** | `film_recipes_c2_v1`, `film_rolls_c2_v1` | `Cinema Lab -> Film Recipes` (9 atomic Film Roll + WB Shift + Creative Look + Stills FX presets, `W23-P1` fixed `10/10`!) & `Film Roll (CL)` (12 calibrated looks across 14 verified CP regions with `1.00×` Photo==Movie parity, `0` NVRAM). |
| **1:1 Punch-In + Guided Physical-Meter `A↔B` Focus Rack** | **PROVEN ON SILICON (Wave 15–23A)** | `focus_rack_c2_v1` | `Cinema Lab -> Focus Rack A-B` (`didx=0x25e`) + Movie Custom Key: numbered `1. Set Point A / 2. Set Point B / 3. Pull A<->B / 1:1 Focus Check` with 5 eased durations (`1.0s..8.0s` + Snap AF), live physical meter marks (`1.2M..3.8M`), and 4-dock non-overlapping progress track (`0` NVRAM). |
| **Auto-Safe Multi-Res Open Gate (`4K 3:2`, `4K 2.4:1`, `5.7K 3:2`, `5.7K 2.4:1`, `6.9K 2.4:1`, `1080p 3:2`, Beyond-5.7K PAL)** | **PROVEN ON SILICON (Waves 3–14)** | `og_multi_*`, `dmmwb4688`, `outsz2560_safe`, `og57*`, `ogan69*`, `play2560_c2_v2`, `avdec_og_c2_v2`, `play57proxy_c2_v2` | Live 6-mode in-camera switcher (`--mode multi`, `0` NVRAM) + single-mode profiles; `30/50/60/120p`, S&Q, Time-Lapse & Proxy auto-fall back to stock `16:9`; universal in-camera playback + Cave 2 cross-codec Proxy Playback Redirect v2 (`0` aspect flicker, Gyroflow `NonRealTimeMeta` intact). ([Details](docs/OPEN_GATE_ARCHITECTURE.md)) |
| **Shutter Angle v22, True Dual-CPU Cine EI v4 (`ISO 800/3200`), Cinema Pro Pack (11 Gems), Frontier Pack, FX3 Pack v3, Big6 v2, Main Control v2, Universal De-Squeeze v2, Focus Map `45/45`, Full-Gate Markers, XPAN Stills, Sub-Second DCT Stills FX, 14 Sleepers & Battery `%` Fix** | **PROVEN ON SILICON (Waves 5–14)** | `shutter_dial_c2_v22`, `cineei_{cp,ui}`, `cinema_pro_pack`, `frontier_cinema`, `fx3_pack_c2_v3`, `big6_*`, `main_control_c2_v2`, `evffill`/`dsqmenu`, `focusmap_og`, `markers_og`, `xpan_*`, `stills_fx`, `sleeper_pack`, `battery_ui` | Full cinema ergonomics suite: deterministic `180° <-> 1/50` Shutter Angle, zero-banding Dual-ISO Cine EI, 12-slot Playback Fn, Big6 Home Screen, `4K Pro Bitrate` (`--pro-bitrate`) & NTSC 30p HEVC (`--hevc30`), universal EVF/LCD/HDMI De-Squeeze, edge-to-edge `45/45` Focus Map, full OG/Scope Shooting Markers & free Grid Lines `1..4`, XPAN `65:24`/`2.35:1` stills, Direct-DCT 35mm grain (`~0.75 s`) + hybrid NEON halation, and 3rd-party battery `%` restore. ([Cinema Features](docs/CINEMA_FEATURES.md) · [Wave 10–14](docs/WAVE10_FEATURES_AND_QEMU.md)) |
| **60fps Zero-Patch False Color Display LUTs** | **Ready (100% Stock Compatible)** | [`luts/`](luts/) (`33³` `.cube`) | Copy `luts/a7cii_FalseColor_SLOG3.cube` or `REC709.cube` to `PRIVATE/SONY/PRO/LUT/` → `Manage User LUTs` → `Display LUT = On`. Works even on 100% stock firmware! |

---

### Honest Binary No-Gos & Silicon Limits (Documented with Disassembly Proof)

We publish negative findings with the exact same rigor as working features — see [`docs/HONEST_NO_GOS_AND_LIMITS.md`](docs/HONEST_NO_GOS_AND_LIMITS.md) and [`docs/WAVE23_SILICON_ENVELOPE.md`](docs/WAVE23_SILICON_ENVELOPE.md):

- **`1080p 3:2` @ `119.88p` NTSC (`0x0ae0`):** Hard IMX710 silicon ceiling (`1722` rows @ `H=356` min = `8.515 ms` / `117.4 fps` max < `119.88p`). *(By contrast, `1080p 3:2` @ `50p / 59.94p / 100p PAL` all pass with `+1.48..+11.48 ms` positive margin and ship in Wave 24 via `--lab-og1080-hfr`!)*
- **Composite RAW NR (`0x133/135`) & 16-bit HDMI RAW (`0x44a/44b`):** Compiled out across both AP and CP in Ver. `2.01`.
- **Reclaimed in Wave 24 ([`WAVE24_PARITY_AND_RECLAIM.md`](docs/WAVE24_PARITY_AND_RECLAIM.md)):** While stock IPC stubs remain compiled out, Wave 24 built clean-room volatile RAM reclaim modules for **Pre-Capture** (live CP `TimeshiftQueueController`), **EVF `Auto:1/2` + 500 ms Debounce**, and **Real Spot `XS/XL` + Custom Cinema AF** (`--af-spot`).
- **Physical Ceilings:** 8K video (`IMX710` is `7008×4672`), S&Q 240p, e-Shutter `> 1/8000s`, 240Hz EVF, e-Front Curtain Off, REC Tally Lamp, and Fan Control are physically absent from the a7C II chassis/sensor.
- **Paid Commercial Licenses (`LICENSE_TYPE_*`):** **Strictly excluded** (`LICENSE_TYPE_GRIDLINE`, `LICENSE_TYPE_4K120P`, `LICENSE_TYPE_AUTHENTICITY`, `B2B/B2C/MPEG_HD` — zero touches anywhere).

---

## Quick-Start: 1-Session USB CLI Usage (`tools/apply_a7cii_suite.py`)

Prefer a visual interface? Run `python -B apps/studio_hub/launcher.py` (see above). For CLI usage, all selected steps apply in **one single USB connection**:

1. Cold-boot the camera (battery out 10–15 s if previously loaded), set top dial to **STILLS**, set `Setup -> USB -> USB Connection Mode = Mass Storage`, and plug in USB-C.
2. Always run `--selftest` offline first (zero USB traffic), then pass `--go`:

```powershell
$env:PYTHONDONTWRITEBYTECODE='1'
python -B tools\apply_a7cii_suite.py --mode multi --lab-ff60p-2f --selftest                         # 51-step Flagship + Motion Lab + Proven Wake-Heal offline check
python -B tools\apply_a7cii_suite.py --mode multi --lab-ff60p-2f --go                               # Apply 51-step Flagship + Proven Wake-Heal in ONE USB session
python -B tools\apply_a7cii_suite.py --mode multi --lab-ff60p-2f --imola-master --bt-mic --go       # 54-step Flagship + Imola2 Cinema Master + BT Wireless Mic (Wake-Heal ON!)
python -B tools\apply_a7cii_suite.py --mode multi --lab-ff60p-2f --no-wake-heal --go                # 50-step Flagship without Wake-Heal (classic battery-pull reset)
python -B tools\apply_a7cii_suite.py --mode multi --pal --go                                        # 51-step PAL 25p/50p Flagship + Proven PAL Wake-Heal
python -B tools\apply_a7cii_suite.py --mode multi --lab-ff60p-2f --af-spot --no-wake-heal --go      # 53-step Flagship + Opt-In Real Spot XS/XL Custom AF
python -B tools\apply_a7cii_suite.py --mode menus-only --lab-og30p-4k --go                          # 43-step Wave 27 FF 4K 3:2 Open Gate @ 29.97p (+20.96 ms, 0 V-ROI)
python -B tools\apply_a7cii_suite.py --mode menus-only --lab-scope30p-12b --go                      # 43-step Wave 27 12-bit FF 4K 2.40:1 CinemaScope @ 29.97p (+12.23 ms)
python -B tools\apply_a7cii_suite.py --mode menus-only --lab-og1080-hfr --go                        # 43-step Wave 24 1080p 3:2 OG HFR (50p/59.94p/100p PAL)
python -B tools\apply_a7cii_suite.py --mode menus-only --pal --lab-gate3-pal50 --go                 # 43-step Wave 24 Gate 3 PAL 50p 12-bit 2.40:1 (set Proxy = Off!)
python -B tools\apply_a7cii_suite.py --telemetry all --go                                           # Read-only L36 telemetry check (22 menus, 0 RAM writes)
python -B tools\push_mlut_cube.py --cube <file.cube> --slot 1 --go                                  # Single-shot volatile RAM .cube MLUT push (0 flash writes)
```

```bash
# macOS / Linux (identical flags)
python3 -B tools/apply_a7cii_suite.py --mode multi --lab-ff60p-2f --selftest
python3 -B tools/apply_a7cii_suite.py --mode multi --lab-ff60p-2f --go
python3 -B tools/apply_a7cii_suite.py --mode multi --lab-ff60p-2f --imola-master --bt-mic --go
python3 -B tools/apply_a7cii_suite.py --mode multi --lab-ff60p-2f --no-wake-heal --go
python3 -B tools/apply_a7cii_suite.py --mode multi --pal --go
python3 -B tools/apply_a7cii_suite.py --mode menus-only --lab-og30p-4k --go
python3 -B tools/apply_a7cii_suite.py --mode 4k --pro-bitrate --go
python3 -B tools/apply_a7cii_suite.py --mode 5.7k --si-hevc --go
python3 -B tools/apply_a7cii_suite.py --mode 6.9k --go
python3 -B tools/apply_a7cii_suite.py --telemetry all --go
```

- **Opt-In Flags:** `--lab-ff60p-2f` (Gate 2G v2 100% FF 4K 50p/60p), `--imola-master` (Wave 27 Imola2 Cinema Master: flat 16×16 `SM_NONE` + `HevcSaoMode=0` + `DbfAlpha/Beta=-6`; 100% Wake-Heal safe; supersedes legacy `--tune-grain`), `--bt-mic` (Wave 27 Camera-Side Bluetooth Wireless Mic Slot #24; 100% Wake-Heal safe), `--lab-og30p-4k` (Wave 27 FF 4K 3:2 Open Gate `@29.97p`, +20.96 ms, 0 V-ROI), `--lab-scope30p-12b` (Wave 27 12-bit FF 4K 2.40:1 `@29.97p`, +12.23 ms), `--af-spot` (Wave 24 Real Spot `XS/XL` & Custom Cinema AF; pair with `--no-wake-heal` on Flagship pools), `--lab-og1080-hfr` (Wave 24 `1080p 3:2` HFR OG), `--pal --lab-gate3-pal50` (Wave 24 Gate 3 Mode B PAL 50p 12-bit 2.40:1 — set camera Proxy Recording = Off), `--pro-bitrate` (`4k`/`menus-only`), `--hevc30` (NTSC 4K 30p 4:2:2 10-bit HEVC), `--hevc25` (PAL 4K 25p HEVC), `--si-hevc` (`5.7k` All-Intra HEVC), `--lab-scope120p` (Wave 22 Lab R&D `menus-only` — set Proxy Recording = Off), `--pal --lab-pal50-ff`.
- **Opt-Out Flags:** `--no-wake-heal` (disable default-ON Proven Suspend-to-RAM CP Wake-Heal), `--no-motion-lab`, `--no-film-fx-live`, `--no-cinema-textures`, `--no-astro-macro`, `--no-digital-slate`, `--no-lcd-cal`, `--no-sd-unlock`, `--no-precap-timeshift`, `--no-evf-debounce`, `--no-pixel-shift`, `--no-frame-guides`, `--no-film-recipes`, `--no-mlut-ram`, `--no-focus-rack`, `--no-cinema-lab`, `--no-dsq`, `--no-focusmap-og`, `--no-markers-og`, `--no-film-rolls`, `--no-xpan`, `--no-stills-fx`, `--no-shutter`, `--no-fx3`, `--no-big6`, `--no-cineei`, `--no-main-ctrl`, `--no-sleepers`, `--no-battery`, `--no-big6-pro`, `--no-cinema-pro`, `--no-frontier`, `--no-scopes`, `--no-play2560`, `--no-play57proxy`.
- **Before USB re-apply, Put-Back, or shooting stock:** Revert `Log Shooting` from `Cine EI` to `Off`/`Flexible ISO` (Tier 1C native NVRAM safety note — see [`docs/TROUBLESHOOTING_AND_PERSISTENCE.md`](docs/TROUBLESHOOTING_AND_PERSISTENCE.md)), or pull the battery for 10–15 s.

---

## Repository Layout

```text
.github/workflows/ci-verify.yml     # Automated Ubuntu CI: 8 native C test suites, Python/App/Site tests, PNG & clean-room audit
.github/workflows/pages.yml         # Automated GitHub Actions deployment for docs/site -> GitHub Pages
.github/workflows/release-studio-hub.yml # Automated Windows/macOS/Linux PyInstaller Studio Hub Release builder
apps/
  studio_hub/                       # Flagship Cinema Lab Studio Hub v27.0 (35 toggles, Forensics Doctor, Spectral LUT Lab, Workspace Setup, Wake-Heal, SSE logs)
  desktop/                          # Lightweight tkinter desktop loader v27.0 & PyInstaller build scripts
  android/                          # Unrooted Android Kotlin USB-C OTG Compose loader v27.0 (CBW/CSW + guarded Jiritsu)
  android-bt-mic/                   # Android Bluetooth Wireless Mic companion (48 kHz BTM1 SPP streamer, IMA-ADPCM/PCM16, VU meter, stale-bond heal)
  bridge/                           # Localhost-default HTTP+SSE USB Bridge v2.7.0 (Mac/Win/$15 Pi Zero 2 W) + security tests
  ios-companion/                    # Native SwiftUI iOS/iPadOS companion app v27.0 + honest USBDriverKit roadmap
  PROTOCOL_SPEC.md                  # Exact USB MSC (054C:0E8A) -> Service Mode (054C:0336) -> Jiritsu wire spec
  README.md                         # Cross-platform apps index
docs/
  site/                             # Live GitHub Pages monograph site (https://ira-koze.github.io/project-a7cii/) + verify_site.py
  SETUP.md                          # Complete 3-step fresh-clone setup guide (tools/setup_workspace.py --bodydata BODYDATA.DAT)
  WAVE27_IMOLA2_MASTERING.md        # Wave 27: Imola2 Hardware Cinema Mastering (--imola-master: flat 16x16 SM_NONE + SAO=0 + DBF=-6)
  WAVE27_COLOR_SCIENCE.md           # Wave 27: 11-Stock Spectral 3D-MLUT v4, CIE Delta-E Verification & Parametric LUT Lab
  WAVE27_SILICON_30P_AND_MOTION_LAB.md # Wave 27: FF 4K 3:2 & 12-bit Scope @ 29.97p + Motion & Time Lab (Smooth Reflection / Holy-Grail / HyperTL)
  WAVE27_BT_MIC.md                  # Wave 27: Camera-Side BT Wireless Mic (--bt-mic: avcam_bt_audio + bt_mic Slot #24, 0 B cave)
  WAVE26_LIVE_FX_SCOPES_AND_ECOSYSTEM.md # Wave 26: Live NEON Film FX, 3-IPC Scopes v4.1, 61KB Film Rolls, App Parity & Release Packaging
  WAVE26_BT_MIC_ARCHITECTURE.md     # Wave 26: Ver. 2.01 Broadcom BSA + av-cam.bin CdLpcmPinSender & BTM1 Wireless Mic Architecture
  WAVE25_TEXTURES_ASTRO_AND_POLISH.md # Wave 25: ARRI-Style Cinema Textures, Imola2 --tune-grain, Astro & Macro Lab, AF Limiter, SD Bench & Track D Polish
  WAVE24_WAKE_HEAL_PROVEN.md        # Wave 24: Real-silicon Suspend-to-RAM CP Wake-Heal proof (CT6_20261222T150639Z: 911 ms, 92/92 spans)
  WAVE24_PARITY_AND_RECLAIM.md      # Wave 24: Rear LCD D65 Cal, Smart V30+ SD Unlock, 800T 3200K, Composable Grain, UVC Guard, Pre-Capture, EVF Debounce & Spot XS/XL
  WAVE24_FRONTIER_AND_SILICON.md    # Wave 24: Hyperfocal Lock, Auto-ETTR, Proxy-OFF Warning, Digital TC Slate, 1080p 3:2 HFR OG & Gate 3 PAL 50p 12-bit
  WAVE23_SILICON_ENVELOPE.md        # Wave 23: 28/28 IMX710 readout & Imola2 envelope audit (1080p 3:2 50/60/100p Strong Go)
  WAVE23_CINEMA_UX_CRAFT.md         # Wave 23A: "Never Lost" UX, UXMB v1 toast bus, 64-glyph font, Cinema HUD & 301/301 safe-zone proof
  WAVE23_QEMU_UI_CI.md              # Wave 23 & 23A: Automated WSL2 AArch64 Visual UI CI (42/42 + 14/14 visual renders, W23-P1 proof)
  WAVE23_LOWLAT_SCOPES_AND_POLISH.md # Wave 23B: Zero-Lag 60fps Scopes v4 (1.91x-3.47x NEON) & Waves 1-20 deep polish
  WAVE23_LIVE_VIDEO_GRAIN_HALATION.md # Wave 23: Live Video Film Grain, BIONZ XR MBL/NADD map & 4.89 ms NEON Halation PoC
  WAVE23_RECLAIM_BLUEPRINTS.md      # Wave 23: Forensic No-Go reclaim (CP TimeshiftQueueController, Spot XS/XL, Custom AF, Auto:1/2)
  WAVE23_PARITY_GEMS.md             # Wave 23: FX3/FX6/a7V/Fujifilm parity gems & non-licensed firmware discoveries
  WAVE23_UNHEARD_OF_FRONTIER.md     # Wave 23: Top 6 zero-cave frontier blueprints (Bulb Intervalometer, Focus Stacker, ARRI Textures, etc.)
  WAVE15_CINEMA_LAB_AND_FF60P.md    # Waves 15-21: Cinema Lab Hub, 23-Grid Atlas, HW 3D MLUTs, Focus Rack, Gate 2G FF 4K 60p
  WAVE10_FEATURES_AND_QEMU.md       # Waves 10-14: De-Squeeze v2, Film Rolls, XPAN, Stills FX, Markers, Focus Map, QEMU harness
  OPEN_GATE_ARCHITECTURE.md         # IMX710 math, 3-CPU auto-safe 4K/5.7K/6.9K resolvers, 6-mode switcher, Proxy v2
  CINEMA_FEATURES.md                # Shutter Angle v22, Dual-CPU Cine EI v4, FX3 Pack v3, Big6, Main Control v2
  HONEST_NO_GOS_AND_LIMITS.md       # Binary disassembly proofs for every No-Go, silicon limit, and 0-paid-license policy
  MEMORY_MAP_AND_VERIFICATION.md    # Exact appFw/libmpr/cpapp cave maps, .rela.dyn ASLR checks, 5-layer verification pyramid
  TROUBLESHOOTING_AND_PERSISTENCE.md # Recovery, USB Service Mode, NVRAM vs Volatile RAM matrix
  roadmap.html                      # Self-contained zero-CDN offline interactive roadmap
luts/                               # 7 spectral film print 33^3 .cube stocks + 2 zero-patch 60fps False Color .cube Display LUTs
tools/
  setup_workspace.py                # 1-command fresh-clone workspace bootstrapper (builds all 243/243 v27.0 pins from BODYDATA.DAT)
  apply_a7cii_suite.py              # 1-session RAM-only USB launcher & selftest harness
  forensics_analyzer.py             # Zero-dependency 12-signature camera log Forensics Doctor + PII redactor
  lut_lab_generator.py              # Parametric spectral 3D .cube LUT generator (Kodak 2383, Fuji 3513DI, ARRI Reveal, 800T, Tri-X)
  push_mlut_cube.py                 # Single-shot volatile RAM .cube MLUT USB pusher (0 flash writes)
  ipsx_cube_compiler.py             # Bit-exact 17^3/33^3 .cube -> Sony IPSX 3D LUT binary compiler
  audit_all_collisions.py           # Global multi-profile firmware truth, DMA span & .rela.dyn ASLR auditor
  verify_all_modes.py               # Capstone cave check + simulated-camera selftest + conflict guard matrix
  qemu_smoke/                       # WSL2 qemu-aarch64 smoke harness (apply -> re-apply -> L36 -> reverse Put-Back)
  builders/                         # Reproducible Python builders (ziglang + Capstone)
  src/                              # Original freestanding ARM64 / ARMv7-R C, ASM, and linker scripts
  tests/                            # Pure-C host unit tests (-O2 -Wall -Wextra -Werror)
scripts/                            # Read-only backup, PTP snapshot, BKID & feature-manager analysis scripts
evidence/                           # Sanitized ILCE-7CM2 Ver. 2.01 BKID, feature-manager & Jiritsu metadata JSONs
```

---

## Credits & Acknowledgments

Project a7C II stands on the shoulders of the open-source Sony camera reverse-engineering community. Sincere gratitude to every researcher and project that laid the foundations for this work:

- [**ArcaneLantern (`ArcaneLantern/a7cii-open-gate-test`)**](https://github.com/ArcaneLantern/a7cii-open-gate-test) — Foundational a7C II RAM-only Open Gate architecture, one-session USB Jiritsu loader design, sensor/DMM/scaler groundwork, and De-Squeeze architecture.
- [**Léo Genot (`leogenot/sony-a7m4-custom-firmware-open-gate`)**](https://github.com/leogenot/sony-a7m4-custom-firmware-open-gate) & [**`sony-a7iv-feature-research`**](https://github.com/leogenot/sony-a7iv-feature-research) — Pioneering Sony 3:2 Open Gate research, ELF/BKID analysis methodology, MIT-licensed research template, and documentation clarity.
- [**QAQLeonard (`QAQLeonard/a7c2-tools`)**](https://github.com/QAQLeonard/a7c2-tools) — Custom Film Rolls and Creative Look color-table research on the a7C II platform inspiring our Photo==Movie photochemical color engine.
- [**chocotan (`chocotan/a7c2-qemu`)**](https://github.com/chocotan/a7c2-qemu) — Full-system Sony ILCE-7CM2 QEMU emulation research and Ver. `2.01` asset pinning powering our Layer 2 verification readiness.
- [**xyzhangxin (`xyzhangxin/sony-a6700-powerful`)**](https://github.com/xyzhangxin/sony-a6700-powerful) — Modern BIONZ XR reverse-engineering research and cross-body feature discoveries across Sony's latest mirrorless cameras.
- [**David Buchanan (`DavidBuchanan314/ILCE-7M4-RE`)**](https://github.com/DavidBuchanan314/ILCE-7M4-RE) & [**`fwtool.py`**](https://github.com/DavidBuchanan314/fwtool.py/tree/a7iv) — BIONZ XR low-level reverse engineering, recovery research, and modern Sony firmware extraction tooling.
- [**ma1co & Contributors (`ma1co/Sony-PMCA-RE`)**](https://github.com/ma1co/Sony-PMCA-RE) — Foundational Sony camera reverse-engineering ecosystem, USB Service Mode transport, Jiritsu tooling, and `fwtool.py`.
- [**solo-south / `a7c2unlocked`**](https://a7c2unlocked.com) — Community inspiration and shared exploration of what the Sony a7C II platform is capable of achieving.
- [**soralis0912 (`soralis0912/sony-a7cii-feature-research`)**](https://github.com/soralis0912/sony-a7cii-feature-research) — Initial ILCE-7CM2 Ver. `2.01` `PRODUCT_MODEL_PP` confirmation, BKID extraction, and `CXD90057_k8` `fwtool.py` support.
