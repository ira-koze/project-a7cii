[Project a7C II](../../README.md) / [Apps](../README.md)

# Android Bluetooth microphone

An experimental Android app for sending phone audio to the camera over Bluetooth. This is a separate project from the [USB field loader](../android/).

> [!IMPORTANT]
> The audio processing and packet format have offline tests. End-to-end recording on a physical camera still needs verification. Bring a reliable audio backup for a shoot.

## Build and test

Open this directory in Android Studio with **JDK 17** and **Android SDK 35**. The app targets Android 8.0 and later.

1. Sync Gradle and run **testDebugUnitTest**. The JVM tests cover the audio codec, checksums, limiter and reconnect logic.
2. Run **assembleDebug** or use **Run** with your test device selected.
3. Use the app’s audio meter to check input. Monitor the recorded result separately before relying on it.

## Research notes

[Audio architecture](../../docs/WAVE26_BT_MIC_ARCHITECTURE.md) · [Transport and test plan](../../docs/WAVE27_BT_MIC.md) · [Later integration changes](../../docs/WAVE28_SILICON_FIXES_AND_UX.md) · [Report a problem](../../SUPPORT.md)
