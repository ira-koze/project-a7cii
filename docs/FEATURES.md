[Project a7C II](../README.md) / [Guides](README.md)

# Feature guide

**[Search all 79 features](https://ira-koze.github.io/project-a7cii/#capabilities)** or open a topic below. Select a feature to see its details. Each label describes the specific function tested. Related modes, lenses and frame rates can have different results.

| Label | What the project checked |
| --- | --- |
| **Camera tested** | A physical a7C II running 2.01, in the documented configuration. |
| **Software tested** | Code, firmware analysis or emulation. Camera performance still needs confirmation. |
| **Experimental** | A research mode. Do not depend on it for a shoot. |

## New in v47.0–v47.1 (Wave 54)

Eleven features newly promoted to **Camera tested** on physical ILCE-7CM2 Ver. 2.01 hardware (`--lab-sq240p` true 239.76p slow-motion, `--lab-raw-video` continuous 12-bit & lossless LJ92 `.MLV` RAW video, `--lab-allfps`, `--lab-og30p-4k`, `--lab-og1080-120p`, **Four-point focus pulls**, **SD card speed checks**, **HEVC texture controls**, **Autofocus presets**, **Anamorphic stabilization**, and **Manual lens presets**), bringing the suite to **58 Camera tested / 16 Software tested / 5 Experimental = 79 total**, alongside two new opt-in modules (`--xhalf`, `--provenance`) plus viewfinder, workflow, Studio Hub, and RAM headroom upgrades:

- **[X-Half 2-in-1 Diptych & Analog Film Roll](https://ira-koze.github.io/project-a7cii/#feature-xhalf-diptych-analog-film-roll)** (`--xhalf`, Cinema Lab Pro Lab G03 #14) · Stitches consecutive stills into 1920×1280 side-by-side white/matte-black diptychs (`DCIM/105DIPT/`) or tracks 24/36-exposure film rolls (`ROLL_###.TXT`).
- **[Ed25519 Capture Provenance Signing](https://ira-koze.github.io/project-a7cii/#feature-ed25519-capture-provenance)** (`--provenance`, Cinema Lab Pro Lab G03 #15) · Independent clean-room RFC 8032 Ed25519 sidecar signing (`<media>.prov.json`) with offline Python & Studio Hub tamper verification (zero paid Sony licenses touched).
- **Surround View OVF Mask** (`step_crop_c2_v1`, `xpan_stills_c2_v1`) · 50% translucent outer framing scrim toggleable via `C2/Delete` alongside solid blackout.
- **S-Log3 Highlight Clipping Blink & 18% Skin IRE Guard** (`scope_osd_c2_v1`) · Sub-mode toggle on EL Zone S-Log3 highlighting >=94% clip blink, 18% middle grey, and 52–61% skin tones.
- **Instant Clip Flagging (`KEEP`/`OK`/`NG`) & Multi-Cam LAN Sync REC** (`digital_slate_c2_v1`, `tc_jamsync_c2_v1`, `cinema_post_bridge.py`, `tc_beacon_sender.py`) · Atomic `CLIP_FLAGS.CSV` selects-only export across DaVinci/Avid/EDL/FCPXML/Gyroflow, plus PIN-authenticated LAN UDP `:9042` Multi-Cam Sync REC.
- **Studio Hub Magic LUT -> Live EVF & Core Reliability** · One-click photo-to-live-EVF LUT push in Studio Hub, Anamorphic IBIS relocated cleanly to coexist with `--af-spot` and `--highfps-scope`, lazy Session Snapshot worker, packed L37 tables adding 3.5–4.7 KB headroom across 4 large modules, and `50/50` native Ver. 2.01 70×60 Cinema Lab menu icons.

## New in v46.0 (Wave 53)

Six features promoted to **Camera tested** (47 of 77 total): [Post Bridge exports](https://ira-koze.github.io/project-a7cii/#feature-camera-to-timeline-post-bridge) · [SD card organizer](https://ira-koze.github.io/project-a7cii/#feature-clean-photos-videos-organizer) · [Reference looks and VFX exports](https://ira-koze.github.io/project-a7cii/#feature-still-to-lut-wratten-bw-vfx-bridge) · [Live 50/50 split-screen LUT compare](https://ira-koze.github.io/project-a7cii/#feature-live-split-screen-lut-compare) · [Video pre-record (Cache Rec 3–10s)](https://ira-koze.github.io/project-a7cii/#feature-cache-rec-video-prerecord) · [Digital teleconverter (1.4× / 2.0× Step Crop)](https://ira-koze.github.io/project-a7cii/#feature-step-crop-digital-teleconverter). Also upgrades Split LUT Compare to 8-bit bilinear + 4×4 Bayer dithering, Video Pre-Record to true 1.00× VFR `.MOV` + 8-bit Bayer Review Player, and AF Spot Custom with forced CP ROI reload on preset switch + live `C2/Delete` + D-pad `W×H` resizing.

## New in v51

Native Sony vertical integration across Cinema Lab and Wave 46–50 modules:

- **Cinema Lab: Pro Lab (Tab 0 G03, 13/18)** · Mirrors all 5 opt-in Wave 46–50 labs (`Rolling Shutter Lab`, `USB-C SSD Recording`, `Split LUT Compare`, `Video Pre-Record`, `Step Crop Teleconv.`) directly into Pro Lab with 5 matching native 70×60 Sony UXC icons (`48/48` catalog).
- **Spot AF Size (`--af-spot`)** · Real-silicon CP crash fixed (`sp`-relative plane addressing), Sony 640×480 reticle rescale, plus automatic zero-NVRAM Sony Focus Area → Spot switch & live native reticle resize.
- **Rolling Shutter Lab / Horizon Lock (`--rs-gyro`)** · Automatic zero-NVRAM Sony Movie SteadyShot → Active switch & auto-restore on Off or Put-Back.
- **Split LUT Compare (`--split-lut`)** · Capacitive LCD touch-drag wipe (10%–90%) and frameless divider ticks directly on the split line.
- **Step Crop Teleconverter (`--step-crop`)** · Clean Leica/RX1R optical framelines and `C2/Delete` hold live `1.4× ↔ 2.0×` cycle.
- **Video Pre-Record (`--cache-rec`)** · Minimal Cinema Line `PRE 3S/5S/10S` top-left safe-zone indicator.

## New in v50

[Video pre-record (Cache Rec 3–10s)](https://ira-koze.github.io/project-a7cii/#feature-cache-rec-video-prerecord) · [Digital teleconverter (1.4× / 2.0× Step Crop)](https://ira-koze.github.io/project-a7cii/#feature-step-crop-digital-teleconverter)

Both v50 opt-in modules (`--cache-rec`, `--step-crop`) are now **Camera tested** on Ver. 2.01 hardware. Physical E-mount lens focus-ring reversal was audited as a hardware/protocol no-go ([silicon audit](FOCUS_RING_REV_AUDIT.md)); external MIDI/HID follow-focus wheels already support direction reversal via `midi_fiz_c2_v1` (`FOCUS_INVERT=1`).

## New in v48–v49

[Anamorphic video auto-desqueeze](https://ira-koze.github.io/project-a7cii/#feature-tkhd-dsq-video-auto-desqueeze) · [Flagship Sleepers (PP7-PP9, SFTP & release lag)](https://ira-koze.github.io/project-a7cii/#feature-flagship-sleepers-pp789-sftp) · [Live 50/50 split-screen LUT compare](https://ira-koze.github.io/project-a7cii/#feature-live-split-screen-lut-compare) · Live Digital ND4–ND64 · USB-C 5V host power · Anamorphic stills export · FX5 Amber Big 6 · -12 dB safety audio & peak limiter · Hardware gyro horizon lock (±10°/±15°)

All v48–v49 additions are **Software tested** pending physical camera verification. [Studio Hub diagnostics](https://ira-koze.github.io/project-a7cii/#feature-forensics-doctor-fresh-setup-ci) is promoted to **Camera tested** (41 total).

## New in v43

[Recording magnifier](WAVE43_REC_FOCUS_MAGNIFIER.md) · [Timecode jam sync](WAVE43_TIMECODE_JAMSYNC.md) · [FreeD tracking](WAVE43_FREED_VP_AND_CAMDKIT.md) · [USB MIDI lens control](WAVE43_MIDI_FIZ_AND_BONOBO_PROBE.md)

These four have software tests. See the [test plan](FEATURE_TEST_PIPELINE.md) for outstanding camera checks.

## Browse by task

<details>
<summary><strong>Recording and framing</strong> (17)</summary>

| Feature | Testing |
| --- | --- |
| [Full-frame 4K 50p and 60p](https://ira-koze.github.io/project-a7cii/#feature-full-frame-4k-50p-60p) | Camera tested |
| [Six Open Gate modes](https://ira-koze.github.io/project-a7cii/#feature-live-6-mode-open-gate-playback) | Camera tested |
| [Open Gate across frame rates](https://ira-koze.github.io/project-a7cii/#feature-unified-allfps-open-gate) | Camera tested |
| [High-speed Open Gate](https://ira-koze.github.io/project-a7cii/#feature-silicon-lab-120p-hfr-pal50) | Camera tested |
| [4K Open Gate at 30p](https://ira-koze.github.io/project-a7cii/#feature-ff-4k-30p-og-and-12b-scope) | Camera tested |
| [6K widescreen at 30p](https://ira-koze.github.io/project-a7cii/#feature-6k-30p-12bit-cinemascope) | Experimental |
| [5.8K widescreen at 50p](https://ira-koze.github.io/project-a7cii/#feature-oversampled-58k-4k50p-and-35k-hd) | Experimental |
| [Slow motion up to 240p](https://ira-koze.github.io/project-a7cii/#feature-sq-240p-200p-vroi-slowmo) | Camera tested |
| [10-bit 4K and USB webcam](https://ira-koze.github.io/project-a7cii/#feature-pro-4k-bitrates-hevc-webcam) | Camera tested |
| [Automatic proxy control](https://ira-koze.github.io/project-a7cii/#feature-smart-proxy-autogate-and-resume-guard) | Camera tested |
| [Internal RAW video](https://ira-koze.github.io/project-a7cii/#feature-continuous-24p-internal-raw-video-lab) | Camera tested |
| [HEVC texture controls](https://ira-koze.github.io/project-a7cii/#feature-imola2-cinema-mastering) | Camera tested |
| [Anamorphic stabilization](https://ira-koze.github.io/project-a7cii/#feature-true-anamorphic-ibis-scaling) | Camera tested |
| [Low rolling shutter & gyro skew control](https://ira-koze.github.io/project-a7cii/#feature-rolling-shutter-lab-lowrs-gyro) | Software tested |
| [Direct USB-C SSD recording](https://ira-koze.github.io/project-a7cii/#feature-direct-usb-c-ssd-recording) | Software tested |
| [Anamorphic video auto-desqueeze](https://ira-koze.github.io/project-a7cii/#feature-tkhd-dsq-video-auto-desqueeze) | Software tested |
| [Video pre-record (Cache Rec 3–10s)](https://ira-koze.github.io/project-a7cii/#feature-cache-rec-video-prerecord) | Camera tested |

</details>

<details>
<summary><strong>Focus and lens controls</strong> (9)</summary>

| Feature | Testing |
| --- | --- |
| [Recording focus magnifier](https://ira-koze.github.io/project-a7cii/#feature-rec-focus-magnifier) | Camera tested |
| [Focus pulls and limits](https://ira-koze.github.io/project-a7cii/#feature-focus-rack-hyperfocal-af-limiter-focusmap) | Camera tested |
| [Four-point focus pulls](https://ira-koze.github.io/project-a7cii/#feature-cine-fiz-4-point-focus-sequencer) | Camera tested |
| [Extra autofocus spots](https://ira-koze.github.io/project-a7cii/#feature-real-spot-xs-xl-custom-af) | Software tested |
| [Autofocus presets](https://ira-koze.github.io/project-a7cii/#feature-af-pro-melanin-safe-ae) | Camera tested |
| [Face tracking and burst buffer](https://ira-koze.github.io/project-a7cii/#feature-face-only-video-af-and-burst-throttle) | Software tested |
| [Clean display and snap focus](https://ira-koze.github.io/project-a7cii/#feature-cinema-lab-pro-ai-uhdr-swipe) | Camera tested |
| [Manual lens presets](https://ira-koze.github.io/project-a7cii/#feature-vintage-manual-lens-bank) | Camera tested |
| [USB MIDI lens control](https://ira-koze.github.io/project-a7cii/#feature-midi-lens-control) | Software tested |

</details>

<details>
<summary><strong>Exposure, displays and monitoring</strong> (13)</summary>

| Feature | Testing |
| --- | --- |
| [Shutter angle and Cine EI](https://ira-koze.github.io/project-a7cii/#feature-shutter-angle-v22-true-cine-ei) | Camera tested |
| [Waveforms and false color](https://ira-koze.github.io/project-a7cii/#feature-zero-lag-60fps-scopes-auto-ettr) | Camera tested |
| [Frame matching and spot meter](https://ira-koze.github.io/project-a7cii/#feature-continuity-ghost-spot-ire) | Camera tested |
| [Frame guides and de-squeeze](https://ira-koze.github.io/project-a7cii/#feature-frame-guides-mattes-grids-desqueeze) | Camera tested |
| [Skin tone monitoring](https://ira-koze.github.io/project-a7cii/#feature-real-tone-melanin-cinema-lab) | Camera tested |
| [Camera status and level](https://ira-koze.github.io/project-a7cii/#feature-cinema-vitals-thermal-shield-look-forge-fcpxml) | Camera tested |
| [LCD color calibration](https://ira-koze.github.io/project-a7cii/#feature-rear-lcd-d65-calibration) | Camera tested |
| [Viewfinder switching](https://ira-koze.github.io/project-a7cii/#feature-evf-auto-debounce) | Camera tested |
| [Recording lights and display](https://ira-koze.github.io/project-a7cii/#feature-hardware-cinema-control) | Camera tested |
| [Vertical display](https://ira-koze.github.io/project-a7cii/#feature-vertical-display-and-ntsc-skip) | Camera tested |
| [Director’s Monitor](https://ira-koze.github.io/project-a7cii/#feature-directors-monitor-visual-setup-auto-restore) | Software tested |
| [Wireless video monitoring](https://ira-koze.github.io/project-a7cii/#feature-native-hw-srt-and-browser-monitor) | Camera tested |
| [Live 50/50 split-screen LUT compare](https://ira-koze.github.io/project-a7cii/#feature-live-split-screen-lut-compare) | Camera tested |

</details>

<details>
<summary><strong>Film looks and color</strong> (6)</summary>

| Feature | Testing |
| --- | --- |
| [Film looks for photos and video](https://ira-koze.github.io/project-a7cii/#feature-film-rolls-fl23-atomic-recipes) | Camera tested |
| [Live grain and halation](https://ira-koze.github.io/project-a7cii/#feature-live-neon-film-fx) | Camera tested |
| [Mist and color recipes](https://ira-koze.github.io/project-a7cii/#feature-beat-fuji-sooc-mist-chrome) | Camera tested |
| [Image texture profiles](https://ira-koze.github.io/project-a7cii/#feature-optical-cinema-textures) | Camera tested |
| [Monitor LUTs](https://ira-koze.github.io/project-a7cii/#feature-spectral-3d-mluts-16-slot-pool) | Camera tested |
| [Reference looks and VFX exports](https://ira-koze.github.io/project-a7cii/#feature-still-to-lut-wratten-bw-vfx-bridge) | Camera tested |

</details>

<details>
<summary><strong>Stills and RAW files</strong> (12)</summary>

| Feature | Testing |
| --- | --- |
| [Pre-capture](https://ira-koze.github.io/project-a7cii/#feature-native-precapture-timeshift) | Camera tested |
| [Custom crops and double exposure](https://ira-koze.github.io/project-a7cii/#feature-xpan-stills-double-exposure-dct-grain) | Camera tested |
| [Pixel Shift](https://ira-koze.github.io/project-a7cii/#feature-zero-nvram-pixel-shift) | Camera tested |
| [RAW stacking and CinemaDNG](https://ira-koze.github.io/project-a7cii/#feature-raw-nr-stack-and-cinemadng-14b) | Camera tested |
| [Macro and night photography](https://ira-koze.github.io/project-a7cii/#feature-astro-and-macro-lab) | Software tested |
| [Time-lapse and long exposures](https://ira-koze.github.io/project-a7cii/#feature-motion-and-time-lab) | Camera tested |
| [Automatic photo triggers](https://ira-koze.github.io/project-a7cii/#feature-field-auto-triggers) | Software tested |
| [Live Photos](https://ira-koze.github.io/project-a7cii/#feature-full-frame-apple-live-photo) | Camera tested |
| [Electronic shutter in AUTO mode](https://ira-koze.github.io/project-a7cii/#feature-auto-mode-electronic-shutter) | Camera tested |
| [Digital teleconverter (1.4× / 2.0× Step Crop)](https://ira-koze.github.io/project-a7cii/#feature-step-crop-digital-teleconverter) | Camera tested |
| [X-Half 2-in-1 Diptych & Analog Film Roll](https://ira-koze.github.io/project-a7cii/#feature-xhalf-diptych-analog-film-roll) | Software tested |
| [Ed25519 Capture Provenance Signing](https://ira-koze.github.io/project-a7cii/#feature-ed25519-capture-provenance) | Software tested |

</details>

<details>
<summary><strong>Audio, timecode and production</strong> (9)</summary>

| Feature | Testing |
| --- | --- |
| [Audio meters and timecode](https://ira-koze.github.io/project-a7cii/#feature-pro-audio-lab-smpte-ltc) | Camera tested |
| [USB-C microphone input](https://ira-koze.github.io/project-a7cii/#feature-usb-c-uac2-digital-mic) | Software tested |
| [Android wireless microphone](https://ira-koze.github.io/project-a7cii/#feature-camera-bt-wireless-mic) | Experimental |
| [Bluetooth headphone monitoring](https://ira-koze.github.io/project-a7cii/#feature-wireless-bt-a2dp-headphone-monitor) | Experimental |
| [Bluetooth earbud microphones](https://ira-koze.github.io/project-a7cii/#feature-bt-earbud-mic-airpods-xm5) | Experimental |
| [Timecode jam sync](https://ira-koze.github.io/project-a7cii/#feature-timecode-jam-sync) | Software tested |
| [QR timecode and slate sync](https://ira-koze.github.io/project-a7cii/#feature-optical-qr-sync-and-crew-qr) | Camera tested |
| [Timecode slate and SD test](https://ira-koze.github.io/project-a7cii/#feature-digital-tc-slate-sd-bench-shutter-guard) | Camera tested |
| [FreeD camera tracking](https://ira-koze.github.io/project-a7cii/#feature-freed-virtual-production) | Software tested |

</details>

<details>
<summary><strong>Setup, storage and remote control</strong> (13)</summary>

| Feature | Testing |
| --- | --- |
| [Cinema Lab menu](https://ira-koze.github.io/project-a7cii/#feature-cinema-lab-big6-main-ctrl-battery) | Camera tested |
| [Studio Hub and remote control](https://ira-koze.github.io/project-a7cii/#feature-studio-hub-6-app-ecosystem) | Camera tested |
| [Menu languages](https://ira-koze.github.io/project-a7cii/#feature-all-34-language-unlock-force-english) | Camera tested |
| [Session recovery](https://ira-koze.github.io/project-a7cii/#feature-suspend-to-ram-wake-heal-auto-restore) | Camera tested |
| [Studio Hub diagnostics](https://ira-koze.github.io/project-a7cii/#feature-forensics-doctor-fresh-setup-ci) | Camera tested |
| [SD card speed checks](https://ira-koze.github.io/project-a7cii/#feature-sd-v60-v90-speed-unlock) | Camera tested |
| [Post Bridge exports](https://ira-koze.github.io/project-a7cii/#feature-camera-to-timeline-post-bridge) | Camera tested |
| [SD card organizer](https://ira-koze.github.io/project-a7cii/#feature-clean-photos-videos-organizer) | Camera tested |
| [Remote control and snapshots](https://ira-koze.github.io/project-a7cii/#feature-sd-session-snapshot-2s-slate-mobile-remote) | Camera tested |
| [Wi-Fi gallery](https://ira-koze.github.io/project-a7cii/#feature-wifi-browser-gallery-lut-uploader) | Camera tested |
| [WebUSB loader](https://ira-koze.github.io/project-a7cii/#feature-webusb-browser-ram-loader) | Software tested |
| [Flagship Sleepers (PP7-PP9, SFTP & release lag)](https://ira-koze.github.io/project-a7cii/#feature-flagship-sleepers-pp789-sftp) | Software tested |
| [Camera Arcade](https://ira-koze.github.io/project-a7cii/#feature-camera-arcade-suite) | Camera tested |

</details>

## Two important limits

- **Full-frame 4K 50p/60p** · The on-camera result covers 16:9. Test a different crop independently before a shoot.
- **Pixel Shift** · 4-shot native `.ARW` capture with visible IBIS sensor stepping is confirmed on camera for PC merging. Test 16-shot sequences independently before a shoot.
- **Confirmed Ver. 2.01 hardware no-gos** · External 16-bit HDMI RAW ([silicon audit](HDMI_RAW_SILICON_AUDIT.md)) and physical E-mount focus-ring reversal ([silicon audit](FOCUS_RING_REV_AUDIT.md); external wheels use `midi_fiz_c2_v1` `FOCUS_INVERT=1`) are blocked in hardware/protocol on Ver. 2.01, so no fake stubs are shipped. Sony also stripped native `libmpr.so` Cache Rec ([silicon audit](CACHE_REC_SILICON_AUDIT.md)), which Wave 50 addresses with a custom 3–10s `.MOV` pre-record engine (`--cache-rec`).

[Camera controls](FIELD_GUIDE.md) · [Technical reports](RESEARCH.md) · [Hardware limits](https://ira-koze.github.io/project-a7cii/#limits) · [Catalog data](site/capabilities.json)
