# Project a7C II v33.2 — Real-Silicon Feature Test Pipeline

Step-by-step on-camera verification guide for **Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)** after applying the volatile RAM suite (`apply_a7cii_suite.py --go`). Every feature is **100% volatile RAM + SD only** (0 NAND / 0 NVRAM writes; cold boot restores stock firmware completely).

---

## 0. Quick Pre-Flight Checklist (Before Starting)

Set these camera options once so every test below triggers cleanly on the first try:

| Setting | Menu Path | Required Value | Needed By |
|---|---|---|---|
| **SD Card** | Card slot | Formatted FAT32/exFAT SD with free space | RAW Lab, Pixel Shift, Pre-Capture, Digital Slate, Cinema Vitals |
| **File Format** | `Shooting > Image Quality > File Format` | **RAW** or **RAW & JPEG** | RAW Lab, Pixel Shift, Pre-Capture |
| **RAW File Type** | `Shooting > Image Quality > RAW File Type` | **Uncompressed** *(required!)* | RAW NR Stack & CinemaDNG |
| **Audio Signals** | `Setup > Sound Option > Audio Signals` | **On** (Volume >= 3) | Shutter Sound, Digital Slate beep |
| **Silent Mode** | `Shooting > Shutter/Silent > Silent Mode Settings` | **Off** | Shutter Sound |
| **Touch Operation** | `Setup > Touch Operation > Touch Operation` | **On** | Swipe Clean UI |
| **LCD Brightness** | `Setup > Finder/Monitor > Monitor Brightness` | **Manual (0)** or **Sunny Weather** | Stealth LCD Dim |

> **Note on Sony Menu Navigation:** All Cinema Lab modules live in **Tab 0 (`My Menu`)**, split into **`Cinema Lab: Video`** (Group 1) and **`Cinema Lab: Tools`** (Group 2). Always exit `MENU` back to Live View after changing a setting — overlays, hardware actuators, and capture workers intentionally pause while `MENU` is open.

---

## 1. Cinema HW Control (Dual REC Tally LEDs, Stealth LCD Dim, Bokeh Hybrid, 120 Hz EVF)

- **Menu Path:** `MENU` > `My Menu` > `Cinema Lab: Video` > **#15 Cinema HW Control** (`0x174`)
- **Rows:** `Tally LED: Off` (cycles `Front+Rear` / `1Hz Pulse` / `Rear Only` / `Front Only`), `Bokeh Shutter: Off`, `Thermal Dim: Off`, `Stealth LCD: Off`, `Force 120Hz EVF: Off`, `Cinema Preset: All On`, `Tally Pulse Test`, `All Controls: Off`

### 1A. Dual Physical REC Tally LEDs (Front Self-Timer Lamp + Rear Bottom-Left Access LED)
1. **Quick Hardware Pulse Test (Standby):** Set dial to **Movie** (or **Stills**), open **Cinema HW Control**, select **`Tally Pulse Test`**.
   - **Expected Cue:** Toast `TALLY LED · FRONT+REAR PULSE` -> both the **front red self-timer/AF lamp** AND the **rear bottom-left red access LED** flash cleanly for **300 ms** -> toast `TALLY TEST · FRONT+REAR OK`.
2. **Live Movie Recording Tally:** Select **`Tally LED: Off`** once -> label changes to **`Tally: Front+Rear`** (toast `TALLY LED · FRONT+REAR STEADY`).
3. Exit `MENU` to Movie Live View (both LEDs remain **OFF** in standby).
4. Press the **Movie REC** button.
   - **Expected Cue:** Both the **front red lamp** (direct PMIC path bypassing Movie-REC AF-assist inhibit) and the **rear bottom-left access LED** light solid red for the entire recording, and turn **OFF** the instant recording stops or Playback is entered.
5. *(Optional)* Re-open **Cinema HW Control** and cycle Row 0 to test **`Tally: 1Hz Pulse`** (500 ms ON / 500 ms OFF), **`Tally: Rear Only`** (discreet operator-only rear LED), and **`Tally: Front Only`** (talent-only front lamp).

### 1B. Stealth LCD Dim & Thermal Shield 48C
1. Set camera `Monitor Brightness` to `Manual (0)` or `Sunny Weather` so the brightness drop is unmistakable.
2. Open **Cinema HW Control** and toggle **`Stealth LCD: Off`** -> **`Stealth LCD: Dim`** (toast `STEALTH LCD · DIMS ON LIVEVIEW`).
3. Exit `MENU` to Live View.
   - **Expected Cue:** Toast `STEALTH LCD · DIMMED` and the rear LCD dims immediately to VDF level `1` (minimum visible floor; re-asserted at `+300 ms` and every `1.5 s` so Menu-exit and Auto-Brightness cannot override it). Opening `MENU` or `Playback` temporarily restores normal brightness; exiting back to Live View re-dims automatically.
4. Toggle **`Thermal Dim: Off`** -> **`Thermal Dim: 48C`** to arm automatic LCD dimming at `>= 48.0 C` (clears with hysteresis at `<= 45.0 C`, emitting `THERMAL LCD DIM · 48C` / `THERMAL LCD CLEAR · 45C`).

### 1C. Bokeh-Safe Hybrid Shutter (`1/1000 s` EFCS <-> E-Shutter)
1. Turn the top **Still/Movie/S&Q** lever to **Stills** and set mode dial to **M** or **S** (with flash **Off**).
2. Open **Cinema HW Control** and toggle **`Bokeh Shutter: Off`** -> **`Bokeh: Auto >1/1000`** (toast `BOKEH HYBRID · EXIT MENU (STILLS)`).
3. Exit `MENU` to Stills Live View.
   - **Expected Cue:** Immediate status toast confirming active state (`BOKEH · EFCS (<=1/800)` or `BOKEH · E-SHUTTER (>=1/1000)`). *(If you are in Movie mode instead of Stills, a gold warning toast `BOKEH · SWITCH TO STILLS` reminds you to flip the lever.)*
4. Dial shutter speed from **`1/500 s`** up past **`1/1000 s`** (e.g., `1/1250 s`).
   - **Expected Cue:** Live toast **`BOKEH · E-SHUTTER (>=1/1000)`** appears and the camera switches to Electronic Shutter to eliminate EFCS bokeh clipping.
5. Dial shutter speed back down to **`1/800 s`** or slower (e.g., `1/640 s`).
   - **Expected Cue:** Live toast **`BOKEH · EFCS (<=1/800)`** appears and the camera returns to EFCS (hysteresis band `1/800`..`1/1000` prevents chatter).

### 1D. Force 120 Hz EVF Lock
1. Open **Cinema HW Control** and toggle **`Force 120Hz EVF: Off`** -> **`Force 120Hz EVF: On`** (toast `FORCE 120HZ EVF · LOCKED`).
2. Exit `MENU` and look through the EVF while panning in both **Stills** and **Movie** modes.
   - **Expected Cue:** Smooth 120 fps EVF refresh locked across Stills/Movie mode switches. Toggle **`All Controls: Off`** when finished to restore all stock hardware defaults.

---

## 2. RAW NR Stack (4f / 8f / 16f / Handheld 8f) & 14-Bit CinemaDNG

- **Menu Path:** `MENU` > `My Menu` > `Cinema Lab: Tools` > **#14 RAW Lab / CinemaDNG** (`0x43E`)
- **Dial & Prerequisites:** **Stills** mode (`Still/Movie/S&Q` lever on **Still**), **`RAW File Type = Uncompressed`** *(mandatory — Compressed/Lossless RAW is rejected with toast `RAW LAB: SET UNCOMPRESSED RAW!`)*, SD card inserted.
- **SD Output Folders:**
  - Stacked RAW NR: **`/DCIM/103RAWN/RAWN0001.DNG`** (incrementing monotonically across reboots)
  - CinemaDNG 1.4 Seq: **`/DCIM/104CDNG/C0001/C0001_000001.DNG`** .. **`C0001_000024.DNG`** + **`C0001_CDNG.JSON`**

### Test Procedure
1. Verify **Stills** mode + **Uncompressed RAW** (`~66 MB` per `.ARW`), point camera at a detailed low-light or high-ISO scene (tripod for `4f/8f/16f`; handheld for `Handheld 8f Align DNG`).
2. Open **RAW Lab / CinemaDNG** and select **`4f RAW NR (+6dB .DNG)`** (or **`Handheld 8f Align DNG`**).
   - **Expected Cue:** Gold toast **`RAW NR: Exit Menu to Start`** and safe-zone top-left HUD pill **`RAW WAIT`** (`y = 54..66`, below Sony's top status bar).
3. Press `MENU` to exit to Stills Live View and hold camera steady.
   - **Expected Cue Sequence:**
     1. Toast `RAW NR: Silent Hi+ Burst` + HUD pill `RAW CAP 01/04..04/04` (silent E-Shutter burst fires automatically, then restores your stock shutter type).
     2. Toast `RAW Lab: Flushing SD...` + HUD pill `FLUSH SD 04/04` (waits strictly for the **newly captured** burst `.ARW` files to finish writing).
     3. *(Handheld mode only)* HUD pill `ALIGN 3X3 02/08..08/08`.
     4. HUD pill `STACK DNG` while NEON 14-bit stacking writes atomically (`*.TMP` -> `fsync` -> `rename`).
     5. Unmistakable completion toast: **`RAW NR · SAVED 103RAWN/RAWN0001`**.
4. Repeat with **`CinemaDNG Seq (14b)`**:
   - **Expected Cue:** `CDNG 14b: Exit Menu to Roll` -> `CDNG CAP` -> `FLUSH SD` -> `CDNG 14B 01/24..24/24` -> completion toast **`CDNG · SAVED 104CDNG/C0001`**.
5. **Inspecting Outputs on PC (Important!):**
   - **Sony's in-camera Playback viewer only displays `.ARW` and `.JPG` files** — it hides `.DNG` files! So in-camera Playback will only show the regular source `.ARW` frames from the burst.
   - Insert the SD card into a PC (or open over USB Mass Storage) and browse **`/DCIM/103RAWN/`** and **`/DCIM/104CDNG/C0001/`**.
   - Open `RAWN0001.DNG` in Lightroom / Adobe Camera Raw / RawTherapee / DaVinci Resolve and compare shadow noise side-by-side against one of the source `.ARW` files from `/DCIM/100MSDCF/`.
   - Import `/DCIM/104CDNG/C0001/` into DaVinci Resolve Media Pool as a single 14-bit lossless CinemaDNG clip (`-12.5%` packed size, SMPTE timecode, Sony SR2 WB, and Digital Slate ReelName in `C0001_CDNG.JSON`).

---

## 3. Pixel Shift Multi Shooting (4-Shot & 16-Shot)

- **Menu Path:** `MENU` > `My Menu` > `Cinema Lab: Tools` > **#7 Pixel Shift** (`0x130`) *(also unlocked in native `Shooting > Drive Mode > Pixel Shift Multi Shooting`)*
- **Dial & Prerequisites:** **Stills** mode, camera mounted on a **tripod**, **RAW** or **RAW & JPEG** enabled, Electronic Shutter allowed (camera auto-switches to silent IBIS stepping).
- **SD Output Folder:** Standard Sony `/DCIM/100MSDCF/DSCxxxxx.ARW` (4 or 16 consecutive `.ARW` frames tagged with Sony Pixel Shift metadata).

### Test Procedure
1. Mount camera on a sturdy tripod aimed at fine static texture (text, brick, test chart).
2. Open **Pixel Shift**, select **`On: 4 Shots`** (or **`On: 16 Shots`**), and pick an interval (e.g., **`Shortest`** or **`1 Sec`**).
3. Exit `MENU` to Stills Live View.
   - **Expected Cue:** Native Sony **Pixel Shift (`4` or `16`)** drive-mode icon appears on the Live View HUD.
4. Press the shutter button once.
   - **Expected Cue:** Camera automatically captures **4** (or **16**) silent frames in sequence with micro-IBIS sensor shifts between frames (0 NVRAM writes — safe to power off anytime without bricking!).
5. Copy the 4 or 16 `.ARW` files to a PC and combine them in **Sony Imaging Edge Desktop (Viewer -> Edit -> Create Pixel Shift Multi Shooting Composite Image)** or PixelShift2DNG to verify full RGB-per-pixel (4-shot) or 132 MP super-resolution (16-shot) output.

---

## 4. Pre-Capture Timeshift (0.3 s / 0.5 s / 1.0 s S1 & 0.5 s AF-ON)

- **Menu Path:** `MENU` > `My Menu` > `Cinema Lab: Tools` > **#8 Pre-Capture** (`0x29A`)
- **Dial & Prerequisites:** **Stills** mode, **Electronic Shutter** (`Shutter/Silent > Shutter Type > Electronic Shutter`), **Continuous Shooting** (`Hi` / `Hi+`).
- **SD Output Folder:** Standard Sony `/DCIM/100MSDCF/` (pre-buffered frames flushed immediately ahead of full shutter release).

### Test Procedure
1. Set **Stills** mode, **Electronic Shutter**, and **Continuous Shooting (`Hi` or `Hi+`)**.
2. Open **Pre-Capture** and select **`0.5s (S1)`** (or **`1.0s (S1)`**; choose **`0.5s (AF-ON)`** if using back-button focus).
3. Exit `MENU` to Stills Live View.
4. Aim at a moving subject (e.g., a running stopwatch on your phone screen!).
5. **Half-press shutter (`S1`)** (or hold **`AF-ON`** for `0.5s (AF-ON)`) for at least **1 second**, then **full-press (`S2`)** right when the stopwatch crosses a whole second (e.g., `05.00 s`).
   - **Expected Cue:** In Playback, inspect the burst sequence — the first saved frames will show timestamps **before** your full press (`~04.50 s`..`04.95 s`), proving the pre-capture ring buffer captured moments prior to S2!

---

## 5. EVF Auto:1 / Auto:2 Debounce & LCD-Only Lock

- **Menu Path:** `MENU` > `My Menu` > `Cinema Lab: Video` > **#12 EVF Auto & Debounce** (`0x02B`)
- **Dial & Prerequisites:** Stock `Setup > Finder/Monitor > Select Finder/Monitor` set to **`Auto`**. Works in both **Stills** and **Movie** modes.

### Test Procedure
1. **Test Anti-Chest 500 ms Debounce:** Select **`Auto:1 + 500ms`** (or **`Auto:2 + 500ms`**) and exit `MENU`.
2. Quickly wave your hand or thumb across the EVF eye sensor for **`< 400 ms`** (simulating waist-level shooting against your chest).
   - **Expected Cue:** Rear LCD stays **ON** with zero flicker / zero accidental EVF switch!
3. Now bring your eye up to the EVF and hold for **`> 500 ms`**.
   - **Expected Cue:** Display cleanly switches from LCD to EVF after the 500 ms debounce window.
4. **Test LCD-Only Lock:** Open **EVF Auto & Debounce**, select **`LCD-Only Lock`**, and exit `MENU`. Cover the EVF sensor completely with your hand.
   - **Expected Cue:** Rear LCD stays permanently locked ON regardless of eye-sensor occlusion. Select **`Off`** to restore stock Sony EVF switching.

---

## 6. Pro Audio Lab (VU + Peak Hold, Stereo Phase, Live Scope, 1 kHz Tone, SMPTE LTC)

- **Menu Path:** `MENU` > `My Menu` > `Cinema Lab: Tools` > **#16 Pro Audio Lab** (`0x3B4`)
- **Dial & Prerequisites:** **Movie** mode (best with headphones plugged in for Tone/LTC tests, or internal/external mic for live meters).

### Test Procedure
1. Flip lever to **Movie** mode, open **Pro Audio Lab**, and select **`Pro VU + Peak Hold`**. Exit `MENU`.
   - **Expected Cue:** Safe-zone L/R horizontal/vertical VU bar meters with falling peak-hold markers respond live when you speak or tap near the microphone.
2. Cycle through **`VU + Stereo Phase`** (adds real-time L/R correlation meter: `+1` mono/in-phase, `0` wide stereo, `-1` phase-inverted) and **`Live Audio Scope`** (real-time scrolling waveform oscilloscope).
3. *(With headphones / external recorder on 3.5 mm jack or internal speaker)* Select **`1kHz -20dB Tone`** -> verify clean continuous reference calibration tone at `-20 dBFS`.
4. Select **`SMPTE LTC Gen`** -> verify audible bi-phase-mark SMPTE LTC timecode signal generated cleanly for external audio sync.
5. Select **`Off`** when finished to stop tone/LTC output and clear the audio HUD.

---

## 7. Cinema Vitals (Vitals HUD Pill, 2-Axis Cine Level, Thermal Shield 48C, Black Box Log)

- **Menu Path:** `MENU` > `My Menu` > `Cinema Lab: Tools` > **#17 Cinema Vitals** (`0x3B7`)
- **Dial & Prerequisites:** Works in **Movie** and **Stills** modes; SD card required for **Black Box Log**.
- **SD Output Folder:** **`/PRIVATE/CINEMALAB/VITALS_xxxx.CSV`** (timestamped temperature, battery, mode, and attitude telemetry log).

### Test Procedure
1. Open **Cinema Vitals**, select **`Vitals HUD Pill`**, and exit `MENU`.
   - **Expected Cue:** Compact safe-zone telemetry pill displaying live internal sensor/board temperature (`C`) and battery vitals without obstructing Sony's top/bottom bars.
2. Select **`2-Axis Cine Level`** (and **`Full Vitals + Level`**), exit `MENU`, and tilt/roll the camera gently left/right and pitch up/down.
   - **Expected Cue:** Real-time roll & pitch artificial horizon bars track camera tilt smoothly and highlight level alignment.
3. Select **`Black Box Log`**, exit `MENU`, wait 5–10 seconds (or record a short clip), then select **`Off`**.
   - **Expected Cue:** Inspect SD card `/PRIVATE/CINEMALAB/` on PC — a `.CSV` telemetry log with live temperature/vitals rows is written cleanly.

---

## 8. Shutter Sound (Custom Mechanical & SD WAV Synthesizer)

- **Menu Path:** `MENU` > `My Menu` > `Cinema Lab: Tools` > **#18 Shutter Sound** (`0x16F`)
- **Dial & Prerequisites:**
  - **Stills** mode + **Electronic Shutter** (`Shutter Type = Electronic Shutter`)
  - **`Setup > Sound Option > Audio Signals = On`** (Volume >= 3)
  - **`Shooting > Shutter/Silent > Silent Mode = Off`**
- **Optional Custom SD WAV:** Place a short mono/stereo PCM `.WAV` file at **`/PRIVATE/CINEMALAB/SHUTTER.WAV`** on the SD card.

### Test Procedure
1. Confirm **Electronic Shutter**, **Audio Signals = On**, and **Silent Mode = Off**.
2. Open **Shutter Sound** and select **`Leica M Click`** (or **`Film SLR Mech`**, **`Hasselblad Leaf`**, **`Contax G2 Snick`**, **`Soft Studio Tick`**).
3. Select **`Preview Sound`** (Row 7) right inside the menu.
   - **Expected Cue:** Immediate audible playback of the selected shutter preset through the camera speaker.
4. Exit `MENU` to Stills Live View and press the shutter button (`S2`) to take a photo.
   - **Expected Cue:** Each silent Electronic Shutter exposure triggers the chosen synthetic mechanical shutter click cleanly in sync with capture.
5. *(Optional)* Copy your own short PCM `.WAV` to `/PRIVATE/CINEMALAB/SHUTTER.WAV`, select **`SD Custom WAV`**, and press `Preview Sound` / shutter to confirm custom sample playback.

---

## 9. Swipe Clean UI (Touchscreen Progressive Overlay Declutter)

- **Menu Path:** Always active (no menu toggle needed; `swipe_clean_ui_c2_v1`)
- **Dial & Prerequisites:** **`Setup > Touch Operation > Touch Operation = On`**, on **Live View** (rear LCD active, `MENU` closed).

### Test Procedure
1. Enable one or more Cinema Lab HUD overlays (e.g., **Cinema Scopes**, **Cinema Vitals**, or **Pro Audio Lab**) and exit `MENU` to LCD Live View.
2. **Swipe horizontally (left or right)** cleanly across the rear LCD touchscreen.
   - **Expected Cue (Progressive Clean Cycle):**
     - **Swipe 1:** Hides Sony's left/right touch icons cleanly (stock Sony touch-icon hide).
     - **Swipe 2:** Engages Cinema Lab Clean Mode (`xpan+0x0FE4`), hiding Cinema Lab HUD overlays for an unobstructed composition view (toast confirmation).
     - **Swipe 3 (or reverse swipe):** Restores all Cinema Lab overlays and Sony touch icons cleanly.

---

## 10. Digital Slate (Visual Clapper Card, JSON Sidecar, SD Speed Bench)

- **Menu Path:** `MENU` > `My Menu` > `Cinema Lab: Tools` > **#9 Digital Slate** (`0x0A7`)
- **Dial & Prerequisites:** **Movie** mode (for auto-logging clips), **Audio Signals = On** (for slate sync tone), SD card inserted.
- **SD Output Folder:** **`/PRIVATE/CINEMALAB/<CLIP>_SLATE.JSON`** (also auto-synced as `ReelName` into CinemaDNG!).

### Test Procedure
1. Open **Digital Slate**, verify **`Auto-Log`** is On, and use **`Next Roll`** / **`Next Scene`** / **`Next Take`** to advance e.g. to `R01 / S02 / T01`.
2. Select **`Show Slate Card`** and exit `MENU` to Movie Live View.
   - **Expected Cue:** Full-screen visual clapperboard slate card displays Roll, Scene, Take, timecode, FPS, and lens/exposure metadata (plus sync beep when triggered).
3. Start and stop a short 3-second Movie recording (or select **`Dump JSON Now`** inside **Digital Slate**).
   - **Expected Cue:** Toast confirms sidecar saved; SD card `/PRIVATE/CINEMALAB/` contains `*_SLATE.JSON` with matching Roll/Scene/Take and zero PII.
4. Select **`SD Speed Bench`** inside **Digital Slate**.
   - **Expected Cue:** Non-destructive sequential SD write/read benchmark runs briefly and reports measured MB/s throughput on screen, removing its temporary test file cleanly afterward.

---

## 11. CP Wake-Heal (Automatic Suspend-to-RAM Recovery)

- **Menu Path:** Always active background daemon (`cp_wake_heal_c2_v1` / `cp_wake_heal_pal_c2_v1`)
- **Dial & Prerequisites:** Set `Setup > Power Setting Option > Power Save Start Time` to **`10 Sec`** (for fast testing), and enable an active CP feature (e.g., **Open Gate** or **FF 4K 60p** or **Tally LED**).

### Test Procedure
1. Enable **Open Gate** (or **FF 4K 60p**) in `Cinema Lab: Video` and confirm it works on Live View.
2. Leave the camera untouched for **10 seconds** (or turn power switch briefly to sleep / wait for Power Save auto-sleep) until the LCD turns off and the camera enters suspend-to-RAM.
3. Half-press the shutter button (`S1`) to wake the camera from sleep.
   - **Expected Cue:** Within ~1–2 seconds of waking, the wake-heal daemon detects CP re-initialization, re-applies the volatile CP patches automatically, and emits toast **`WAKE-HEAL · CP RESTORED`** — Open Gate / 4K 60p / LUT / XPAN remain active with zero USB reconnection required!

---

## 12. Wave 33.2 (`v33.2`) Round 3B Real-Silicon Fixes, SOOC/Media Tools & Wave 34 Blueprint

### 12A. Round 3B Real-Silicon Fixes Verified Across 12 Modules (`36` `.so`, `0` NAND / `0` NVRAM)
- **Strict 0-NAND eSOL PrFILE2 `libInfraFsys.so` SD API (`6` modules):** `pro_audio_lab`, `stills_fx`, `ultra_hdr`, `ghost_overlay`, `cinema_vitals`, and `digital_slate` strictly resolve `/dev/mmca` / `/dev/mmcb` via `Fsys_GetDriveLetter` (fail-closed when unmounted, zero `'A'`/NAND fallback, GOT-guarded PLTs).
- **Default-ON Cinema HUD & Stage-1/2 Swipe:** `xpan_stills_c2_v1` renders enabled Cinema Lab overlays immediately across all Sony `DISP` modes (including `DISP=NO_INFO`) and auto-unmutes on new actions; `swipe_clean_ui_c2_v1` (`1,276 B` cave) cleanly drives Stage-1 Sony LiveView hide (`PRM 0x0930/0x0937/0x093E` + `hideCpWidget`) while keeping Cinema Lab HUD visible, Stage-2 full clean view, and reverse restore.
- **OG-Flush Ghost & Spot IRE:** `ghost_overlay_c2_v1` resolves live Open Gate (`og_mode in {1,2,6}`) & Stills viewports to 100% flush `[0..240)` (`y=0..479`) and exports `.PPM` via strict 0-NAND `Fsys_*`.
- **Real `upm.ko` Cinema Vitals & 0-Freeze Audio/Thermal Isolation:** `cinema_vitals_c2_v1` queries live kernel `upm.ko` (`qid=0x8092026F` temps/voltage/battery) + 1 Hz `Fsys_GetFreeSpace` on `SCHED_OTHER`, eliminating Thermal Shield and Pro Audio WAV stalls.
- **`hideCpWidget` Digital Slate Clarity:** `digital_slate_c2_v1` hides Sony CP shutter/F-stop/ISO widgets during the 2.0 s clap (unconditionally restoring on exit/menu/shutdown), raises bottom text above Sony's exposure bar (`bot_guard=11%`), and cleans `BENCH.TMP` via `Fsys_Remove`.
- **Opt-In Camera Arcade Input Guard:** `arcade_optin_c2_v1` adds a `232 B` upstream `onKeyEvent` key-swallow cave (`0x01655400`, `0x0179A20C → 0x01E7A054`) blocking stray dial/ring inputs during gameplay while always passing `MENU/REC/PLAY/S1/S2/Power/Mode`.
- **HW Tally, Bokeh, Pre-Capture, Auto Subject AI & Ultra HDR:** Fixed HW Tally master REC state (`0x07E54C20`) + 1-based Bokeh PRM (`0x07E6F200/20`); unlocked all 5 Pre-Capture inhibit rows (`0x5AABA10..CF0`); fixed Auto Subject AI `UNFOCUSING=4` + live volatile `PRM 0x68C/0x7C4` sync; upgraded Ultra HDR with basename-safe `Fsys_Rename`, non-dot 8.3 `.TMP`/`.BAK`, and clear `SET RAW+JPEG` UX.

### 12B. Beat-Fuji SOOC, Clean SD Organizer, BT Audit & Wave 34 Blueprint
- **Beat-Fuji SOOC (`stills_fx_c2_v1` + `tools/sooc_recipe_studio.py`):** In-camera Rows 11–12 add **Optical Mist** (`Off / Black 1/8 / Black 1/4 / White HDF`) and **Color Chrome** (`Off / Weak / Strong`), paired with the offline SOOC Recipe Studio CLI/exporter (`python -B tools/sooc_recipe_studio.py`).
- **Clean `Photos/` & `Videos/` SD Organizer (`tools/clean_media_organizer.py`):** Non-destructive desktop/SD workflow sorting Sony `DCIM/` + `PRIVATE/M4ROOT/CLIP/` + Cinema Lab sidecars cleanly into `Photos/` and `Videos/`.
- **Ver. `2.01` BT HFP/A2DP Binary Truth Audit:** [`docs/WAVE33_BT_HEADSET_HFP_A2DP.md`](WAVE33_BT_HEADSET_HFP_A2DP.md) (HFP SCO compile-time stripped in `bsa_server`, `0` kernel BT `.ko`, live A2DP Source `BSA_Av*` + `SBC_Encoder` & Sink `BSA_Avk*` proven).
- **Wave 34 Continuous 24p RAW Video Blueprint:** [`docs/WAVE34_CONTINUOUS_RAW_VIDEO_SILICON_RESEARCH.md`](WAVE34_CONTINUOUS_RAW_VIDEO_SILICON_RESEARCH.md) (`CAM0 L0 AIF_RawOut` + `/dev/pcidma` Path A + CP `DevHdmiCmdUpdateRawPin` Path C + Imola2 10b 4:2:2 HEVC All-I 600M bonus).

---

## Troubleshooting Quick Reference

| Symptom | Root Cause | Fix |
|---|---|---|
| RAW Lab toast says `RAW LAB: SWITCH TO STILLS!` | Top lever is on Movie or S&Q | Flip top lever to **Still** |
| RAW Lab toast says `RAW LAB: SET UNCOMPRESSED RAW!` | Camera is in Compressed or Lossless RAW | Set `RAW File Type = Uncompressed` |
| RAW Lab files not visible in camera Playback | Sony Playback hides `.DNG` files | Inspect `/DCIM/103RAWN/` & `/DCIM/104CDNG/` on PC |
| Bokeh Shutter stays silent / warns in Movie mode | Hybrid EFCS/E-Shutter is Stills-only | Switch to **Stills** (`M`/`S` mode, flash Off) and cross `1/1000 s` |
| Shutter Sound is silent | Mechanical shutter, Silent Mode On, or Audio Signals Off | Use **Electronic Shutter** + `Silent Mode = Off` + `Audio Signals = On` |
| Swipe Clean UI doesn't respond | Touch Operation disabled or Menu open | Enable `Touch Operation = On` and exit `MENU` to LCD Live View |
