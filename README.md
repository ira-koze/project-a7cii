<h1><a href="https://ira-koze.github.io/project-a7cii/"><picture><source media="(max-width: 600px)" srcset="docs/images/cover-small.jpg"><img src="docs/images/cover.jpg" width="100%" alt="Project a7C II — Cinema tools for the Sony a7C II"></picture></a></h1>

<p align="center">
  <a href="https://ira-koze.github.io/project-a7cii/"><strong>Explore</strong></a> &nbsp;·&nbsp;
  <a href="https://github.com/ira-koze/project-a7cii/releases/latest"><strong>Download</strong></a> &nbsp;·&nbsp;
  <a href="docs/SETUP.md"><strong>Setup</strong></a> &nbsp;·&nbsp;
  <a href="docs/README.md"><strong>Docs</strong></a>
</p>

Keep your lens’s full field of view at **4K 50p or 60p**, shoot **3:2 Open Gate up to 6.9K**, record true **239.76p slow motion** and **internal Bayer RAW video** (`.MLV` → CinemaDNG), or try film looks, Pixel Shift, and live exposure scopes in camera. Project a7C II is free, open source, and loads into temporary RAM over USB-C by default.

**For Sony a7C II (`ILCE-7CM2`) on firmware 2.01 only.** Studio Hub loads the tools into temporary memory over USB-C. You supply Sony’s original `BODYDATA.DAT` file.

> [!WARNING]
> This experimental project is independent of Sony. Use it at your own risk. Back up your card and test before a shoot. Contributors are not responsible for damage, lost footage or warranty issues. [Safety notes](SECURITY.md)

## Quick start

1. **[Download Studio Hub](https://github.com/ira-koze/project-a7cii/releases/latest)** for Windows x64, Mac with Apple silicon or Linux x64. Open the app with your camera disconnected.
2. **Prepare the files.** In Quick Install, enter the update file path, build the workspace and choose a preset. Run **Verify Offline**. Stop if a check fails.
3. **Connect the camera.** Set the dial to **Stills** and USB Connection Mode to **Mass Storage**. Connect USB-C, review the selection, then choose **Apply to Camera**. Wait for completion before disconnecting.

[Full setup](docs/SETUP.md) · [Other apps](apps/README.md) · [Troubleshooting](docs/TROUBLESHOOTING_AND_PERSISTENCE.md)

## Choose a preset

| Preset | What you get |
| --- | --- |
| **Cinema Flagship** | Full-frame 4K, Open Gate, exposure scopes and focus tools. |
| **Film & Stills** | Film profiles, grain and panoramic crops. Video stays in 16:9. |
| **Custom Pick** | Select individual tools, like uncropped 4K alone. |

[![Camera screen previews showing the movie controls and an exposure waveform](docs/images/screens.jpg)](docs/FIELD_GUIDE.md)

*Simulated camera screens.* [See the controls](docs/FIELD_GUIDE.md) · [Compare images](https://ira-koze.github.io/project-a7cii/#gallery) · [Browse features and test results](docs/FEATURES.md) · [Hardware limits](docs/HONEST_NO_GOS_AND_LIMITS.md)

## Common questions

<details>
<summary>Has every mode been tested on a camera?</summary>

No — **58 of 79 features** are currently camera-tested on a Sony a7C II on firmware 2.01 (including uncropped 4K 60p, 3:2 Open Gate up to 6.9K, true 239.76p slow motion, internal Bayer RAW video, Pixel Shift, Live Photos, film looks, scopes, and Wi-Fi Gallery). Check the [test label for each feature](docs/FEATURES.md) before relying on a mode. Confirmed firmware/silicon no-gos are documented openly ([16-bit HDMI RAW](docs/HDMI_RAW_SILICON_AUDIT.md) · [Native Cache Rec](docs/CACHE_REC_SILICON_AUDIT.md) · [Focus Ring Rotate](docs/FOCUS_RING_REV_AUDIT.md)).

</details>

<details>
<summary>How do I end a session?</summary>

Stop recording and wait for card activity to finish. If you used Cine EI, set Log Shooting to Off or Flexible ISO. Turn the camera off, disconnect USB and remove the battery for 10–15 seconds. [Saved camera settings can persist](docs/TROUBLESHOOTING_AND_PERSISTENCE.md#my-settings-survived-a-battery-swap).

</details>

<details>
<summary>Do I need Pilot?</summary>

No. The regular Studio Hub workflow leaves the installed firmware in place. The optional Pilot method changes internal storage and carries [different risks](SECURITY.md#what-changes-on-the-camera).

</details>

## Project links

[Studio Hub source](apps/studio_hub/) · [Roadmap](ROADMAP.md) · [Contributing](CONTRIBUTING.md) · [Get help](SUPPORT.md) · [Report a security issue](SECURITY.md#report-a-security-or-safety-issue)

[GPL-3.0](LICENSE) · [Credits and licenses](NOTICE.md) · [Support hardware testing](https://ko-fi.com/hrntirakoze)
