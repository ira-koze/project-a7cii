# Cross-Platform Companion Apps & Field Deployment Guide

This guide documents how the **Sony a7C II (`ILCE-7CM2`, Ver. `2.01`)** volatile RAM-only Cinema & Open Gate loader runs across **Windows, macOS, Linux, Android, iPadOS, and iOS** — with complete technical honesty about each operating system's USB kernel and sandbox rules.

> **Core Safety Guarantee (All Platforms)**
>
> - **100% Volatile RAM-Only:** Every platform drives the exact same one-session USB Service Mode (`Senser`) protocol with zero NAND flash writes. Removing the NP-FZ100 battery for **10–15 seconds** returns executable camera memory to 100% stock.
> - **Zero Proprietary Sony Blobs Distributed:** None of the companion apps bundle Sony firmware, decryption keys, or prebuilt `.so` payloads. Users compile and verify their own local modules from official firmware offline and supply them locally (with mandatory SHA-256 verification before every transfer).
> - **Zero Commercial License / DRM Bypasses:** Paid Sony commercial licenses (`LICENSE_TYPE_*`) remain strictly excluded on every platform.

---

## 1. Honest Platform Matrix

| Platform | Direct USB-C to Camera? | Transport / Driver Stack | Admin / Special Setup Required? | Field Portability | Companion App in Repo |
| --- | :---: | --- | --- | --- | --- |
| **Windows 10 / 11** | **Yes (Native)** | `libusb` + `libusb-win32` (`libusb0`) or WinUSB via Zadig | One-time **Zadig** driver install for `054C:0E8A` (Mass Storage) and `054C:0336` (Service Mode) | Laptop / Tablet PC | [`apps/desktop/`](../apps/desktop/) |
| **macOS 12+ (Apple Silicon & Intel)** | **Yes (Native)** | `libusb` (`brew install libusb` or `libusb-package` wheel) + `diskutil unmountDisk` + kernel driver detach | **Zero Zadig.** Requires `sudo` / admin prompt once per apply to unmount SD card and detach `IOUSBMassStorageDriver` | MacBook / Mac mini | [`apps/desktop/`](../apps/desktop/) |
| **Linux (x86_64 & ARM64 / Raspberry Pi)** | **Yes (Native)** | `libusb-1.0` (`libusb-1.0-0`) + `umount` + `detach_kernel_driver(0)` | `sudo` or udev rules for `VID 054C` | Laptop / **$15 Pi Zero 2 W** | [`apps/desktop/`](../apps/desktop/) & [`apps/bridge/`](../apps/bridge/) |
| **Android 8+ (Unrooted)** | **Yes (Native USB-C OTG!)** | `android.hardware.usb.UsbManager` + `claimInterface(..., force=true)` + `bulkTransfer` / `controlTransfer` | **Zero root, zero driver install.** Standard Android USB permission dialog for `054C:0E8A` & `054C:0336` | **Pocket phone + USB-C cable (~15s apply!)** | [`apps/android/`](../apps/android/) |
| **iPadOS 16+ (USB-C iPad)** | **Only via Entitled `USBDriverKit` (Not Raw Userland)** | Today: SwiftUI Companion -> Local Wi-Fi USB Bridge. Roadmap: Apple-entitled `USBDriverKit` `.dext` (`com.apple.developer.driverkit.transport.usb`) | Apple Developer account + explicit Apple approval of `USBDriverKit` USB Vendor entitlement (cannot run unsigned/sideloaded freely) | iPad + Bridge (Mac/Win/Pi Zero 2 W) | [`apps/ios-companion/`](../apps/ios-companion/) + [`apps/bridge/`](../apps/bridge/) |
| **iOS (Unjailbroken iPhone)** | **No (Apple Sandbox Limit)** | Native SwiftUI Companion App over local Wi-Fi / Personal Hotspot -> Local HTTP+SSE USB Bridge | **Zero jailbreak.** Pairs via one-time Bearer token / QR code to Mac, Windows, or pocket Raspberry Pi Zero 2 W bridge | iPhone + **$15 Pocket Pi Zero 2 W** or laptop | [`apps/ios-companion/`](../apps/ios-companion/) + [`apps/bridge/`](../apps/bridge/) |

---

## 2. Why Each Platform Works the Way It Does

### Windows (Direct Native USB)
Windows binds `USBSTOR.SYS` to the camera in Mass Storage mode (`054C:0E8A`), and shows an unclaimed device when the camera re-enumerates into Sony Service Mode (`054C:0336`).
- Installing `libusb-win32` (`libusb0`) via **Zadig** replaces `USBSTOR` so `pyusb`/`libusb` can issue raw Bulk transfers and Vendor Control transfers (`0x37FF`/`0xD7AA`).
- While `libusb0` is active on `054C:0E8A`, Windows Explorer intentionally shows no drive letter and the camera LCD reads *"Check the connected device"* — this is normal.
- Our desktop GUI ([`apps/desktop/a7cii_loader_gui.py`](../apps/desktop/a7cii_loader_gui.py)) auto-detects both `054C:0E8A` and `054C:0336` via Windows PnP (`Win32_PnPEntity`) and runs the full one-session loader with live step progress.

### macOS (Direct Native USB — Zero Zadig!)
macOS ships `IOUSBMassStorageDriver` in-kernel and allows `libusb` to detach it cleanly **without** installing third-party kexts or Zadig drivers:
1. Locate the camera and its attached SD card BSD disk (e.g., `disk4`) via `ioreg -a -r -c IOUSBHostDevice -l`.
2. Safely unmount (do **not** eject) the memory card with `diskutil unmountDisk /dev/disk4` so Finder/Photos cannot cut off any writes.
3. Detach `IOUSBMassStorageDriver` on interface `0` via `libusb` (`detach_kernel_driver(0)`, requires `sudo`/admin elevation on macOS).
4. Execute the MSC -> Service Mode (`054C:0336`) switch and complete all suite steps in one USB session.
- The exact same desktop GUI ([`apps/desktop/a7cii_loader_gui.py`](../apps/desktop/a7cii_loader_gui.py)) runs natively on macOS using Python's built-in `tkinter`/`ttk` and can be packaged into a standalone `.app` bundle via [`apps/desktop/build_macos.sh`](../apps/desktop/build_macos.sh).

### Android (Direct Native USB-C OTG — Best Field Experience!)
Modern unrooted Android phones expose full USB Host Mode (`android.hardware.usb.UsbManager`) to normal userland apps:
- Declaring `VID 0x054C` + `PID 0x0E8A` and `PID 0x0336` in [`sony_usb_device_filter.xml`](../apps/android/app/src/main/res/xml/sony_usb_device_filter.xml) lets Android prompt the user with a standard system USB permission dialog as soon as the USB-C cable is plugged in.
- Calling `UsbDeviceConnection.claimInterface(iface, true)` asks Android's kernel to release the Mass Storage driver for interface 0 — **no root required**.
- `UsbDeviceConnection.bulkTransfer(...)` and `UsbDeviceConnection.controlTransfer(...)` implement Bulk-Only Transport (CBW/CSW), `START_SENSER` / `STOP_SENSER`, and `PFUNC_ADJUST` (`0x40`) Jiritsu framing directly over a single USB-C-to-USB-C cable in the field (~15 seconds total).
- Locally compiled & verified `.so` modules are loaded by the user via Android Storage Access Framework (`ACTION_OPEN_DOCUMENT_TREE`) and SHA-256-verified before every transfer.

### iOS & iPadOS (100% Honest Apple Sandbox Architecture)
We will not make false promises about raw USB on unjailbroken iPhones:
- **Why unjailbroken iPhone cannot do direct USB Service Mode:** iOS does not ship `libusb`, does not allow apps to issue arbitrary USB Vendor Control transfers (`bmRequestType = 0x43`) or raw SCSI Bulk-Only Transport CBW/CSW commands over USB-C, and restricts `ExternalAccessory` to MFi-licensed hardware. `ImageCaptureCore` only exposes PTP/MTP photo import, never raw vendor-specific interfaces (`bInterfaceClass = 0xFF`, `PID 0x0336`).
- **How our iOS/iPadOS solution works today (Zero Jailbreak):**
  1. Run [`apps/bridge/bridge_server.py`](../apps/bridge/bridge_server.py) on **Mac, Windows, or a $15 pocket Raspberry Pi Zero 2 W** connected to the a7C II over USB-C.
  2. Connect the iPhone/iPad over local Wi-Fi or the phone's own Personal Hotspot.
  3. Open the native SwiftUI companion app ([`apps/ios-companion/A7CIICompanionApp.swift`](../apps/ios-companion/A7CIICompanionApp.swift)), scan or paste the per-session Bearer pairing token, choose your Open Gate / Cinema Suite configuration, and tap **Simulate** or **Apply Live** with real-time SSE step progress.
- **iPadOS 16+ `USBDriverKit` Roadmap:**
  - Apple added `DriverKit` / `USBDriverKit` (`IOUserUSBHostDevice` / `IOUserUSBHostInterface`) for **M-series USB-C iPads** starting in iPadOS 16.
  - A future iPadOS-only direct-USB driver extension (`.dext`) could match `idVendor = 0x054C`, `idProduct = 0x0E8A` & `0x0336` and bridge commands over `IOUserClient` to our SwiftUI app.
  - **Honest blocker:** Building and installing a `USBDriverKit` `.dext` requires a paid Apple Developer membership **plus** an explicit Apple-approved managed entitlement (`com.apple.developer.driverkit.transport.usb` scoped to vendor ID `0x054C`), which Apple routinely restricts to hardware manufacturers. Until Apple relaxes `USBDriverKit` for third-party camera utilities, the **SwiftUI Companion + Local USB Bridge** (especially with a pocket Pi Zero 2 W) is the reliable, zero-entitlement shipping architecture for both iPhone and iPad.

---

## 3. Recommended Workflows by Scenario

| Scenario | Recommended Stack | Time to Apply |
| --- | --- | --- |
| **Studio / Desk (Windows or Mac)** | [`apps/desktop/a7cii_loader_gui.py`](../apps/desktop/a7cii_loader_gui.py) (GUI) or `tools/apply_a7cii_suite.py` (CLI) | ~15–20 s |
| **Run-and-Gun Field (Android User)** | [`apps/android/`](../apps/android/) + single USB-C-to-USB-C data cable | ~15 s |
| **Run-and-Gun Field (iPhone / iPad User)** | [`apps/ios-companion/`](../apps/ios-companion/) + Raspberry Pi Zero 2 W running [`apps/bridge/bridge_server.py --lan`](../apps/bridge/README.md) on iPhone Hotspot | ~20 s |
| **Offline Verification (No Camera Attached)** | Any app -> **Simulate (Selftest)** (`--selftest`) | ~5 s |

---

## 4. Security Architecture Summary

1. **Strict Allowlist & Zero Command Injection (`apps/desktop/loader_model.py` & `apps/bridge/bridge_server.py`):**
   - Both the Desktop GUI and the Wi-Fi USB Bridge share the same pure-Python validator (`loader_model.py`).
   - Only enumerated suite modes (`multi` — featured Live In-Camera `Off 16:9 / 4K / 5.7K / 6.9K` Switcher at `MENU > Shooting > Image Quality/Rec > Open Gate`, Stills Fn & Stills Custom Key; `22` steps default — plus `4k`, `5.7k`, `6.9k`, `6.1k`, `6.5k`, `5.7k-4x3`, `menus-only` `12` steps, `shutter-only` `1` step), explicit Wave 6 boolean toggles (`--no-cinema-pro`, `--no-frontier`, `--no-scopes`, `--pro-bitrate`, `--hevc30`, `--hevc25`, `--si-hevc`, `--precap`+`--no-sleepers`), and a strict 64-hex `--clear-result` digest are accepted. Subprocesses are always invoked with `shell=False` and an explicit argument vector.
2. **Per-Session Bearer Auth & Localhost-by-Default (`apps/bridge/bridge_server.py`):**
   - Binds `127.0.0.1` by default; network exposure requires explicit `--lan`.
   - Every `/api/*` endpoint requires a 256-bit random per-session `Authorization: Bearer <token>` verified via constant-time `hmac.compare_digest`.
   - Enforces a 16 KiB request body size limit and single-job mutual exclusion so two clients cannot race on the USB bus.
3. **Wire-Level Packet Guard & SHA-256 Pinning:**
   - Every `.so` payload is SHA-256 checked against its pinned digest before any byte leaves the host, and every step enforces the strict Jiritsu command allowlist documented in [`apps/PROTOCOL_SPEC.md`](../apps/PROTOCOL_SPEC.md).

---

## 5. Related Documentation

- [`apps/PROTOCOL_SPEC.md`](../apps/PROTOCOL_SPEC.md) — Exact USB MSC -> Service Mode (`Senser`) -> Jiritsu wire specification
- [`apps/README.md`](../apps/README.md) — Index of all Desktop, Android, Bridge, and iOS companion implementations
- [`docs/TROUBLESHOOTING_AND_PERSISTENCE.md`](TROUBLESHOOTING_AND_PERSISTENCE.md) — Recovery, NVRAM persistence matrix, Proxy playback, and Cine EI workflow
- [`docs/OPEN_GATE_ARCHITECTURE.md`](OPEN_GATE_ARCHITECTURE.md) — IMX710 sensor modes and 3-CPU Auto-Safe Open Gate architecture
