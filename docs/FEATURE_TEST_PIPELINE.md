[Project a7C II](../README.md) / [Research](RESEARCH.md)

# Camera verification guide

Use this v47.1 test plan to distinguish observations on a physical **Sony a7C II, firmware 2.01**, from software checks. If you want to set up a normal session, follow [Studio Hub setup](SETUP.md).

> [!WARNING]
> Back up the card and read the [safety policy](../SECURITY.md) before testing. Stop on any failed check. Removing the battery clears temporary code, while native camera settings and card files can remain. The optional Pilot workflow changes internal storage and carries additional risks.

## Choose the relevant session

- **[Camera controls](#1--camera-controls-and-recording)** covers the recording magnifier, Command Deck, Open Gate and shutter behavior.
- **[Optional tools](#2--optional-tools-and-accessories)** covers timecode, virtual production, MIDI lens control and other accessories.
- **[Experimental video](#3--experimental-video-modes)** separates format and frame-rate tests.
- **[WebUSB and Pilot](#4--webusb-and-pilot-dry-runs)** covers browser and startup tests in dry-run mode.

Record the mode and actual result, including failures. Remove identifiers, paths, pairing codes and sensitive material before sharing. [Troubleshooting](TROUBLESHOOTING_AND_PERSISTENCE.md) · [Feature guide](FEATURES.md)

## Existing camera evidence

<details>
<summary>See previously verified functions</summary>

Currently **`58 / 79` tracked capabilities** are **Camera tested** on Sony ILCE-7CM2 Ver. `2.01` hardware (including Open Gate up to 6.9K, uncropped FF 4K 60p, true 239.76p slow motion, internal Bayer RAW video, Pixel Shift, Live Photos, Melanin & Skin Lab, Wi-Fi Gallery, Rear LCD D65, Split LUT Compare, Video Pre-Record, Step Crop, and AUTO E-Shutter — see [FEATURES.md](FEATURES.md) for the full table). Key baseline modules confirmed earlier:

| Module | Feature | `v47.1` Status | Notes |
| --- | --- | :---: | --- |
| `shutter_sound_c2_v1` | **Electronic Shutter Sound & Row 6 `Dial Switch SFX`** *(Promoted in `v41.0`!)* | **PROVEN** | *Done — real e-shutter capture + Dial Switch SFX confirmed on silicon!* |
| `evf_auto_debounce_c2_v1` | **EVF Auto & Debounce** (`Auto:1/2` 500 ms) | **PROVEN** | *Done — no re-test needed.* |
| `precap_timeshift_c2_v1` | **Pre-Capture Time-Shift** (`0.3s / 0.5s / 1.0s`) | **PROVEN** | *Done — no re-test needed.* |
| `ghost_overlay_c2_v1` | **Continuity Ghost & Spot IRE** (Onion / Split / Edge-Diff / Spot) | **PROVEN** | **Wave 41 UI:** Live Spot IRE pill + `[UP/DOWN]` Ghost opacity nudge (`20%/35%/50%/65%`, Session 1 #7). |
| `hw_cinema_ctrl_c2_v1` | **Hardware Cinema Control** (Dual Tally, Stealth Dim, Bokeh Shutter, 120 Hz EVF) | **PROVEN** | *Done — no re-test needed.* |
| `digital_slate_c2_v1` | **Full-Bleed Open-Gate Digital Timecode Slate** (`640×480` LCD & `1024×768` EVF) | **PROVEN** | **Wave 41–42 UI:** Interactive `NATV` clapper card (`[CTR]`/`[L]`/`[R]`/`[MENU]`) + direct launch from Wave 42 Command Deck Tile 5 (Session 1 #1 & #5). |
| `cp_wake_heal_c2_v1` | **Suspend-to-RAM CP Wake-Heal** (`911 ms`, `92/92` spans) | **PROVEN** | **Wave 42 UI:** Persistent GOLD `"WAKE * FLIP STILLS"` pill on Movie-mode wake -> CYAN `"WAKE-HEAL * HEALING"` -> instant auto-clear on Stills heal (Session 1 #3). |
| `pro_audio_lab_c2_v1` | **Pro Audio Lab & SMPTE LTC** (VU, Phase, Audio Scope) | **PROVEN** | **Wave 41 UI:** Live stereo L/R bottom strip + `[MENU]` minimize to `AUDIO LTC` corner pill (Session 1 #6). |
| `arcade_optin_c2_v1` | **Camera Arcade Opt-In** (DOOM E1M1 + Rain/Snake/Breakout + Speaker SFX) | **PROVEN** | *Done — no re-test needed.* |

</details>

## Local tools and terminal setup

<details>
<summary>Show setup for this test plan</summary>

**Windows PowerShell** (paste these 4 lines so `$PY`, `$REPO`, and `$SRC` resolve automatically and zero `.pyc` bytecode is written):

```powershell
$env:PYTHONDONTWRITEBYTECODE = "1"
$REPO = if (Test-Path ".\tools\apply_a7cii_suite.py") { (Resolve-Path ".").Path } elseif (Test-Path "..\tools\apply_a7cii_suite.py") { (Resolve-Path "..").Path } elseif (Test-Path ".\sony-a7cii-feature-research\tools\apply_a7cii_suite.py") { (Resolve-Path ".\sony-a7cii-feature-research").Path } else { Read-Host "Full path to cloned project-a7cii repo" }
$SRC  = Split-Path -Parent $REPO
$PY   = @("$SRC\a7cii-open-gate-test\windows\.venv\Scripts\python.exe", "$REPO\.venv\Scripts\python.exe", (Get-Command python -ErrorAction SilentlyContinue).Source) | Where-Object { $_ -and (Test-Path $_) } | Select-Object -First 1
```

**macOS Apple Silicon / Linux:** If launching a downloaded `.app` release bundle on macOS, clear Gatekeeper once with `xattr -dr com.apple.quarantine Project-a7CII-Studio-Hub.app`; from source, run with `PYTHONDONTWRITEBYTECODE=1 python3 -B tools/apply_a7cii_suite.py ...`.

</details>

## Before any test

1. **Prepare the camera.** Use Stills, set USB Connection Mode to Mass Storage and insert a backed-up, camera-formatted MBR SDHC or SDXC card with free space. A UHS-II V90 card is recommended for the RAW video test in session 3.
2. **Check the settings for your test.** Exit the menu before testing. Overlays, triggers, sound effects and capture tools pause while the menu is open.

<details>
<summary>Stills, audio, touch and lens settings</summary>

| Test | Required setting |
| --- | --- |
| Ultra HDR, custom crop, upright XMP, Pixel Shift or Live Photos | Shooting → Image Quality → File Format → RAW & JPEG |
| RAW noise reduction, three-shot RAW HDR, four-shot Pixel Shift merge or CinemaDNG | Shooting → Image Quality → RAW File Type → Uncompressed |
| Shutter sounds, control dial sounds, slate beep or arcade sounds | Setup → Sound Option → Audio Signals → On and volume ≥ 3. Set Shooting → Shutter/Silent → Silent Mode to Off. |
| Clean display swipe | Setup → Touch Operation → Touch Operation → On |
| Snap Focus or Lock on a compatible lens such as the FE 24mm f/1.4 GM | Setup → Operation Customize → Custom Key/Dial Set. → Focus Hold Button → Focus Hold |

</details>

**If the camera hangs**, stop the test. Do not interrupt a card write. If USB Service Mode still responds, collect read-only diagnostics before a power reset. [Follow the recovery steps](TROUBLESHOOTING_AND_PERSISTENCE.md#the-camera-froze-or-apply-stopped) before another test.

<details>
<summary>Read-only crash logs and recovery between sessions</summary>

Use the terminal setup above. Keep `/log`, `AVCAM_ULOG` and `klog` private.

```powershell
& $PY -B "$SRC\run_rec_crash_diag.py" --go
& $PY -B "$REPO\tools\parse_camera_logs.py"
& $PY -B "$REPO\tools\apply_a7cii_suite.py" --telemetry all --go
```

For a normal temporary session, [end the session](SETUP.md#5-end-the-session) before switching tests. The separate `--putback --go` path makes a best-effort reversal using `camera_private/last_applied_suite.json`. It can continue after a soft RAM guard refusal. Before using it, return to Stills with Open Gate at 4K 3:2, FF 4K 60p and De-Squeeze off, and Film Roll set to Stock.

</details>

## 1 · Camera controls and recording

<details>
<summary>Show the camera control checklist</summary>

Start from a clean cold boot in **Stills** mode (`USB Connection Mode = Mass Storage`) and apply the Flagship suite in one command:

```powershell
& $PY -B "$REPO\tools\apply_a7cii_suite.py" --mode multi --go
```

*(For PAL regions add `--pal` [`69` steps / `38` L36 checks]; for NTSC Gate 2G + Wake-Heal add `--lab-ff60p-2f` [`69` steps / `38` L36 checks]; to opt out of Movie-REC Focus Magnifier pass `--no-rec-mag`. To verify offline before plugging in USB, swap `--go` for `--strict-pins --selftest`. Confirm `Cinema Lab: Frontier` (`G04`) auto-hides cleanly with `0` blank rows when no Frontier opt-ins are installed!)*

### Priority Wave 43 (`v43.0`) Headline Check (Run #0 First!)

- [ ] **0. `rec_mag_c2_v1` (Default-ON `G01 #17`) — Live Focus Magnifier During Active Movie Recording (`CP 0x09 → 0x65`)**
  - **Path:** `MENU → Cinema Lab: Video → #17 REC Focus Mag`.
  - **Action & Pass Criteria:**
    1. **Read-Only Pre-Flight Probe First:** Select Row 3 **`CP 0x09->0x65 Probe`** → confirm `0`-write probe reports clean Ver. `2.01` `avail_697 @ 0x01BB60A0` + `0x01654800` cave state.
    2. **Normal Movie REC Punch-In:** Select Row 2 **`REC Mag + HUD Pill`** (or Row 1 `REC Punch-In (Auto)`), exit `MENU` to **Movie** mode (`24p`/`30p`/`60p`), press **`MOVIE REC`**, confirm `NATV` REC Focus Mag pill appears, and trigger your mapped Focus Magnifier button while recording is active → confirm crisp EVF/LCD punch-in with **zero recording interruption** (Imager `0x0109` & Video Encoder `0x0d09` locked untouched!).
    3. **Clean `MOVIE STOP` Exit & Hard S&Q Refusal:** Press **`MOVIE STOP`** → confirm magnifier exits cleanly and recorded clip plays back uncropped (`100%` full frame). Flip top lever to **S&Q** and verify hard S&Q refusal with zero crash/caution hang. Return to Row 0 **`Off`**.

- [ ] **0B. Read-Only Bonobo BIS / Pixel Shift Probe (`--bonobo-probe`, `6,512 B`, `0` Writes)**
  - **Action:** In **Stills** mode (`USB Connection Mode = Mass Storage`), run this strictly read-only probe (`0` camera writes) to inspect your camera's live per-unit `BKID 0x000f0025` Hall gains and 40-byte `0x39` Bonobo SPI packet (alongside Wave 43's `cpapp-b.bin @ 0x00AA867C..0x00AA869A` `Mode 6`/`Mode 4` sensor-lift centering proof):
    ```powershell
    & $PY -B "$REPO\tools\dump_wave10_telemetry.py" --bonobo-probe
    ```
  - **Pass Criteria:** Clean `6,512 B` 7-page RO dump (`0` writes) showing `BKID 0x000f0025` bytes and live `0x39` Bonobo packet state.

### Priority Wave 42 (`v42.0`) Hardware Verification Checklist (Run #1–#3 Next!)

- [ ] **1. `menu_icons_ux_c2_v1` — Native 6-Tile ARRI/Leica-Style LiveView Cinema Command Deck (`2× C2/Trash`)**
  - **Path:** Exit `MENU` to **Movie** LiveView (and also test in **Stills** LiveView!).
  - **Action:**
    1. **Double-tap `C2/Trash` within `350 ms`** → confirm the frosted 6-tile **Cinema Command Deck** (`MOVIE 2X C2` / `STILLS 2X C2`) opens cleanly over LiveView with zero shutter/delete trigger.
    2. Use the **D-Pad** (`UP/DOWN/LEFT/RIGHT`) to navigate across all 6 live tiles and press **`[CENTER]`** to cycle each tile live without ever opening Sony's 56-item menu:
       - **Tile 1 (`SCOPES`):** Cycles Waveform / EL Zone / False Color / Off live.
       - **Tile 2 (`GUIDES`):** Cycles Frame Guides (`2.39:1`, `4:5`, etc.) live.
       - **Tile 3 (`DE-SQUEEZE`):** Cycles Anamorphic De-Squeeze (`1.33×`..`2.0×` / Off) live.
       - **Tile 4 (`FILM LOOK`):** Cycles **all 9 Film Recipes LIVE right over your viewfinder** (`Portra 400`, `CineStill 800T`, etc.) synchronously on the Main UI Thread!
       - **Tile 5 (`SLATE`):** Opens the interactive `NATV` Digital Slate card cleanly with **zero accidental clap beep**.
       - **Tile 6 (`CLEAN GLASS`):** Toggles Clean Glass cleanly.
    3. Verify auto-close on **`[MENU]`**, **`REC`**, and **`Playback`** (zero stuck input or leaked keys).

- [ ] **2. `motion_lab_c2_v1` Row 3 — `1/12800 s` Universal 14-Bit & 12-Bit Silicon-Safe Electronic Shutter (`"E-Shut 1/12800 (14b)"`)**
  - **Path:** **Stills** mode (standby, `rec_status == 0`), **Electronic Shutter**, **Manual (`M`)** or **Shutter Priority (`S`)** → `MENU → Cinema Lab: Tools → Motion & Time Lab` → select Row 3 **`E-Shut 1/12800 (14b)`** → exit `MENU`.
  - **Pass Criteria:**
    1. Confirm toast `"E-SHUT 1/12800 * 14B SAFE"` and persistent CYAN `NATV` corner pill **`"E-SHUT 1/12800"`**.
    2. Turn the shutter dial past `1/8000 s` to **`1/10000 s`** and **`1/12800 s`** — capture test frames in both **14-bit Single Uncompressed RAW** and **12-bit Continuous (`Hi+`)**, verifying clean exposures and correct EXIF shutter speed (`1/12800 s`) with zero error dialogs.
    3. Temporarily switch **Shutter Type → Mechanical Shutter** and confirm the camera remains strictly capped at **`1/4000 s`** (Mechanical Shutter guards untouched!).
    4. Return to `Motion & Time Lab` → Row 0 **`Off`** (and later verify `--putback`) → confirm `"E-SHUT 1/12800"` pill clears and Electronic Shutter returns to exact stock **`1/8000 s`**.

- [ ] **3. `og_menu_c2_v1` + `ff60p_menu_c2_v1` + `cp_wake_heal_c2_v1` — 4K 3:2 & FF 60p 3:2 Open Gate Movie-REC Freeze Fix, Direct In-Movie Reload & `NATV` Companion Pills**
  - **Path:** **Movie** mode (`XAVC HS 4K` 10-bit 4:2:2, `Proxy Recording = Off`, `APS-C S35 = Off`).
  - **Action & Pass Criteria:**
    1. **4K 3:2 Open Gate (`24p`/`25p`) REC Fix (`PredMode 3→1`, `+4.25 MiB` `MultiBuf` headroom):** Stay in **Movie** mode (NO Stills-dial detour — testing Wave 42's proven in-place `U→X→S→W→M→E→L` Movie reload!) → select `Open Gate → 4K 3:2` → confirm `"OG 4K 3:2 * READY"` corner pill → press **`MOVIE REC`** and record a **15-second clip** → press `STOP` → play clip back cleanly (**ZERO REC freeze!**).
    2. **FF 4K 60p `3:2 OG` (`60p`/`50p`) REC Fix + FPS Guidance:** Switch Movie Frame Rate to **`24p`** first and enable `FF 4K 60p → 3:2 OG` → confirm immediate GOLD guidance toast **`"FF 4K60 ARMED * SET 60P FPS"`** + GOLD `NATV` pill **`"FF 4K60 3:2"`**. Now switch Sony's Rec Frame Rate to **`60p`** (or `50p` PAL) → confirm pill turns CYAN → record a **15-second 3:2 60p/50p clip** → press `STOP` (**ZERO REC freeze!**).
    3. **Fail-Closed Safety Guards:** Temporarily turn **`APS-C S35 = On`** (or **`XAVC S-I 4K`** on `5.7K`/`6.9K`) and attempt to arm Open Gate / FF 4K60 → confirm clean fail-closed WARN toast & pill (`"OG * APS-C S35 ON"`, `"OG >4K * USE HS/S"`) with `0` writes; return `APS-C S35 = Off`.
    4. **Wake-Heal Movie-Resume Guidance:** Power camera OFF (or sleep) while on the **Movie** dial, then power ON in **Movie** mode → confirm persistent GOLD pill **`"WAKE * FLIP STILLS"`** + toast `"WAKE-HEAL * FLIP STILLS 1S"` → flip dial to **Stills** for 1 s → confirm CYAN **`"WAKE-HEAL * HEALING"`** -> `< 200 ms` restore -> pill auto-clears cleanly with `"WAKE-HEAL * CP RESTORED (OK)"`.

### Focused Wave 41 Flagship Interactive Controls & Fixes Checklist

- [ ] **4. `xpan_stills_c2_v1` + `swipe_clean_ui_c2_v1` — True 100% Zero-Icon Clean Glass Double-Swipe**
  - **Path:** LCD Live View (`Touch Operation = On`) in **Movie** mode AND **Stills** mode — test BOTH with Cinema Lab overlays active AND with **0** Cinema Lab overlays active!
  - **Action:** **Swipe Right once** (Stage 1 hides Cinema Lab overlays) → **Swipe Right twice** (Stage 2 Clean Glass Wipe zeros 100% of Sony's stubborn top/bottom bars: Audio, AF, STBY/REC, Format, SD/Time, Battery, MM, ISO/WB, leaving only the brief 1.4 s `CLEAN VIEW · SWIPE SHOW` pill) → press **`MENU`**, **`Fn`**, and **`Playback`** (verify NONE are wiped!) → **Swipe Left** (verify Sony's full HUD repaints cleanly).

- [ ] **5. `digital_slate_c2_v1` — Wave 41 Interactive `NATV` Clapper Card (`[CTR]` / `[L]` / `[R]` / `[MENU]`)**
  - **Path:** `MENU → Cinema Lab: Tools → Digital TC Slate` → pick any non-Off row → exit `MENU` to Live View.
  - **Pass Criteria:** Centered gold `DIGITAL SLATE` card appears (`ROLL R01 · SC 01 · TK 01`, live SMPTE TC, hints `[CTR] CLAP  [R] TK+1  [L] SC+1  [MENU] HIDE`). Press **`[RIGHT]`** (Take increments live), **`[LEFT]`** (Scene increments + Take resets to 1), **`[CENTER]`** (fires full-screen 2.0 s optical clapboard + speaker beep immediately), and **`[MENU]`** (hides card cleanly while retaining `SLATE R01 S01 T01` corner pill when Auto-Log is ON). Return to **`Off`** (card & pill both vanish!).

- [ ] **6. `film_recipes_c2_v1` + `focus_rack_c2_v1` — 3 s Film Recipe Confirmation Strip & Focus Rack Optical Ruler**
  - **Film Recipes:** Commit any recipe in `MENU → Cinema Lab: Tools → Film Recipes` → exit `MENU` → confirm the 0-thread 3-second gold bottom confirmation strip (`FILM RECIPE · <NAME>`, `row/9` pips, `ACTIVE · 9 FILM LOOKS  [MENU] OK`) + persistent `<RECIPE>` corner pill (confirm physical `[L/R]` Drive/ISO buttons remain untouched on LiveView, and `[MENU]` dismisses early). Return to **`Off`** (pill clears!).
  - **Focus Rack A→B:** Arm an A→B pull in `MENU → Cinema Lab: Video → Focus Rack` → confirm live bottom optical ruler (`A 1.2m --●-- B 3.8m`) tracks pull progress cleanly and clears on idle/Off.

- [ ] **7. `ghost_overlay_c2_v1` + `menu_icons_ux_c2_v1` — Ghost `[UP/DOWN]` Opacity Nudge & Right-Edge EL Zone / False Color Scale Legends**
  - **Continuity Ghost:** Grab a reference frame + enable Onion-Skin → confirm live `SPOT <ire> IRE · Z<n>` / `GHOST 35%` corner pill and press **`[UP]` / `[DOWN]`** to step opacity live (`20% / 35% / 50% / 65%`). Return to **`Off`**.
  - **Right-Edge Vertical Legends:** Enable `Cinema Scopes → EL Zone` (`EV +6..0..-6`) and `False Color` (`FC 100..0`) → confirm razor-thin vertical scale legend on the right edge (corner pills shift cleanly left of it; yields cleanly in Clean Glass Wipe). Return to **`Off`**.

- [ ] **8. `focus_hold_c2_v1` — Wave 41 P1 Fix: Row 5 `Snap Focus / Lock` Directly From AF-C**
  - **Path:** Put camera in **AF-C** with an encoded E-mount lens (e.g., FE 24mm f/1.4 GM) → open `MENU → Cinema Lab: Pro Lab → Focus-Hold Pro` → select Row 5 **`Snap Focus / Lock`** → exit `MENU` to Live View.
  - **Pass Criteria:** Wave 41 sanitizes AF-C `0xFFFFFFFF` distance, defers until LiveView settles (`100 ms`), wakes `NID_FOCUS_POS_DISP` via zero-net `±2` MF steps, drives the lens cleanly to **`2.5 m`** with a **`SNAP 2.5M`** corner pill, and cycles `2.5m → 5.0m → Hyperfocal → 1.5m → AF-Lock` on every barrel button tap (never strands in MF on non-ring-touch abort!). Return to **`Off`**.

- [ ] **9. `pro_audio_lab_c2_v1` + `raw_stack_c2_v1` + `astro_macro_lab_c2_v1` — Live Audio Strip & Corner Pills**
  - **Pro Audio Lab:** Enable live meter mode → confirm stereo L/R bottom strip + `[MENU]` minimize to `AUDIO LTC` corner pill (and confirm `/DCIM/106AUD/CAL_1KHZ.WAV` `/dev/mmcaa` write if not yet checked).
  - **RAW Stack / Astro Lab:** Confirm `RAW STACK` progress pill and `ASTRO NPF`/`MACRO STACK` pill (strictly suppressed with 0 non-red glare when `Astro Red 650nm` is active!).

### Wave 40 Carryover Spot-Checks (Skip Any Item Already Passed in Wave 40)

- [ ] **1. `raw_stack_c2_v1` — `/dev/mmcaa` MBR SDHC/SDXC Write (3-Shot RAW HDR & 4-Shot Pixel Shift Merge)**
  - **Path:** **Stills** mode + **`RAW File Type = Uncompressed`** → `MENU → Cinema Lab: Tools → #14 RAW NR Stack`.
  - **Action:**
    1. Trigger **3-Shot RAW HDR Merge** → exit `MENU` → hold steady while burst fires and merges.
    2. Trigger **4-Shot Pixel Shift True-RGB Merge** (tripod/table) → exit `MENU` → wait for completion toast.
  - **Pass Criteria:** Wave 40's `/dev/mmcaa` MBR partition 1 probe + guarded Ver. `2.01` `appFw.so` PLT fallbacks eliminate the `NO SD CARD` / `ERR` failure on camera-formatted SDHC/SDXC cards — unmistakable completion toast (`RAW LAB · SAVED ...`), zero freezes, and valid 16-bit `.DNG` files appear on SD under **`/DCIM/103RAWN/`** and **`/DCIM/109PXSH/`** *(verify on PC; Sony Playback hides `.DNG`)*.

- [ ] **2. `pro_audio_lab_c2_v1` — `1 kHz -20 dB` Tone & SMPTE LTC `/dev/mmcaa` SD Write** *(Core Pro Audio already **PROVEN**)*
  - **Path:** **Movie** mode → `MENU → Cinema Lab: Tools → #16 Pro Audio Lab`.
  - **Action:** Trigger **`1kHz -20dB Tone`** (and optionally **`SMPTE LTC Gen`**) → exit `MENU` → confirm completion toast with zero freeze → verify **`/DCIM/106AUD/CAL_1KHZ.WAV`** (and LTC `.WAV`) exist and play cleanly on PC. Return to **`Off`**.

- [ ] **3. `pixel_shift_c2_v1` — Corner Pill Spot-Check & Honest Wave 42 Bonobo DSP Proof**
  - **Already Proven on Silicon (`DSC09732..35`, `DSC09736..39`, `DSC09728..30`):** Zero-NVRAM 4/16-shot 14-bit uncompressed `.ARW` sequencer (`M == 4` + P/A/S, `Shortest`..`30s`) with genuine Sony MakerNote `0x202F` (`GroupID`, `1/4..4/4`) + `0x203C` UUID tags — saves individual `.ARW` frames (combine in Imaging Edge Desktop / PixelShift2DNG or use as zero-motion multi-frame RAW NR burst).
  - **Honest Wave 42 Bonobo DSP Finding:** Wave 42 proved ILCE-7CM2's `cpapp-b.bin` uses the integrated CXD90057 Bonobo BIS DSP (`0x39` SPI packet) with `BKID 0x000f0025 +0x70..+0x73 == 00 00 00 00` (missing factory 3-coil Hall gains), and while Cartesian Mode 1 (`0.1831 µm/LSB` -> `28 LSB = 1.0 px`) exists, axis polarity & opaque `bonobo.bin` `Mode 1 + PSMS(4)` response are not shipped blind (`docs/WAVE42_SILICON_IMPOSSIBLES_FORENSICS.md`). Simply spot-check that enabling 4-Shot/16-Shot shows the **`PSHIFT 4-SHOT` / `PSHIFT 16-SHOT`** corner pill and returning to **`Off`** clears it cleanly.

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

</details>

## 2 · Optional tools and accessories

<details>
<summary>Show the accessory checklist</summary>

Pull the battery for **10 seconds** for a clean cold boot, return dial to **Stills** (`Mass Storage`), and load the full **`91`-step MAX Frontier** stack (`58` L36 telemetry checks — all AP/CP Frontier opt-ins including Wave 43–44 `--tc-jamsync --freed-vp --midi-fiz --instax-print`, `--imola-master`, `--bt-mic`, `--unfilter-lens`, `--arcade-optin`, `--unlock-lang`) together in ONE USB session:

```powershell
& $PY -B "$REPO\tools\apply_a7cii_suite.py" --mode multi --imola-master --bt-mic --bt-a2dp --bt-earbud-mic --field-triggers --vintage-lens --wifi-gallery --apple-live-photo --face-af-burst --melanin-lab --af-pro --usb-mic --qr-labs --srt-monitor --anamorphic-ibis --tc-jamsync --freed-vp --midi-fiz --instax-print --unfilter-lens --arcade-optin --unlock-lang --go
```

*(Verify offline first anytime by replacing `--go` with `--strict-pins --selftest` — confirms all `91/91` steps and `393` SHA-256 pins with `0` USB traffic. Note: `--lab-raw-video` is also wired into `G04` as item #14 and tested cleanly in Session 3 Test 3B so its CP hook stays isolated!)*

### Unified Wave 44 Menu Locations — All 18 Frontier Modules Inside `Cinema Lab: Frontier` (`G04`)!

No more hunting through buried Sony submenus or pinning items manually to My Menu! Every installed Frontier module is surfaced automatically inside **`MENU → Tab 0 (My Menu) → Cinema Lab: Frontier`** (`18` items `<= 18`, `61` total tools across `G01=17 / G02=18 / G03=8 / G04=18`) on a verified Gold Radio-List `scr=(0x02E1, 0x04B7)` leaf (`0/962` live-leaf leaks):

| # | Flag | Menu Title | Wave 43 On-Camera Menu Path | Relocated Gold Leaf |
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
| 15 | `--tc-jamsync` *(Wave 43)* | **`TC Jam-Sync (LTC)`** | `MENU → Cinema Lab: Frontier → TC Jam-Sync (LTC)` | `0x026C` *(Gold Radio-List, `NATV_SRC=57`)* |
| 16 | `--freed-vp` *(Wave 43)* | **`FreeD 60Hz VP`** | `MENU → Cinema Lab: Frontier → FreeD 60Hz VP` | `0x026D` *(Gold Radio-List, `NATV_SRC=58`)* |
| 17 | `--midi-fiz` *(Wave 43)* | **`USB-C MIDI FIZ`** | `MENU → Cinema Lab: Frontier → USB-C MIDI FIZ` | `0x0319` *(Gold Radio-List, `NATV_SRC=59`)* |
| 18 | `--instax-print` *(Wave 44)* | **`Instax Link Print`** | `MENU → Cinema Lab: Frontier → Instax Link Print` | `0x02A8` *(Gold Radio-List, `NATV_SRC=60`)* |
| — | `--arcade-optin` | **`Camera Arcade`** *(4 Modes)* | `MENU → Cinema Lab: Pro Lab → Camera Arcade` | Core `G03` *(DOOM E1M1 **PROVEN**)* |

### Priority Wave 43 Frontier Checklist (Test #W43-1 to #W43-3 First!)

- [ ] **W43-1. `--tc-jamsync` (`Cinema Lab: Frontier → TC Jam-Sync (LTC)` — 3.5 mm LTC + UDP `:9042` `TCJ1` + TOD)**
  - **Steps:**
    1. **1-Tap TOD RTC Jam:** Select Row 4 **`Jam System Clock TOD`** → confirm Sony's native TC updates via BB IPC `0x200D/0x0400..0404` (`vdf_srvc_set_timecode`) and peer `digital_slate` matches.
    2. **2-Second 3.5 mm SMPTE 12M LTC Jam-and-Unplug:** Plug a Tentacle Sync / Deity TC-1 / Zoom LTC source into the 3.5 mm mic jack → select Row 1 **`Jam 3.5mm LTC (2s)`** (or Row 5 `LTC Signal Monitor` first) → confirm 3-frame monotonic lock + confirm beep → unplug 3.5 mm cable, roll a 10 s clip, and verify exact `tmcd` start timecode in `ffprobe`.
    3. **Wi-Fi Multi-Cam UDP `:9042` `TCJ1` Beacon:** Join camera & PC to the same LAN Wi-Fi, start the beacon on PC:
       ```powershell
       & $PY -B "$REPO\tools\tc_beacon_sender.py" --fps 23.976 --mode broadcast
       ```
       Then pick Row 2 **`Wi-Fi UDP TC Sync`** (or Row 3 `Auto-Jam + Drift Mon`) → confirm lock & drift pill. Return to Row 0 **`Off`**.

- [ ] **W43-2. `--freed-vp` (`Cinema Lab: Frontier → FreeD 60Hz VP` — 60 Hz UE5/Blender UDP + `camdkit` JSON)**
  - **Steps:**
    1. **Read-Only Telemetry First:** Select Row 5 **`Live VP Telemetry RO`** → confirm live Ver. `2.01` IMU (`PRM 0x0F92/0x0F93`, 2-axis 1-deg integer granularity) + E-mount focal/focus/iris readout.
    2. **60 Hz `FreeD` D1 UDP Stream + `camdkit` Sidecar:** Start the companion receiver on your LAN PC (configure `/PRIVATE/CINEMALAB/FREED.CFG` with your PC's RFC1918 LAN IP if targeting unicast):
       ```powershell
       & $PY -B "$REPO\tools\freed_vp_receiver.py" --port 40000 --blender-out camera_track.py
       ```
       Select Row 2 **`FreeD + camdkit Log`** (optionally Row 4 `Zero/Tare Origin`), pan/tilt and roll a 10 s clip, then stop REC → verify 29-byte `FreeD` D1 packets arrive at ~60 Hz with valid checksums AND a REC-stop `SMPTE RIS camdkit` JSON sidecar is written cleanly on SD (`0` NAND). Return to Row 0 **`Off`**.

- [ ] **W43-3. `--midi-fiz` (`Cinema Lab: Frontier → USB-C MIDI FIZ` — Motorless E-Mount Focus/Iris/REC)**
  - **Steps:** Set `USB Connection Mode = Select When Connected` and plug a class-compliant USB-C MIDI controller (use a passive `5.1 kΩ Rd` USB-C OTG host adapter if needed).
    1. **Read-Only Probe First:** Select Row 1 **`Probe USB-C MIDI`** → confirm on-demand signed `/usr/kmod/snd-usbmidi-lib.ko` + `usbhid.ko` load and MIDI port discovery (`0` lens actuation).
    2. **Live Focus + Iris + A-B Hard Stops:** Select Row 2 **`Focus + Iris FIZ`** (or Row 4 `FIZ + A-B Hard Stops` / Row 3 `Cinema 8-Knob Map`) → turn mapped CC knobs (or custom `/PRIVATE/CINEMALAB/MIDI.CFG`) and confirm smooth velocity-damped E-mount Focus Pull (`PID 0x4020`), Iris, ISO/Shutter, A-B stops, and REC trigger. Return to Row 0 **`Off`**.

### Priority Wave 41 Frontier Interactive Control & P0 Crash-Fix Checklist (Carryover)

- [ ] **0. `--anamorphic-ibis` (`Cinema Lab: Frontier → Anamorphic IBIS`) — Wave 41 P0 Crash-Free CP Fix (`0x00C2FF40`)**
  - **Steps:** In standby (`rec_status == 0`), open `MENU → Cinema Lab: Frontier → Anamorphic IBIS` → select **`1.33x`**, **`1.5x`**, **`1.8x`**, **`2.0x`**, and **`Auto-Sync De-Sq + 90deg`** → exit `MENU` to Live View, pan/tilt horizontally & vertically, rotate camera 90° portrait, then return to **`Off`**.
  - **Pass Criteria:** **ZERO CP crash / reboot** (hook relocated from `XN=1` `0x00115900` to executable SOLID `.text` `0x00C2FF40` with receipt-verified `rawpoke` I-cache flush at `0x00C2FF00`), crisp **`ANAM IBIS 1.33X..2.0X`** / **`VERT 90 IBIS`** corner pill appears and clears cleanly on `Off`.

### Core Frontier Modules (Now With Wave 41 `NATV` Cards, QR Matrices, Reticles, Audio Bars & Corner Pills)

- [ ] **1. `--wifi-gallery` (`Cinema Lab: Frontier → Wi-Fi Gallery` — No Voice Memo Stepper + `/dev/mmcaa` Fix)**
  - **Steps:**
    1. Open `MENU → Cinema Lab: Frontier → Wi-Fi Gallery` → confirm it renders as a **clean standard radio-list menu** (NO Voice Memo slider/stepper!).
    2. Select **`Self-Test Loopback`** → confirm pass toast.
    3. Connect camera Wi-Fi (AP or 5 GHz client) → select **`Gallery + LUT Upload`** (`:8088`) → exit `MENU` → verify the **Wave 41 scannable `NATV` V1–V3 QR pairing card** appears with URL, PIN, and live client count → scan with phone camera to open `:8088` → press **`[CENTER]`** to rotate PIN + QR live → press **`[MENU]`** to minimize to the **`WIFI :8088`** corner pill while the HTTP server keeps serving! Return to **`Off`** (card & pill clear).

- [ ] **2. `--apple-live-photo` (`Cinema Lab: Frontier → Apple Live Photo` — No FPS Hijack + `/dev/mmcaa` Fix)**
  - **Steps:** (**Stills** mode, `RAW & JPEG` or `JPEG`)
    1. Open `MENU → Cinema Lab: Frontier → Apple Live Photo` → confirm it renders as a **clean radio-list menu** and selecting rows NEVER hijacks Movie Rec Frame Rate!
    2. Select **`Save Test Live Photo`** → confirm toast `LIVE PHOTO · SAVED 100LIVE_/LIVE0001` on your MBR `/dev/mmcaa` card.
    3. Select **`On (1.5s + 1.5s)`** → exit `MENU` → confirm passive **`LIVE 3S`** corner pill appears (zero modal clutter!) → take a real still → watch live progress bar (`LIVE 3S SAVE`) during MOV+JPG write → verify paired `LIVE####.JPG` + `LIVE####.MOV` in `/DCIM/100LIVE_/`. Return to **`Off`**.

- [ ] **3. `--melanin-lab` (`Cinema Lab: Frontier → Melanin & Skin Lab` — No FPS Hijack/Crash + `mltn_set()=1`)**
  - **Steps:**
    1. Open `MENU → Cinema Lab: Frontier → Melanin & Skin Lab` → confirm it renders as a **clean radio-list menu** with zero crash and zero Rec Frame Rate hijack!
    2. **Embed-LUT Guard Check:** Temporarily turn `Log Shooting → Embed LUT File = On` and pick **`MST 1-10 False Color (S-Log3)`** → confirm clean refusal toast (`MELANIN · TURN OFF EMBED LUT FOR FC`), then turn `Embed LUT File = Off`.
    3. Test **`MST 1-10 False Color (Rec.709 / S-Log3)`**, the **4 Spectral 33³ Melanin MLUTs**, and **`Sheen + Shadow Meter (Spot)`** → confirm passive **`MST <band> · <ire> IRE`** corner pill updates live (zero modal clutter!) and clears cleanly on **`Off`**.

- [ ] **4. `--arcade-optin` (`Cinema Lab: Pro Lab → Camera Arcade` — Wave 40 Upgraded Rain, Snake & Breakout + Unified Speaker SFX)** *(DOOM E1M1 already **PROVEN**!)*
  - **Prerequisites:** `Audio Signals = On`, `Silent Mode = Off`.
  - **Steps:** Open `MENU → Cinema Lab: Pro Lab → Camera Arcade` and test all **3 newly upgraded modes** (plus spot-check `Mini-DOOM 3D` stays 100% intact):
    1. **Digital Rain:** Confirm beveled `640×64` metallic STBAR, live **Dual-Trace Oscilloscope**, `DISP` phosphor color cycling (**Green / Amber / Cyan**), and gated speaker SFX on keypress/pulse.
    2. **Cinema Snake:** Confirm beveled `640×64` STBAR, reactive **Emerald Viper** mascot face, timed **Golden Film Reel** bonus spawns, combo chimes, and crisp speaker SFX on eat/turn/crash.
    3. **Lens Breakout:** Confirm beveled `640×64` STBAR, **2-Hit Titanium Bricks**, live **G-Master Aperture Iris** indicator, multi-stage brick crack SFX, and clean `MENU` exit restoring all Sony widgets (`hideCpWidget(0)`).

### Wave 39 Frontier Opt-Ins (All Directly Inside `Cinema Lab: Frontier` G04)

- [ ] **5. `--usb-mic` (`Cinema Lab: Frontier → USB-C Digital Mic`)**
  - Set `USB Connection Mode = Select When Connected`; plug DJI Mic 2 / Rode Wireless Pro / Zoom F3 via USB-C (use a passive `5.1 kΩ Rd` USB-C OTG host adapter if needed).
  - Run **Row 1: `Probe USB-C Audio`** FIRST (100% read-only) → enable **Row 2 (`48kHz Stereo`)** / **Row 3 (`Dual-Mono Safety -6dB`)** → confirm Wave 41 **live stereo L/R bottom audio strip with `-6 dB` safety tick** → press **`[MENU]`** to minimize to **`USB-C 48K`** corner pill → return to **Row 0: `Off`**.

- [ ] **6. `--qr-labs` (`Cinema Lab: Frontier → QR Labs & TC Sync`)**
  - Run **Row 5: `QR Self-Test (Loopback)`** → generate a sync QR with Studio Hub `v47.1` or `& $PY -B "$REPO\tools\qr_labs_gen.py" --tc now --slate 05/11/03 --preset SLOG3 --format svg --out slate_sync.svg` → select **Row 1: `Scan QR: Sync TC & Config`** and confirm Wave 41 **optical Scanner reticle + live lock meter** (`[MENU]` exit) → test **Rows 2–4** (`Show Crew QR`) and press **`[L/R]`** to cycle Timecode / Slate / Wi-Fi / Recipe QR cards live → return to **Row 0: `Off`**.

- [ ] **7. `--srt-monitor` (`Cinema Lab: Frontier → SRT Director Stream`)**
  - Connect camera & laptop/phone to 5 GHz Wi-Fi → run **Row 5 (`Self-Test Loopback`)** & **Row 1 (`Probe SRT + Wi-Fi IP`)** → enable **Row 2 / 3 / 4** → verify Wave 41 **scannable `NATV` V2 QR pairing card** (`srt://<ip>:9000` + HTTP `:8089` PIN), press **`[CENTER]`** for live loopback test, press **`[MENU]`** to minimize to **`SRT LIVE :9000`** corner pill while streaming continues → return to **Row 0: `Off`**.

- [ ] **8. `--anamorphic-ibis` (`Cinema Lab: Frontier → Anamorphic IBIS`)**
  - In standby (`rec_status == 0`), test **`1.33x`–`2.0x Anamorphic IBIS`** directional pan/tilt feel + **Row 6: `Auto-Sync De-Sq + 90deg`** (verify live De-Squeeze tracking and 90° portrait Vertiscope axis swap) → confirm switching is safely refused during REC → return to **Row 0: `Off`** in standby.

### Remaining Frontier Opt-Ins (All Directly Inside `Cinema Lab: Frontier` G04)

- [ ] **9. `--af-pro` (`Cinema Lab: Frontier → AF Pro & Face-AE`):** Select **`Melanin-Safe AE+AF`** → confirm `Face Priority in Multi = Off` while Eye-AF stays `On` and `DRO = Lv2`; sweep **`AF-C Sports Lock`**, **`Low-Light Dim-Face`**, **`Cinema Rack Smooth`**, **`Anti-Hunt + HUD`**; confirm bit-exact **`Off`** restore. *(Offline PC check: `& $PY -B "$REPO\tools\af_bench\af_eval_harness.py" --suite default` → `5/5` PASS.)*
- [ ] **10. `--vintage-lens` (`Cinema Lab: Frontier → Vintage Lens Bank`):** Pick **`2: 35mm f/1.4`** / **`4: 58mm Helios`** → confirm instant volatile IBIS update + passive **`35MM F1.4 IBIS`** / **`58MM F2.0 IBIS`** corner pill + 20 Hz sharpness bar → return to **`Off`**.
- [ ] **11. `--face-af-burst` (`Cinema Lab: Frontier → Face-AF & Burst Ctrl`):** Movie **`Face-Only AF (1.5s)`** (`FACE HOLD` corner pill) + Stills **`Burst Throttle: Soft`** (`BURST <pct>%` pill with live progress bar) → return to **`Off`**.
- [ ] **12. `--field-triggers` (`Cinema Lab: Frontier → Field Auto-Triggers`):** Arm **`Motion Auto-Capture`** / **`Audio Clap`** / **`Trap Focus`** → verify Wave 41 **center corner-bracket optical reticle + live signal/threshold bar**, press **`[L/R]`** to tune sensitivity live, press **`[MENU]`** to minimize to **`TRIG ARMED`** pill → return to **`Off`**.
- [ ] **13. `--bt-a2dp` (`Cinema Lab: Frontier → BT A2DP Monitor`):** (`Bluetooth Function = On`) verify Wave 41 **stereo L/R bottom audio strip (`-6 dB` tick)** + `[MENU]` minimize to **`BT A2DP`** pill during `1kHz Tone` / `Monitor Live (48kHz)` → return to **`Off`**.
- [ ] **14. `--bt-earbud-mic` (`Cinema Lab: Frontier → BT Earbud Mic`):** **CRITICAL SAFETY ORDER:** Run **Row 1: `BCM4339 SCO Probe (5s)`** FIRST (0 `bsa_server` patches) and record exact toast; verify Wave 41 **stereo audio strip** + `[MENU]` minimize to **`BT MIC SCO`** pill on Loopback/Pair/mSBC → return to **Row 0: `Off`**.

</details>

## 3 · Experimental video modes

<details>
<summary>Show individual mode checks</summary>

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

</details>

## 4 · WebUSB and Pilot dry runs

<details>
<summary>Show the dry-run checklists</summary>

### 4A — Zero-Install WebUSB Browser Loader (`0` NAND Writes)
1. Start the local loopback server:
   ```powershell
   & $PY -B -m http.server 8000 --bind 127.0.0.1 --directory "$REPO\tools\webusb_loader"
   ```
2. Open **`http://127.0.0.1:8000/`** in Chrome / Edge (or unrooted Android Chrome + USB-C OTG).
3. [ ] Click **Run Dry-Run Self-Test** → confirm **`10/10` PASS**.
4. [ ] Plug in a7C II in **Stills + Mass Storage**, select local `helper_c2/` + manifest, and click **Probe Camera (Read-Only MSC/Inquiry)** → confirm `054C:0E8A` detected cleanly.

### 4B — Optional Advanced `pilot-ap/` Aerospace-Safe Read-Only Preflight & Cinema Lab SD Stager (`0` NAND Writes!)

Read [`pilot-ap/FIRST_USER_PREFLIGHT_GUIDE.md`](../pilot-ap/FIRST_USER_PREFLIGHT_GUIDE.md) first! Wave 42 upgrades `pilot-ap/` with a **10/10 fault-injection test suite**, **triple-fail-safe boot recovery** (no SD / `/pilot/disable` / automatic `/pilot/.boot_guard` crash-counter & `TRASH/PLAY` safe-mode key hold), **per-module SHA-256 verification before `dlopen()`**, a strict **Cinema Lab SD card stager** (`stage_sd_cinemalab.py`), and the read-only **`pilot_ap_flasher.py --preflight-only`** gate (respecting Ver. `2.01`'s binary-verified `58.50 MiB` free space on `nflasha15` via `--strategy 2stage-barrier` + atomic `pilot.so`):

```powershell
# 1. Offline 10/10 fault-injection & bootloader verification (0 camera touches)
& $PY -B "$REPO\pilot-ap\tests\run_all_tests.py"
& $PY -B "$REPO\pilot-ap\tools\build_ap_package.py" --appfw <path\to\official_2.01_appFw.so>

# 2. Offline SHA-256-pinned Cinema Lab SD staging + verification (0 camera touches)
& $PY -B "$REPO\pilot-ap\tools\stage_sd_cinemalab.py" --profile flagship-ntsc --out-sd <SD_DRIVE_ROOT>
& $PY -B "$REPO\pilot-ap\tools\stage_sd_cinemalab.py" --verify-sd <SD_DRIVE_ROOT>

# 3. Read-only live camera preflight & verified PC stock backup (0 bytes written to NAND!)
& $PY -B "$REPO\pilot-ap\tools\pilot_ap_flasher.py" --preflight-only --strategy 2stage-barrier `
  --map "$REPO\pilot-ap\dist\a7c2-pilot-ap-pkg\patch.ap-only.json" `
  --pilot-dso "$REPO\pilot-ap\dist\a7c2-pilot-ap-pkg\pilot_a7c2.so" `
  --backup-dir <SAFE_PC_FOLDER>\a7c2_stock_backup_201 --pilot-cli <PILOT_CLONE>\tools\pilot.py
```
- [ ] Confirm offline `run_all_tests.py` prints **10/10 gates GREEN**, `--verify-sd` passes with `(0 CP NAND writes)`, and `--preflight-only` passes `100/100` 0-retry USB stability reads, battery `>= 60%`, `58.50 MiB` `nflasha15` superblock check, stock `appFw.so` SHA-256 (`2ea02f7e...df539b`), and verified PC disk backup with **`0` bytes written to NAND** (`cp_patching_allowed: false`).

</details>

## Evidence template

<details>
<summary>Show the results format</summary>

```markdown
### Real-Silicon Test Report — Sony ILCE-7CM2 Ver. 2.01 (`v47.1`)

- **Region / Lens / SD Card:** (e.g., NTSC/PAL, FE 24mm f/1.4 GM, V60/V90 SDXC)
- **Session 1 — Wave 43 & 42 Headline Tests (`68` Steps NTSC / `69` PAL; G04 auto-hidden = 0 blank rows):**
  - `rec_mag_c2_v1` (`G01 #17` Default-ON) Live Focus Magnifier During Movie REC (`CP 0x09->0x65 Probe` RO, normal Movie REC punch-in w/ 0 REC drop, clean `MOVIE STOP` exit, hard S&Q refusal, `NATV` REC pill): PASS / FAIL
  - Read-Only `dump_wave10_telemetry.py --bonobo-probe` (`6,512 B`, `0` writes, `BKID 0x000f0025` + 40 B `0x39` Bonobo packet): PASS / FAIL / SKIPPED
  - Native 6-Tile LiveView Cinema Command Deck (`2x C2/Trash` Movie & Stills, 3x2 D-pad wrap, `[CTR]` live Scopes / Guides / De-Squeeze / all 9 Film Recipes LIVE / Slate card w/ 0 accidental beep / Clean Glass, `[MENU]`/`REC`/Playback auto-close): PASS / FAIL
  - `motion_lab` Row 3 `E-Shut 1/12800 (14b)` (`"E-SHUT 1/12800"` pill, 14-bit Single & 12-bit Cont capture at `1/10000` & `1/12800`, Mechanical capped at `1/4000`, `Off` & `--putback` stock `1/8000` restore): PASS / FAIL
  - `og_menu` 4K 3:2 (`24p/25p`) & `ff60p_menu` FF 4K60 3:2 OG (`60p/50p`) Movie-REC freeze fix (`PredMode 3->1`, 15 s clips w/ 0 freeze, direct in-Movie reload w/ 0 Stills detour, `XAVC S-I`/`APS-C` fail-closed guards, `"FF 4K60 ARMED * SET 60P FPS"` toast): PASS / FAIL
  - `cp_wake_heal` Movie-mode wake persistent `"WAKE * FLIP STILLS"` -> `"WAKE-HEAL * HEALING"` -> instant Stills auto-clear: PASS / FAIL
- **Session 1 — Wave 41 Interactive Controls Carryover:**
  - True 100% Zero-Icon Clean Glass Double-Swipe (`xpan_stills` + `swipe_clean_ui`, incl. 0-overlay Movie & Stills; Menu/Fn/Playback untouched; Swipe Left restores): PASS / FAIL
  - Interactive Digital Slate `NATV` card (`[CTR]` Clap+Beep, `[R]` Take+1, `[L]` Scene+1, `[MENU]` Hide -> pill): PASS / FAIL
  - Film Recipes 3 s 9-pip confirmation strip (`[MENU] OK`, 0 LiveView key capture) & Focus Rack A->B optical ruler: PASS / FAIL
  - Continuity Ghost Spot IRE pill + `[UP/DOWN]` opacity nudge (`20%/35%/50%/65%`) & right-edge EL Zone / False Color vertical legends: PASS / FAIL
  - `focus_hold` Row 5 `Snap Focus / Lock` from AF-C (`0xFFFFFFFF` sanitize + LiveView deferral + `2.5m` drive + corner pill): PASS / FAIL
  - `pro_audio_lab` live stereo L/R strip + `[MENU]` minimize to `AUDIO LTC` pill + `raw_stack` / `pixel_shift` / `astro_macro_lab` pills: PASS / FAIL
  - Best-effort `--putback --go` (`last_applied_suite.json` clean unwind, all `NATV` cards/pills & E-Shutter cap restored): PASS / FAIL
- **Session 2 (`MENU → Cinema Lab: Frontier` G04 Wave 44, 43 & 41 Controls — `91` Steps MAX Frontier):**
  - `--tc-jamsync` (`G04 #15`): 1-tap TOD jam, 2 s 3.5 mm SMPTE 12M LTC jam-and-unplug -> native `tmcd` + peer `digital_slate`, Wi-Fi UDP `:9042` `TCJ1` (`tc_beacon_sender.py`) & drift monitor: PASS / FAIL
  - `--freed-vp` (`G04 #16`): `Live VP Telemetry RO`, 60 Hz 29 B `FreeD` D1 UDP (`freed_vp_receiver.py`), REC-stop `SMPTE RIS camdkit` JSON sidecar: PASS / FAIL
  - `--midi-fiz` (`G04 #17`): RO `Probe USB-C MIDI`, velocity-damped Focus Pull (`PID 0x4020`), Iris/ISO/Shutter, A-B hard stops, REC trigger: PASS / FAIL
  - `--anamorphic-ibis` Wave 41 P0 crash-free CP fix (`0x00C2FF40` + receipt-verified I-cache flush + `ANAM IBIS` / `VERT 90` pill + `Off` restore): PASS / FAIL
  - `--wifi-gallery` scannable `NATV` V1–V3 QR card (`[CTR]` rotate PIN, `[MENU]` minimize to `WIFI :8088` pill): PASS / FAIL
  - `--srt-monitor` scannable `NATV` V2 QR card (`[CTR]` test, `[MENU]` minimize to `SRT LIVE :9000` pill): PASS / FAIL
  - `--qr-labs` Crew QR `[L/R]` cycle card + Scanner optical reticle & lock meter: PASS / FAIL
  - `--field-triggers` armed optical reticle + live threshold meter (`[L/R]` sensitivity, `[MENU]` -> `TRIG ARMED` pill): PASS / FAIL
  - `--usb-mic` / `--bt-a2dp` / `--bt-earbud-mic` live stereo L/R audio strips (`-6 dB` tick, `[MENU]` minimize to pill): PASS / FAIL
  - Passive corner pills: `--melanin-lab` (`MST * IRE`), `--apple-live-photo` (`LIVE 3S` + save bar), `--face-af-burst` (`FACE HOLD` / `BURST %`), `--vintage-lens` (`50MM F1.4 IBIS`): PASS / FAIL
- **Session 3 (Isolated Lab Silicon Video Modes):**
  - `--lab-58k-50p` / `--lab-raw-video` / `--lab-6k30p-scope` / `--lab-og1080-120p` / `--lab-sq240p`: PASS / FAIL / SKIPPED
- **Session 4 (WebUSB + `pilot-ap` 10/10 Offline & `--preflight-only` 0-NAND Check):** PASS / SKIPPED
- **Attachments:** `--telemetry all --go` (or Studio Hub `v47.1` Privacy-Scrubbed Diagnostics ZIP), phone clips/photos, sample SD files.
```

</details>

## Troubleshooting reference

[Start with common fixes](TROUBLESHOOTING_AND_PERSISTENCE.md) for USB, setup and recovery.

<details>
<summary>Show test-specific symptoms and checks</summary>

| Symptom | Root Cause | Fix |
| --- | --- | --- |
| `Errno 2: No such file or directory` in PowerShell | Terminal working directory is outside repo root | Run the 4-line `$PY` / `$REPO` / `$SRC` setup block at the top of this playbook once per terminal |
| macOS blocks the downloaded app | The app has not passed macOS verification | Confirm the release source and checksum. Follow the [Mac setup guidance](TROUBLESHOOTING_AND_PERSISTENCE.md) or run from source. |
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

</details>
