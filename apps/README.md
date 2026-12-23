# Project a7C II (`ILCE-7CM2`, Ver. `2.01`) — Cross-Platform Companion Apps & Studio Hub

Open-source companion apps and wire protocol documentation for configuring, verifying, and loading the **100% volatile RAM-only** Open Gate & Cinema Lab suite onto the Sony a7C II across **Windows, macOS, Linux, Android, iPadOS, and iOS**.

> **Zero Proprietary Sony Assets & Zero Flash Writes**
>
> - None of the apps in this directory contain Sony firmware, decryption keys, or compiled `.so` binaries. Users generate and verify their own local modules offline.
> - Every app drives the exact same RAM-only USB Service Mode (`Senser`) protocol with zero NAND flash writes. Removing the NP-FZ100 battery for **10–15 seconds** returns executable camera memory to 100% stock.
> - Paid commercial licenses (`LICENSE_TYPE_*`) remain strictly excluded across all platforms.

---

## Directory Index

| Component | Target Platforms | Direct USB-C? | Entry Point / Highlights |
| --- | --- | :---: | --- |
| [**Cinema Lab Studio Hub (Flagship)**](studio_hub/) | Windows 10/11, macOS 12+, Linux | **Yes** (`libusb`) | [`launcher.py`](studio_hub/launcher.py) — Zero-external-dependency local web/desktop manager (`127.0.0.1`, `X-Hub-Token` CSRF protection), live Sony USB state polling (`054C:0E8A` / `054C:0336`), 33 modular toggles + presets + opt-in `--tune-grain`, **Silicon-Proven No-Battery-Pull Suspend-to-RAM CP Wake-Heal (`911 ms`, default ON; `--no-wake-heal` opt-out)**, synced PowerShell/POSIX CLI box, SSE terminal logs, `640×480` screen grabber, and drag-and-drop `17³`/`33³` `.cube` 3D MLUT USB pusher ([`test_studio_hub.py`](studio_hub/test_studio_hub.py)). |
| [**Classic Desktop GUI Loader**](desktop/) | Windows 10/11, macOS 12+, Linux | **Yes** (`libusb`) | [`a7cii_loader_gui.py`](desktop/a7cii_loader_gui.py) (`tkinter`/`ttk`, zero UI pip installs), [`loader_model.py`](desktop/loader_model.py) (+ [`test_loader_model.py`](desktop/test_loader_model.py)), PyInstaller recipes [`build_windows.ps1`](desktop/build_windows.ps1) & [`build_macos.sh`](desktop/build_macos.sh). |
| [**Android USB-C OTG App**](android/) | Android 8+ (Unrooted) | **Yes** (`UsbManager`) | Native Kotlin + Jetpack Compose Material 3 app: [`SonyUsbTransport.kt`](android/app/src/main/java/org/a7ciiresearch/loader/usb/SonyUsbTransport.kt) (CBW/CSW + guarded Senser/Jiritsu + SHA-256 pinning), [`SuitePlan.kt`](android/app/src/main/java/org/a7ciiresearch/loader/model/SuitePlan.kt), [`MainActivity.kt`](android/app/src/main/java/org/a7ciiresearch/loader/ui/MainActivity.kt). |
| [**Local Wi-Fi USB Bridge**](bridge/) | macOS, Windows, Linux / **$15 Pi Zero 2 W** | **Yes** (Host USB) | [`bridge_server.py`](bridge/bridge_server.py) (localhost default, `--lan` opt-in, 256-bit Bearer token, strict flag allowlist, live SSE & polling) + [`test_bridge_server.py`](bridge/test_bridge_server.py). |
| [**iOS / iPadOS SwiftUI App**](ios-companion/) | iPhone & iPad (iOS/iPadOS 16+) | Via Bridge *(see roadmap)* | [`A7CIICompanionApp.swift`](ios-companion/A7CIICompanionApp.swift) (dark cinema SwiftUI, QR/URI bridge pairing, live SSE progress, honest Apple sandbox & iPadOS `USBDriverKit` roadmap). |
| [**USB Wire Protocol Spec**](PROTOCOL_SPEC.md) | All implementers | Reference | Exact `054C:0E8A` MSC -> `054C:0336` Service Mode -> Jiritsu framing, chunked reader rule, status codes & mandatory transport guards. |
| [**Platform Matrix & Guide**](../docs/CROSS_PLATFORM_APPS.md) | Users & developers | Overview | Honest OS comparison (`Windows`, `macOS`, `Linux`, `Android`, `iPadOS`, `iOS`), field workflows & security model. |

---

## Supported Suite Modes

- **`multi` (Featured Default — Cinema Flagship):** Live In-Camera 6-Mode Open Gate & CinemaScope Switcher (`Off 16:9 / 4K 3:2 / 4K 2.4:1 / 5.7K 3:2 / 5.7K 2.4:1 / 6.9K 2.4:1`), Gate 2G v2 100% FF 4K 50p/60p (`--lab-ff60p-2f`), 23-child Cinema Lab, ARRI-Style Optical Cinema Textures (`#21`), Astro & Macro Lab (`#22`: `>30s` Bulb, Optical Focus Stacker & 650 nm Star HFR), Universal AF Limiter A–B, Digital TC Slate + SD Speed Bench + Shutter-Close Guard, Rear LCD D65 Cal, Smart V30+ SD Unlock, Native CP Pre-Capture, EVF Debounce, Zero-NVRAM Pixel Shift, and Proven `911 ms` Wake-Heal (default ON; `--no-wake-heal` opt-out — 49 steps in one USB session, 50 with opt-in `--tune-grain`).
- **`4k`**, **`5.7k`**, **`6.9k`**, **`6.1k` (PAL)**, **`6.5k` (PAL)**, **`5.7k-4x3` (PAL)**, **`menus-only`**, **`shutter-only`**.

---

## Quick Verification Commands (Offline, Zero USB)

```bash
# Flagship Cinema Lab Studio Hub full REST/SSE/CSRF + 0-leak test suite
python -B apps/studio_hub/test_studio_hub.py

# Launch Cinema Lab Studio Hub (Windows / macOS / Linux)
python -B apps/studio_hub/launcher.py

# Classic Desktop core model unit tests
python -B -m unittest discover -s apps/desktop -p "test_*.py" -v

# Local USB Bridge security, allowlist & SSE unit tests
python -B -m unittest discover -s apps/bridge -p "test_*.py" -v
```
