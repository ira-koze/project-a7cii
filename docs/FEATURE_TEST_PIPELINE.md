# Project a7C II `v40.0` — 4-Session Real-Silicon Verification & Proof Playbook

Practical, step-by-step physical hardware test guide for **Sony ILCE-7CM2 (a7C II, Official Firmware Ver. `2.01`, `373` SHA-256 pinned `.so` modules [`85` rebuilt across `27` modules], Waves 1–40)**. With **8 newly hardware-confirmed modules promoted to Proven on Real Silicon (`26` total)**, Sessions 1 and 2 are laser-focused on re-verifying ONLY the **Wave 40 real-silicon fixes** and the new **`MENU → Cinema Lab: Frontier` (`G04`)** Gold Radio-List menu group.

Every session below runs **100% in volatile LPDDR4 RAM (`0` NAND writes, `0` mod NVRAM writes)** — pulling the NP-FZ100 battery for **10–15 seconds** restores 100% factory Sony Ver. `2.01` at any time.

---

## Already Proven on Real Silicon (Promoted in `v40.0` — Skip Unless Re-Checking a Wave 40 Sub-Fix)

The following **8 modules** were physically confirmed on Sony ILCE-7CM2 Ver. `2.01` hardware and are now **PROVEN** (do not waste time re-testing their core behavior):

| Module | Feature | `v40.0` Status | What (If Anything) to Spot-Check in Wave 40 |
| --- | --- | :---: | --- |
| `evf_auto_debounce_c2_v1` | **EVF Auto & Debounce** (`Auto:1/2` 500 ms) | **PROVEN** | *Done — no re-test needed.* |
| `precap_timeshift_c2_v1` | **Pre-Capture Time-Shift** (`0.3s / 0.5s / 1.0s`) | **PROVEN** | *Done — no re-test needed.* |
| `ghost_overlay_c2_v1` | **Continuity Ghost & Spot IRE** (Onion / Split / Edge-Diff / Spot) | **PROVEN** | *Core done (optional `/dev/mmcaa` Ref PPM spot-check).* |
| `hw_cinema_ctrl_c2_v1` | **Hardware Cinema Control** (Dual Tally, Stealth Dim, Bokeh Shutter, 120 Hz EVF) | **PROVEN** | *Done — no re-test needed.* |
| `digital_slate_c2_v1` | **Full-Bleed Open-Gate Digital Timecode Slate** (`640×480` LCD & `1024×768` EVF) | **PROVEN** | *Core done (optional `/dev/mmcaa` JSON sidecar spot-check).* |
| `cp_wake_heal_c2_v1` | **Suspend-to-RAM CP Wake-Heal** (`911 ms`, `92/92` spans) | **PROVEN** | *Done — no re-test needed.* |
| `pro_audio_lab_c2_v1` | **Pro Audio Lab & SMPTE LTC** (VU, Phase, Audio Scope) | **PROVEN** | **Re-verify ONLY:** `1 kHz -20 dB` Tone & LTC `/dev/mmcaa` SD write (`/DCIM/106AUD/`, Session 1 #2). |
| `arcade_optin_c2_v1` | **Camera Arcade Opt-In** (DOOM E1M1 + Rain/Snake/Breakout) | **PROVEN** | **Re-verify ONLY:** Wave 40 upgraded Rain, Snake & Breakout + unified Speaker SFX (Session 2 #4). |

---

## Copy-Paste Shell Setup (Run Once Per Terminal — Eliminates `Errno 2`)

**Windows PowerShell** (paste these 4 lines so `$PY`, `$REPO`, and `$SRC` resolve automatically and zero `.pyc` bytecode is written):

```powershell
$env:PYTHONDONTWRITEBYTECODE = "1"
$REPO = if (Test-Path ".\tools\apply_a7cii_suite.py") { (Resolve-Path ".").Path } elseif (Test-Path "..\tools\apply_a7cii_suite.py") { (Resolve-Path "..").Path } elseif (Test-Path ".\sony-a7cii-feature-research\tools\apply_a7cii_suite.py") { (Resolve-Path ".\sony-a7cii-feature-research").Path } else { Read-Host "Full path to cloned project-a7cii repo" }
$SRC  = Split-Path -Parent $REPO
$PY   = @("$SRC\a7cii-open-gate-test\windows\.venv\Scripts\python.exe", "$REPO\.venv\Scripts\python.exe", (Get-Command python -ErrorAction SilentlyContinue).Source) | Where-Object { $_ -and (Test-Path $_) } | Select-Object -First 1
```

**macOS Apple Silicon / Linux:** If launching a downloaded `.app` release bundle on macOS, clear Gatekeeper once with `xattr -dr com.apple.quarantine Project-a7CII-Studio-Hub.app`; from source, run with `PYTHONDONTWRITEBYTECODE=1 python3 -B tools/apply_a7cii_suite.py ...`.

---

## Pre-Flight Rules (30 Seconds Before Starting)

1. **Top Dial & USB Mode:** Set the top Still/Movie/S&Q lever to **Stills**, set `Setup → USB → USB Connection Mode = Mass Storage (MSC)`, and insert a camera-formatted **MBR SDHC/SDXC card** with free space (UHS-II V90 recommended for Session 3 RAW Video).
2. **Stills & Audio Prerequisites:**
   - `Shooting → Image Quality → File Format = RAW & JPEG` *(needed by Ultra HDR, Custom Crop + Leica M11 Upright `.XMP`, Pixel Shift, and Apple Live Photo)*
   - `Shooting → Image Quality → RAW File Type = Uncompressed` *(mandatory for RAW NR, 3-Shot RAW HDR, 4-Shot Pixel Shift Merge, and CinemaDNG 1.4)*
   - `Setup → Sound Option → Audio Signals = On` (`Volume >= 3`) and `Shooting → Shutter/Silent → Silent Mode = Off` *(needed by Custom Shutter Sounds, `Dial Switch SFX`, Digital Slate beep, and Arcade SFX)*
   - `Setup → Touch Operation → Touch Operation = On` *(needed by Movie & Stills 2-Stage Clean Swipe)*
3. **One-Time Sony Lens Focus-Hold Button Tip (24mm GM / G-Master Lenses):** To cycle `Snap Focus / Lock` straight from the barrel button on lenses like the FE 24mm f/1.4 GM, ensure it is bound once under:
   - `Setup (Yellow Suitcase) → Operation Customize → Custom Key/Dial Set. → Focus Hold Button → Focus Hold`
4. **Always Exit `MENU` to Live View:** Overlays, triggers, sound hooks, and capture workers pause intentionally while `MENU` is open.
5. **Before Pulling the Battery After Any Soft Crash or Freeze (Critical!):**
   If a test ever hangs, soft-crashes, or reboots unexpectedly, **do NOT pull the battery immediately** if USB Service Mode still responds! Plug USB-C in first and capture `/log` + `AVCAM_ULOG` + `klog` strictly read-only (`0` RAM writes):
   ```powershell
   & $PY -B "$SRC\run_rec_crash_diag.py" --go
   & $PY -B "$REPO\tools\parse_camera_logs.py"
   & $PY -B "$REPO\tools\apply_a7cii_suite.py" --telemetry all --go
   ```
6. **Clean Recovery Between Sessions (`--putback` or 10 s Battery Pull):** Wave 40's `--putback --go` performs best-effort reverse unwind (comparing flags against `camera_private/last_applied_suite.json` and continuing past soft RAM guard refusals). Before `--putback`, return to **Stills** with `Open Gate = 4K 3:2`, `FF 4K 60p = Off`, `De-Squeeze = Off`, `Film Roll = Stock` — or simply pull the NP-FZ100 battery for **10 seconds** between sessions.

---

## Session 1 — Wave 40 Flagship Fix Re-Verification (`67` Steps)

Start from a clean cold boot in **Stills** mode (`USB Connection Mode = Mass Storage`) and apply the Flagship suite in one command:

```powershell
& $PY -B "$REPO\tools\apply_a7cii_suite.py" --mode multi --go
```

*(For PAL regions add `--pal`; to verify offline before plugging in USB, swap `--go` for `--strict-pins --selftest`. Confirm `Cinema Lab: Frontier` (`G04`) auto-hides cleanly with `0` blank rows when no Frontier opt-ins are installed!)*

### Focused Wave 40 Flagship Checklist (Only Wave 40 Fixes)

- [ ] **1. `raw_stack_c2_v1` — `/dev/mmcaa` MBR SDHC/SDXC Write (3-Shot RAW HDR & 4-Shot Pixel Shift Merge)**
  - **Path:** **Stills** mode + **`RAW File Type = Uncompressed`** → `MENU → Cinema Lab: Tools → #14 RAW NR Stack`.
  - **Action:**
    1. Trigger **3-Shot RAW HDR Merge** → exit `MENU` → hold steady while burst fires and merges.
    2. Trigger **4-Shot Pixel Shift True-RGB Merge** (tripod/table) → exit `MENU` → wait for completion toast.
  - **Pass Criteria:** Wave 40's `/dev/mmcaa` MBR partition 1 probe + guarded Ver. `2.01` `appFw.so` PLT fallbacks eliminate the `NO SD CARD` / `ERR` failure on camera-formatted SDHC/SDXC cards — unmistakable completion toast (`RAW LAB · SAVED ...`), zero freezes, and valid 16-bit `.DNG` files appear on SD under **`/DCIM/103RAWN/`** and **`/DCIM/109PXSH/`** *(verify on PC; Sony Playback hides `.DNG`)*.

- [ ] **2. `pro_audio_lab_c2_v1` — `1 kHz -20 dB` Tone & SMPTE LTC `/dev/mmcaa` SD Write** *(Core Pro Audio already **PROVEN**)*
  - **Path:** **Movie** mode → `MENU → Cinema Lab: Tools → #16 Pro Audio Lab`.
  - **Action:** Trigger **`1kHz -20dB Tone`** (and optionally **`SMPTE LTC Gen`**) → exit `MENU` → confirm completion toast with zero freeze → verify **`/DCIM/106AUD/CAL_1KHZ.WAV`** (and LTC `.WAV`) exist and play cleanly on PC. Return to **`Off`**.

- [ ] **3. `pixel_shift_c2_v1` — Manual (`M == 4`) PASM Fix, Flashless `FlashStatus` & Interval Sub-Row Arming**
  - **Path:** **Stills** mode → `MENU → Cinema Lab: Tools → #7 Pixel Shift`.
  - **Action:**
    1. **Fail-Closed Guard Spot-Check:** Intentionally leave **Mechanical Shutter** (or **JPEG-only** or **Continuous Drive**) active and pick **`On: 4 Shots`** → confirm refusal toast (`SET E-SHUTTER / SILENT`, `SET RAW / RAW+JPG`, `SET SINGLE DRIVE`) with `0` IPC sent and zero semi-crash.
    2. **Manual (`M`) Mode + Interval Sub-Row Fix:** Switch mode dial to **Manual (`M`)** + **Electronic Shutter** + **RAW / RAW+JPEG** + **Single Drive** (do **not** need to touch stock `FlashMode` when no external flash is mounted!) → select **`On: 4 Shots`** → pick **`Shortest`** in the interval sub-row → exit `MENU` → confirm Sony's native Pixel Shift `4` icon appears → press shutter once on a steady surface.
  - **Pass Criteria:** Manual `M` mode (`ExposureMode == 4`) is accepted immediately (no false `SET P/A/S/M MODE` or `TURN FLASH OFF`), interval sub-row (`Row 993/994 +0x80`) arms `SID 0x5db` + `PID 0x40ee` cleanly, and 4 silent micro-IBIS `.ARW` frames save with `0` NVRAM writes. Set back to **`Off`**.

- [ ] **4. `shutter_sound_c2_v1` — Real Electronic Shutter Capture Sound Trigger + New Row 6 `Dial Switch SFX`**
  - **Path:** **Stills** mode + **Electronic Shutter** + `Audio Signals = On` + `Silent Mode = Off` → `MENU → Cinema Lab: Tools → #18 Shutter Sound`.
  - **Action:**
    1. Select **`Leica M Click`** (or **`Film SLR Mech`**) → exit `MENU` → take 2–3 real stills with **Electronic Shutter** → confirm a crisp click fires on **every actual capture** (and does NOT falsely fire on focus/zoom or Mechanical shutter, and stays completely silent during Movie REC).
    2. Re-open `#18 Shutter Sound` and select Row 6 **`Dial Switch SFX`** → exit `MENU` → flip the top **Still ↔ Movie / S&Q** dial back and forth.
  - **Pass Criteria:** Real e-shutter stills trigger audio reliably via `0x07E5BB38` + `ShutterType != 0`; independent Row 6 **`Dial Switch SFX`** plays a tactile chime on every Still ↔ Movie/S&Q switch (`0x07E5D5F0`).

- [ ] **5. `film_fx_live_c2_v1` — Open-Gate Full-Frame (`0..480`) Live Film FX + Fast `AdamSequencer` Primary**
  - **Path:** **Movie** mode (`4K 3:2` Open Gate) AND **Stills** mode → `MENU → Cinema Lab: Tools → Live Film FX` → test **`Pro-Mist Glow`**, **`CineStill 800T Halation`**, and **`Kodak 500T Grain`** → exit `MENU`.
  - **Action:** Point at a bright lamp/window highlight near both the **top/bottom edges** and center of the 3:2 Open-Gate frame, and **pan fast left/right** on both LCD and EVF.
  - **Pass Criteria:** Glow, halation, and grain span the **entire `0..480` full-frame height** (zero 16:9 bottom cutoff!) and track fast pans smoothly with Wave 40's `AdamSequencer` primary + half-res `320×240` NEON `row_nz` fast-path (`1.85×–2.59×` faster). Return to **`Off`**.

- [ ] **6. `swipe_clean_ui_c2_v1` — Movie & Stills Clean Double-Swipe (`PROP_FLUSH` Fix)**
  - **Path:** LCD Live View (`Touch Operation = On`) in **Movie** mode (test **Stills** mode too!), with Sony's Histogram, Audio Meters, and opposite-side Touch Icons visible + any Cinema Lab overlay active.
  - **Action:**
    1. **Swipe Right once** (Stage 1) → hides Cinema Lab HUD overlays cleanly.
    2. **Swipe Right twice** (Stage 2) → invokes Wave 40's synchronous `PROP_FLUSH` (`0x024CB494`) across all 5 DISP PRMs + both touch-icon PRMs (`0x22F4`/`0x22F5`) + `hideCpWidget(1)`.
    3. **Swipe Left once** (and also test pressing `MENU` / `Playback`).
  - **Pass Criteria:** Stage 2 clears **every** native Movie and Stills overlay — Histogram, Top/Bottom bars, Audio Meters, **opposite-side Touch Icons**, and CP exposure digits — leaving a 100% clean monitor; `1× Left` / `MENU` / `Playback` restores every widget unconditionally!

- [ ] **7. `menu_icons_ux_c2_v1` — Restored Cinema Scopes Icon (`0x020023A3`)**
  - **Path:** `MENU → Tab 0 (My Menu) → Cinema Lab: Video`.
  - **Pass Criteria:** **`Cinema Scopes`** displays the clean Gamma/Waveform Curve icon (`0x020023A3`) alongside all other Cinema Lab rows (no broken/missing icon).

- [ ] **8. `focus_hold_c2_v1` — Row 5 `Snap Focus / Lock` Instant `2.5 m` Menu Drive + Cycling**
  - **Path:** `MENU → Cinema Lab: Pro Lab → Focus-Hold Pro` (encoded E-mount lens mounted, e.g., 24mm GM).
  - **Action:**
    1. Confirm Row 5 is labeled **`Snap Focus / Lock`** and select it → observe the lens **immediately drive to `2.5 m`** right on menu commit (no waiting for a barrel button press first!).
    2. Exit `MENU` and press your mapped barrel Focus-Hold button (or re-tap Row 5 in menu) to cycle **`2.5m → 5.0m → Hyperfocal → 1.5m → AF-Lock`**; touch the manual focus ring slightly to verify immediate manual-ring abort. Return to **`Off`**.

- [ ] **9. Optional `/dev/mmcaa` SD Spot-Checks & Wave 40 Best-Effort `--putback` Test**
  - *(Optional 30 s SD check)* Verify `/dev/mmcaa` writes on `XPAN / Custom Crop` (Leica M11 Upright `.XMP`), `Cinema Vitals → Black Box Log` (`THERMAL_LOG.CSV`), `Stills FX`, or `Ultra HDR` (`/DCIM/105UHDR/`).
  - **Best-Effort `--putback` Test:** Return dial to **Stills** (`Open Gate = 4K 3:2`, `FF 4K 60p = Off`, `De-Squeeze = Off`, `Film Roll = Stock`), connect USB-C, and run:
    ```powershell
    & $PY -B "$REPO\tools\apply_a7cii_suite.py" --mode multi --putback --go
    ```
    Confirm `last_applied_suite.json` matches cleanly and every module unwinds in reverse order without aborting early on soft RAM guard checks!

---

## Session 2 — `MENU → Cinema Lab: Frontier` (`G04`) + 14/14 Gold Radio-List Menus + Wave 40 Upgraded Arcade Suite (`82` Steps)

Pull the battery for **10 seconds** for a clean cold boot, return dial to **Stills** (`Mass Storage`), and load all **13** AP/CP Frontier opt-ins + **Camera Arcade** together in ONE USB session (`82` steps):

```powershell
& $PY -B "$REPO\tools\apply_a7cii_suite.py" --mode multi --bt-a2dp --bt-earbud-mic --field-triggers --vintage-lens --wifi-gallery --apple-live-photo --face-af-burst --melanin-lab --af-pro --arcade-optin --usb-mic --qr-labs --srt-monitor --anamorphic-ibis --go
```

*(Verify offline first anytime by replacing `--go` with `--strict-pins --selftest` — confirms all `82/82` steps and `373` SHA-256 pins with `0` USB traffic. Note: `--lab-raw-video` is also wired into `G04` as item #14 and tested cleanly in Session 3 Test 3B so its CP hook stays isolated!)*

### Unified Wave 40 Menu Locations — Every Frontier Module Inside `Cinema Lab: Frontier` (`G04`)!

No more hunting through buried Sony submenus or pinning items manually to My Menu! Every installed Frontier module is surfaced automatically inside **`MENU → Tab 0 (My Menu) → Cinema Lab: Frontier`** on a verified Gold Radio-List `scr=(0x02E1, 0x04B7)` leaf (`0/962` live-leaf leaks):

| # | Flag | Menu Title | Wave 40 On-Camera Menu Path | Relocated Gold Leaf |
| :---: | --- | --- | --- | :---: |
| 1 | `--wifi-gallery` | **`Wi-Fi Gallery`** | `MENU → Cinema Lab: Frontier → Wi-Fi Gallery` | `0x026B` *(fixes Voice Memo stepper + `/dev/mmcaa`)* |
| 2 | `--apple-live-photo` | **`Apple Live Photo`** | `MENU → Cinema Lab: Frontier → Apple Live Photo` | `0x0280` *(fixes FPS hijack + `/dev/mmcaa`)* |
| 3 | `--melanin-lab` | **`Melanin & Skin Lab`** | `MENU → Cinema Lab: Frontier → Melanin & Skin Lab` | `0x028F` *(fixes FPS hijack/crash + `mltn_set()=1`)* |
| 4 | `--af-pro` | **`AF Pro & Face-AE`** | `MENU → Cinema Lab: Frontier → AF Pro & Face-AE` | `0x00A1` *(Gold Radio-List)* |
| 5 | `--usb-mic` | **`USB-C Digital Mic`** | `MENU → Cinema Lab: Frontier → USB-C Digital Mic` | `0x0269` *(Gold Radio-List)* |
| 6 | `--qr-labs` | **`QR Labs & TC Sync`** | `MENU → Cinema Lab: Frontier → QR Labs & TC Sync` | `0x026A` *(Gold Radio-List, peer `0x05AE4AD0`)* |
| 7 | `--srt-monitor` | **`SRT Director Stream`** | `MENU → Cinema Lab: Frontier → SRT Director Stream` | `0x040B` *(Gold Radio-List)* |
| 8 | `--anamorphic-ibis` | **`Anamorphic IBIS`** | `MENU → Cinema Lab: Frontier → Anamorphic IBIS` | `0x040D` *(Gold Radio-List)* |
| 9 | `--face-af-burst` | **`Face-AF & Burst Ctrl`** | `MENU → Cinema Lab: Frontier → Face-AF & Burst Ctrl` | `0x0291` *(Gold Radio-List)* |
| 10 | `--bt-a2dp` | **`BT A2DP Monitor`** | `MENU → Cinema Lab: Frontier → BT A2DP Monitor` | `0x0294` *(Gold Radio-List)* |
| 11 | `--bt-earbud-mic` | **`BT Earbud Mic`** | `MENU → Cinema Lab: Frontier → BT Earbud Mic` | `0x02A4` *(Gold Radio-List)* |
| 12 | `--field-triggers` | **`Field Auto-Triggers`** | `MENU → Cinema Lab: Frontier → Field Auto-Triggers` | `0x03FA` *(Gold Radio-List)* |
| 13 | `--vintage-lens` | **`Vintage Lens Bank`** | `MENU → Cinema Lab: Frontier → Vintage Lens Bank` | `0x0440` *(Gold Radio-List + `/dev/mmcaa`)* |
| 14 | `--lab-raw-video` *(Session 3B)* | **`RAW Video Lab`** | `MENU → Cinema Lab: Frontier → RAW Video Lab` | `0x0296` *(Gold Radio-List + `/dev/mmcaa`)* |
| — | `--arcade-optin` | **`Camera Arcade`** *(4 Modes)* | `MENU → Cinema Lab: Pro Lab → Camera Arcade` | Core `G03` *(DOOM E1M1 **PROVEN**)* |

### Priority Wave 40 Verification Checklist (Test #1–#4 First!)

- [ ] **1. `--wifi-gallery` (`Cinema Lab: Frontier → Wi-Fi Gallery` — No Voice Memo Stepper + `/dev/mmcaa` Fix)**
  - **Steps:**
    1. Open `MENU → Cinema Lab: Frontier → Wi-Fi Gallery` → confirm it renders as a **clean standard radio-list menu** (NO Voice Memo slider/stepper!).
    2. Select **`Self-Test Loopback`** → confirm pass toast.
    3. Connect camera Wi-Fi (AP or 5 GHz client) → select **`Gallery + LUT Upload`** (`:8088`) → note the 6-digit PIN → open **`http://<camera-ip>:8088`** on phone/laptop → confirm `/DCIM/` & `/PRIVATE/M4ROOT/CLIP/` browse and download cleanly off your MBR `/dev/mmcaa` card, plus volatile `.cube` LUT upload and **`Rotate Session PIN`**. Return to **`Off`**.

- [ ] **2. `--apple-live-photo` (`Cinema Lab: Frontier → Apple Live Photo` — No FPS Hijack + `/dev/mmcaa` Fix)**
  - **Steps:** (**Stills** mode, `RAW & JPEG` or `JPEG`)
    1. Open `MENU → Cinema Lab: Frontier → Apple Live Photo` → confirm it renders as a **clean radio-list menu** and selecting rows NEVER hijacks Movie Rec Frame Rate!
    2. Select **`Save Test Live Photo`** → confirm toast `LIVE PHOTO · SAVED 100LIVE_/LIVE0001` on your MBR `/dev/mmcaa` card.
    3. Select **`On (1.5s + 1.5s)`** → exit `MENU` → wait 2 s → take a real still → confirm paired `LIVE####.JPG` + `LIVE####.MOV` appear in `/DCIM/100LIVE_/` and import cleanly into iPhone/iPad/Mac Photos with the **`LIVE`** badge & original Sony EXIF intact. Return to **`Off`**.

- [ ] **3. `--melanin-lab` (`Cinema Lab: Frontier → Melanin & Skin Lab` — No FPS Hijack/Crash + `mltn_set()=1`)**
  - **Steps:**
    1. Open `MENU → Cinema Lab: Frontier → Melanin & Skin Lab` → confirm it renders as a **clean radio-list menu** with zero crash and zero Rec Frame Rate hijack!
    2. **Embed-LUT Guard Check:** Temporarily turn `Log Shooting → Embed LUT File = On` and pick **`MST 1-10 False Color (S-Log3)`** → confirm clean refusal toast (`MELANIN · TURN OFF EMBED LUT FOR FC`), then turn `Embed LUT File = Off`.
    3. Test **`MST 1-10 False Color (Rec.709 / S-Log3)`**, the **4 Spectral 33³ Melanin MLUTs** (`Melanin Luminous 500T`, `Deep Umber Portra`, `Mixed-Tone Balanced`, `Studio Velvet (No-Ash)`), and **`Sheen + Shadow Meter (Spot)`**. Return to **`Off`**.

- [ ] **4. `--arcade-optin` (`Cinema Lab: Pro Lab → Camera Arcade` — Wave 40 Upgraded Rain, Snake & Breakout + Unified Speaker SFX)** *(DOOM E1M1 already **PROVEN**!)*
  - **Prerequisites:** `Audio Signals = On`, `Silent Mode = Off`.
  - **Steps:** Open `MENU → Cinema Lab: Pro Lab → Camera Arcade` and test all **3 newly upgraded modes** (plus spot-check `Mini-DOOM 3D` stays 100% intact):
    1. **Digital Rain:** Confirm beveled `640×64` metallic STBAR, live **Dual-Trace Oscilloscope**, `DISP` phosphor color cycling (**Green / Amber / Cyan**), and gated speaker SFX on keypress/pulse.
    2. **Cinema Snake:** Confirm beveled `640×64` STBAR, reactive **Emerald Viper** mascot face, timed **Golden Film Reel** bonus spawns, combo chimes, and crisp speaker SFX on eat/turn/crash.
    3. **Lens Breakout:** Confirm beveled `640×64` STBAR, **2-Hit Titanium Bricks**, live **G-Master Aperture Iris** indicator, multi-stage brick crack SFX, and clean `MENU` exit restoring all Sony widgets (`hideCpWidget(0)`).

### Wave 39 Frontier Opt-Ins (All Directly Inside `Cinema Lab: Frontier` G04)

- [ ] **5. `--usb-mic` (`Cinema Lab: Frontier → USB-C Digital Mic`)**
  - Set `USB Connection Mode = Select When Connected`; plug DJI Mic 2 / Rode Wireless Pro / Zoom F3 via USB-C (use a passive `5.1 kΩ Rd` USB-C OTG host adapter if needed).
  - Run **Row 1: `Probe USB-C Audio`** FIRST (100% read-only) → test **Row 5: `USB Mic Test Meter`** → record 5 s Movie clips in **Row 2 (`48kHz Stereo`)** & **Row 3 (`Dual-Mono Safety -6dB`)** → return to **Row 0: `Off`**.

- [ ] **6. `--qr-labs` (`Cinema Lab: Frontier → QR Labs & TC Sync`)**
  - Run **Row 5: `QR Self-Test (Loopback)`** → generate a sync QR with Studio Hub `v40.0` or `& $PY -B "$REPO\tools\qr_labs_gen.py" --tc now --slate 05/11/03 --preset SLOG3 --format svg --out slate_sync.svg` → select **Row 1: `Scan QR: Sync TC & Config`** and aim lens at QR (confirm beep + `Digital Slate` updates to `R05 S11 T03`) → test **Rows 2–4** (`Show QR: Wi-Fi Gallery / Active Slate + TC / Camera Rig Card`) with a phone camera → return to **Row 0: `Off`**.

- [ ] **7. `--srt-monitor` (`Cinema Lab: Frontier → SRT Director Stream`)**
  - Connect camera & laptop/phone to 5 GHz Wi-Fi → run **Row 5 (`Self-Test Loopback`)** & **Row 1 (`Probe SRT + Wi-Fi IP`)** → test **Row 3 (`Start Browser Live :8089`)** with the 6-digit PIN → test **Row 2 (`Start SRT Monitor :9000`)** / **Row 4 (`Dual`)** in VLC/OBS (`srt://<ip>:9000?mode=caller&passphrase=<pass>&pbkeylen=16&latency=120000`) → return to **Row 0: `Off`**.

- [ ] **8. `--anamorphic-ibis` (`Cinema Lab: Frontier → Anamorphic IBIS`)**
  - In standby (`rec_status == 0`), test **`1.33x`–`2.0x Anamorphic IBIS`** directional pan/tilt feel + **Row 6: `Auto-Sync De-Sq + 90deg`** (verify live De-Squeeze tracking and 90° portrait Vertiscope axis swap) → confirm switching is safely refused during REC → return to **Row 0: `Off`** in standby.

### Remaining Frontier Opt-Ins (All Directly Inside `Cinema Lab: Frontier` G04)

- [ ] **9. `--af-pro` (`Cinema Lab: Frontier → AF Pro & Face-AE`):** Select **`Melanin-Safe AE+AF`** → confirm `Face Priority in Multi = Off` while Eye-AF stays `On` and `DRO = Lv2`; sweep **`AF-C Sports Lock`**, **`Low-Light Dim-Face`**, **`Cinema Rack Smooth`**, **`Anti-Hunt + HUD`**; confirm bit-exact **`Off`** restore. *(Offline PC check: `& $PY -B "$REPO\tools\af_bench\af_eval_harness.py" --suite default` → `5/5` PASS.)*
- [ ] **10. `--vintage-lens` (`Cinema Lab: Frontier → Vintage Lens Bank`):** Pick **`2: 35mm f/1.4`** / **`4: 58mm Helios`** → confirm instant volatile IBIS focal-length update + 20 Hz live center sharpness bar + optional `/PRIVATE/CINEMALAB/LENSES.CFG` read on `/dev/mmcaa` → return to **`Off`**.
- [ ] **11. `--face-af-burst` (`Cinema Lab: Frontier → Face-AF & Burst Ctrl`):** Movie **`Face-Only AF (1.5s)`** (step out of frame → holds foreground plane without background hunting, releases on re-entry) + Stills **`Burst Throttle: Soft`** (`Hi+` burst buffer gauge & soft cadence pacing) → return to **`Off`**.
- [ ] **12. `--field-triggers` (`Cinema Lab: Frontier → Field Auto-Triggers`):** Verify **`Audio Clap Trigger`** (Stills S2 / Movie REC), **`Motion Auto-Capture`**, **`Trap Focus (Single)`**, and optional **`Lightning Trigger`** → return to **`Off`**.
- [ ] **13. `--bt-a2dp` (`Cinema Lab: Frontier → BT A2DP Monitor`):** (`Bluetooth Function = On`) **`Scan & Pair Earbuds`** → **`Test 1kHz Tone -> BT`** → **`Monitor Live (48kHz)`** → return to **`Off`**.
- [ ] **14. `--bt-earbud-mic` (`Cinema Lab: Frontier → BT Earbud Mic`):** **CRITICAL SAFETY ORDER:** Run **Row 1: `BCM4339 SCO Probe (5s)`** FIRST (0 `bsa_server` patches) and record the exact toast! Run **Row 5: `Loopback Self-Test`** → ONLY if Row 1 reports `PASS`, test **Row 2 (`Pair`)** + **Row 3 (`16kHz mSBC`)** / **Row 4 (`8kHz CVSD`)** → return to **Row 0: `Off`**.

---

## Session 3 — Lab Silicon Video Modes (Isolated 1-Mode-at-a-Time Tests)

> **Isolation Rule:** Test **ONE** `--lab-*` CP video mode per cold boot! Pull the battery for **10 seconds** between modes, confirm `Proxy Recording = Off`, and record a **10-second test clip** for each mode (plus verify Playback and `STOP`). If any mode freezes or refuses to roll REC, plug USB-C in and run `& $PY -B "$SRC\run_rec_crash_diag.py" --go` BEFORE pulling the battery.

### Test 3A — Wave 35 `5760×2400` 12-Bit Unbinned PAL 50p + Full-Frame 3.5K Oversampled 1080p (`--lab-58k-50p`)
```powershell
& $PY -B "$REPO\tools\apply_a7cii_suite.py" --mode menus-only --pal --lab-58k-50p --go
```
- [ ] **Mode 1 (`5760×2400` 12-Bit Unbinned PAL 50p · `T_ro = 18.942 ms < 20.0 ms`, `+1.058 ms / +156L`, `0E/0W` Oracle):** PAL, Movie, XAVC S/HS 4K @ `50p` (10-bit 4:2:2) → 10 s panning clip → confirm `5760×2400 @ 50.00 fps` (`12:5` CinemaScope) in `ffprobe`.
- [ ] **Mode 2 (Full-Frame 3.5K Oversampled 1080p 50p / 59.94p):** XAVC S/S-I HD @ `50p` (and NTSC `59.94p`) → confirm zero APS-C crop and oversampled `1920×1080` sharpness.

### Test 3B — Wave 34/40 Continuous 24p Internal Bayer RAW Video (`--lab-raw-video`, Now in `Cinema Lab: Frontier` G04 + `/dev/mmcaa`)
```powershell
& $PY -B "$REPO\tools\apply_a7cii_suite.py" --mode menus-only --lab-raw-video --go
```
- **Prerequisites:** Fast **UHS-II V90 SDXC** card inserted, **Movie** mode (`23.98p` / `24p`), Stills idle.
- **Wave 40 Menu Path:** **`MENU → Tab 0 (My Menu) → Cinema Lab: Frontier → RAW Video Lab`** *(relocated to Gold Radio-List leaf `0x0296` + `/dev/mmcaa` MBR SD fix!)*.
- [ ] **Step 1 — Safe 1-Frame Silicon Gate Probe (RUN FIRST!):** Select **Row 1: `Silicon Probe (1f)`** → exit `MENU` to Movie Live View → confirm **`RAWV · PROBE OK`** toast.
- [ ] **Step 2 — Continuous 24p `.MLV` Clip (ONLY after Row 1 Probe OK):** Select **`2.3K OG 12b 24p`** (or `2.3K 16:9 12b 24p` / `3.5K LJ92 24p`) → record 5–10 s → verify `/DCIM/107RAWV/RAWV0001.MLV` on SD.
- [ ] **Step 3 — Convert to DaVinci Resolve CinemaDNG 1.4 on PC:**
  ```powershell
  & $PY -B "$REPO\tools\mlv_to_cinemadng.py" E:\DCIM\107RAWV\RAWV0001.MLV --out .\RAWV0001_CDNG
  ```

### Test 3C — 6K 30p 12-Bit CinemaScope (`--lab-6k30p-scope`, NTSC)
```powershell
& $PY -B "$REPO\tools\apply_a7cii_suite.py" --mode menus-only --lab-6k30p-scope --go
```
- [ ] NTSC, Movie, XAVC S/HS 4K @ `29.97p` (`Proxy = Off`) → 10 s clip → verify `5760×2400 @ 29.97 fps` (`2.40:1`) and in-camera playback.

### Test 3D — Dual-Geometry 1080p 3:2 Open Gate @ 120p NTSC / 100p PAL (`--lab-og1080-120p`)
```powershell
& $PY -B "$REPO\tools\apply_a7cii_suite.py" --mode menus-only --lab-og1080-120p --go
```
- [ ] Movie, XAVC S HD @ `119.88p` (NTSC `95.54%`-FF) or `100p` (PAL `100%`-FF, add `--pal`), `Proxy = Off` → 10 s clip → verify `1920×1280` 3:2 playback.

### Test 3E — True `239.76p` 10× NTSC / `200p` 8× PAL V-ROI S&Q (`--lab-sq240p`)
```powershell
& $PY -B "$REPO\tools\apply_a7cii_suite.py" --mode menus-only --lab-sq240p --go
```
- [ ] Top lever **S&Q**, XAVC S HD (`120p` NTSC → `239.76p` 10× `1280×544`; or `100p` PAL → `200p` 8× `1280×720`), `Proxy = Off` → 5 s clip → verify smooth 10×/8× slow motion.

---

## Session 4 — Zero-Install WebUSB & Optional Advanced `pilot-ap/` Dry-Run

### 4A — Zero-Install WebUSB Browser Loader (`0` NAND Writes)
1. Start the local loopback server:
   ```powershell
   & $PY -B -m http.server 8000 --bind 127.0.0.1 --directory "$REPO\tools\webusb_loader"
   ```
2. Open **`http://127.0.0.1:8000/`** in Chrome / Edge (or unrooted Android Chrome + USB-C OTG).
3. [ ] Click **Run Dry-Run Self-Test** → confirm **`10/10` PASS**.
4. [ ] Plug in a7C II in **Stills + Mass Storage**, select local `helper_c2/` + manifest, and click **Probe Camera (Read-Only MSC/Inquiry)** → confirm `054C:0E8A` detected cleanly.

### 4B — Optional Advanced `pilot-ap/` Read-Only Offline Preflight (`0` Camera Touches!)
```powershell
& $PY -B "$REPO\pilot-ap\tests\run_all_tests.py"
& $PY -B "$REPO\pilot-ap\tools\build_ap_package.py" --appfw <path\to\official_2.01_appFw.so>
& $PY -B "$REPO\pilot-ap\tools\verify_rollback_backup.py" --help
```
- [ ] Confirm offline `run_all_tests.py` PASS, stock `appFw.so` SHA-256 matches `2ea02f7e...df539b`, and `cp_patching_allowed: false` (`0` CP NAND patches).

---

## Evidence Return Template (`v40.0` Wave 40 Verification)

```markdown
### Real-Silicon Test Report — Sony ILCE-7CM2 Ver. 2.01 (`v40.0`)

- **Region / Lens / SD Card:** (e.g., NTSC/PAL, FE 24mm f/1.4 GM, V60/V90 SDXC)
- **Session 1 (Wave 40 Flagship Fix Re-Verification — `67` Steps; G04 auto-hidden = 0 blank rows):**
  - `raw_stack` `/dev/mmcaa` SD write (`3-Shot RAW HDR` `/DCIM/103RAWN/` & `4-Shot Pixel Shift Merge` `/DCIM/109PXSH/`): PASS / FAIL
  - `pro_audio_lab` `1 kHz -20 dB` Tone & LTC `/dev/mmcaa` SD write (`/DCIM/106AUD/`): PASS / FAIL
  - `pixel_shift` in Manual `M` mode (`M == 4`, flashless `FlashStatus`, `4 Shots -> Shortest` interval sub-row arming): PASS / FAIL
  - `shutter_sound` real e-shutter capture trigger + Row 6 `Dial Switch SFX` (Stills <-> Movie chime): PASS / FAIL
  - `film_fx_live` Open-Gate full-frame `0..480` + fast `AdamSequencer` primary + half-res NEON (LCD & EVF): PASS / FAIL
  - `swipe_clean_ui` Movie & Stills Clean Double-Swipe (`PROP_FLUSH` clears Histogram + Audio Meters + opposite-side Touch Icons + CP widgets; Swipe Left restores): PASS / FAIL
  - `menu_icons_ux` restored Cinema Scopes curve icon (`0x020023A3`): PASS / FAIL
  - `focus_hold` Row 5 `Snap Focus / Lock` instant `2.5 m` menu drive + cycling: PASS / FAIL
  - Best-effort `--putback --go` (`last_applied_suite.json` clean unwind): PASS / FAIL
- **Session 2 (`MENU → Cinema Lab: Frontier` G04 + Upgraded Arcade — `82` Steps):**
  - `Cinema Lab: Frontier` (`G04`) shows all installed Frontier modules on clean Gold Radio-List leaves: PASS / FAIL
  - `--wifi-gallery` (NO Voice Memo stepper + `/dev/mmcaa` `:8088` browse/download + `.cube` upload): PASS / FAIL
  - `--apple-live-photo` (NO FPS hijack + `/dev/mmcaa` `DCIM/100LIVE_` + iPhone/Mac `LIVE` badge & EXIF): PASS / FAIL
  - `--melanin-lab` (NO FPS hijack/crash + Embed-LUT guard + `MST 1–10` False Color + 4 MLUTs + Spot Meter): PASS / FAIL
  - `--arcade-optin` (Wave 40 upgraded Digital Rain Oscilloscope + Cinema Snake Emerald Viper + Lens Breakout Titanium/G-Master Iris + unified Speaker SFX): PASS / FAIL
  - `--usb-mic` **Row 1 `Probe USB-C Audio` EXACT TOAST:** `<paste>` · 48 kHz Stereo / `-6 dB` Safety: PASS / FAIL
  - `--qr-labs` (Loopback + Optical `!T`/`!S`/`!C` Scan + Rows 2–4 On-Screen Crew QR): PASS / FAIL
  - `--srt-monitor` (Probe + `:8089` PIN Browser MJPEG + `:9000` AES-128 SRT / Dual): PASS / FAIL
  - `--anamorphic-ibis` (`1.33×–2.0×` Yaw/Pitch + Auto-Sync De-Sq & 90° Vertiscope + `Off` restore): PASS / FAIL
  - `--af-pro` / `--vintage-lens` (`/dev/mmcaa`) / `--face-af-burst` / `--field-triggers` / `--bt-a2dp`: PASS / FAIL
  - `--bt-earbud-mic` **Row 1 `BCM4339 SCO Probe (5s)` EXACT TOAST:** `<paste>` · Live Audio: PASS / FAIL / SKIPPED
- **Session 3 (Isolated Lab Silicon Video Modes):**
  - `--lab-58k-50p` (`5760×2400` 12-bit PAL 50p + FF 3.5K 1080p): PASS / FAIL
  - `--lab-raw-video` (`Cinema Lab: Frontier → RAW Video Lab`, **Row 1 `Silicon Probe (1f)` TOAST:** `<paste>`, `.MLV` `/dev/mmcaa` -> CinemaDNG): PASS / FAIL
  - `--lab-6k30p-scope` / `--lab-og1080-120p` / `--lab-sq240p`: PASS / FAIL
- **Session 4 (WebUSB + `pilot-ap` Offline):** PASS / SKIPPED
- **Attachments:** `--telemetry all --go` (or Studio Hub `v40.0` Privacy-Scrubbed Diagnostics ZIP), phone clips/photos, sample SD files.
```

---

## Troubleshooting Quick Reference

| Symptom | Root Cause | Fix |
| --- | --- | --- |
| `Errno 2: No such file or directory` in PowerShell | Terminal working directory is outside repo root | Run the 4-line `$PY` / `$REPO` / `$SRC` setup block at the top of this playbook once per terminal |
| macOS Gatekeeper blocks downloaded `Project-a7CII-Studio-Hub.app` | Quarantine extended attribute on downloaded `.zip` | Run `xattr -dr com.apple.quarantine Project-a7CII-Studio-Hub.app` once before opening |
| `--putback` warns about flag mismatch | Active session flags differ from `--putback` CLI flags | Wave 40 reads `camera_private/last_applied_suite.json` and warns; pass matching flags (with `FF 4K 60p = Off` in Stills) or pull battery 10 s |
| 24mm GM / G-Master lens button doesn't trigger `Snap Focus / Lock` | Barrel button not mapped to Sony's Focus Hold function | Map once: `Setup (Yellow Suitcase) → Operation Customize → Custom Key/Dial Set. → Focus Hold Button → Focus Hold` (or cycle right from `Focus-Hold Pro` Row 5!) |
| Pixel Shift toast says `SET E-SHUTTER / SILENT`, `SET RAW / RAW+JPG`, `SET SINGLE DRIVE`, or `USE STILLS MODE` | Fail-closed prerequisite guard blocked an illegal CP state | Set **Stills P/A/S/M (Manual `M` works in Wave 40!) + Electronic/Silent Shutter + RAW/RAW+JPG/HEIF + Single Drive**, then pick `4/16 Shots → Shortest` |
| Melanin Lab toast says `MELANIN · TURN OFF EMBED LUT FOR FC` | `Embed LUT File` is ON, which would bake false color into recorded video | Set `Shooting → Image Quality/Rec → Log Shooting → Embed LUT File = Off` before engaging `MST 1–10` False Color |
| RAW Lab toast says `RAW LAB: SWITCH TO STILLS!` or `SET UNCOMPRESSED RAW!` | Top lever not on Still or compressed RAW selected | Flip top lever to **Still** and set `RAW File Type = Uncompressed` (inspect `.DNG` files on PC — Sony Playback hides `.DNG`) |
| Shutter Sound / `Dial Switch SFX` / Arcade SFX is silent | Mechanical shutter, Silent Mode On, or Audio Signals Off | Use **Electronic Shutter** + `Silent Mode = Off` + `Audio Signals = On` (`Dial Switch SFX` is toggled independently on Row 6) |
| Swipe Clean UI doesn't respond | Touch Operation disabled or Menu open | Enable `Touch Operation = On` and exit `MENU` to LCD Live View |
| Ultra HDR says `SET RAW+JPEG` | Camera is in JPEG-only or RAW-only | Set `Shooting → Image Quality → File Format = RAW & JPEG` |
| `--bt-earbud-mic` Row 1 Probe reports non-zero hex error | `BCM4339` ROM rejected `0xFC1C` or `0x043D` | Record exact toast + run `--telemetry all --go`; do not run Row 3 until analyzed |
| `--wifi-gallery` `:8088` or `--srt-monitor` `:9000`/`:8089` unreachable | Camera Wi-Fi not started or wrong subnet/PIN | Start camera Wi-Fi AP/client first, then run `Show PIN / IP` or `Probe SRT + Wi-Fi IP` |
| `--usb-mic` Row 1 Probe shows 0 ALSA USB audio cards | `dwc3` stayed in Gadget/Idle or mic acts as DRP power source | Set `USB Connection Mode = Select When Connected` and use a **passive USB-C OTG host adapter (`5.1 kΩ Rd`) + USB-A-to-C cable** |
| `--anamorphic-ibis` refuses ratio switch | Camera is actively recording (`rec_status != 0`) | Stop recording before changing Anamorphic IBIS squeeze presets |
| WebUSB shows no camera on Windows | Windows MSC/Service driver mismatch | On desktop Windows use Studio Hub (`libusb-win32`); on Android OTG / macOS / Linux Chrome WebUSB works natively |
