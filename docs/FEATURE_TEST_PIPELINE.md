# Project a7C II `v38.0` — 4-Session Real-Silicon Verification & Proof Playbook

Practical, step-by-step physical hardware test guide for **Sony ILCE-7CM2 (a7C II, Official Firmware Ver. `2.01`, `361` SHA-256 pinned `.so` modules, Waves 1–38)**. Running these four short sessions verifies every remaining **Verified on Firmware / QEMU** and **Lab / R&D** capability on physical silicon so proven features can be promoted to **Proven on Real Silicon** and any hardware edge case can be diagnosed immediately.

Every session below runs **100% in volatile LPDDR4 RAM (`0` NAND writes, `0` mod NVRAM writes)** — pulling the NP-FZ100 battery for **10–15 seconds** restores 100% factory Sony Ver. `2.01` at any time.

---

## Copy-Paste PowerShell Setup (Run Once Per Terminal — Eliminates `Errno 2`)

Paste these **4 lines** at the top of any PowerShell window (whether you opened it inside the repo root, `docs\`, or the parent workspace folder) so `$PY`, `$REPO`, and `$SRC` resolve automatically and zero `.pyc` bytecode is ever written:

```powershell
$env:PYTHONDONTWRITEBYTECODE = "1"
$REPO = if (Test-Path ".\tools\apply_a7cii_suite.py") { (Resolve-Path ".").Path } elseif (Test-Path "..\tools\apply_a7cii_suite.py") { (Resolve-Path "..").Path } elseif (Test-Path ".\sony-a7cii-feature-research\tools\apply_a7cii_suite.py") { (Resolve-Path ".\sony-a7cii-feature-research").Path } else { Read-Host "Full path to cloned project-a7cii repo" }
$SRC  = Split-Path -Parent $REPO
$PY   = @("$SRC\a7cii-open-gate-test\windows\.venv\Scripts\python.exe", "$REPO\.venv\Scripts\python.exe", (Get-Command python -ErrorAction SilentlyContinue).Source) | Where-Object { $_ -and (Test-Path $_) } | Select-Object -First 1
```

---

## Pre-Flight Rules (30 Seconds Before Starting)

Complete these six checks once on your a7C II before Session 1:

1. **Top Dial & USB Mode:** Set the top Still/Movie/S&Q lever to **Stills**, set `Setup → USB → USB Connection Mode = Mass Storage (MSC)`, and insert a formatted **SDXC card** with free space (UHS-II V90 recommended for Session 3 RAW Video).
2. **Stills & Audio Prerequisites:**
   - `Shooting → Image Quality → File Format = RAW & JPEG` *(needed by Ultra HDR, Custom Crop + Leica M11 Upright `.XMP`, Pixel Shift, and Apple Live Photo)*
   - `Shooting → Image Quality → RAW File Type = Uncompressed` *(mandatory for RAW NR, 3-Shot RAW HDR, 4-Shot Pixel Shift Merge, and CinemaDNG 1.4)*
   - `Setup → Sound Option → Audio Signals = On` (`Volume >= 3`) and `Shooting → Shutter/Silent → Silent Mode = Off` *(needed by Custom Shutter Sounds, Digital Slate beep, and DOOM E1M1 SFX)*
   - `Setup → Touch Operation → Touch Operation = On` *(needed by 2-Stage Clean Swipe)*
   - `Setup → Finder/Monitor → Select Finder/Monitor = Auto` and `Monitor Brightness = Manual (0)` or `Sunny Weather` *(makes Stealth LCD Dim unmistakable)*
3. **Proxy Recording for High-FPS / 2-Core Lab Modes:** Default-ON `proxy_autogate_c2_v1` auto-mutes Proxy upstream on 120p / 240p / FF 60p / 2-Core Lab modes, **but for Session 3 isolated Lab tests explicitly verify `Shooting → Image Quality/Rec → Proxy Settings → Proxy Recording = Off`** so Sony's proxy encoder never contends with experimental sensor modes.
4. **Always Exit `MENU` to Live View:** Overlays, triggers, sound hooks, and capture workers pause intentionally while `MENU` is open. After picking a menu row, press `MENU` (or half-press `S1`) back to Live View.
5. **Before Pulling the Battery After Any Soft Crash or Freeze (Critical!):**
   If a test ever hangs, soft-crashes, or reboots unexpectedly, **do NOT pull the battery immediately** if USB Service Mode still responds! Plug USB-C in first and capture `/log` + `AVCAM_ULOG` + `klog` strictly read-only (`0` RAM writes):
   ```powershell
   & $PY -B "$SRC\run_rec_crash_diag.py" --go
   & $PY -B "$REPO\tools\parse_camera_logs.py"
   & $PY -B "$REPO\tools\apply_a7cii_suite.py" --telemetry all --go
   ```
   *(If the camera is completely unresponsive, pull the NP-FZ100 battery for 10–15 seconds, reboot to stock, and then run `& $PY -B "$SRC\run_rec_crash_diag.py" --go` to inspect persisted `/log` crash entries.)*
6. **Clean Cold Boot Between Sessions:** Pull the battery for **10 seconds** (or run `& $PY -B "$REPO\tools\apply_a7cii_suite.py" --putback --go` in Stills mode) between Session 1, Session 2, and each isolated Lab mode in Session 3 so every session starts from clean Ver. `2.01` RAM.

---

## Session 1 — Core Flagship (`67` Steps) + Wave 38 Fixes (Pixel Shift Guard, 60 fps NEON Glow/Halation & Leica M11 Upright `.XMP`)

Start from a clean cold boot in **Stills** mode (`USB Connection Mode = Mass Storage`) and apply the Flagship suite in one command:

```powershell
& $PY -B "$REPO\tools\apply_a7cii_suite.py" --mode multi --go
```

*(For PAL regions add `--pal`; to verify offline before plugging in USB, swap `--go` for `--strict-pins --selftest`. Cinema Lab lives in `MENU → Tab 0 (My Menu)` across `Cinema Lab: Video` [16 tools], `Cinema Lab: Tools` [18 tools], and `Cinema Lab: Pro Lab` [8 tools].)*

### Part 1A — Wave 38 & Wave 35 Real-Silicon Fixes (Verify & Film/Photo Each)

- [ ] **1. Wave 38 60 fps Zero-Division NEON Live Film FX (Pro-Mist Glow, Halation & 35mm Grain)**
  - **Path:** `MENU → Cinema Lab: Tools → Live Film FX` → test **`Pro-Mist Glow`**, **`CineStill 800T Halation`**, and **`Kodak 500T Grain`** → exit `MENU`.
  - **Action:** Point at a bright lamp/LED or window highlight and **pan fast left/right** on both the rear **LCD** and **OLED EVF** while filming the rear screen with your phone.
  - **Pass Criteria:** Wave 38's primary 60 fps `LC PRC` (`0x0169d840`) frame tap and zero-division NEON pipeline (`20 → 0` `udiv/sdiv`, `872` NEON ops, up to `2.64×` faster blits) keep Pro-Mist Glow and 800T Halation locked tightly to fast pans on both LCD and EVF with zero trailing ghost lag; HUD/guides remain crisp on top; switching back to `Off` tears down cleanly with zero race or freeze.

- [ ] **2. True 2-Stage Clean Swipe (Hides Histogram + Top/Bottom Bars + CP Widgets)**
  - **Path:** Always active on LCD Live View (`Touch Operation = On`). Turn on a Cinema Lab overlay first (e.g., `Cinema Vitals → Vitals HUD Pill` or `Frame Guides`) and make sure Sony's Histogram (`DISP`) is visible.
  - **Action:**
    1. **Swipe Right once** across the rear LCD.
    2. **Swipe Right a second time** across the rear LCD.
    3. **Swipe Left once** (and also test pressing `MENU` or `Playback`).
  - **Pass Criteria:**
    - `1× Right`: hides Cinema Lab HUD overlays cleanly.
    - `2× Right`: hides **Sony's Histogram, Top/Bottom DISP bars, AND remaining hardcoded CP exposure/battery widgets (`hideCpWidget`)** for a pure frameless monitor.
    - `1× Left` (or `MENU`/`Playback`): restores every Sony widget and Cinema Lab overlay unconditionally with zero stuck hidden digits.

- [ ] **3. Un-Greyed `EVF Auto & Debounce`**
  - **Path:** `MENU → Cinema Lab: Video → #12 EVF Auto & Debounce` (test in both **Stills** and **Movie** standby; `Select Finder/Monitor = Auto`).
  - **Action:** Confirm the menu is **no longer greyed out**; select **`Auto:2 + 500ms`** → exit `MENU` → wave hand briefly (`< 400 ms`) across EVF sensor → hold eye to EVF (`> 500 ms`). Also test **`LCD-Only Lock`**, then return to `Off`.
  - **Pass Criteria:** Selectable immediately with no `"disabled"` popup; brief hand wave keeps LCD steady without flicker; `> 500 ms` switches cleanly to EVF.

- [ ] **4. Wave 38 Pixel Shift Prerequisite Guard (`CaptureManager.cpp:2082` Semi-Crash Fix)**
  - **Mandatory Sony Ver. `2.01` CP Prerequisites (All 5 Enforced Fail-Closed by Wave 38):**
    1. **Stills Mode + `P` / `A` / `S` / `M` Exposure Dial** *(NOT Movie/S&Q, NOT Auto/Scene)*
    2. **Electronic Shutter / Silent Mode = ON** *(NOT Mechanical / EFCS)*
    3. **File Format = `RAW`, `RAW & JPEG`, or `RAW & HEIF`** *(NOT JPEG/HEIF-only)*
    4. **Drive Mode = Single Shooting** *(NOT Continuous / Self-Timer / Bracket)*
    5. **Flash Mode = Flash Off**
  - **Path:** **Stills** mode → `MENU → Cinema Lab: Tools → #7 Pixel Shift`.
  - **Action:**
    1. **Fail-Closed Guard Check (First!):** Intentionally leave **Mechanical Shutter** (or **JPEG-only**, or **Continuous Drive**) active and pick **`On: 4 Shots`** → verify Wave 38 blocks the commit with `0` IPC sent, zero semi-crash, and displays the exact actionable toast (`SET E-SHUTTER / SILENT`, `SET RAW / RAW+JPG`, `SET SINGLE DRIVE`, `SET P/A/S/M MODE`, `TURN FLASH OFF`, or `USE STILLS MODE`).
    2. **Live 4-Shot Capture:** Set all 5 prerequisites (`P/A/S/M` + **Electronic/Silent Shutter** + **RAW/RAW+JPG/HEIF** + **Single Drive** + **Flash Off**) → select **`On: 4 Shots`** (`Shortest` interval) → exit `MENU` → confirm Sony's native Pixel Shift `4` icon appears → press shutter once on a steady surface/tripod.
  - **Pass Criteria:** Illegal states are refused safely with clear guidance and zero `CaptureManager.cpp:2082` stall; legal state captures 4 silent micro-IBIS shifted `.ARW` frames cleanly (`0` NVRAM writes). Set back to `Off` afterward.

- [ ] **5. Movie-Only `Open Gate` Menu**
  - **Path:** `MENU → Cinema Lab: Video`.
  - **Action:** Open `Cinema Lab: Video` with the top lever in **Stills** mode, then exit `MENU`, flip the lever to **Movie** mode, and re-open `Cinema Lab: Video`.
  - **Pass Criteria:** In **Stills** mode, the greyed-out `Open Gate` row is **cleanly hidden**; in **Movie** mode, `Open Gate` appears and switches modes live (`4K 3:2`, `5.7K 3:2`, etc.).

- [ ] **6. Audible Live E-Shutter Capture Sounds**
  - **Path:** **Stills** mode + **Electronic Shutter** + `Audio Signals = On` + `Silent Mode = Off` → `MENU → Cinema Lab: Tools → #18 Shutter Sound`.
  - **Action:** Select **`Leica M Click`** (or **`Film SLR Mech`**) → test `Preview Sound` → exit `MENU` → press **full shutter (`S2`)** to take 2–3 real stills. Then flip to **Movie** mode and press **REC**.
  - **Pass Criteria:** You hear a crisp audible mechanical click on every real e-shutter still capture, and **complete silence** during Movie REC.

### Part 1B — Stills, Leica M11 Upright `.XMP`, Cinema & Hardware Tools (Same Session!)

- [ ] **7. 9-Ratio Custom Crop + Wave 38 Leica M11 Automatic Upright `.XMP` Sidecar**
  - **Path:** **Stills** mode (`RAW & JPEG`) → `MENU → Cinema Lab: Tools → #3 Pano Crop (XPAN)`.
  - **Action:**
    1. Pick **`65:24 XPAN`** (or **`4:5`** / **`9:16`**) → exit `MENU`.
    2. Aim at a doorway, window frame, or bookshelf while intentionally tilting the camera upward ~`10°` (pitch) and rolling ~`3°` → take 2 stills.
    3. Inspect the resulting `DSC0xxxx.xmp` beside your untouched 33 MP `.ARW` in `/DCIM/100MSDCF/` in Adobe Lightroom / ACR or a text editor on PC.
  - **Pass Criteria:** Cropped JPEG appears cleanly on SD **and** `DSC0xxxx.xmp` contains both `crs:HasCrop="True"` and live Ver. `2.01` IMU Leica M11 Upright metadata (`crs:UprightVersion="151388160"`, `crs:UprightTransformCount="6"`, `crs:PerspectiveVertical`, `crs:PerspectiveRotate`, `crs:UprightFocalLength35mm`, `exif:CameraElevationAngle`, `aux:CameraPitchDeg`, `aux:CameraRollDeg`) written over strict 0-NAND `libInfraFsys.so`, straightening verticals automatically in Lightroom/ACR. Set back to `Off`.

- [ ] **8. `Fsys` 3-Shot RAW HDR Merge & 4-Shot Pixel Shift True-RGB Merge**
  - **Path:** **Stills** mode + **`RAW File Type = Uncompressed`** → `MENU → Cinema Lab: Tools → #14 RAW NR Stack`.
  - **Action:**
    1. Select **3-Shot RAW HDR Merge** → exit `MENU` → hold steady while burst fires and merges.
    2. Select **4-Shot Pixel Shift True-RGB Merge** (tripod/table) → exit `MENU` → wait for completion toast.
  - **Pass Criteria:** Unmistakable completion toasts (`RAW LAB · SAVED ...`), zero freezes, and merged 16-bit `.DNG` files appear on the SD card under **`/DCIM/103RAWN/`** (HDR) and **`/DCIM/109PXSH/`** (Pixel Shift True-RGB). *(Remember: Sony Playback hides `.DNG` — verify files on PC!)*

- [ ] **9. Pre-Capture Time-Shift (`0.3 s / 0.5 s / 1.0 s`)**
  - **Path:** **Stills** + **Electronic Shutter** + **Continuous Drive (`Lo/Mid/Hi/Hi+`)** → `MENU → Cinema Lab: Tools → #8 Pre-Capture` → select **`0.5s (S1)`** (or `0.5s (AF-ON)`).
  - **Action:** Exit `MENU`, point at a phone stopwatch, **half-press `S1` (or hold `AF-ON`) for 1.5 s** → verify live **`PRE-CAP BUFFERING`** cue → press **`S2`** right as the stopwatch crosses a whole second.
  - **Pass Criteria:** Burst playback contains frames timestamped **before** your full press (`~0.5 s` earlier). Set back to `Off`.

- [ ] **10. Continuity Ghost + Live Spot IRE / Stop Meter**
  - **Path:** `MENU → Cinema Lab: Tools → #15 Ghost & Spot IRE`.
  - **Action:** Select **`Grab Ref Frame`** → exit `MENU` → switch to **`Onion Skin 50%`**, **`Split Wipe 50/50`**, **`Edge Diff Match`**, and **`Spot IRE + Stop`**. Move camera slightly to verify alignment overlay and point at bright/dark areas to watch IRE & S-Log3 Stop update live. Set back to `Off`.

- [ ] **11. Pro Audio Lab & SMPTE LTC**
  - **Path:** **Movie** mode → `MENU → Cinema Lab: Tools → #16 Pro Audio Lab`.
  - **Action:** Verify **`Pro VU + Peak Hold`**, **`VU + Stereo Phase`**, and **`Live Audio Scope`** respond to speech/taps; trigger **`1kHz -20dB Tone`** and **`SMPTE LTC Gen`** (check `/DCIM/106AUD/` on SD for generated `.WAV` files with zero UI freeze). Set back to `Off`.

- [ ] **12. Cinema Vitals + 48 °C Thermal Shield**
  - **Path:** `MENU → Cinema Lab: Tools → #17 Cinema Vitals`.
  - **Action:** Test **`Vitals HUD Pill`** (live sensor temp °C, battery voltage/%, SD free space), **`2-Axis Cine Level`** (tilt roll/pitch), and **`Black Box Log`** for 10 seconds → confirm `/PRIVATE/CINEMALAB/THERMAL_LOG.CSV` (or `VITALS_*.CSV`) writes cleanly on SD. Set back to `Off`.

- [ ] **13. Hardware Cinema Control (Front+Rear Tally, Stealth Dim, Bokeh Shutter > `1/1000 s`)**
  - **Path:** `MENU → Cinema Lab: Video → #15 Cinema HW Control`.
  - **Action:**
    1. Run **`Tally Pulse Test`** (both front lamp + rear bottom-left access LED flash 300 ms).
    2. Set **`Tally: Front+Rear`** (and optionally **`1Hz Pulse`**) → exit `MENU` in Movie → press **REC** → verify both LEDs light during REC and turn off on STOP.
    3. Toggle **`Stealth LCD: Dim`** → exit `MENU` → verify immediate rear LCD dim (`MENU` restores brightness).
    4. In **Stills** (`M`/`S`, flash Off), toggle **`Bokeh: Auto >1/1000`** → exit `MENU` → roll shutter from `1/640 s` up past `1/1250 s` and back to `1/640 s` → confirm live `E-SHUTTER` / `EFCS` switch toasts.
    5. Select **`All Controls: Off`**.

- [ ] **14. Auto Subject AI + Focus-Hold Pro + Bad-Pixel DDX + IBIS Assist**
  - **Path:** `MENU → Cinema Lab: Pro Lab` (`G03 #1..#5`).
  - **Action:** Open **`Auto Subject AI`** (point at a face/pet/object to verify subject auto-detection), **`Focus-Hold Pro`** (verify AF lock / smart trigger), **`Bad-Pixel DDX`** (check menu/status cleanly), and **`IBIS Assist`** (set shutter `<= 1/15 s` in Stills to verify live stability box & focal-length pill). Return all to `Off`.

- [ ] **15. Digital Timecode Slate (Clap + Beep + Off Toggle)**
  - **Path:** **Movie** mode (`Audio Signals = On`) → `MENU → Cinema Lab: Tools → #9 Digital Slate`.
  - **Action:** Trigger **`Show Slate Card`** → exit `MENU` → confirm full-screen 2.0 s optical clapboard hides Sony CP exposure digits cleanly (`hideCpWidget`), sounds the sync beep, and writes `/PRIVATE/CINEMALAB/*_SLATE.JSON` after a 3 s test clip (or `Dump JSON Now`). Confirm toggling `Off` restores stock exposure digits cleanly.

- [ ] **16. Suspend-to-RAM Wake-Heal (Power OFF 3 s → Power ON)**
  - **Action:** Leave an active CP feature enabled (e.g., **Open Gate** in Movie mode), unplug USB, switch the physical **Power switch OFF for 3 seconds**, then switch **Power ON** (do NOT pull the battery).
  - **Pass Criteria:** Within ~1–2 s of waking, **`WAKE-HEAL · CP RESTORED`** appears and Open Gate / Cinema Lab menus continue working with zero crash and zero USB reconnect.

---

## Session 2 — Waves 35–38 AP Frontier Pack (`78` Steps, 1 Combined USB Command, `0` CP Risk)

Pull the battery for **10 seconds** for a clean cold boot, return dial to **Stills** (`Mass Storage`), and load all **10** Waves 35–38 opt-in AP Frontier modules together in ONE safe USB session (`0` CP sensor changes):

```powershell
& $PY -B "$REPO\tools\apply_a7cii_suite.py" --mode multi --bt-a2dp --bt-earbud-mic --field-triggers --vintage-lens --wifi-gallery --apple-live-photo --face-af-burst --melanin-lab --af-pro --arcade-optin --go
```

*(Verify offline first anytime by replacing `--go` with `--strict-pins --selftest` — confirms all `78/78` steps and `361` SHA-256 pins with `0` USB traffic.)*

### Exact Ver. `2.01` Menu Locations for All 10 Frontier Modules

| # | Flag | Menu Title | Exact On-Camera Sony Menu Path |
| :---: | --- | --- | --- |
| 1 | `--bt-a2dp` | **`BT A2DP Monitor`** | `MENU → Shooting (Red) → Shooting Mode → BT A2DP Monitor` |
| 2 | `--bt-earbud-mic` | **`BT Earbud Mic`** | `MENU → Shooting (Red) → Shooting Option → Selection/Memo Shot → BT Earbud Mic` |
| 3 | `--field-triggers` | **`Field Auto-Triggers`** | `MENU → Shooting (Red) → Image Quality/Rec → Time-lapse Settings → Field Auto-Triggers` |
| 4 | `--vintage-lens` | **`Vintage Lens Bank`** | `MENU → Exposure/Color (Pink) → Exposure → Vintage Lens Bank` |
| 5 | `--wifi-gallery` | **`Wi-Fi Gallery`** | `MENU → Playback (Blue) → Selection/Memo → Wi-Fi Gallery` |
| 6 | `--apple-live-photo` | **`Apple Live Photo`** | `MENU → Shooting (Red) → Image Quality/Rec → Movie Settings → Apple Live Photo` |
| 7 | `--face-af-burst` | **`Face-AF & Burst Ctrl`** | `MENU → Shooting (Red) → Image Quality/Rec → S&Q Settings → Face-AF & Burst Ctrl` |
| 8 | `--melanin-lab` | **`Melanin & Skin Lab`** | `MENU → Shooting (Red) → Image Quality/Rec → Movie Settings → Melanin & Skin Lab` |
| 9 | `--af-pro` | **`AF Pro & Face-AE`** | `My Menu → Add Item` / `Fn` / `Custom Key` → **`AF Pro & Face-AE`** *(dead-parent leaf `0x00A1`, 0 stock-container leaks)* |
| 10 | `--arcade-optin` | **`Camera Arcade`** (`Mini-DOOM 3D`) | `MENU → Tab 0 (My Menu) → Cinema Lab: Pro Lab → Camera Arcade → Mini-DOOM 3D` |

### Step-by-Step Verification Checklist (Test in Order)

- [ ] **1. `--bt-a2dp` — Wireless Bluetooth `A2DP` Headphone Monitoring**
  - **Menu:** `Shooting → Shooting Mode → BT A2DP Monitor` (ensure `Network → Bluetooth → Bluetooth Function = On`).
  - **Steps:** Put Bluetooth earbuds/headphones into pairing mode → select **`Scan & Pair Earbuds`** → wait for **`A2DP · CONNECTED`** toast → select **`Test 1kHz Tone -> BT`** (confirm you hear the crisp 2 s 1 kHz stereo tone in your earbuds!) → switch to **`Monitor Live (48kHz)`** and **`Monitor + Low-Lat`** → select **`Off`** when finished (confirm clean disconnect).

- [ ] **2. `--bt-earbud-mic` — Direct AirPods / WF-1000XM5 BT Earbuds Wireless Mic**
  - **Menu:** `Shooting → Shooting Option → Selection/Memo Shot → BT Earbud Mic` (`Bluetooth Function = On`).
  - **CRITICAL SAFETY ORDER — RUN ROW 1 FIRST!**
    1. **Step 1 (Zero-Patch Hardware Probe):** Select **Row 1: `BCM4339 SCO Probe (5s)`** FIRST! This installs **ZERO `bsa_server` RAM patches**, queries `0x1002`/`0x1005` + tests `0xFC1C` SCO-over-HCI routing and immediately restores `0xFC1C` back to stock. **Photograph or write down the exact toast** (e.g., `BT SCO PROBE · PASS (043D)`, `BT SCO PROBE · PASS (0428)`, or any hex code like `BT SCO PROBE · FC1C 0x12`) and run `--telemetry all --go` if it fails!
    2. **Step 2 (Offline DSP Loopback):** Select **Row 5: `Loopback Self-Test`** → confirm `BT MIC TEST · PASS`.
    3. **Step 3 (Live Earbuds — ONLY after Row 1 reports `PASS`):** Put AirPods / Sony WF-1000XM5 in pairing mode → select **Row 2: `Pair / Connect Earbuds`** → wait for pairing/SLC confirmation → switch to **Row 3: `Live Mic (16kHz mSBC)`** (and test **Row 4: `Live Mic (8kHz CVSD)`** as fallback) → record a 5-second Movie clip speaking into the earbuds → play back clip on PC to confirm recorded voice clarity!
    4. Select **Row 0: `Off`** when done to restore `bsa_server` stock bytes cleanly.

- [ ] **3. `--field-triggers` — Trap Focus, Motion, Lightning & Audio Clap Triggers**
  - **Menu:** `Shooting → Image Quality/Rec → Time-lapse Settings → Field Auto-Triggers`.
  - **Steps:**
    1. **Audio Clap Trigger:** Select **`Audio Clap Trigger`** → exit `MENU` in **Stills** → clap sharply near the camera → confirm shutter fires (`1.5 s` debounce). Flip to **Movie** → clap again → confirm Movie REC starts/stops.
    2. **Motion Auto-Capture:** Place camera still on a table → select **`Motion Auto-Capture`** → exit `MENU` → wait 1 s to settle → wave hand across center of frame → confirm auto-capture triggers.
    3. **Trap Focus (Single):** In **Stills** (AF-S or MF) → select **`Trap Focus (Single)`** → exit `MENU` → bring an object cleanly into the focus plane → confirm single S2 capture fires on focus lock.
    4. *(Optional)* Test **`Lightning Trigger`** in a dim room by flashing a phone LED briefly. Return to **`Off`**.

- [ ] **4. `--vintage-lens` — Vintage Manual Lens Sharpness Bar & 8-Slot Auto-IBIS Bank**
  - **Menu:** `Exposure/Color → Exposure → Vintage Lens Bank`.
  - **Steps:**
    1. Select **`2: 35mm f/1.4`** (or **`4: 58mm Helios`**) → confirm toast `LENS · 35mm f/1.4 · IBIS 35mm` → open Sony's `SteadyShot → SteadyShot Adjust / Manual Focal Length` and confirm IBIS switched immediately to `35mm` (`60mm` for 58mm) with zero NVRAM writes.
    2. Exit `MENU` to Live View and rack manual focus across a high-contrast target → watch the **live sharpness percentage / peaking bar** climb to `100%` at critical focus.
    3. *(Optional)* Place a custom `/PRIVATE/CINEMALAB/LENSES.CFG` on your SD card and test **`7/8: Custom + SD`**. Return to **`Off`** and confirm original SteadyShot setting restores cleanly.

- [ ] **5. `--wifi-gallery` — PIN-Gated 5 GHz On-Camera Wi-Fi Browser Gallery & Volatile `.cube` Uploader**
  - **Menu:** `Playback → Selection/Memo → Wi-Fi Gallery`.
  - **Prerequisites:** Enable the camera's Wi-Fi access point (or connect camera & phone to the same 5 GHz Wi-Fi network via Sony's `Network → Wi-Fi` settings).
  - **Steps:**
    1. Select **`Self-Test Loopback`** first → confirm pass toast.
    2. Select **`Gallery + LUT Upload`** (or **`Start Gallery :8088`**) → note the 6-digit PIN in the toast (select **`Show PIN / IP`** anytime to display `<ip>:8088 · PIN <6-digit>`).
    3. Connect your phone/laptop to the camera's Wi-Fi and open **`http://<camera-ip>:8088`** in Safari/Chrome.
    4. Enter the **6-digit PIN** → browse `/DCIM/` and `/PRIVATE/M4ROOT/CLIP/`, download a full-resolution `.JPG`/`.ARW` or `.MP4` straight to your phone, and upload a small `.cube` file (e.g., from `luts/`) to test volatile RAM LUT staging.
    5. Test **`Rotate Session PIN`** → confirm the previous phone browser session immediately requires the new PIN. Return to **`Off`**.

- [ ] **6. `--apple-live-photo` — Full-Frame Apple Live Photo**
  - **Menu:** `Shooting → Image Quality/Rec → Movie Settings → Apple Live Photo` (**Stills** mode, `RAW & JPEG` or `JPEG`).
  - **Steps:**
    1. Select **`Save Test Live Photo`** first → confirm toast `LIVE PHOTO · SAVED 100LIVE_/LIVE0001`.
    2. Select **`On (1.5s + 1.5s)`** → exit `MENU` to Stills Live View → wait 2 seconds while pointing at a moving hand/scene → press shutter (`S2`) and hold steady 2 seconds after capture → confirm toast `LIVE PHOTO · SAVED 100LIVE_/LIVE####`.
    3. Select **`Play Last Live Photo`** (or enter Playback and press **`REC`**) to preview motion playback.
    4. Copy the paired `LIVE####.JPG` + `LIVE####.MOV` from **`/DCIM/100LIVE_/`** on SD and AirDrop / import BOTH files together into **iPhone / iPad / Mac Photos** → verify the **`LIVE`** badge appears, long-press plays smooth motion, and original Sony EXIF (lens, ISO, shutter, date) is 100% intact! Set back to **`Off`**.

- [ ] **7. `--face-af-burst` — Face-Only Video AF Hold & Smart Burst Buffer Throttle**
  - **Menu:** `Shooting → Image Quality/Rec → S&Q Settings → Face-AF & Burst Ctrl`.
  - **Steps:**
    1. **Face-Only Video AF Hold:** Flip to **Movie** mode (AF-C + Subject/Face Detect On) → select **`Face-Only AF (1.5s)`** → exit `MENU` → put your face in frame until Sony's face box locks → **step completely out of frame** for 4–5 seconds → confirm focus **holds cleanly on your foreground plane instead of hunting to the background** → step back into frame → confirm focus releases and resumes tracking instantly!
    2. **Smart Burst Buffer Throttle:** Flip to **Stills** mode (`Continuous Shooting = Hi+`, `RAW & JPEG`) → select **`Burst Throttle: Soft`** (or **`Face-AF + Burst Both`**) → exit `MENU` → **hold down `S2`** through a long burst until the buffer drops below `25%` → watch the live buffer gauge & confirm cadence softly paces down before locking up, then release `S2` and confirm your drive speed automatically restores to `Hi+` once the buffer clears above `60%`! Set back to **`Off`**.

- [ ] **8. `--melanin-lab` — Wave 38 Real-Tone Melanin Cinema Lab (`MST 1–10` False Color, 4 Spectral MLUTs & Sheen/Shadow Spot Meter)**
  - **Menu:** `Shooting → Image Quality/Rec → Movie Settings → Melanin & Skin Lab`.
  - **Steps:**
    1. **Embed-LUT Recording Safety Guard Check:** Temporarily turn `Log Shooting → Embed LUT File = On` and select **`MST 1-10 False Color (S-Log3)`** → confirm the safety guard refuses upload cleanly (`MELANIN · TURN OFF EMBED LUT FOR FC`) so false color can never bake into recorded footage. Switch `Embed LUT File = Off` afterward.
    2. **`MST 1–10` Melanin-Calibrated False Color (0 ms Hardware IPSX):** Test **`MST 1-10 False Color (Rec.709)`** and **`MST 1-10 False Color (S-Log3)`** → exit `MENU` → verify 0 ms 60 fps IPSX false color distinguishes deep skin (`MST 8–10`), medium-deep (`MST 5–7`), light skin (`MST 1–4`), sheen warning (`75–88 IRE`), and highlight clip (`>= 94 IRE`).
    3. **4 Spectral 33³ Melanin MLUTs:** Step through **`LUT: Melanin Luminous 500T`**, **`LUT: Deep Umber Portra`**, **`LUT: Mixed-Tone Balanced`**, and **`LUT: Studio Velvet (No-Ash)`** → verify warm, luminous deep-skin separation with zero grey/ashy shadow lift (`fade = 0`, `shadow_lift = 0.0`).
    4. **Live Sheen + Shadow Spot Meter:** Select **`Sheen + Shadow Meter (Spot)`** → exit `MENU` → point center spot at a portrait or skin tone under key lighting → confirm live HUD updates center IRE, `MST` band (`1–10`), `p95` specular sheen warning, `p05` shadow floor, and `dEV` contrast spread. Return to **`Off`** (confirm clean Display LUT restore).
    5. **Offline 12-Preset SOOC Recipe Studio Check (PC, 0 USB):**
       ```powershell
       & $PY -B "$REPO\tools\sooc_recipe_studio.py" list
       ```
       Confirm all **12** presets (8 classic + 4 `melanin_real_tone`) appear cleanly.

- [ ] **9. `--af-pro` — Wave 38 AF Pro & Melanin-Safe Face-AE Tuning + Quantitative AF Eval Harness**
  - **Menu:** Pin **`AF Pro & Face-AE`** via `My Menu → Add Item` / `Fn` / `Custom Key` (leaf `0x00A1`, zero stock-container leaks).
  - **Steps:**
    1. **`Melanin-Safe AE+AF` (Row 2):** Select **`Melanin-Safe AE+AF`** → exit `MENU` → open Sony's stock `Exposure → Metering → Face Priority in Multi Mtr.` and `Focus → Subject Recognition in AF` → confirm **`Face Priority in Multi = Off`** while **Eye-AF / Subject Recognition stays `On`** and **`DRO = Lv2`**, stopping `+0.7–+1.5 EV` exposure over-lift on darker skin (`MST 6–10`) while holding crisp Eye-AF lock!
    2. **Preset Sweep:** Test **`AF-C Sports Lock`**, **`Low-Light Dim-Face`**, **`Cinema Rack Smooth`**, and **`Anti-Hunt + HUD`** → verify live AF lock-confidence / subject-state (`EYE`/`FACE`/`TRK`/`SEEK`) / focus-distance HUD telemetry and foreground-occlusion anti-hunt hold (verify pressing your lens's physical Focus-Hold button always takes priority).
    3. **Bit-Exact `Off` Restore:** Select **`Off`** → confirm every modified AF/Face-AE/DRO parameter restores bit-exact to your pre-activation settings with `0` NVRAM writes.
    4. **Offline Quantitative AF Evaluation Harness (PC, 0 USB):**
       ```powershell
       & $PY -B "$REPO\tools\af_bench\af_eval_harness.py" --suite default
       ```
       Confirm **`5/5` scenarios PASS** (`low_light_mst8_10_dark_skin_portrait`, `mixed_complexion_two_shot`, `fast_lateral_pan_occlusion_08s`, `foreground_walkthrough_distractor`, `inverted_180_overhead_framing`).

- [ ] **10. `--arcade-optin` — Wave 38 Authentic 1993 DOOM E1M1 Engine (`Mini-DOOM 3D`)**
  - **Menu:** `MENU → Tab 0 (My Menu) → Cinema Lab: Pro Lab → Camera Arcade → Mini-DOOM 3D` (`Audio Signals = On`, `Silent Mode = Off` to test SFX).
  - **Controls:** D-Pad `UP/DOWN` move, `LEFT/RIGHT` turn, `AF-ON` / `CENTER` fire Shotgun (Pistol fallback at 0 shells), `C1`/`C2` open hazard blast doors, `DISP` toggle wireframe automap, `Fn`/`ISO` mute SFX, `MENU`/`REC`/`PLAY` instant clean exit.
  - **Pass Criteria:** Full-screen `hideCpWidget(1)` E1M1 Hangar with 5 procedural textures (`STARTAN`, `STONE`, `COMPUTER`, sliding `DOOR`, `EXIT`), distance fog, `F_SKY1` Phobos skybox, z-buffered animated Imps & Zombiemen launching dodgeable fireballs, beveled `640×64` metallic `STBAR` + reactive Doomguy mugshot, centered Shotgun with muzzle flash & shell ejection, working green wireframe automap, gated speaker SFX, zero key leakage to underlying camera exposure, and instant unconditional `hideCpWidget(0)` widget restoration on `MENU` exit!

---

## Session 3 — Lab Silicon Video Modes (Isolated 1-Mode-at-a-Time Tests)

> **Isolation Rule:** Test **ONE** `--lab-*` CP video mode per cold boot! Pull the battery for **10 seconds** between modes, confirm `Proxy Recording = Off`, and record a **10-second test clip** for each mode (plus verify normal Playback and `STOP`). If any mode freezes or refuses to roll REC, plug USB-C in and run `& $PY -B "$SRC\run_rec_crash_diag.py" --go` BEFORE pulling the battery.

### Test 3A — Wave 35 `5760×2400` 12-Bit Unbinned PAL 50p + Full-Frame 3.5K Oversampled 1080p (`--lab-58k-50p`)
```powershell
& $PY -B "$REPO\tools\apply_a7cii_suite.py" --mode menus-only --pal --lab-58k-50p --go
```
- [ ] **Mode 1 (`5760×2400` 12-Bit Unbinned PAL 50p · `T_ro = 18.942 ms < 20.0 ms`, `+1.058 ms / +156L`, `0E/0W` Oracle):** Set camera to **PAL**, **Movie**, **XAVC S 4K** (or **XAVC HS 4K**) at **`50p`** (`10-bit 4:2:2`) → record a 10-second panning clip → verify clean stop, zero drops, and `5760×2400 @ 50.00 fps` (`12:5` CinemaScope) in `ffprobe`/MediaInfo on PC.
- [ ] **Mode 2 (Full-Frame 3.5K Oversampled 1080p 50p / 59.94p):** Switch to **XAVC S HD** (or **XAVC S-I HD**) at **`50p`** (and test NTSC **`59.94p`**) → record a 10-second clip of fine text/foliage → confirm full-frame field of view (zero APS-C crop) and noticeably sharper oversampled `1920×1080` detail!

### Test 3B — Wave 34 Continuous 24p Internal Bayer RAW Video (`--lab-raw-video`)
```powershell
& $PY -B "$REPO\tools\apply_a7cii_suite.py" --mode menus-only --lab-raw-video --go
```
- **Prerequisites:** Fast **UHS-II V90 SDXC** card inserted, **Movie** mode (`23.98p` / `24p`), Stills idle.
- **Menu Path:** `MENU → Playback (Blue) → Playback Target → RAW Video Lab`.
- [ ] **Step 1 — Safe 1-Frame Silicon Gate Probe (RUN THIS FIRST!):** Select **Row 1: `Silicon Probe (1f)`** → exit `MENU` to Movie Live View → select **Row 5: `Probe Report Toast`** if needed → confirm **`RAWV · PROBE OK`** toast (proves live `CAM0 L0 -> L1` + `aif_id=30` DMA tap cleanly on 1 frame!).
- [ ] **Step 2 — Continuous 24p `.MLV` Clip (ONLY after Row 1 Probe OK):** Select **`2.3K OG 12b 24p`** (and optionally **`2.3K 16:9 12b 24p`** or **`3.5K LJ92 24p`**) → record a 5–10 second test clip → verify `/DCIM/107RAWV/RAWV0001.MLV` on SD.
- [ ] **Step 3 — Convert to DaVinci Resolve CinemaDNG 1.4 on PC:**
  ```powershell
  & $PY -B "$REPO\tools\mlv_to_cinemadng.py" E:\DCIM\107RAWV\RAWV0001.MLV --out .\RAWV0001_CDNG
  ```
  Open `RAWV0001_CDNG` in DaVinci Resolve and confirm clean 12-bit/14-bit Bayer color & frame cadence.

### Test 3C — 6K 30p 12-Bit CinemaScope (`--lab-6k30p-scope`, NTSC)
```powershell
& $PY -B "$REPO\tools\apply_a7cii_suite.py" --mode menus-only --lab-6k30p-scope --go
```
- [ ] Set **NTSC**, **Movie**, **XAVC S/HS 4K @ `29.97p`** (`Proxy = Off`) → record a 10-second clip → verify `5760×2400 @ 29.97 fps` (`2.40:1`) and in-camera playback.

### Test 3D — Dual-Geometry 1080p 3:2 Open Gate @ 120p NTSC / 100p PAL (`--lab-og1080-120p`)
```powershell
& $PY -B "$REPO\tools\apply_a7cii_suite.py" --mode menus-only --lab-og1080-120p --go
```
- [ ] Set **Movie**, **XAVC S HD @ `119.88p`** (NTSC `95.54%`-FF) or **`100p`** (PAL `100%`-FF, add `--pal`), `Proxy = Off` → record a 10-second clip → verify `1920×1280` 3:2 slow-motion playback.

### Test 3E — True `239.76p` 10× NTSC / `200p` 8× PAL V-ROI S&Q (`--lab-sq240p`)
```powershell
& $PY -B "$REPO\tools\apply_a7cii_suite.py" --mode menus-only --lab-sq240p --go
```
- [ ] Switch top lever to **S&Q**, set **XAVC S HD** (`120p` NTSC slot → `239.76p` 10× `1280×544`; or `100p` PAL slot → `200p` 8× `1280×720`), `Proxy = Off` → record a 5-second clip of a fan/hand/water drop → verify crisp 10×/8× slow motion with zero frame drops.

---

## Session 4 — Zero-Install WebUSB & Optional Advanced `pilot-ap/` Dry-Run

### 4A — Zero-Install WebUSB Browser Loader (`0` NAND Writes)
1. Start the local loopback server (WebUSB requires `http://127.0.0.1` or `https://`):
   ```powershell
   & $PY -B -m http.server 8000 --bind 127.0.0.1 --directory "$REPO\tools\webusb_loader"
   ```
2. Open **`http://127.0.0.1:8000/`** in **Chrome / Edge** (or on an unrooted **Android phone with Chrome + USB-C OTG**).
3. [ ] Click **Run Dry-Run Self-Test** (camera unplugged) → confirm **`10/10` checks PASS** (including tamper/oversize/NVRAM refusals).
4. [ ] Plug in the a7C II in **Stills + Mass Storage**, select your local `helper_c2/` folder + SHA-256 manifest, and click **Probe Camera (Read-Only MSC/Inquiry)** → confirm WebUSB sees Sony `054C:0E8A` cleanly.

### 4B — Optional Advanced `pilot-ap/` Read-Only Offline Preflight (`0` Camera Touches!)
> **Important Separation:** The commands below are **100% offline / read-only** and never flash your camera. Actual AP NAND flashing (`Himpq/Pilot`) is strictly optional, carries real boot-critical risk if interrupted, and should stay completely separate from Sessions 1–4.

```powershell
# 1. Run complete offline AP-only Pilot build + fault-injection test suite (0 USB):
& $PY -B "$REPO\pilot-ap\tests\run_all_tests.py"

# 2. Build & verify AP-only offline package against your official Ver. 2.01 appFw.so (0 USB):
& $PY -B "$REPO\pilot-ap\tools\build_ap_package.py" --appfw <path\to\official_2.01_appFw.so>

# 3. Verify rollback backup hashes offline before ever considering hardware flash:
& $PY -B "$REPO\pilot-ap\tools\verify_rollback_backup.py" --help
```
- [ ] Confirm offline `run_all_tests.py` PASS, stock `appFw.so` SHA-256 matches `2ea02f7e...df539b`, and `cp_patching_allowed: false` (`0` CP NAND patches).

---

## Evidence Return Template (Share Back to Promote to Proven on Real Silicon)

Copy/fill this compact checklist after your testing sessions so we can fix any edge case immediately and promote every confirmed feature to **Proven on Real Silicon**:

```markdown
### Real-Silicon Test Report — Sony ILCE-7CM2 Ver. 2.01 (`v38.0`)

- **Region / Lens / SD Card:** (e.g., NTSC/PAL, lens model, V60/V90 card)
- **Session 1 (Core Flagship `67` Steps + Wave 38 Fixes):**
  - Wave 38 60 fps Zero-Div NEON Pro-Mist Glow / 800T Halation / 500T Grain (LCD & EVF): PASS / FAIL (notes)
  - 2-Stage Clean Swipe (Histogram + bars + CP widgets + restore): PASS / FAIL
  - EVF Auto & Debounce un-greyed: PASS / FAIL
  - Wave 38 Pixel Shift Prerequisite Guard (refusal toast on Mech/JPEG/Cont + clean 4-shot on P/A/S/M + E-Shutter + RAW + Single + Flash Off): PASS / FAIL
  - Movie-only Open Gate menu: PASS / FAIL
  - Live E-Shutter Shutter Sounds: PASS / FAIL
  - Custom Crop + Wave 38 Leica M11 Automatic Upright `.XMP` sidecar (`crs:PerspectiveVertical/Rotate`): PASS / FAIL
  - 3-Shot RAW HDR (`/DCIM/103RAWN/`) & 4-Shot Pixel Shift Merge (`/DCIM/109PXSH/`): PASS / FAIL
  - Pre-Capture / Ghost+Spot IRE / Pro Audio+LTC / Vitals / HW Control / Auto AI / Slate / Wake-Heal: PASS / FAIL (list any issues)
- **Session 2 (Waves 35–38 AP Frontier Pack `78` Steps):**
  - `--bt-a2dp` (Pair + 1 kHz Tone + Live Monitor): PASS / FAIL (earbuds model)
  - `--bt-earbud-mic` **Row 1 `BCM4339 SCO Probe (5s)` EXACT TOAST:** `<paste exact toast text>`
  - `--bt-earbud-mic` Row 2/3/4 (AirPods/WF-1000XM5 recording): PASS / FAIL / SKIPPED
  - `--field-triggers` (Clap / Motion / Trap): PASS / FAIL
  - `--vintage-lens` (IBIS switch + Sharpness bar): PASS / FAIL
  - `--wifi-gallery` (`:8088` PIN + download + `.cube` upload): PASS / FAIL
  - `--apple-live-photo` (`DCIM/100LIVE_` + iPhone/Mac Photos `LIVE` badge + EXIF): PASS / FAIL
  - `--face-af-burst` (Face-exit AF hold + Hi+ burst gauge/throttle): PASS / FAIL
  - `--melanin-lab` (Embed-LUT guard + MST 1–10 False Color + 4 Melanin MLUTs + Spot Meter): PASS / FAIL
  - `--af-pro` (`Melanin-Safe AE+AF` Face-AE decouple + Presets + bit-exact `Off` restore + `af_eval_harness.py` 5/5): PASS / FAIL
  - `--arcade-optin` (Wave 38 Authentic 1993 DOOM E1M1: textures, Imps, STBAR, Shotgun, doors, automap, SFX, clean `MENU` exit): PASS / FAIL
- **Session 3 (Isolated Lab Silicon Video Modes):**
  - `--lab-58k-50p` (`5760×2400` 12-bit PAL 50p + FF 3.5K 1080p 50/59.94p): PASS / FAIL
  - `--lab-raw-video` **Row 1 `Silicon Probe (1f)` EXACT TOAST:** `<paste>` · Continuous `.MLV` -> CinemaDNG: PASS / FAIL
  - `--lab-6k30p-scope` / `--lab-og1080-120p` / `--lab-sq240p`: PASS / FAIL
- **Session 4 (WebUSB + `pilot-ap` Offline):**
  - WebUSB Dry-Run Self-Test + Live MSC Probe: PASS / FAIL
  - `pilot-ap` offline verification: PASS / SKIPPED
- **Attachments / Evidence:**
  - Photos or short phone clips of OSD/LCD/LEDs
  - Output of `& $PY -B "$REPO\tools\apply_a7cii_suite.py" --telemetry all --go`
  - Sample SD outputs (`*.XMP`, `*.DNG` header/info, `LIVE####.JPG`+`.MOV`, `ffprobe` output of test clips, or `parse_camera_logs.py` output if anything errored)
```

---

## Troubleshooting Quick Reference

| Symptom | Root Cause | Fix |
| --- | --- | --- |
| `Errno 2: No such file or directory` in PowerShell | Terminal working directory is outside repo root | Run the 4-line `$PY` / `$REPO` / `$SRC` copy-paste block at the top of this playbook once per terminal |
| Pixel Shift toast says `SET E-SHUTTER / SILENT`, `SET RAW / RAW+JPG`, `SET SINGLE DRIVE`, `SET P/A/S/M MODE`, `TURN FLASH OFF`, or `USE STILLS MODE` | Wave 38 fail-closed prerequisite guard blocked an illegal CP state that would hit `CaptureManager.cpp:2082` | Set all 5 prerequisites: **Stills P/A/S/M + Electronic/Silent Shutter + RAW/RAW+JPG/HEIF + Single Drive + Flash Off** |
| Melanin Lab toast says `MELANIN · TURN OFF EMBED LUT FOR FC` | `Embed LUT File` is ON, which would bake false color into recorded video | Set `Shooting → Image Quality/Rec → Log Shooting → Embed LUT File = Off` before engaging `MST 1–10` False Color |
| RAW Lab toast says `RAW LAB: SWITCH TO STILLS!` | Top lever is on Movie or S&Q | Flip top lever to **Still** |
| RAW Lab toast says `RAW LAB: SET UNCOMPRESSED RAW!` | Camera is in Compressed or Lossless RAW | Set `RAW File Type = Uncompressed` |
| RAW Lab `.DNG` files not visible in camera Playback | Sony Playback hides `.DNG` files | Inspect `/DCIM/103RAWN/`, `/DCIM/109PXSH/` & `/DCIM/104CDNG/` on PC |
| Bokeh Shutter warns in Movie mode | Hybrid EFCS/E-Shutter is Stills-only | Switch to **Stills** (`M`/`S`, flash Off) and cross `1/1000 s` |
| Shutter Sound or DOOM SFX is silent | Mechanical shutter, Silent Mode On, or Audio Signals Off | Use **Electronic Shutter** + `Silent Mode = Off` + `Audio Signals = On` |
| Swipe Clean UI doesn't respond | Touch Operation disabled or Menu open | Enable `Touch Operation = On` and exit `MENU` to LCD Live View |
| Ultra HDR says `SET RAW+JPEG` | Camera is in JPEG-only or RAW-only | Set `Shooting → Image Quality → File Format = RAW & JPEG` |
| Pre-Capture doesn't buffer on half-press | Mechanical shutter or Single-shot drive | Set **Stills** + **Electronic Shutter** + **Continuous Drive (`Lo/Mid/Hi/Hi+`)** and hold `S1` |
| `--bt-earbud-mic` Row 1 Probe reports non-zero hex error | `BCM4339` ROM rejected `0xFC1C` or `0x043D` | Record exact toast + run `--telemetry all --go`; do not run Row 3 until analyzed |
| `--wifi-gallery` browser cannot reach `:8088` | Camera Wi-Fi not started or wrong subnet | Start camera Wi-Fi AP/client first, then run `Show PIN / IP` to read exact IPv4 |
| WebUSB shows no camera on Windows | Windows MSC/Service driver mismatch | On desktop Windows use Studio Hub (`libusb-win32`); on Android OTG / macOS / Linux Chrome WebUSB works natively |
