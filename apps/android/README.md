# Sony a7C II Android USB-C OTG Field Loader (`v30.0` · Unrooted)

A native **Android Kotlin + Jetpack Compose** USB Host Mode app (`v30.0` parity: all **37 default-ON modular toggles** including Continuity Ghost / Spot IRE `ghost_overlay_c2_v1` `G02 #15`, 14-Bit Computational RAW Stack NR + CinemaDNG 1.4 `raw_stack_c2_v1`, Overflow-Safe 2-Group 28-Tool Cinema Lab, Motion & Time Lab `motion_lab_c2_v1`, 11-Stock Spectral 3D-MLUT v4, Live Film FX `film_fx_live_c2_v1`, Scopes v4.1 3-IPC persistent DMM `scope_dmm_yield`, `>3×` faster `61 KB` bulk Film Rolls, Proven `911 ms` Wake-Heal + Universal Lab Wake-Heal, `--lab-allfps`, `--lab-ff60p-2f`, `--lab-og1080-120p`, `--imola-master`, relocated `--bt-mic`, `--lab-og30p-4k`, `--lab-scope30p-12b`, `--af-spot`, and Silicon Lab modes with Proxy Recording = Off warnings) that connects directly to the Sony **ILCE-7CM2 (a7C II, Ver. `2.01`)** over a standard **USB-C-to-USB-C data cable** — **zero root, zero PC, zero Zadig drivers required**.

> Looking for the companion Android wireless microphone app? See [`apps/android-bt-mic/`](../android-bt-mic/).

## Why Android Works Directly Over USB-C OTG

Android's `android.hardware.usb.UsbManager` API grants unrooted apps direct Bulk and Vendor Control transfers after the user approves the system USB permission prompt:
- [`sony_usb_device_filter.xml`](app/src/main/res/xml/sony_usb_device_filter.xml) matches Sony `VID 0x054C` (`1356`) with `PID 0x0E8A` (`3722`, a7C II Mass Storage) and `PID 0x0336` (`822`, Sony Service Mode).
- Calling `UsbDeviceConnection.claimInterface(iface, true)` detaches Android's kernel mass-storage driver for interface `0` cleanly without root.
- [`SonyUsbTransport.kt`](app/src/main/java/org/a7ciiresearch/loader/usb/SonyUsbTransport.kt) implements:
  - USB Mass Storage Bulk-Only Transport (`USBC` CBW / `USBS` CSW, `TEST UNIT READY`, `INQUIRY`, `REQUEST SENSE`).
  - `START_SENSER` (`0x43, 0x01, 0x37FF, 0xD7AA`) & `STOP_SENSER` (`0x43, 0x01, 0xC800, 0x2855`).
  - `Senser` 12-byte little-endian framing (`<IHHBBBB`) with the 1 MiB chunked 512-byte aligned reader (avoiding PMCA's 512B skip drift).
  - Strictly allowlisted `PFUNC_ADJUST` (`0x40`) / category `0x1001` Jiritsu commands (`0x400F`, `0x4010`, `0x4011`, `0x4012`), mandatory pre-send SHA-256 verification, and guaranteed `/tmp/jiritsu/libJit.so` deletion + `STOP_SENSER` teardown.

---

## Zero Proprietary Assets Policy

This Android project contains **zero** Sony firmware, keys, or `.so` modules:
1. Build and verify your `libJit_c2_*.so` modules offline on your workstation using [`tools/README.md`](../../tools/README.md).
2. Generate a local `pins.json` mapping `"<level>:<design>"` -> `"<64-hex-sha256>"` (matching your verified build output) and copy the folder (`helper_c2/` + `pins.json`) onto your Android phone storage.
3. Supply your local `SenserKeyProvider` implementation offline (matching your local `Sony-PMCA-RE` installation) to enable the 3-round `SenserAuthClient` challenge-response on `054C:0336`.
4. In the app, tap **Select Local helper_c2/ Folder** (Android Storage Access Framework) and tap **Verify SHA-256** before connecting the camera.

---

## Building in Android Studio

1. Install **Android Studio Ladybug (2024.2+)** with Android SDK 35 and JDK 17.
2. Open `apps/android/` as an existing Gradle project.
3. Sync Gradle and build the debug APK:
   ```bash
   ./gradlew :app:assembleDebug
   ```
4. Install on an Android 8.0+ (API 26+) phone with USB OTG / USB Host support:
   ```bash
   adb install app/build/outputs/apk/debug/app-debug.apk
   ```

---

## Field Workflow (~15 Seconds)

1. Cold-boot the a7C II (if previously loaded, pull the NP-FZ100 battery for 10–15 seconds).
2. Set the camera mode dial to **STILLS** and `MENU -> Setup -> USB -> USB Connection Mode = Mass Storage`.
3. Plug a **USB-C data cable** (not a charge-only cable) between your Android phone and the a7C II.
4. Approve the Android USB permission dialog for `054C:0E8A`, and again for `054C:0336` if prompted after the switch.
5. Select your mode (`6-Mode Open Gate + Cinema Lab Flagship` recommended — `53` steps with Proven `911 ms` Wake-Heal ON, `52` with `--no-wake-heal` or `--no-ghost-overlay`, `54` with `--imola-master`, `56` with `--imola-master --bt-mic`, `55` with `--af-spot --no-wake-heal`; `47` steps for Wave 30 `--lab-allfps` + Lab Wake-Heal; `46` steps for `--lab-og1080-120p` / `--lab-og30p-4k` / `--lab-scope30p-12b` / `--lab-og1080-hfr` / `--lab-gate3-pal50` + Lab Wake-Heal), NTSC/PAL, and any of the 37 cinema modules, verify SHA-256, and apply.
