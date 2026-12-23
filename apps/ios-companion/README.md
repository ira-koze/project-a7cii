# Sony a7C II iOS / iPadOS SwiftUI Companion App (`v30.0` · `apps/ios-companion/`)

A native **SwiftUI (iOS 16+ / iPadOS 16+)** companion app (`v30.0` parity: all **37 default-ON modular toggles** including Continuity Ghost / Spot IRE `ghost_overlay`, 14-Bit Computational RAW Stack NR + CinemaDNG 1.4 `raw_stack`, Overflow-Safe 2-Group 28-Tool Cinema Lab, Motion & Time Lab `motion_lab`, 11-Stock Spectral 3D-MLUT v4, Live Film FX `film_fx_live`, Scopes v4.1 3-IPC persistent DMM `scope_dmm_yield`, `>3×` faster `61 KB` bulk Film Rolls, Proven `911 ms` Wake-Heal + Universal Lab Wake-Heal, `--lab-allfps`, `--lab-ff60p-2f`, `--lab-og1080-120p`, `--imola-master`, relocated `--bt-mic`, `--lab-og30p-4k`, `--lab-scope30p-12b`, `--af-spot`, and Silicon Lab modes with Proxy Recording = Off warnings) for configuring and triggering the Sony **ILCE-7CM2 (a7C II, Ver. `2.01`)** volatile RAM-only Open Gate & Cinema Suite from an iPhone or iPad via Bridge `v3.0.0`.

---

## Honest Apple USB Sandbox Reality

1. **Unjailbroken iPhone (iOS):** Apple's iOS sandbox does **not** allow userland apps to load `libusb`, claim raw USB Mass Storage interfaces, send raw SCSI CBW/CSW packets, or issue raw USB Vendor Control transfers (`bmRequestType = 0x43`, `START_SENSER`). `ImageCaptureCore` only exposes PTP/MTP photo import, never Sony's vendor-specific Service Mode (`054C:0336`, `bInterfaceClass = 0xFF`).
2. **Shipping Solution Today (Zero Jailbreak):** This SwiftUI app communicates over local Wi-Fi or your iPhone's **Personal Hotspot** with [`apps/bridge/bridge_server.py`](../bridge/bridge_server.py) running on:
   - Your **Mac** or **Windows** laptop, OR
   - A **$15 pocket Raspberry Pi Zero 2 W** plugged directly into the a7C II over USB-C in your camera bag!
   All API calls are authenticated with a per-session 256-bit Bearer token and strictly validated against the `loader_model.py` allowlist (zero arbitrary command execution).

---

## iPadOS 16+ `USBDriverKit` Direct-USB Roadmap

Starting with **iPadOS 16** on M-series USB-C iPads, Apple exposes `DriverKit` / `USBDriverKit` (`IOUserUSBHostDevice` & `IOUserUSBHostInterface`):
- **How a future direct-USB iPadOS extension would work:**
  1. Ship a companion `.dext` target matching `idVendor = 0x054C`, `idProduct = 0x0E8A` (Mass Storage) and `0x0336` (Service Mode).
  2. Expose an `IOUserClient` IPC bridge to `A7CIICompanionApp` to drive the exact protocol documented in [`apps/PROTOCOL_SPEC.md`](../PROTOCOL_SPEC.md) with user-supplied local `.so` modules via the Files app (`UIDocumentPickerViewController`).
- **Honest Entitlement Blocker:** Signing and activating a `USBDriverKit` `.dext` requires a paid Apple Developer membership **plus** manual Apple approval of the managed entitlement `com.apple.developer.driverkit.transport.usb` scoped to vendor ID `0x054C` — which Apple typically restricts to hardware vendors. Until that restriction changes, the **Local USB Bridge** architecture works reliably on every iPhone and iPad with zero special Apple entitlements.

---

## Building in Xcode

1. Open **Xcode 15+** -> **File -> New -> Project -> iOS -> App** (`SwiftUI`, iOS 16.0 deployment target).
2. Replace the generated `*App.swift` and `ContentView.swift` with [`A7CIICompanionApp.swift`](A7CIICompanionApp.swift).
3. In `Info.plist`, add:
   - `NSLocalNetworkUsageDescription`: `"Connects to your local a7C II USB Bridge on Wi-Fi or Personal Hotspot."`
   - `NSCameraUsageDescription`: `"Scans the local USB Bridge pairing QR code."` (optional, for QR pairing)
   - Under `NSAppTransportSecurity`, enable `NSAllowsLocalNetworking = YES` (required for plain HTTP on local LAN/hotspot IPs such as `192.168.x.x` / `172.20.10.x`).
4. Build & run on iOS Simulator or your iPhone/iPad.

## Pairing Walkthrough

1. Start the bridge on your Mac, Windows PC, or pocket Pi Zero 2 W:
   ```bash
   sudo python3 -B apps/bridge/bridge_server.py --lan --port 8742
   ```
2. Tap **Pair Bridge** in the app and paste (or QR-scan) the printed `a7cii-bridge://<ip>:8742?token=<bearer>` URI.
3. Confirm the USB badge shows **`054C:0E8A · Mass Storage`** (or `054C:0336 · Service Mode`), run **Simulate (Selftest)** first, then tap **Apply Live**.
