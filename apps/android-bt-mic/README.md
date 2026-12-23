# Sony a7C II Android Bluetooth Wireless Mic Companion (`apps/android-bt-mic`)

A clean-room **Android Kotlin + Jetpack Compose** wireless microphone companion app for **Project a7C II (`ILCE-7CM2`, Firmware Ver. `2.01`)**.

It turns any unrooted Android phone (Android 8.0+ / API 26+) into a low-latency 48 kHz wireless lavalier/boom transmitter streaming over **Bluetooth Classic RFCOMM SPP** (`00001101-0000-1000-8000-00805F9B34FB`) using the shared `BTM1` / `BTA1` binary wire protocol matching [`tools/src/bt_mic_core.c`](../../tools/src/bt_mic_core.c) bit-for-bit.

## Features

- **Dual Codec Modes (`BTM1`, 48 kHz):**
  - **IMA-ADPCM 4:1 (`195 kbps` payload, `244 B` per 10 ms frame):** Long-range Bluetooth Classic EDR resilience through walls/crowds with self-synchronizing per-packet headers.
  - **Uncompressed 48 kHz PCM16 (`768 kbps` payload, `960 B` per 10 ms frame):** Zero-compression studio link at close range.
- **Clean Studio Front-End:** Requests `AudioSource.UNPROCESSED` (automatic fallback to `VOICE_COMMUNICATION` / `MIC`), `-12 dB .. +18 dB` gain stage, C1-continuous soft-knee peak limiter (`-3.0 dBFS` knee, `-0.5 dBFS` ceiling), live segmented peak VU meter, and tactile **Mute** button.
- **Pocket-Ready Foreground Service:** `BtMicForegroundService` (`FOREGROUND_SERVICE_TYPE_MICROPHONE` + bounded `PARTIAL_WAKE_LOCK`) keeps 10 ms audio packets flowing reliably with the screen off.
- **Reflection-Free Stale-Bond Recovery:** Alternates Secure/Insecure RFCOMM SPP, tags `BTM_FLAG_REBIND_REQ` so camera-side `bt_mic_core` can invoke Broadcom `BSA_SecRemoveDevice`, applies capped exponential backoff (`500 ms .. 8,000 ms`), and surfaces a 1-tap Bluetooth Settings link if Android-side re-pairing is needed.
- **Live Camera Ack Telemetry (`BTA1`, 12 B):** Displays camera `REC` tally, buffer fill (`ms`), underruns, clipping, and stale-bond self-heal confirmation.

## Building & Testing

1. Open `apps/android-bt-mic/` in **Android Studio Ladybug (2024.2+)** with Android SDK 35 and JDK 17.
2. Run JVM unit tests (verifies CRC-16, IMA-ADPCM bit-exact parity with `bt_mic_core.c`, soft-knee limiter ceiling, and reconnect FSM):
   ```bash
   ./gradlew :app:testDebugUnitTest
   ```
3. Build and install the debug APK:
   ```bash
   ./gradlew :app:assembleDebug
   adb install app/build/outputs/apk/debug/app-debug.apk
   ```

## Honest Live-Camera Bring-Up Status

- **Verified Offline:**
  - Ver. `2.01` camera Bluetooth stack (`/usr/bin/startBTCore.sh`, `/usr/bin/bsa_server`, `/usr/lib/libbsa.so` SPP RFCOMM & `BSA_SecRemoveDevice` exports) and `av-cam.bin` `CdLpcmPinSender` (`0x082fd8`, `0x082ca0..0x082e74`, `8 × 0x1800 B` = `32 ms` stereo 16-bit 48 kHz slots) are **binary-proven directly from Ver. `2.01` firmware**.
  - The camera-side freestanding pure-C core (`tools/src/bt_mic_core.{h,c}`) and wire protocol (`BTM1`/`BTA1`) are **compiled and verified** on Host x86_64, WSL2 QEMU AArch64 Cortex-A53, Capstone PIC audit (`0 ADRP`, `0 LSE`, `0 FP`, `0 NVRAM`), and cross-language bit-exact parity with `BtmProtocol.kt`.
- **Requires Live Silicon Verification:**
  - Binding the runtime `CdLpcmPinSender` heap instance (`x19` -> `[x19 + 0x58]` DMM ring base) and exercising the live `/tmp_bt/` `bsa_server` SPP RFCOMM session on real a7C II hardware has **not** yet been run on live silicon. See [`docs/WAVE26_BT_MIC_ARCHITECTURE.md`](../../docs/WAVE26_BT_MIC_ARCHITECTURE.md) for the exact 2-step read-only silicon bring-up probe.
