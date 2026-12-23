# Project a7C II (`ILCE-7CM2`, Ver. `2.01` · `v28.0`) — Cross-Platform Companion Apps & Studio Hub

Open-source companion apps and wire protocol documentation for configuring, verifying, and loading the **100% volatile RAM-only** Open Gate & Cinema Lab `v28.0` suite onto the Sony a7C II across **Windows, macOS, Linux, Android, iPadOS, and iOS**.

> **Zero Proprietary Sony Assets & Zero Flash Writes**
>
> - None of the apps in this directory contain Sony firmware, decryption keys, or compiled `.so` binaries. Users generate and verify their own local modules offline.
> - Every loader drives the exact same RAM-only USB Service Mode (`Senser`) protocol with zero NAND flash writes. Removing the NP-FZ100 battery for **10–15 seconds** returns executable camera memory to 100% stock.
> - Paid commercial licenses remain strictly excluded across all platforms.

---

## Directory Index (All 6 Companion Apps)

| Component | Target Platforms | Direct USB-C? | Entry Point / Highlights |
| --- | --- | :---: | --- |
| [**Cinema Lab Studio Hub `v28.0` (Flagship)**](studio_hub/) | Windows 10/11, macOS 12+, Linux | **Yes** (`libusb`) | [`launcher.py`](studio_hub/launcher.py) — **One-click standalone downloads on GitHub Releases** (`ProjectA7CII-StudioHub-v28.0-windows-x64.exe`, `Project-a7CII-Studio-Hub-macos-arm64.zip`, `a7cii-studio-hub-linux-x64` + `SHA256SUMS.txt` via [`release-studio-hub.yml`](../.github/workflows/release-studio-hub.yml)). Calm 5-view local manager (`127.0.0.1`, `X-Hub-Token` CSRF protection), live USB state polling (`054C:0E8A` / `054C:0336`), **36 modular toggles** (adding 14-Bit RAW Stack NR -> DNG `raw_stack_c2_v1`, 2-Group 27-Tool Cinema Lab, opt-in `--lab-og1080-120p`, relocated `--bt-mic`, `--imola-master`), **Forensics Doctor** (13-signature log diagnostics incl. `PREFLIGHT_SITE_MISMATCH` + forced PII redaction), **Spectral LUT Lab v28** (11 recipes, 17³/33³/65³ + DaVinci/FCP/Premiere **Post Bridge**), **SD Profile Auto-Restore** (`0` NAND writes), **Proven `911 ms` Wake-Heal** (default ON), `23` L36 telemetry checks, SSE logs, `640×480` screen grabber, and `.cube` 3D MLUT pusher ([`test_studio_hub.py`](studio_hub/test_studio_hub.py)). |
| [**Classic Desktop GUI Loader `v28.0`**](desktop/) | Windows 10/11, macOS 12+, Linux | **Yes** (`libusb`) | [`a7cii_loader_gui.py`](desktop/a7cii_loader_gui.py) (`tkinter`/`ttk`, zero UI pip installs), [`loader_model.py`](desktop/loader_model.py) (`v28.0` full 36-toggle + Wave 24–28 flag parity incl. `--lab-og1080-120p` & `--no-raw-stack` + [`test_loader_model.py`](desktop/test_loader_model.py)), PyInstaller recipes [`build_windows.ps1`](desktop/build_windows.ps1) & [`build_macos.sh`](desktop/build_macos.sh). |
| [**Android USB-C OTG Field Loader `v28.0`**](android/) | Android 8+ (Unrooted) | **Yes** (`UsbManager`) | Native Kotlin + Jetpack Compose Material 3 app: [`SonyUsbTransport.kt`](android/app/src/main/java/org/a7ciiresearch/loader/usb/SonyUsbTransport.kt) (CBW/CSW + guarded Senser/Jiritsu + SHA-256 pinning), [`SuitePlan.kt`](android/app/src/main/java/org/a7ciiresearch/loader/model/SuitePlan.kt) (`v28.0` 36-toggle + Wave 24–28 flags incl. `--lab-og1080-120p` & `--no-raw-stack`), [`MainActivity.kt`](android/app/src/main/java/org/a7ciiresearch/loader/ui/MainActivity.kt). |
| [**Android Bluetooth Wireless Mic Companion**](android-bt-mic/) | Android 8+ (Unrooted) | Wireless / Audio | Dedicated Android Bluetooth Classic SPP 48 kHz wireless mic (`BTM1`/`BTA1`, IMA-ADPCM/PCM16, soft-knee limiter, stale-bond heal) pairing bit-for-bit with Wave 28's relocated camera-side `--bt-mic` (`avcam_bt_audio_c2_v1` Page-0 `0x089020` / `BTAB 0x46BF00` + `bt_mic_c2_v1`, G02). |
| [**Local Wi-Fi USB Bridge `v2.8.0`**](bridge/) | macOS, Windows, Linux / **$15 Pi Zero 2 W** | **Yes** (Host USB) | [`bridge_server.py`](bridge/bridge_server.py) (`BRIDGE_VERSION = "2.8.0"`, localhost default, `--lan` opt-in, 256-bit Bearer token, `--auto-restore` / `--watch-auto-restore` USB plug-in volatile RAM profile watcher, `GET/POST /api/auto-restore` & `/api/profile`, full `v28.0` 36-toggle allowlist, live SSE & polling) + [`test_bridge_server.py`](bridge/test_bridge_server.py). |
| [**iOS / iPadOS SwiftUI Companion `v28.0`**](ios-companion/) | iPhone & iPad (iOS/iPadOS 16+) | Via Bridge *(see roadmap)* | [`A7CIICompanionApp.swift`](ios-companion/A7CIICompanionApp.swift) (dark cinema SwiftUI, QR/URI bridge pairing, full `v28.0` 36-module & Wave 28 toggles, Proxy-OFF callouts, live SSE progress, honest Apple sandbox & iPadOS `USBDriverKit` roadmap). |
| [**USB Wire Protocol Spec**](PROTOCOL_SPEC.md) | All implementers | Reference | Exact `054C:0E8A` MSC -> `054C:0336` Service Mode -> Jiritsu framing, chunked reader rule, status codes & mandatory transport guards. |
| [**Platform Matrix & Guide**](../docs/CROSS_PLATFORM_APPS.md) | Users & developers | Overview | Honest OS comparison (`Windows`, `macOS`, `Linux`, `Android`, `iPadOS`, `iOS`), field workflows & security model. |

---

## Wave 28 (`v28.0`) Supported Suite Modes & Exact Step Counts

- **Flagship NTSC (`--mode multi --lab-ff60p-2f`):** **`52` steps** with Proven `911 ms` Wake-Heal ON (`51` with `--no-wake-heal` or `--no-raw-stack`, `53` with `--imola-master`, `54` with `--bt-mic`, `55` with `--imola-master --bt-mic`, `54` with `--af-spot --no-wake-heal`). Includes all **36 default-ON modular toggles** — adding Wave 28 **14-Bit Computational RAW Stack NR -> DNG (`raw_stack_c2_v1`, G02 #14)**, **Overflow-Safe 2-Group 27-Tool Cinema Lab** (`G01 Cinema Lab: Video` 13 + `G02 Cinema Lab: Tools` 14 `<= 18`), menu-safe Motion & Astro Labs, Focus Rack 1:1 toast, relocated BT Mic cave (`0x089020` / `BTAB 0x46BF00`), 11-Stock Spectral 3D-MLUT v4, Live Film FX, Scopes v4.1 (`scope_dmm_yield`), `>3×` faster `61 KB` bulk Film Rolls, Cinema Textures, Universal AF Limiter A–B, Digital TC Slate + SD Speed Bench, Rear LCD D65 Cal, Smart V30+ SD Unlock, Native CP Pre-Capture, EVF Debounce, and Zero-NVRAM Pixel Shift.
- **Flagship PAL (`--mode multi --pal`):** **`52` steps** with Proven PAL Wake-Heal ON (`53` with `--imola-master`, `54` with `--bt-mic`, `51` with `--no-wake-heal`).
- **Wave 28 & Silicon Lab Modes (`menus-only --lab-og1080-120p`, `menus-only --lab-og30p-4k`, `menus-only --lab-scope30p-12b`, `menus-only --lab-og1080-hfr`, `menus-only --pal --lab-gate3-pal50`, `menus-only --lab-scope120p`, `menus-only --highfps-scope`):** **`44` steps**.
- **Base `menus-only`:** **`40` steps** (`41` with `--imola-master`, `42` with `--bt-mic`).
- **Single-Res Open Gate (`4k`, `5.7k`, `6.9k`, `6.1k`, `6.5k`, `5.7k-4x3`):** **`48` steps**.
- **`shutter-only`:** **`1` step**.
- **Read-Only Telemetry (`--telemetry all`):** **`23` L36 checks** (zero RAM writes).

---

## Quick Verification Commands (Offline, Zero USB)

```bash
# Flagship Cinema Lab Studio Hub v28.0 full REST/SSE/CSRF + Doctor + LUT Lab + Post Bridge + Profile + 0-leak test suite
python -B apps/studio_hub/test_studio_hub.py

# Launch Cinema Lab Studio Hub v28.0 (Windows / macOS / Linux)
python -B apps/studio_hub/launcher.py

# Classic Desktop core model v28.0 unit tests
python -B -m unittest discover -s apps/desktop -p "test_*.py" -v

# Local USB Bridge v2.8.0 security, allowlist, auto-restore & SSE unit tests
python -B -m unittest discover -s apps/bridge -p "test_*.py" -v
```
