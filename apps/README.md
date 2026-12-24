# Project a7C II (`ILCE-7CM2`, Ver. `2.01` · `v32.0`) — Cross-Platform Companion Apps & Studio Hub

Open-source companion apps and wire protocol documentation for configuring, verifying, and loading the **100% volatile RAM-only** Open Gate & Cinema Lab `v32.0` suite onto the Sony a7C II across **Windows, macOS, Linux, Android, iPadOS, and iOS**.

> **Zero Proprietary Sony Assets & Zero Flash Writes**
>
> - None of the apps in this directory contain Sony firmware, decryption keys, or compiled `.so` binaries. Users generate and verify their own local modules offline.
> - Every loader drives the exact same RAM-only USB Service Mode (`Senser`) protocol with zero NAND flash writes. Removing the NP-FZ100 battery for **10–15 seconds** returns executable camera memory to 100% stock.
> - Paid commercial licenses remain strictly excluded across all platforms.

---

## Directory Index (All 6 Companion Apps)

| Component | Target Platforms | Direct USB-C? | Entry Point / Highlights |
| --- | --- | :---: | --- |
| [**Cinema Lab Studio Hub `v32.0` (Flagship)**](studio_hub/) | Windows 10/11, macOS 12+, Linux | **Yes** (`libusb`) | [`launcher.py`](studio_hub/launcher.py) — **One-click standalone downloads on GitHub Releases** (`ProjectA7CII-StudioHub-v30.0-windows-x64.exe`, `Project-a7CII-Studio-Hub-macos-arm64.zip`, `a7cii-studio-hub-linux-x64` + `SHA256SUMS.txt` via [`release-studio-hub.yml`](../.github/workflows/release-studio-hub.yml)). Calm 5-view local manager (`127.0.0.1`, `X-Hub-Token` CSRF protection) with zero-terminal **1-Click `BODYDATA.DAT` Visual Setup Wizard** (`260` verified modules), **4s Zero-Click Battery-Swap Auto-Restore Watch**, **60fps Pure-Browser Director's Monitor** (live UVC/HDMI + Waveform/Parade/Vectorscope/EL Zone + 3D LUTs + Anamorphic De-Squeeze + Onion-Skin Wipe), **1-Click CinemaDNG 1.4 Packager & Verifier** in Post Bridge, **37 modular toggles** (adding Continuity Ghost / Spot IRE `G02 #15`, 2-Group 28-Tool Cinema Lab, `--lab-allfps` Unified All-FPS Open Gate + Universal Lab Wake-Heal), **Forensics Doctor** (13 sigs), `24` L36 telemetry checks, SSE logs, `640×480` screen grabber, and `.cube` 3D MLUT pusher ([`test_studio_hub.py`](studio_hub/test_studio_hub.py)). |
| [**Classic Desktop GUI Loader `v32.0`**](desktop/) | Windows 10/11, macOS 12+, Linux | **Yes** (`libusb`) | [`a7cii_loader_gui.py`](desktop/a7cii_loader_gui.py) (`tkinter`/`ttk`, zero UI pip installs), [`loader_model.py`](desktop/loader_model.py) (`v32.0` full 37-toggle + Wave 24–30 flag parity incl. `--lab-allfps` & `--no-ghost-overlay` + [`test_loader_model.py`](desktop/test_loader_model.py)), PyInstaller recipes [`build_windows.ps1`](desktop/build_windows.ps1) & [`build_macos.sh`](desktop/build_macos.sh). |
| [**Android USB-C OTG Field Loader `v32.0`**](android/) | Android 8+ (Unrooted) | **Yes** (`UsbManager`) | Native Kotlin + Jetpack Compose Material 3 app: [`SonyUsbTransport.kt`](android/app/src/main/java/org/a7ciiresearch/loader/usb/SonyUsbTransport.kt) (CBW/CSW + guarded Senser/Jiritsu + SHA-256 pinning), [`SuitePlan.kt`](android/app/src/main/java/org/a7ciiresearch/loader/model/SuitePlan.kt) (`v32.0` 37-toggle + Wave 24–30 flags incl. `--lab-allfps` & `--no-ghost-overlay`), [`MainActivity.kt`](android/app/src/main/java/org/a7ciiresearch/loader/ui/MainActivity.kt). |
| [**Android Bluetooth Wireless Mic Companion**](android-bt-mic/) | Android 8+ (Unrooted) | Wireless / Audio | Dedicated Android Bluetooth Classic SPP 48 kHz wireless mic (`BTM1`/`BTA1`, IMA-ADPCM/PCM16, soft-knee limiter, stale-bond heal) pairing bit-for-bit with Wave 28's relocated camera-side `--bt-mic` (`avcam_bt_audio_c2_v1` Page-0 `0x089020` / `BTAB 0x46BF00` + `bt_mic_c2_v1`, G02). |
| [**Local Wi-Fi USB Bridge `v3.2.0`**](bridge/) | macOS, Windows, Linux / **$15 Pi Zero 2 W** | **Yes** (Host USB) | [`bridge_server.py`](bridge/bridge_server.py) (`BRIDGE_VERSION = "3.2.0"`, localhost default, `--lan` opt-in, 256-bit Bearer token, `--auto-restore` / `--watch-auto-restore` USB plug-in volatile RAM profile watcher, `GET/POST /api/auto-restore` & `/api/profile`, full `v32.0` 37-toggle allowlist incl. `--lab-allfps`, live SSE & polling) + [`test_bridge_server.py`](bridge/test_bridge_server.py). |
| [**iOS / iPadOS SwiftUI Companion `v32.0`**](ios-companion/) | iPhone & iPad (iOS/iPadOS 16+) | Via Bridge *(see roadmap)* | [`A7CIICompanionApp.swift`](ios-companion/A7CIICompanionApp.swift) (dark cinema SwiftUI, QR/URI bridge pairing, full `v32.0` 37-module & Wave 30 toggles incl. `--lab-allfps`, Proxy-OFF callouts, live SSE progress, honest Apple sandbox & iPadOS `USBDriverKit` roadmap). |
| [**USB Wire Protocol Spec**](PROTOCOL_SPEC.md) | All implementers | Reference | Exact `054C:0E8A` MSC -> `054C:0336` Service Mode -> Jiritsu framing, chunked reader rule, status codes & mandatory transport guards. |
| [**Platform Matrix & Guide**](../docs/CROSS_PLATFORM_APPS.md) | Users & developers | Overview | Honest OS comparison (`Windows`, `macOS`, `Linux`, `Android`, `iPadOS`, `iOS`), field workflows & security model. |

---

## Wave 32 (`v32.0`) Supported Suite Modes & Exact Step Counts

- **Flagship NTSC (`--mode multi --lab-ff60p-2f`):** **`59` steps** with Proven `911 ms` Wake-Heal ON (`60` with `--no-wake-heal` or `--no-ghost-overlay` or `--no-raw-stack`, `58` with `--imola-master`, `59` with `--bt-mic`, `60` with `--imola-master --bt-mic`, `59` with `--af-spot --no-wake-heal`). Includes all **41 default-ON modular toggles** — adding Wave 30 **Continuity Ghost / Onion-Skin & Live Spot IRE Meter (`ghost_overlay_c2_v1`, G02 #15)**, **Overflow-Safe 2-Group 28-Tool Cinema Lab** (`G01 Cinema Lab: Video` 13 + `G02 Cinema Lab: Tools` 15 `<= 18`, 0 live-menu leaks), 14-Bit RAW Stack NR + CinemaDNG 1.4 Seq, menu-safe Motion & Astro Labs, Focus Rack 1:1 toast, relocated BT Mic cave (`0x089020` / `BTAB 0x46BF00`), 11-Stock Spectral 3D-MLUT v4, Live Film FX, Scopes v4.1 (`scope_dmm_yield`), `>3×` faster `61 KB` bulk Film Rolls, Cinema Textures, Universal AF Limiter A–B, Digital TC Slate + SD Speed Bench, Rear LCD D65 Cal, Smart V30+ SD Unlock, Native CP Pre-Capture, EVF Debounce, and Zero-NVRAM Pixel Shift.
- **Flagship PAL (`--mode multi --pal`):** **`59` steps** with Proven PAL Wake-Heal ON (`58` with `--imola-master`, `59` with `--bt-mic`, `60` with `--no-wake-heal`).
- **Wave 30 Unified All-FPS Open Gate (`menus-only --lab-allfps`):** **`51` steps** with Universal Lab Wake-Heal ON (`50` with `--no-wake-heal`).
- **Lab Wake-Heal Silicon Modes (`menus-only --lab-og1080-120p`, `--lab-og30p-4k`, `--lab-scope30p-12b`, `--lab-og1080-hfr`, `--pal --lab-gate3-pal50`):** **`46` steps** with Lab Wake-Heal ON (`45` with `--no-wake-heal`).
- **Other Lab Modes (`menus-only --lab-scope120p`, `menus-only --highfps-scope`):** **`45` steps**.
- **Base `menus-only`:** **`41` steps** (`42` with `--imola-master`, `43` with `--bt-mic`).
- **Single-Res Open Gate (`4k`, `5.7k`, `6.9k`, `6.1k`, `6.5k`, `5.7k-4x3`):** **`49` steps**.
- **`shutter-only`:** **`1` step**.
- **Read-Only Telemetry (`--telemetry all`):** **`30` L36 checks** (zero RAM writes).

---

## Quick Verification Commands (Offline, Zero USB)

```bash
# Flagship Cinema Lab Studio Hub v30.0 full REST/SSE/CSRF + Setup Wizard + Watch + CinemaDNG + Doctor + LUT Lab + Post Bridge + 0-leak test suite
python -B apps/studio_hub/test_studio_hub.py

# Launch Cinema Lab Studio Hub v30.0 (Windows / macOS / Linux)
python -B apps/studio_hub/launcher.py

# Classic Desktop core model v30.0 unit tests
python -B -m unittest discover -s apps/desktop -p "test_*.py" -v

# Local USB Bridge v3.0.0 security, allowlist, auto-restore & SSE unit tests
python -B -m unittest discover -s apps/bridge -p "test_*.py" -v
```
