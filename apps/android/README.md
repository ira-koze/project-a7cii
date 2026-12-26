[Project a7C II](../../README.md) / [Apps](../README.md)

# Android field loader

A developer build for connecting an Android phone directly to a Sony a7C II. The phone must support **USB host mode** and run Android 8.0 or later. If you just want a phone remote, use [Director’s Remote](../bridge/) in a browser.

## What the checkout includes

The Kotlin app uses Android’s USB host APIs. It has a planner, checks for local files and a simulated workflow. The repository ships no Sony firmware, helper binaries or private key material. **Building an APK alone will not prepare a live camera session.** The local file and authentication requirements are separate.

## Build and test

1. Open this directory as a Gradle project in Android Studio with JDK 17 and Android SDK 35.
2. Sync the project. Run the **testDebugUnitTest** task, then **assembleDebug** using the Gradle tool window.
3. Use an Android device or emulator to inspect the interface. Keep the camera disconnected while checking the plan.

For direct USB, the device must grant permission to the app. A charging-only cable will not work. If a local file, permission or compatibility check fails, stop and [check the setup](../../docs/SETUP.md).

[Platform comparison](../../docs/CROSS_PLATFORM_APPS.md) · [App sources](app/src/) · [Safety and privacy](../../SECURITY.md)
