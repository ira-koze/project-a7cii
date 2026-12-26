[Project a7C II](../../README.md) / [Apps](../README.md)

# iPhone and iPad companion

Control the camera from a SwiftUI app over a local network. **A separate computer or Raspberry Pi handles USB.** The current app cannot load camera tools over a direct iPhone or iPad cable.

For a browser remote without an Xcode build, open [Director’s Remote](../bridge/).

## Build in Xcode

1. In Xcode 15 or later, create an **iOS App** using SwiftUI with an iOS 16.0 deployment target.
2. Replace the generated app entry point and ContentView with [A7CIICompanionApp.swift](A7CIICompanionApp.swift).
3. Set the local network privacy description in your app’s Info settings. Explain that the app connects to a local camera bridge. Allow local networking under App Transport Security. If you use camera-based QR pairing, include a camera usage description.
4. Build for your iPhone, iPad or the simulator.

## Pair the app

Start the [bridge on a trusted network](../bridge/README.md#use-another-device). Join that network on your phone. Choose **Pair Bridge** and enter the pairing details shown on the host. Keep the token and pairing code private.

Check the camera status and run **Simulate** before any live operation. The bridge host must stay powered and connected while the job runs.

[Connection options](../../docs/CROSS_PLATFORM_APPS.md) · [Troubleshooting](../../docs/TROUBLESHOOTING_AND_PERSISTENCE.md) · [Security](../../SECURITY.md)
