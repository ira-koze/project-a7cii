[Project a7C II](../README.md) / [Guides](../docs/README.md)

# Apps and remotes

**Start with [Studio Hub](studio_hub/).** Choose a preset, verify it offline and connect over USB-C. If you want to use a phone, pick the connection below that matches your setup.

[Download Studio Hub](https://github.com/ira-koze/project-a7cii/releases/latest) · [Set up your camera](../docs/SETUP.md) · [Compare platforms](../docs/CROSS_PLATFORM_APPS.md)

## On a computer

| App | Best for |
| --- | --- |
| [Studio Hub](studio_hub/) | Presets, custom tools, monitor previews, organizing footage and diagnostics. Desktop downloads for Windows x64, Apple silicon and Linux x64. |
| [Classic desktop loader](desktop/) | A smaller Python interface for preparing and checking a session. |
| [WebUSB loader](../tools/webusb_loader/) | A local browser interface for users who already have the required workspace files. Browser and OS support vary. |

## On a phone or tablet

| App | Connection |
| --- | --- |
| [Director’s Remote and USB bridge](bridge/) | Open the remote in your phone’s browser. A separate computer or Raspberry Pi stays connected to the camera over USB. |
| [Android field loader](android/) | Direct USB on a compatible Android host. Requires a local build and additional setup. |
| [iPhone and iPad companion](ios-companion/) | SwiftUI client for the bridge. The host computer handles USB. |
| [Android microphone](android-bt-mic/) | Experimental Bluetooth audio project. Live camera support remains under test. |

Use the [feature library](../docs/FEATURES.md) to check what has been tested. The same camera and firmware requirements apply across the apps. Do not share pairing links, tokens or device logs.

## For contributors

[Run from source](../docs/BUILD.md) · [Protocol reference](PROTOCOL_SPEC.md) · [Local checks](../CONTRIBUTING.md#local-checks) · [Security](../SECURITY.md)
