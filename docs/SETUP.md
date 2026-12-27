[Project a7C II](../README.md) / [Guides](README.md)

# Set up Studio Hub

Start with the camera **disconnected**. Prepare the files and run a simulated session on your computer first. The steps below use the standard temporary USB workflow.

> [!IMPORTANT]
> Only the **Sony a7C II (ILCE-7CM2)** on official public firmware **2.01** (build `32014_05.2025101101`) is supported. Check **Setup → Setup Option → Version** on the camera. Stop if either the model or the version differs. Some factory-shipped Ver. 2.01 bodies carry earlier build `32014_05.2025092301` and are [intentionally blocked before any write](TROUBLESHOOTING_AND_PERSISTENCE.md#identity-refused-on-firmware-201). This guide does not install or downgrade firmware.

## What you need

- A Windows x64 PC, Mac with Apple silicon or Linux x64 PC for the packaged app. [Other platforms](CROSS_PLATFORM_APPS.md)
- Sony’s original **2.01** update file, `BODYDATA.DAT`. The project cannot supply it. Keep the file on your own computer.
- A charged battery (at least 40%), a backed-up card and a USB-C **data** cable.

<details>
<summary>Check the Sony file before you start</summary>

Studio Hub checks the file locally. Its expected size is **1,139,929,560 bytes**. The SHA-256 for the official update is

```text
eb4943e6099754d64deaef5047942e9bfe258f232d0b7bc39fa23b3cd10e1e31
```

A mismatch means the file is incomplete or different. Stop and check the source. GitHub Releases provides separate checksums for the desktop downloads.

</details>

## 1. Get the app

Open the [latest release](https://github.com/ira-koze/project-a7cii/releases/latest) and expand **Assets**. Pick the download for your computer.

| Platform | File |
| --- | --- |
| Windows x64 | [Windows app (.exe)](https://github.com/ira-koze/project-a7cii/releases/latest/download/a7cii-studio-hub-windows-x64.exe) |
| macOS, Apple silicon | [Mac app (.zip)](https://github.com/ira-koze/project-a7cii/releases/latest/download/Project-a7CII-Studio-Hub-macos-arm64.zip) |
| Linux x64 | [Linux executable](https://github.com/ira-koze/project-a7cii/releases/latest/download/a7cii-studio-hub-linux-x64) |

Compare your download with [SHA256SUMS.txt](https://github.com/ira-koze/project-a7cii/releases/latest/download/SHA256SUMS.txt) from the same release. Extract the Mac ZIP before opening the app. On Linux, allow the downloaded file to run as a program in its file properties.

<details>
<summary>Check a download from the terminal</summary>

Run the command in your Downloads folder and compare the result with the line for your file. If it differs, do not run the download.

**Windows PowerShell**

```powershell
Get-FileHash .\a7cii-studio-hub-windows-x64.exe -Algorithm SHA256
```

**macOS**

```sh
shasum -a 256 Project-a7CII-Studio-Hub-macos-arm64.zip
```

**Linux**

```sh
sha256sum a7cii-studio-hub-linux-x64
```

</details>

## 2. Build the workspace

Open Studio Hub as your regular user. In **Quick Install**, paste the full path to `BODYDATA.DAT`. Select **Check File**, then **Verify SHA-256**. When both checks pass, choose **Build Local Workspace**.

Setup may need an internet connection to fetch build tools. The Sony file stays local. If the workspace is already ready, move on to the preset.

## 3. Check the preset offline

Choose **Cinema Flagship** for video, **Film & Stills** for photo looks or **Custom Pick** for individual tools. Check that the video region matches your camera.

Select **Verify Offline**. Some versions label it **Verify Offline (Selftest)**. It simulates the session without applying anything to the camera. If it fails, open **Doctor** and [check the error](TROUBLESHOOTING_AND_PERSISTENCE.md#the-offline-check-failed). Repeat the check if you change the selection.

## 4. Connect and apply

1. Close other camera or tethering apps. Turn the camera on in **Stills**, even if you plan to shoot video.
2. Set **Setup → USB → USB Connection Mode → Mass Storage**. Connect directly with the data cable.
3. Wait for Studio Hub to recognize the camera. Review the preset, select **Apply to Camera** and read the confirmation.
4. Keep power and USB connected until the job finishes. If it stops partway through, [recover before recording](TROUBLESHOOTING_AND_PERSISTENCE.md#the-camera-froze-or-apply-stopped).
5. After success, safely disconnect and open **MENU → Cinema Lab**. Make a short test recording and play it back.

## 5. End the session

Finish recording and let the card finish writing. If you used Cine EI, change **Log Shooting** to **Off** or **Flexible ISO**. Turn off Auto-Restore if you enabled it. Power down, unplug USB and remove the battery for **10–15 seconds**.

Reinsert the battery and start the camera without USB. That clears the temporary tools. [Saved camera settings](TROUBLESHOOTING_AND_PERSISTENCE.md#my-settings-survived-a-battery-swap) can remain. A battery pull does not undo a separate Pilot installation.

---

[Camera controls](FIELD_GUIDE.md) · [USB troubleshooting](TROUBLESHOOTING_AND_PERSISTENCE.md) · [Run from source](BUILD.md) · [Risks and limitations](../SECURITY.md)
