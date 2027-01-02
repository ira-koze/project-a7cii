[Project a7C II](../README.md) / [Guides](README.md)

# Troubleshooting

Use this guide for a **standard Studio Hub USB session**. If you installed the optional Pilot startup method, read its [separate safety guidance](../pilot-ap/FIRST_USER_PREFLIGHT_GUIDE.md). Removing the battery does not reverse changes to internal storage.

[Camera froze](#the-camera-froze-or-apply-stopped) · [Update file](#studio-hub-rejected-the-file) · [Identity refused](#identity-refused-on-firmware-201) · [Offline check](#the-offline-check-failed) · [USB](#the-camera-is-missing) · [Playback](#a-clip-will-not-play) · [Saved settings](#my-settings-survived-a-battery-swap)

## The camera froze or Apply stopped

> [!WARNING]
> Do not start another recording after an interrupted Apply. Cutting power while the card is writing can corrupt files.

1. If the camera responds, stop recording. Wait for the card access light to go out. If you used Cine EI, set **Log Shooting** to **Off** or **Flexible ISO**.
2. Stop Auto-Restore if it is enabled. Turn the camera off and unplug USB. To clear a temporary session, remove the battery for **10–15 seconds**.
3. Reinsert the battery and restart in **Stills**, with USB disconnected. Check Log Shooting again. Confirm normal operation before considering another session.
4. If problems continue, stop testing. Review the last job in **Doctor**. [Get help](../SUPPORT.md) without posting raw logs.

## Studio Hub rejected the file

Check **camera model, firmware version, file size and checksum** against the [setup guide](SETUP.md#what-you-need). Use the actual file path, without surrounding quotation marks. Renaming a different update will not make it compatible.

## Identity refused on firmware 2.01

> [!NOTE]
> **`IDENTITY REFUSED: version.txt '32014_05.2025092301' vs '32014_05.2025101101'`** (GitHub Issue #15) means the mandatory read-only identity gate stopped safely **before** staging, writing, or deleting anything on your camera.

Sony shipped at least two distinct firmware builds that both display **Ver. 2.01** in the camera menu: Sony’s public Nov 11, 2025 release (`32014_05.2025101101`, supported) and an earlier internal/factory build (`32014_05.2025092301`, intentionally blocked).

Read-only live probing (`--probe-identity --go`, commit `3628457`, zero writes, zero PII) on a real `32014_05.2025092301` ILCE-7CM2 body verified all 5 core partition files and all 7 system binaries against public `32014_05.2025101101`:

- **Core partitions (4/5 match):** `DeviceInfo.xml` (`517 B`), `chassis` (`CXD90057+CXD90058`), `LayoutMaster_Menu.uxc` (`3,636 B`), and `DmmCfg.bin` (`43,508 B`) all **MATCH** bit-for-bit; only `version.txt` differs (`32014_05.2025092301`, `sha256=4acc9d0ac400e17a...` vs public `32014_05.2025101101`, `sha256=78f5c0e07e722e35...`).

Neither `libmpr.so` nor `appFw.so` embeds compile timestamp strings — these are genuine compiled AP binary differences. Applying `2025101101` RAM addresses to a `2025092301` body would target shifted or mismatched AP code and symbol offsets, so the gate refuses with **zero writes**.

- **Policy:** Project a7C II **never distributes Sony `.DAT` firmware files** (copyright / clean-room policy) and **will not bypass the identity gate** for mismatched AP binaries.
- **Next steps if your camera reports `32014_05.2025092301`:**
  1. Download Sony’s official public Ver. 2.01 `BODYDATA.DAT` (`1,139,929,560 bytes`, build `32014_05.2025101101`) directly from Sony Support and verify its SHA-256 against the [setup guide](SETUP.md#what-you-need).
  2. Place `BODYDATA.DAT` at the root of an SD card and check **MENU → Setup → Setup Option → Version → Software Update** on the camera to see whether Sony’s official updater offers to update to `2025101101` or reports that the camera is already on the latest version.
  3. If Sony’s official updater blocks a same-version `2.01 → 2.01` update, keep the camera safely on stock firmware until either Sony releases a newer official firmware version or a dedicated clean-room port is built for that build. Do not attempt to bypass the identity gate.

## The offline check failed

Keep the camera unplugged. Read the **first** error in Doctor. If the workspace is incomplete, return to Quick Install and verify the file before rebuilding. If Studio Hub flags a conflict, return to a preset and change one selection at a time. Repeat **Verify Offline** after each change.

If running from source, [check your workspace](BUILD.md#check-the-workspace) from the root of the same checkout you used for the build.

## The camera is missing

| Check | What to try |
| --- | --- |
| USB cable | Use a data cable directly into the computer. A charging cable can power the camera without transferring data. |
| Camera mode | Start in **Stills**. Under **Setup → USB**, set **USB Connection Mode → Mass Storage** and **USB LUN Setting → Multi**. |
| Competing apps | Close Imaging Edge, Photos, Image Capture and other camera or tethering software. |
| Connection | Once no job or card write is active, disconnect cleanly, reconnect and select the connection indicator to rescan. |

<details>
<summary>Windows, Mac and Linux checks</summary>

**Windows** · If the camera appears as a drive but the app reports a USB error, note the exact error and device ID. Do not replace the system storage driver just to make a missing device appear.

**Mac** · Run Studio Hub as your regular account. Check the USB accessory prompt, close other apps using the camera and keep the screen unlocked while connecting. Some live USB actions may request separate authorization.

**Linux** · Confirm your user has access to the USB device and the system has `libusb`. Reconnect after a permissions change. If unsure, ask your administrator for a rule scoped to your device.

[Compare connection methods](CROSS_PLATFORM_APPS.md)

</details>

## A clip will not play

For modes above 4K, the camera may need a lower-resolution proxy for playback. An “Unable to display” message alone does not tell you whether the original clip is damaged. Keep the files and check a copy on a computer before formatting the card.

Full-frame 4K 50p/60p has different proxy requirements. Smart Proxy Auto-Gate pauses incompatible proxy recording. If you disabled that control, check the mode’s [proxy rules](WAVE23_PROXY_UX_SAFETY.md) before another take.

<details>
<summary>The framing changed or I see flicker</summary>

- **Missing frame height** · Check the selected Movie format and frame rate, and whether APS-C/Super 35 or S&Q is active. Modes do not all support the same combinations.
- **Broad rolling bands under indoor light** · Try a short clip in daylight. If the bands disappear, check the lighting frequency and shutter setting.
- **Tearing, color blocks or crashes** · Stop recording. After the card finishes writing, [end the session](#the-camera-froze-or-apply-stopped) and test ordinary camera operation before using the tools again.

</details>

## My settings survived a battery swap

The session code runs in temporary memory. Sony can still remember settings you selected, including Log Shooting. Files on the card also remain. If Auto-Restore is enabled, a USB reconnect can load tools again.

**Before filming without the tools**, check **Log Shooting** and your usual exposure settings. A battery pull is not a camera settings reset.

[Detailed persistence and playback notes](PERSISTENCE_REFERENCE.md) · [Camera controls](FIELD_GUIDE.md) · [Report a problem](../SUPPORT.md)
