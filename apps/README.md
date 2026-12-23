# Project a7C II (`ILCE-7CM2`, Ver. `2.01` · `v27.0`) — Cross-Platform Companion Apps & Studio Hub

Open-source companion apps and wire protocol documentation for configuring, verifying, and loading the **100% volatile RAM-only** Open Gate & Cinema Lab `v27.0` suite onto the Sony a7C II across **Windows, macOS, Linux, Android, iPadOS, and iOS**.

> **Zero Proprietary Sony Assets & Zero Flash Writes**
>
> - None of the apps in this directory contain Sony firmware, decryption keys, or compiled `.so` binaries. Users generate and verify their own local modules offline.
> - Every loader drives the exact same RAM-only USB Service Mode (`Senser`) protocol with zero NAND flash writes. Removing the NP-FZ100 battery for **10–15 seconds** returns executable camera memory to 100% stock.
> - Paid commercial licenses remain strictly excluded across all platforms.

---

## Directory Index (All 6 Companion Apps)

| Component | Target Platforms | Direct USB-C? | Entry Point / Highlights |
| --- | --- | :---: | --- |
| [**Cinema Lab Studio Hub `v27.0` (Flagship)**](studio_hub/) | Windows 10/11, macOS 12+, Linux | **Yes** (`libusb`) | [`launcher.py`](studio_hub/launcher.py) — **One-click standalone downloads on GitHub Releases** (`a7cii-studio-hub-windows-x64.exe`, `Project-a7CII-Studio-Hub-macos-arm64.zip`, `a7cii-studio-hub-linux-x64` + `SHA256SUMS.txt` via [`release-studio-hub.yml`](../.github/workflows/release-studio-hub.yml)). Zero-external-dependency local manager (`127.0.0.1`, `X-Hub-Token` CSRF protection), live USB state polling (`054C:0E8A` / `054C:0336`), **35 modular toggles** (adding Motion & Time Lab `motion_lab` + 11-Stock Spectral 3D-MLUT v4 + opt-in `--imola-master`, `--bt-mic`, `--lab-og30p-4k`, `--lab-scope30p-12b`), **Forensics Doctor** (12-signature log diagnostics + forced PII redaction), **Spectral LUT Lab**, **First-Run Workspace Setup Card**, **Proven `911 ms` Wake-Heal** (default ON; `--no-wake-heal` opt-out), `22` L36 telemetry checks, SSE logs, `640×480` screen grabber, and drag-and-drop `.cube` 3D MLUT pusher ([`test_studio_hub.py`](studio_hub/test_studio_hub.py)). |
| [**Classic Desktop GUI Loader `v27.0`**](desktop/) | Windows 10/11, macOS 12+, Linux | **Yes** (`libusb`) | [`a7cii_loader_gui.py`](desktop/a7cii_loader_gui.py) (`tkinter`/`ttk`, zero UI pip installs), [`loader_model.py`](desktop/loader_model.py) (`v27.0` full 35-toggle + Wave 24–27 flag parity + [`test_loader_model.py`](desktop/test_loader_model.py)), PyInstaller recipes [`build_windows.ps1`](desktop/build_windows.ps1) & [`build_macos.sh`](desktop/build_macos.sh). |
| [**Android USB-C OTG Field Loader `v27.0`**](android/) | Android 8+ (Unrooted) | **Yes** (`UsbManager`) | Native Kotlin + Jetpack Compose Material 3 app: [`SonyUsbTransport.kt`](android/app/src/main/java/org/a7ciiresearch/loader/usb/SonyUsbTransport.kt) (CBW/CSW + guarded Senser/Jiritsu + SHA-256 pinning), [`SuitePlan.kt`](android/app/src/main/java/org/a7ciiresearch/loader/model/SuitePlan.kt) (`v27.0` 35-toggle + Wave 24–27 flags + Proxy-OFF safety hints), [`MainActivity.kt`](android/app/src/main/java/org/a7ciiresearch/loader/ui/MainActivity.kt). |
| [**Android Bluetooth Wireless Mic Companion**](android-bt-mic/) | Android 8+ (Unrooted) | Wireless / Audio | Dedicated Android Bluetooth Classic SPP 48 kHz wireless mic (`BTM1`/`BTA1`, IMA-ADPCM/PCM16, soft-knee limiter, stale-bond heal) pairing bit-for-bit with Wave 27's opt-in camera-side `--bt-mic` (`avcam_bt_audio_c2_v1` + `bt_mic_c2_v1`, Slot #24). |
| [**Local Wi-Fi USB Bridge `v2.7.0`**](bridge/) | macOS, Windows, Linux / **$15 Pi Zero 2 W** | **Yes** (Host USB) | [`bridge_server.py`](bridge/bridge_server.py) (`BRIDGE_VERSION = "2.7.0"`, localhost default, `--lan` opt-in, 256-bit Bearer token, full `v27.0` allowlist & conflict validation, live SSE & polling) + [`test_bridge_server.py`](bridge/test_bridge_server.py). |
| [**iOS / iPadOS SwiftUI Companion `v27.0`**](ios-companion/) | iPhone & iPad (iOS/iPadOS 16+) | Via Bridge *(see roadmap)* | [`A7CIICompanionApp.swift`](ios-companion/A7CIICompanionApp.swift) (dark cinema SwiftUI, QR/URI bridge pairing, full `v27.0` 35-module & Wave 27 toggles, Proxy-OFF callouts, live SSE progress, honest Apple sandbox & iPadOS `USBDriverKit` roadmap). |
| [**USB Wire Protocol Spec**](PROTOCOL_SPEC.md) | All implementers | Reference | Exact `054C:0E8A` MSC -> `054C:0336` Service Mode -> Jiritsu framing, chunked reader rule, status codes & mandatory transport guards. |
| [**Platform Matrix & Guide**](../docs/CROSS_PLATFORM_APPS.md) | Users & developers | Overview | Honest OS comparison (`Windows`, `macOS`, `Linux`, `Android`, `iPadOS`, `iOS`), field workflows & security model. |

---

## Wave 27 (`v27.0`) Supported Suite Modes & Exact Step Counts

- **Flagship NTSC (`--mode multi --lab-ff60p-2f`):** **`51` steps** with Proven `911 ms` Wake-Heal ON (`50` with `--no-wake-heal`, `52` with `--imola-master`, `53` with `--bt-mic`, `54` with `--imola-master --bt-mic`, `53` with `--af-spot --no-wake-heal`). Includes all **35 default-ON modular toggles** — adding Wave 27 **Motion & Time Lab (`motion_lab_c2_v1`, Slot #25)**, **11-Stock Spectral 3D-MLUT v4**, **26-item Cinema Lab hub**, Live Film FX (`film_fx_live_c2_v1`), Scopes v4.1 (`scope_dmm_yield`), `>3×` faster `61 KB` bulk Film Rolls, ARRI-Style Cinema Textures, Astro & Macro Lab, Universal AF Limiter A–B, Digital TC Slate + SD Speed Bench, Rear LCD D65 Cal, Smart V30+ SD Unlock, Native CP Pre-Capture, EVF Debounce, and Zero-NVRAM Pixel Shift.
- **Flagship PAL (`--mode multi --pal`):** **`51` steps** with Proven PAL Wake-Heal ON (`52` with `--imola-master`, `53` with `--bt-mic`, `50` with `--no-wake-heal`).
- **Wave 27 & Silicon Lab Modes (`menus-only --lab-og30p-4k`, `menus-only --lab-scope30p-12b`, `menus-only --lab-og1080-hfr`, `menus-only --pal --lab-gate3-pal50`, `menus-only --lab-scope120p`, `menus-only --highfps-scope`):** **`43` steps**.
- **Base `menus-only`:** **`39` steps** (`40` with `--imola-master`, `41` with `--bt-mic`).
- **Single-Res Open Gate (`4k`, `5.7k`, `6.9k`, `6.1k`, `6.5k`, `5.7k-4x3`):** **`47` steps**.
- **`shutter-only`:** **`1` step**.
- **Read-Only Telemetry (`--telemetry all`):** **`22` L36 checks** (zero RAM writes).

---

## Quick Verification Commands (Offline, Zero USB)

```bash
# Flagship Cinema Lab Studio Hub v27.0 full REST/SSE/CSRF + Doctor + LUT Lab + 0-leak test suite
python -B apps/studio_hub/test_studio_hub.py

# Launch Cinema Lab Studio Hub v27.0 (Windows / macOS / Linux)
python -B apps/studio_hub/launcher.py

# Classic Desktop core model v27.0 unit tests
python -B -m unittest discover -s apps/desktop -p "test_*.py" -v

# Local USB Bridge v2.7.0 security, allowlist & SSE unit tests
python -B -m unittest discover -s apps/bridge -p "test_*.py" -v
```
