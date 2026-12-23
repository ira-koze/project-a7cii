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

## Honest Live-Camera Bring-Up Status (`v28.0`)

- **Verified Offline (`v28.0`, `--bt-mic` opt-in):**
  - Ver. `2.01` camera Bluetooth stack (`/usr/bin/startBTCore.sh`, `/usr/bin/bsa_server`, `/usr/lib/libbsa.so` SPP RFCOMM & `BSA_SecRemoveDevice` exports) and `av-cam.bin` `CdLpcmPinSender` (`0x082fd8`, `0x082ca0..0x082e74`, `8 × 0x1800 B` = `32 ms` stereo 16-bit 48 kHz slots) are **binary-proven directly from Ver. `2.01` firmware**.
  - Wave 28 (`v28.0`) relocates `avcam_bt_audio_c2_v1` cleanly into **av-cam.bin Page 0 zero-filled RX cave `0x089020..0x0895F0`** and mailbox **`BTAB` at `0x46BF00` (`phys 0x40146BF00`)** (fixing Wave 27's live-silicon `0x04073680` preflight refusal!) synced with `bt_mic_c2_v1` (L36/37/38, Cinema Lab G02, `0 B` AP cave, `0 B` CP, Wake-Heal safe), verified with host x86_64 C tests, WSL2 QEMU AArch64 Cortex-A53 execution, Capstone PIC audit (`0 ADRP`, `0 LSE`, `0 FP`, `0 NVRAM`), 1,425-leaf Menu Walker, and bit-exact cross-language `BTM1`/`BTA1` parity with `BtmProtocol.kt`. See [`docs/WAVE27_BT_MIC.md`](../../docs/WAVE27_BT_MIC.md) and [`docs/WAVE28_SILICON_FIXES_AND_UX.md`](../../docs/WAVE28_SILICON_FIXES_AND_UX.md).
- **Requires Live Silicon Verification:**
  - Live `/tmp_bt/` `bsa_server` RFCOMM pairing and live `CdLpcmPinSender` PCM recording on physical a7C II silicon have **not** yet been tested in-camera (keep `--bt-mic` opt-in until field-confirmed; battery pull restores 100% stock). See [`docs/WAVE27_BT_MIC.md`](../../docs/WAVE27_BT_MIC.md) and [`docs/WAVE26_BT_MIC_ARCHITECTURE.md`](../../docs/WAVE26_BT_MIC_ARCHITECTURE.md) for the bring-up checklist.
