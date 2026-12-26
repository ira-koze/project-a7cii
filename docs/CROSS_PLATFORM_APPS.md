[Project a7C II](../README.md) / [Guides](README.md)

# Choose a connection

Use a **USB data cable** between the camera and the device doing the work. A remote can control that device over a local network. The camera connection still runs through the USB host.

## I have a computer

| Computer | Simplest starting point |
| --- | --- |
| Windows x64 | [Studio Hub for Windows](SETUP.md#1-get-the-app). Close other camera tools before connecting. |
| Mac with Apple silicon | [Studio Hub for Mac](SETUP.md#1-get-the-app). Extract the ZIP and open the app under your regular account. |
| Linux x64 | [Studio Hub for Linux](SETUP.md#1-get-the-app). Check USB access for your user. |
| Other Mac or Linux hardware | See [source requirements](BUILD.md). The release builds target the architectures above. Toolchain and USB support depend on your system. |

For a lightweight desktop option see the [classic Python interface](../apps/desktop/). With a prepared workspace you can also check [WebUSB requirements](../tools/webusb_loader/).

## I want a phone as a remote

**Phone or tablet → local Wi-Fi → bridge host → USB-C → camera**

1. Use a computer or compatible Raspberry Pi as the [bridge host](../apps/bridge/).
2. Connect both devices to the same trusted private network. Keep the host powered and in range.
3. Pair through the browser remote or the [iOS client](../apps/ios-companion/). Run the simulated check before starting a camera job.

The bridge listens locally by default. LAN access is optional. Keep the pairing token private, stop sharing when finished, and never expose the service to the public internet.

## I want to travel without a computer

**Android** · A phone with USB host support can use the [Android field loader](../apps/android/). Prepare and verify the files on a computer before traveling. This is a developer build, with additional local requirements.

**iPhone or iPad** · The current [companion](../apps/ios-companion/) needs a bridge for loading. Connecting a USB cable to the phone alone cannot replace the bridge. For a browser-based remote, the phone needs no native app.

**Wireless audio** · The [Android microphone experiment](../apps/android-bt-mic/) is a separate project. Carry a known working audio source for important recordings.

[All apps](../apps/README.md) · [Setup](SETUP.md) · [USB help](TROUBLESHOOTING_AND_PERSISTENCE.md#the-camera-is-missing) · [Safety and privacy](../SECURITY.md)
