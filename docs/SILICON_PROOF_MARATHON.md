[Project a7C II](../README.md) / [Camera Verification Guide](FEATURE_TEST_PIPELINE.md) / [Research](RESEARCH.md)

# Real-Silicon Proof Marathon — Sony a7C II (`ILCE-7CM2`, Ver. `2.01`)

This playbook is the complete, zero-conflict, copy-paste-ready **Windows PowerShell** field manual to validate **all 42 remaining hardware/PC proofs** on real **Sony a7C II (`ILCE-7CM2`, Firmware Ver. `2.01`)** silicon in the **minimum number of clean USB sessions**:

- **All `31` remaining `emulator_verified` ("Software tested") capabilities** *(excluding the 2 already promoted to `camera_tested` on real silicon: `zero-nvram-pixel-shift` **Pixel Shift** and `all-34-language-unlock-force-english` **Menu languages**)*
- **All `10` `lab_rd` ("Experimental") capabilities** (`7` isolated silicon video modes + `3` Bluetooth audio modules)
- **Wave 44 NEW `--instax-print`** (`instax_print_c2_v1` — Direct Bluetooth Instax Link Instant Printer)

Every single CLI flag and telemetry target in this document is verified directly against [`tools/apply_a7cii_suite.py`](../tools/apply_a7cii_suite.py) dry-run planning (`RC=0`, `0` flag errors) and [`tools/audit_all_collisions.py`](../tools/audit_all_collisions.py) (`0` cross-module byte collisions).

> [!WARNING]
> **100% Volatile RAM-Only Safety Contract:** Every session below writes **`0` bytes to NAND**, **`0` bytes to NVRAM**, and touches **`0` paid Sony commercial licenses**. Back up your SD card and review [SECURITY.md](../SECURITY.md) before starting. Pulling the **NP-FZ100 battery for 10–15 seconds** always returns executable RAM to 100% factory Sony Ver. `2.01`. If any experimental mode hangs, do **not** interrupt an active SD write — see [Recovery and Crash Diagnostics](#recovery-and-crash-diagnostics) first.

---

## Hardware Profile and Why Your SanDisk Extreme PRO V30 Card Is Ideal

| Hardware Item | Specification | Marathon Notes |
| --- | --- | --- |
| **Camera Body** | Sony **a7C II (`ILCE-7CM2`)**, Firmware **Ver. `2.01`** | Required exact firmware (`BODYDATA.DAT` SHA-256 `eb4943e6...e1e31`). |
| **SD Card** | **SanDisk Extreme PRO SDXC UHS-I 140 MB/s (V30)** | Camera-formatted MBR/exFAT SDXC with free space (`>= 16 GB` recommended). |
| **Host OS** | Windows 10/11 (**Windows PowerShell 5.1+**) | Uses `-B` + `PYTHONDONTWRITEBYTECODE=1` (`0` `.pyc` files left in tree). |
| **Optional Accessories** | Encoded E-mount lens (AF/FIZ/Focus-Hold tests), Wi-Fi phone/PC, 3.5 mm LTC source, USB-C UAC2 mic + passive `5.1 kΩ Rd` OTG adapter, USB-C MIDI controller + OTG, BT headphones/earbuds, Fujifilm Instax Link printer | Explicitly tagged per test below; every camera-only check works with **zero** extra accessories. |

### Why a SanDisk Extreme PRO UHS-I 140 MB/s (V30) Card Is *Ideal* for Proving `sd-v60-v90-speed-unlock`

Most testers assume you need a V90 card to test everything, but a **V30 UHS-I SDXC card is actually the single best test instrument for proving `sd-v60-v90-speed-unlock` (`sd_speed_unlock_c2_v1`)**:

1. **What Stock Sony Ver. `2.01` Does (Before Applying Suite):** Sony enforces two hard pre-record speed-class lockouts (`libmpr.so @ 0x1056b0` / `0x1058a0` and `appFw.so @ 0x3551b24`) that immediately refuse recording **XAVC S-I 4K All-Intra** (`240–600 Mbps`) and **S&Q 120p / 240p** / high-bitrate 4:2:2 modes on any V30 card with a card-speed refusal dialog before a single frame is encoded.
2. **What `sd_speed_unlock_c2_v1` Changes (Smart V30+ Floor):** It lifts both pre-record V60/V90 refusal gates for **V30+ SDXC / CFexpress cards (`>= 240 Mbps`)** while keeping **C4 / V10 / FAT32 SDHC cards safely blocked** and leaving Sony's real runtime `Fsys_Write` / FIFO overflow guard **100% stock**.
3. **Realistic Media Physics on Your SanDisk Extreme PRO UHS-I 140 MB/s (V30):**
   - UHS-I SDR104 peaks around `~70–90 MB/s` (`~560–720 Mbps`) write (the "140 MB/s" label is proprietary-reader read speed) with a guaranteed V30 floor of **`30 MB/s` (`240 Mbps`)**.
   - **Continuous Clean Recording Expected on V30:**
     - **XAVC S-I 4K `24p` (`240 Mbps` = `30.0 MB/s`)** & **S&Q `120p` (`~100–250 Mbps`)**: Unlocks cleanly and records continuously!
     - **XAVC HS/S 4K Open Gate (`100–200 Mbps` = `12.5–25.0 MB/s`)** & **Lab `6K 30p` / `5.8K 50p` (`150–300 Mbps` = `18.8–37.5 MB/s`)**: Typically sustains cleanly on a fresh SanDisk Extreme PRO V30.
   - **Bounded Burst Expected on V30 (Proves Gate Unlock — NOT a Firmware Bug):**
     - **XAVC S-I 4K `60p` (`600 Mbps` = `75.0 MB/s`)**: Unlocks past Sony's refusal and records cleanly for the camera's internal RAM buffer duration (**~5–15 seconds** depending on card wear/temperature) before Sony's stock runtime FIFO-full guard cleanly stops REC. That cleanly proves the firmware speed gate is unlocked!
     - **Session 3G Continuous 24p Internal RAW Video (`--lab-raw-video`, `~80–120 MB/s`)**: Row 1 **`Silicon Probe (1f)`** proves the live CP `CAM0 L0 OTF + aif_id=30 + DmmCfg 0x0047` gate 100% cleanly on V30; continuous `2.3K/3.5K .MLV` will capture a **short 1–4 second burst** on V30 (use a UHS-II V90 card for sustained multi-minute RAW clips).
   - **Measure Your Card Live:** In Session 1, trigger `Cinema Lab: Tools → Digital Slate → Row 6 SD Benchmark` to log your card's exact sustained in-camera `MB/s`!

---

## One-Time PowerShell Terminal Setup (Paste Once Per Window)

Open **Windows PowerShell** inside the `sony-a7cii-feature-research` directory (or anywhere nearby) and paste these 4 lines so `$PY`, `$REPO`, and `$SRC` resolve cleanly with **zero `.pyc` files**:

```powershell
$env:PYTHONDONTWRITEBYTECODE = "1"
$REPO = if (Test-Path ".\tools\apply_a7cii_suite.py") { (Resolve-Path ".").Path } elseif (Test-Path "..\tools\apply_a7cii_suite.py") { (Resolve-Path "..").Path } elseif (Test-Path ".\sony-a7cii-feature-research\tools\apply_a7cii_suite.py") { (Resolve-Path ".\sony-a7cii-feature-research").Path } else { Read-Host "Full path to sony-a7cii-feature-research repo" }
$SRC  = Split-Path -Parent $REPO
$PY   = @("$SRC\a7cii-open-gate-test\windows\.venv\Scripts\python.exe", "$REPO\.venv\Scripts\python.exe", (Get-Command python -ErrorAction SilentlyContinue).Source) | Where-Object { $_ -and (Test-Path $_) } | Select-Object -First 1
```

### Universal Camera Pre-Flight (Before Every USB Session)

1. **Cold Boot Between Incompatible Sessions:** Power camera OFF → pull **NP-FZ100 battery for 10 seconds** → reinsert battery → power ON in **Stills** mode (`Setup → USB → USB Connection Mode = Mass Storage`).
2. **Recommended Stills/Video Baseline Settings:**
   - `Shooting → Image Quality/Rec → File Format = RAW & JPEG`
   - `Shooting → Image Quality/Rec → RAW File Type = Uncompressed` *(required for `RAW NR Stack` / HDR / CinemaDNG)*
   - `Shooting → Image Quality/Rec → Proxy Settings → Proxy Recording = Off` *(good hygiene for Session 3 Lab modes even though Smart Proxy Auto-Gate is active)*
   - `Setup → Sound Option → Audio Signals = On`, Volume `>= 3`, `Silent Mode = Off`
   - `Setup → Touch Operation → Touch Operation = On`
   - `Setup → Network → Bluetooth → Bluetooth Function = On` *(for Session 2 `--instax-print` & Session 3H BT Audio)*
3. **Always Exit `MENU` to Live View** after selecting a Cinema Lab row — overlays, triggers, captures, and workers pause while Sony's menu is open.
4. **Offline Sanity Check Anytime:** Swap `--go` for `--selftest` (simulated camera, `0` USB) or omit `--go` (dry-run plan) on any command below.

---

## Marathon Session Map (Complete 42-Item Accounting)

| Session | Scope | USB Sessions Needed | Exact Coverage |
| --- | --- | :---: | --- |
| **[Session 1](#session-1-flagship-and-default-on-software-tested-sweep-1-usb-session)** | Flagship + Default-ON `emulator_verified` + `--imola-master` + `--af-spot` | **1** (`72` steps) | **11** `emulator_verified` capabilities |
| **[Session 2](#session-2-opt-in-frontier-suite-and-wave-44-instax-print-1-combined-usb-session)** | Combined Opt-In Frontier Suite + Wave 44 `--instax-print` | **1** (`84` steps NTSC / `85` PAL) | **14** `emulator_verified` capabilities + **Wave 44 `--instax-print`** |
| **[Session 3](#session-3-experimental-lab_rd-video-and-bluetooth-audio-matrix)** | `7` isolated Lab Video modes (`3A–3G`) + `1` combined BT Audio Lab (`3H`) | **8** *(7 video + 1 BT audio; up to 11 if testing optional 3B-2 / 3E-2 sub-modes)* | **10** `lab_rd` capabilities (`7` video + `3` BT audio) |
| **[Session 4](#session-4-0-usb-pc-side-studio-hub-and-webusb-proofs)** | PC-side Studio Hub, Post Bridge, Forensics Doctor, Recipes, Organizer, WebUSB | **0** *(optional 1 RO WebUSB probe)* | **6** `emulator_verified` capabilities *(+ PC halves of RAW Stack, Remote & SOOC Studio)* |
| **TOTAL** | **100% of remaining unproven catalog + Wave 44** | **10 USB sessions minimum** | **`31` `emulator_verified` + `10` `lab_rd` + `1` Wave 44 = `42` items** |

*(Already `camera_tested` and therefore excluded from this marathon: `zero-nvram-pixel-shift` **Pixel Shift** and `all-34-language-unlock-force-english` **Menu languages**, alongside the prior 26 hardware-proven features = `28` already proven.)*

---

## Session 1: Flagship and Default-ON Software-Tested Sweep (1 USB Session)

### Apply Command (`72` Steps — Single Clean USB Session, Zero Conflicts)

Start from a clean cold boot in **Stills** mode (`Mass Storage`) and run:

```powershell
# NTSC Flagship + --imola-master + --af-spot (72 steps; plain --mode multi has no Wake-Heal conflict!)
& $PY -B "$REPO\tools\apply_a7cii_suite.py" --mode multi --imola-master --af-spot --go
```

> [!NOTE]
> **Why no `--no-wake-heal` is needed above (and when you DO need it):** Plain NTSC `--mode multi` does not attach Flagship Wake-Heal, so `--af-spot` (`af_spot_custom_cp_c2_v1`) applies cleanly right out of the box. If you are on **PAL** (`--pal`) or want **NTSC Gate 2G (`--lab-ff60p-2f`)**, Flagship Wake-Heal auto-enables its fixed 7-module CP pool — add `--no-wake-heal` so `--af-spot` passes cleanly (`72` steps in both cases):
> ```powershell
> # PAL variant (72 steps):
> & $PY -B "$REPO\tools\apply_a7cii_suite.py" --mode multi --pal --imola-master --af-spot --no-wake-heal --go
> # NTSC Gate 2G variant (72 steps):
> & $PY -B "$REPO\tools\apply_a7cii_suite.py" --mode multi --lab-ff60p-2f --imola-master --af-spot --no-wake-heal --go
> ```

### Session 1 Test Checklist (`11` `emulator_verified` Capabilities)

Run items `1.1` through `1.11` in order, then plug USB-C back in once at the end for the read-only telemetry readback!

#### 1.1 `sd-v60-v90-speed-unlock` — SD Card Speed Checks (`sd_speed_unlock_c2_v1`, Default-ON L19/L20)
- **Menu Path:** Flip top dial to **Movie** → `MENU → Shooting → Image Quality/Rec → File Format`:
  1. Select **`XAVC S-I 4K`** (`24p 240M` first, then `60p 600M` if NTSC / `50p 500M` if PAL).
  2. Flip top dial to **S&Q** → `XAVC S HD` `120fps` (`100fps` PAL) 10-bit `4:2:2`.
  3. *(Bonus speed check)* `MENU → Cinema Lab: Tools → Digital Slate → Row 6 SD Benchmark`.
- **Expected Visual / File Outcome:**
  - **Zero pre-record V60/V90 refusal dialog** on your **SanDisk Extreme PRO UHS-I V30** card!
  - `XAVC S-I 4K 24p` (`240 Mbps` = `30 MB/s`) and `S&Q 120p` record cleanly and write playable `.MP4` files in `/PRIVATE/M4ROOT/CLIP/`.
  - `XAVC S-I 4K 60p` (`600 Mbps` = `75 MB/s`) starts recording cleanly (proving the firmware gate is unlocked!) and either sustains or stops safely after ~5–15 s when the camera buffer fills (expected V30 UHS-I limit, zero crash).
- **Telemetry / Readback Check:** `sd_speed_unlock_c2_v1` is a pure Level 19/20 binary patch (no Level 36 block). Proof is the Step L19 `DONE` log from apply + successful `XAVC S-I 4K` / `S&Q 120p` `.MP4` files verified with `ffprobe` on PC.

#### 1.2 `imola2-cinema-mastering` — HEVC Texture Controls (`imola_cinema_master_c2_v1`, Opt-In `--imola-master` L19/L20)
- **Menu Path:** **Movie** mode → `File Format = XAVC HS 4K` (`24p` or `25p`, 10-bit `4:2:2`) — record a **10-second** clip of a finely textured scene (foliage, brick, fabric, or ISO 3200 shadow grain). Optionally also record a 5 s `XAVC S 4K` clip.
- **Expected Visual / File Outcome:** Clip records and plays back cleanly in-camera with noticeably finer micro-texture and grain preservation (`SM_NONE` flat `16×16` quantization + `HevcSaoMode = 0` + `DbfAlpha/Beta = -6`).
- **Telemetry / Bitstream Readback Check:** `imola_cinema_master_c2_v1` is an `av-cam.bin` Level 19/20 patch (no L36 block). Verify directly on the recorded `.MP4` on PC (if `ffmpeg` is installed):
  ```powershell
  ffmpeg -v error -i E:\PRIVATE\M4ROOT\CLIP\C0001.MP4 -frames:v 1 -c copy -bsf:v trace_headers -f null - 2>&1 | Select-String -Pattern "scaling_list_enabled|sao_enabled|tc_offset_div2|beta_offset_div2" | Select-Object -First 12
  ```
  **PASS Criteria:** `sps_scaling_list_enabled_flag = 0`, `sps_sao_enabled_flag = 0`, `slice_tc_offset_div2 = -6`, `slice_beta_offset_div2 = -6`.

#### 1.3 `real-spot-xs-xl-custom-af` — Extra Autofocus Spots (`af_spot_custom_c2_v1`, Opt-In `--af-spot`, `G01 #13`)
- **Menu Path:** Set Sony `Focus Area = Spot: M` (or `Spot: S` / `Spot: L`) in **Stills** (or **Movie**) → `MENU → Tab 0 (My Menu) → Cinema Lab: Video → Spot AF Size`.
- **Action & Expected Visual Outcome:**
  1. Cycle Row 1 **`Spot: XS (14x16)`**, Row 2 **`Spot: XL (79x64)`**, Row 3 **`Wide Bar (3:1)`**, Row 4 **`Tall Bar (1:3)`**, and Row 5 **`Micro Spot`**; exit `MENU` after each.
  2. Confirm toast (`AF SPOT · XS (14x16)` etc.), visibly resized viewfinder AF reticle matching each geometry, and real PDAF/CDAF half-press lock on a small/wide target.
  3. Return to Row 0 **`Stock (Off)`** and confirm stock reticle size restores cleanly.
- **Read-Only Telemetry Check:**
  ```powershell
  & $PY -B "$REPO\tools\apply_a7cii_suite.py" --telemetry af_spot_custom_c2_v1 --go
  ```
  **PASS Criteria:** `verdict: APPLIED`, `commits > 0`, `ok_cnt > 0`, `err = 0`.

#### 1.4 `rear-lcd-d65-calibration` — LCD Color Calibration (`lcd_d65_cal_c2_v1`, Default-ON, `G02 #10`)
- **Menu Path:** **Stills** or **Movie** standby (`rec_status == 0`) → `MENU → Cinema Lab: Tools → LCD D65 Cal`.
- **Action & Expected Visual Outcome:**
  1. Select Row 1 **`D65 Studio`** → exit `MENU` → confirm toast (`LCD CAL · D65 STUDIO + CABC OFF`) and visually neutral 6500K / deeper shadow contrast on the **Rear LCD** with zero CABC auto-dimming drift when panning bright-to-dark.
  2. Look into the **OLED EVF** → confirm EVF color/gamma is **100% untouched** (`panel_idx=2` physically fenced).
  3. Test Row 2 **`D65 Warm Cinema`** → confirm warmer cinema tone, then return to Row 0 **`Off`** → confirm instant bit-exact stock LCD restore.
- **Read-Only Telemetry Check:**
  ```powershell
  & $PY -B "$REPO\tools\apply_a7cii_suite.py" --telemetry lcd_d65_cal_c2_v1 --go
  ```
  **PASS Criteria:** `verdict: APPLIED`, `snap_valid = 1`, `ok_cnt >= 2`, `err = 0`.

#### 1.5 `raw-nr-stack-and-cinemadng-14b` — RAW Stacking and CinemaDNG (`raw_stack_c2_v1`, Default-ON, `G02 #14`)
- **Prerequisites:** **Stills** mode + `RAW File Type = Uncompressed`.
- **Menu Path:** `MENU → Cinema Lab: Tools → RAW NR Stack`.
- **Action & Expected Visual Outcome:**
  1. Select Row 1 **`RAW NR 4f/8f/16f DNG`** → exit `MENU` → hold steady while burst fires and stacks → confirm `RAW STACK` pill + completion toast (`RAW LAB · SAVED ...`).
  2. Select Row 3 **`3-Shot RAW HDR (.DNG)`** → exit `MENU` → wait for merge toast.
  3. *(Optional tripod/table)* Select Row 4 **`4-Shot Pixel Shift RGB`** and Row 5 **`CinemaDNG Seq (14b)`** → confirm completion toasts.
  4. Return to Row 0 **`Off / Restore Stock`**. Inspect SD card on PC *(Sony Playback hides `.DNG`)*: valid 16-bit/14-bit `.DNG` files appear under `/DCIM/103RAWN/RAWNxxxx.DNG`, `/DCIM/103RAWN/HDR0xxxx.DNG`, `/DCIM/109PXSH/PXSHxxxx.DNG`, and `/DCIM/104CDNG/Cxxxx/`.
- **Read-Only Telemetry Check:**
  ```powershell
  & $PY -B "$REPO\tools\apply_a7cii_suite.py" --telemetry raw_stack_c2_v1 --go
  ```
  **PASS Criteria:** `verdict: APPLIED`, `stacks_done >= 1` / `hdr_done >= 1`, `mmap_live = 0`, `err = 0`. *(Also validate the `.DNG` sequence on PC in [Session 4G](#4g-webusb-browser-ram-loader-and-cinemadng-validation).)*

#### 1.6 `astro-and-macro-lab` — Macro and Night Photography (`astro_macro_lab_c2_v1`, Default-ON, `G02 #11`)
- **Menu Path:** **Stills** mode (encoded E-mount lens mounted) → `MENU → Cinema Lab: Tools → Astro & Macro Lab`.
- **Action & Expected Visual Outcome:**
  1. **Star HFR Meter:** Select Row 7 **`Star HFR Meter`** → exit `MENU` → point at a small bright point light / LED in a dim room → confirm **650 nm pure crimson** (`G=0, B=0`) HFR/FWHM readout + V-curve bar on LCD.
  2. **Optical-DoF `A→B` Focus Stacker:** Manually focus near on a tabletop object → commit Row 4 **`Stack: Set Near A`**; focus slightly farther → commit Row 5 **`Stack: Set Far B`**; commit Row 6 **`Run Stack (DoF)`** → exit `MENU` → confirm automatic silent e-shutter focus-bracket sequence fires and saves sharp `.ARW`/`.JPG` slices to `/DCIM/`.
  3. **Bulb Intervalometer (`>30s`):** In **Manual (`M`)** mode with shutter dialed to **`BULB`**, commit Row 1 **`Bulb 60s x 25`** → exit `MENU` → confirm exposure triggers cleanly past 30 s (you can abort early anytime via Row 0 **`Off / Abort Run`**).
- **Read-Only Telemetry Check:**
  ```powershell
  & $PY -B "$REPO\tools\apply_a7cii_suite.py" --telemetry astro_macro_lab_c2_v1 --go
  ```
  **PASS Criteria:** `verdict: APPLIED`, `commits > 0`, `err = 0` (or `USER_ABORT` if cancelled early).

#### 1.7 `motion-and-time-lab` — Time-Lapse and Long Exposures (`motion_lab_c2_v1`, Default-ON, `G02 #12`)
- **Menu Path:** **Stills** mode (`rec_status == 0`) → `MENU → Cinema Lab: Tools → Motion Lab`.
- **Action & Expected Visual Outcome:**
  1. **Wave 42 `1/12800 s` 14-Bit Safe E-Shutter:** Set **Electronic Shutter** + **`M`** or **`S`** → select Row 3 **`E-Shut 1/12800 (14b)`** → exit `MENU` → confirm `"E-SHUT 1/12800"` CYAN pill, dial shutter past `1/8000` to **`1/10000`** & **`1/12800 s`**, capture 14-bit Single + 12-bit `Hi+` frames (verify `1/12800` in EXIF), and confirm **Mechanical Shutter** stays strictly capped at **`1/4000 s`**.
  2. **Zero-ND Smooth Reflection (`8f`):** Select Row 1 **`Smooth Reflection 8f`** → exit `MENU` → hold steady while 8 frames capture and NEON-average → confirm `/DCIM/102MOTN/MOTNxxxx.JPG` saved on SD!
  3. **Holy-Grail / Focus Hypertimelapse:** Briefly start Row 4 **`Holy-Grail Sunset`** (or Row 6 **`Focus Hypertimelapse`**), confirm 2+ interval frames trigger with HUD readout, then cancel cleanly via Row 0 **`Off`** (confirm `E-SHUT 1/12800` pill clears and e-shutter returns to exact stock `1/8000 s`).
- **Read-Only Telemetry Check:**
  ```powershell
  & $PY -B "$REPO\tools\apply_a7cii_suite.py" --telemetry motion_lab_c2_v1 --go
  ```
  **PASS Criteria:** `verdict: APPLIED`, `smooth_done >= 1`, `mmap_live = 0`, `err = 0`.

#### 1.8 `cine-fiz-4-point-focus-sequencer` — Four-Point Focus Pulls (`cine_fiz_cue_c2_v1`, Default-ON, `G01 #16`)
- **Prerequisites:** Encoded E-mount lens set to **MF** (or **DMF**).
- **Menu Path:** `MENU → Cinema Lab: Video → Cine FIZ Cue`.
- **Action & Expected Visual Outcome:**
  1. Focus on subject 1 → commit Row 1 **`Mark Cue A`** (`FIZ CUE A · <dist>` toast); focus on subject 2 → Row 2 **`Mark Cue B`**; focus on subject 3 → Row 3 **`Mark Cue C`** (optionally Row 4 **`Mark Cue D`**).
  2. Commit Row 5 **`Run A-D (Smooth)`** → exit `MENU` → watch the lens smoothly S-curve pull `A → B → C (→ D)` with the bottom progress indicator (`y = 374..421`, zero HUD overlap).
  3. Commit Row 7 **`Reverse D-A`** → confirm smooth reverse pull; lightly touch the focus ring mid-pull to confirm instant manual-override abort. Return to Row 0 **`Off / Clear Cues`**.
- **Read-Only Telemetry Check:**
  ```powershell
  & $PY -B "$REPO\tools\apply_a7cii_suite.py" --telemetry cine_fiz_cue_c2_v1 --go
  ```
  **PASS Criteria:** `verdict: APPLIED`, `commits >= 4`, `err = 0`, `mmap_live = 0`.

#### 1.9 `sd-session-snapshot-2s-slate-mobile-remote` — Remote Control and Snapshots (`session_snap_c2_v1`, Default-ON, `G01 #14`)
- **Menu Path:** **Stills** standby → `MENU → Cinema Lab: Video → Session Snapshot`.
- **Action & Expected Visual Outcome:**
  1. Turn ON two visible Cinema Lab settings (for example `Frame Guides = 2.39:1` and `LCD D65 Cal = D65 Studio`).
  2. Commit Row 1 **`Save Session`** and Row 3 **`Save Slot A`** → confirm save toast.
  3. Turn both settings back **`Off`**, then commit Row 4 **`Load Slot A`** (and Row 2 **`Restore Session`**) → confirm both settings immediately replay back ON with toast (`SESSION RESTORED ...`).
  4. Verify on PC that `/PRIVATE/CINEMALAB/SESSION_STATE.BIN` (`512 B`), `SESSION_STATE.JSON`, and `SESSION_SLOT_A.BIN` exist on your SD card. *(Mobile Remote browser half is verified in [Session 4C](#4c-directors-monitor-visual-setup-auto-restore-and-mobile-remote).)*
- **Read-Only Telemetry Check:**
  ```powershell
  & $PY -B "$REPO\tools\apply_a7cii_suite.py" --telemetry session_snap_c2_v1 --go
  ```
  **PASS Criteria:** `verdict: APPLIED`, `commits >= 3`, `err = 0`.

#### 1.10 `beat-fuji-sooc-mist-chrome` — Mist and Color Recipes (`stills_fx_c2_v1`, Default-ON, `G02 #4`)
- **Prerequisites:** **Stills** mode + `File Format = RAW & JPEG` (or `JPEG`).
- **Menu Path:** `MENU → Cinema Lab: Tools → Stills FX`.
- **Action & Expected Visual Outcome:**
  1. Enable **Row 10 `Clean Copy`**, **Row 9 `Stock Grain +`** (e.g. level 3–5), **Row 11 `Optical Mist`** (`Black 1/8` → `Black 1/4` → `White HDF`), and **Row 12 `Color Chrome`** (`Weak` → `Strong`).
  2. Shoot 2 stills aiming at a lamp/window highlight + colorful object → confirm completion toast, stylized SOOC JPEG in `/DCIM/100MSDCF/` showing soft optical mist bloom + deep color chrome richness + grain, AND a bit-exact clean un-processed JPEG copy in **`/DCIM/101CLEAN/CLN0xxxx.JPG`**.
  3. Return Mist, Color Chrome, Grain, Clean Copy, and Stills FX back to **`Off`**. *(PC SOOC Recipe Studio half is verified in [Session 4E](#4e-beat-fuji-sooc-mist-chrome-pc-sooc-recipe-studio).)*
- **Read-Only Telemetry Check:**
  ```powershell
  & $PY -B "$REPO\tools\apply_a7cii_suite.py" --telemetry stills_fx_c2_v1 --go
  ```
  **PASS Criteria:** `verdict: APPLIED`, `shots_processed >= 2`, `last_err = 0`.

#### 1.11 `rec-focus-magnifier` — Recording Focus Magnifier (`rec_mag_c2_v1`, Default-ON Wave 43, `G01 #17`)
- **Menu Path:** `MENU → Cinema Lab: Video → REC Focus Mag`.
- **Action & Expected Visual Outcome:**
  1. **Run Read-Only Pre-Flight Probe First:** Select Row 3 **`CP 0x09->0x65 Probe`** → exit `MENU` → confirm `0`-write card reports clean Ver. `2.01` CP state (`probe_cp_ok = 1`).
  2. **Live Movie REC Punch-In:** Select Row 2 **`REC Mag + HUD Pill`**, flip to **Movie** mode (`24p`/`30p`/`60p`), press **`MOVIE REC`**, confirm `NATV` REC pill appears, and press your mapped Sony Focus Magnifier button **while recording is active** → confirm crisp EVF/LCD punch-in with **zero recording drop**.
  3. **Clean Exit & S&Q Safety Refusal:** Press **`MOVIE STOP`** → confirm magnifier exits cleanly and recorded clip plays back 100% uncropped. Flip top lever to **S&Q** → verify clean S&Q refusal with zero crash/hang. Return to Row 0 **`Off`**.
- **Read-Only Telemetry Check:**
  ```powershell
  & $PY -B "$REPO\tools\apply_a7cii_suite.py" --telemetry rec_mag_c2_v1 --go
  ```
  **PASS Criteria:** `verdict: APPLIED`, `probe_cp_ok = 1`, `haita_lifts >= 1`, `sq_refusals >= 1`, `err = 0`.

#### Session 1 Bulk Read-Only Telemetry Dump (Recommended Before Ending Session 1)
Instead of 9 separate USB plugs, you can plug in **once** at the end of Session 1 (in **Stills + Mass Storage**) to dump all 58 L36 modules in a single read-only pass:
```powershell
& $PY -B "$REPO\tools\apply_a7cii_suite.py" --telemetry all --go
```
Then finish Session 1 with a **10-second battery pull** (or `--putback-last --go` after returning to Stills with Open Gate = 4K 3:2, FF 4K 60p = Off, De-Squeeze = Off, Film Roll = Stock).

---

## Session 2: Opt-In Frontier Suite and Wave 44 Instax Print (1 Combined USB Session)

All **14 opt-in Frontier `emulator_verified` modules** PLUS **Wave 44 `--instax-print`** live cleanly in `MENU → Cinema Lab: Frontier` (`G04`, slots `#3`–`#18`, skipping `#1`–`#2` BT audio and `#14` RAW Video Lab which are kept isolated in Session 3). Verified against `tools/audit_all_collisions.py` (`multi-all-frontier-v43`) and `tools/apply_a7cii_suite.py`: **zero** ELF/RAM/RX-cave collisions! `--usb-mic` and `--tc-jamsync` automatically share a single `avcam_bt_audio_c2_v1` backend patch.

### Step 2.0 — Cold Boot and Apply Session 2 (Single USB Session)

1. Start from a **10-second battery pull** cold boot.
2. Put camera in **Stills + Mass Storage**, plug in USB, and run **one** of these commands:

```powershell
# NTSC cameras (84 steps — all 14 Frontier opt-ins + Wave 44 Instax Print + full Cinema Lab):
& $PY -B "$REPO\tools\apply_a7cii_suite.py" --mode multi `
  --field-triggers --vintage-lens --wifi-gallery --apple-live-photo `
  --face-af-burst --melanin-lab --af-pro --usb-mic --qr-labs `
  --srt-monitor --anamorphic-ibis --tc-jamsync --freed-vp --midi-fiz `
  --instax-print --go

# PAL cameras (85 steps — adds Flagship PAL Wake-Heal automatically):
& $PY -B "$REPO\tools\apply_a7cii_suite.py" --mode multi --pal `
  --field-triggers --vintage-lens --wifi-gallery --apple-live-photo `
  --face-af-burst --melanin-lab --af-pro --usb-mic --qr-labs `
  --srt-monitor --anamorphic-ibis --tc-jamsync --freed-vp --midi-fiz `
  --instax-print --go
```

3. Safely eject, unplug USB, and wait for the green `READY` toast.
4. Open **`MENU → Cinema Lab: Frontier`** (`G04`): confirm all **15 items** appear with zero blank rows or garbled labels.

### Steps 2.1 – 2.15 — Camera Test Matrix (All 15 Modules in One Boot)

Run down the table in order — always return each module to **Row 0 `Off`** before starting the next row so overlays/threads stay isolated.

| # | Capability ID / Flag | `Cinema Lab: Frontier` Menu Item | Extra Hardware Needed? | Crisp 1-Line Camera Test & Expected Outcome | Telemetry Check (`--telemetry <mod> --go`) |
|---|---|---|---|---|---|
| **2.1** | `field-auto-triggers` (`--field-triggers`) | `Field Auto-Triggers` | None (audio clap or hand wave) | Pick **Row 3 `Motion Auto-Capture`**, wave hand in frame → shutter fires + saves still; test **Row 5 `Audio Clap Trigger`**, clap loudly → shutter fires; return to `Off`. | `field_triggers_c2_v1` (`verdict: APPLIED`, `triggers >= 1`, `last_err = 0`) |
| **2.2** | `vintage-manual-lens-bank` (`--vintage-lens`) | `Vintage Lens Bank` | None (works with any lens or body cap; best with adapted MF lens) | Pick **Row 4 `4: 58mm Helios`** → confirm IBIS focal length updates to `58mm` (`NATV` pill); shoot 1 still → verify EXIF lens metadata stamps `58mm` + `f/2.0` on SD; return to `Off`. | `vintage_lens_c2_v1` (`verdict: APPLIED`, `preset_idx = 4`, `shots_tagged >= 1`) |
| **2.3** | `wifi-browser-gallery-lut-uploader` (`--wifi-gallery`) | `Wi-Fi Gallery` | Phone/laptop on same Wi-Fi (or none for Row 5) | Run **Row 5 `Self-Test Loopback`** first (0 Wi-Fi needed) → confirm `NATV` PASS card; then enable **Row 2 `Gallery + LUT Upload`** + **Row 4 `Show PIN / IP`**, open `http://<camera-ip>:8088` on phone/PC with the 6-digit PIN → confirm live DCIM thumbnail gallery loads + optional `.cube` upload works; return to `Off`. | `wifi_gallery_c2_v1` (`verdict: APPLIED`, `selftest_ok = 1`, `http_reqs >= 1`) |
| **2.4** | `full-frame-apple-live-photo` (`--apple-live-photo`) | `Apple Live Photo` | Optional iPhone/Mac to inspect Live Photo badge | Run **Row 5 `Save Test Live Photo`** (or set **Row 2 `On (1.0s + 1.0s)`** and shoot 1 still) → confirm paired `IMG_xxxx.JPG` + `IMG_xxxx.MOV` with matching `ContentIdentifier` UUID written to SD; test **Row 4 `Play Last Live Photo`**; return to `Off`. | `apple_live_photo_c2_v1` (`verdict: APPLIED`, `pairs_saved >= 1`, `last_err = 0`) |
| **2.5** | `face-only-video-af-and-burst-throttle` (`--face-af-burst`) | `Face-AF & Burst Ctrl` | None (any face/portrait subject) | Flip to Movie + **Row 1 `Face-Only AF (0.5s)`**, pan off face → confirm focus holds instead of hunting background; flip to Stills + **Row 4 `Burst Throttle: Safe`** (ideal on SanDisk V30!), hold Hi+ burst → confirm clean throttled cadence without buffer lockup; return to `Off`. | `face_af_burst_c2_v1` (`verdict: APPLIED`, `hold_events >= 1` or `throttle_ticks >= 1`) |
| **2.6** | `real-tone-melanin-cinema-lab` (`--melanin-lab`) | `Melanin & Skin Lab` | None (hand/skin in frame) | Pick **Row 1 `MST 1-10 False Color (Rec.709)`** → confirm Monk Skin Tone `1–10` false-color overlay on LCD; switch to **Row 3 `LUT: Melanin Luminous 500T`** → confirm smooth neutral shadow roll-off with zero green/ashy cast; return to `Off`. | `melanin_tone_c2_v1` (`verdict: APPLIED`, `active_mode` cycled cleanly, `last_err = 0`) |
| **2.7** | `af-pro-melanin-safe-ae` (`--af-pro`) | `AF Pro & Face-AE` | None (face + bright window backlight) | Pick **Row 2 `Melanin-Safe AE+AF`** (then **Row 5 `Anti-Hunt + HUD`**) → point at backlit face/hand and verify steady face exposure + `NATV` AF/AE telemetry HUD with zero abrupt metering jumps; return to `Off` (verifies exact stock restore). | `af_pro_tune_c2_v1` (`verdict: APPLIED`, `restore_ok = 1`, `last_err = 0`) |
| **2.8** | `usb-c-uac2-digital-mic` (`--usb-mic`) | `USB-C Digital Mic` | **Optional:** USB-C UAC2 mic/dongle (e.g. DJI Mic 2 / RODE Wireless PRO / USB-C ADC) | Without mic, run **Row 1 `Probe USB-C Audio`** → confirm clean probe card (`0` crash). With USB-C UAC2 mic plugged in (camera USB set to standard/off mass storage), re-run **Row 1** to detect card/samplerate, pick **Row 2 `USB Mic: 48kHz Stereo`** (or **Row 3 `Dual-Mono Safety (-6dB)`**), record 5 s Movie clip → confirm live audio meters move & `.MP4` carries clean 48 kHz PCM audio; return to `Off`. | `usb_audio_mic_c2_v1` (`verdict: APPLIED`, `probe_ok = 1`; with mic: `frames_rx > 0`) |
| **2.9** | `optical-qr-sync-and-crew-qr` (`--qr-labs`) | `QR Labs & TC Sync` | Phone/PC screen to display generated QR (or none for Row 5) | Run **Row 5 `QR Self-Test (Loopback)`** → confirm `NATV` PASS card; pick **Row 3 `Show QR: Active Slate + TC`** → scan camera LCD with phone camera to read exact scene/slate/TC payload; then generate a sync QR on PC (command below), select **Row 1 `Scan QR: Sync TC & Config`**, point lens at PC screen → confirm TC/slate locks; return to `Off`. | `qr_labs_c2_v1` (`verdict: APPLIED`, `selftest_ok = 1`, `scans_ok >= 1` when scanned) |
| **2.10** | `native-hw-srt-and-browser-monitor` (`--srt-monitor`) | `SRT Director Stream` | Phone/PC on same Wi-Fi (or none for Row 1 & Row 5) | Run **Row 5 `Self-Test Loopback`** → confirm pure-integer JPEG+MPEG-TS+SRT loopback PASS; run **Row 1 `Probe SRT + Wi-Fi IP`** → note IP; pick **Row 3 `Start Browser Live :8089`** (or **Row 4 `Start Dual (SRT + Web)`**) → open `http://<camera-ip>:8089` in browser (or `srt://<camera-ip>:9000` in VLC/OBS) to confirm low-latency live feed; return to `Off`. | `srt_stream_c2_v1` (`verdict: APPLIED`, `selftest_ok = 1`, `frames_tx > 0`) |
| **2.11** | `true-anamorphic-ibis-scaling` (`--anamorphic-ibis`) | `Anamorphic IBIS` | None (best tested with 1.33x–2.0x anamorphic lens) | Pick **Row 2 `1.33x Anamorphic IBIS`** → gently pan horizontally vs. vertically and verify smooth pitch/yaw stabilization with zero corner warp; cycle **Row 7 `Auto-Sync De-Sq + 90deg`** alongside `Cinema Lab: Video → De-Squeeze Display` → verify automatic factor sync; return both to `Off`. | `anamorphic_ibis_c2_v1` (`verdict: APPLIED`, `scale_applied >= 1`, `last_err = 0`) |
| **2.12** | `timecode-jam-sync` (`--tc-jamsync`) | `Timecode Jam-Sync` | **Optional:** 3.5 mm LTC source (Tentacle/Deity) or PC on same Wi-Fi | Run **Row 4 `Jam System Clock TOD`** (0 extra hardware!) → confirm camera TC jumps to exact time-of-day; optionally run `tc_beacon_sender.py --broadcast` on PC (below) + **Row 2 `Wi-Fi UDP TC Sync`**, or plug 3.5 mm LTC + **Row 1 `Jam 3.5mm LTC (2s)`** → verify sub-frame lock & drift monitor; return to `Off`. | `tc_jamsync_c2_v1` (`verdict: APPLIED`, `jams_ok >= 1`, `last_err = 0`) |
| **2.13** | `freed-virtual-production` (`--freed-vp`) | `FreeD 60Hz VP` | **Optional:** PC on same Wi-Fi (UDP 40000) | Pick **Row 5 `Live VP Telemetry RO`** → tilt/pan camera & confirm live 60 Hz IMU pitch/roll/yaw + lens focus/zoom readout on LCD; pick **Row 3 `camdkit Sidecar Only`** (or **Row 2 `FreeD + camdkit Log`** with PC receiver below), record 5 s clip → confirm `.json` `camdkit` sidecar written to SD; return to `Off`. | `freed_vp_c2_v1` (`verdict: APPLIED`, `packets_tx >= 1` or `sidecars_written >= 1`) |
| **2.14** | `midi-lens-control` (`--midi-fiz`) | `USB-C MIDI FIZ Deck` | **Optional:** USB-C MIDI controller (e.g. Korg nanoKONTROL2 / Loupedeck / MIDI knob box) | Without MIDI deck, run **Row 1 `Probe USB-C MIDI`** → confirm clean probe card (`0` crash). With USB-C MIDI controller connected, select **Row 5 `Live CC Monitor`**, twist knobs → confirm live CC values on LCD; switch to **Row 2 `Focus + Iris FIZ`** → verify smooth focus/iris tracking; return to `Off`. | `midi_fiz_c2_v1` (`verdict: APPLIED`, `probe_ok = 1`; with MIDI deck: `cc_rx > 0`) |
| **2.15** | **Wave 44 NEW** (`--instax-print`) | `Instax BLE Print` | **Optional:** Fujifilm Instax Mini Link / Square Link / Link Wide printer (powered ON) | **No printer needed for baseline proof:** pick **Row 1 `Scan & Pair Instax`** → confirm `NATV` scanning card runs cleanly over `libbsa.so` BLE GATT and times out cleanly to `NO INSTAX PRINTER FOUND` with zero hang, then return to `Off`. **With Instax Link printer powered ON (0 film wasted):** pick **Row 5 `Dry-Run Test (0 Film)`** → camera discovers printer over BLE, resizes/encodes the latest `/DCIM/` `.JPG`/`.ARW`, streams every BLE GATT `DL_START`/`DL_DATA`/`DL_END` chunk, and intentionally skips `PRINT_EXEC` (`0` film ejected). **Full physical print:** pick **Row 2 (`Mini`)**, **Row 3 (`Square`)**, or **Row 4 (`Wide`)** to print the latest frame directly from camera! Return to `Off`. | `instax_print_c2_v1` (`verdict: APPLIED`, `bsa_ready = 1`; without printer: `last_err = 7` clean timeout & `mmap_live = 0` on Off; with printer dry-run: `dry_runs >= 1`, `chunks_tx > 0`, `last_err = 0`; with real print: `prints_ok >= 1`) |

### Optional PC Companion Commands for Session 2 (2.9, 2.12, 2.13)

Run these on your Windows PC on the same LAN as the camera while testing `2.9`, `2.12`, or `2.13`:

```powershell
# 2.9 — Generate a printable/on-screen QR Sync card for the camera to scan:
& $PY -B "$REPO\tools\qr_labs_gen.py" --tc 10:00:00:00 --fps 24 --slate "A001_C001" --out "$REPO\out\qr_sync_test.png"

# 2.12 — Broadcast Wi-Fi UDP Timecode beacon to camera Row 2 (Wi-Fi UDP TC Sync):
& $PY -B "$REPO\tools\tc_beacon_sender.py" --broadcast --fps 24 --duration 30

# 2.13 — Listen for 60 Hz FreeD D1 UDP packets from camera on port 40000 & verify Unreal/UE5 framing:
& $PY -B "$REPO\tools\freed_vp_receiver.py" --port 40000 --ue5-check --duration 15 --save-json "$REPO\out\freed_capture.json"
# Convert captured FreeD JSON to a Blender Python camera-track import script:
& $PY -B "$REPO\tools\freed_vp_receiver.py" --to-blender "$REPO\out\freed_capture.json" -o "$REPO\out\freed_blender_cam.py"
```

### Session 2 Bulk Read-Only Telemetry Dump

Plug camera in **once** (Stills + Mass Storage) to capture every Session 2 module plus Wave 44 Instax Print:

```powershell
& $PY -B "$REPO\tools\apply_a7cii_suite.py" --telemetry all --go
& $PY -B "$REPO\tools\apply_a7cii_suite.py" --telemetry instax_print_c2_v1 --go
```

*(Need a single Frontier module re-checked? Pass `--telemetry <mod> --go` using the exact module name from the rightmost column above.)*
Finish Session 2 with a **10-second battery pull** before starting Session 3.

---

## Session 3: Experimental (`lab_rd`) Video and Bluetooth Audio Matrix

Session 3 covers ALL **10 `lab_rd` (Experimental)** capabilities: **7 mutually exclusive Lab Video experiments** (`3A`–`3G`) plus **3 Bluetooth Audio modules** that stack cleanly into **1 single USB session** (`3H`).

> **CRITICAL ISOLATION & WAKE-HEAL RULES (Verified in `tools/apply_a7cii_suite.py`):**
> 1. **One Lab Video mode per cold boot (`3A`–`3G`):** All 7 Lab Video experiments share the `cpapp-b.bin` RX cave (`0x00C2F400..0x00C2FD64`) and `libmpr.so` hook (`0x2E4700`). Always do a **10-second battery pull** between `3A`, `3B`, `3C`, `3D`, `3E`, `3F`, and `3G`.
> 2. **`--mode menus-only` is mandatory for Lab Video (`3A`–`3G`):** Never combine `--lab-*` video flags with `--mode multi` — `--mode menus-only` gives the Lab video patch clean ownership of the CP tables while keeping the Cinema Lab menus available.
> 3. **Universal Lab Wake-Heal (`cp_wake_heal_lab_c2_v1`):** Automatically armed for `3A`–`3F` (heals CP state cleanly across EVF/sleep wake cycles). Only pass `--no-wake-heal` if diagnosing a boot-time crash. **`3G` (`--lab-raw-video`) intentionally leaves Wake-Heal OFF** (handled automatically by the script).
> 4. **NTSC vs. PAL lock:** `3B` (`--lab-og30p-4k`, `--lab-scope30p-12b`) and `3C` (`--lab-6k30p-scope`) are **NTSC-only** (do NOT pass `--pal`). `--lab-gate3-pal50` in `3E` requires `--pal`.
> 5. **SanDisk Extreme PRO UHS-I V30 expectation:** Every `3A`–`3G` session automatically includes `sd_speed_unlock_c2_v1` so the camera will **not** refuse recording on your V30 card. For high-bitrate experiments (`3C` 6K 30p, `3D` 240p S&Q, `3F` 5.8K 50p, `3G` RAW Video), expect clean clip starts of **5–15 seconds** (or 1–3 s bursts for RAW) before the V30 ~30–90 MB/s sustained write ceiling triggers a normal buffer stop — that still **proves** the firmware sensor/ISP pipeline!

### 3A. `unified-allfps-open-gate` — Unified All-FPS Open Gate (`--lab-allfps`, 63 steps)

- **Cold boot + USB Apply:**
  ```powershell
  & $PY -B "$REPO\tools\apply_a7cii_suite.py" --mode menus-only --lab-allfps --go
  ```
- **Camera Test:** Flip to **Movie**, set `MENU → Cinema Lab: Video → Open Gate → 4K 3:2`. Test recording short 5 s clips at **24p**, **30p**, **50p/60p** (depending on NTSC/PAL selector), and verify sleep/wake (`power-save` or EVF toggle) recovers cleanly without losing Open Gate aspect ratio.
- **PROVEN vs. Expected Silicon Limit:**
  - **PROVEN:** Live view stays 3:2 full-height with zero stretch/lockup across frame rates; playable `4K 3:2` `.MP4` clips at `24p` and `30p` (and `60p` if ISP bandwidth holds); `cp_wake_heal_lab_c2_v1` telemetry confirms clean wake heal.
  - **Expected Silicon Limit:** `60p` Open Gate may show bandwidth/sensor-clock pressure or soft-drop on a V30 card — log exact `mediainfo` resolution/fps + whether CP hung or fell back cleanly.
- **Telemetry Dump (Stills + Mass Storage):**
  ```powershell
  & $PY -B "$REPO\tools\apply_a7cii_suite.py" --telemetry cp_wake_heal_lab_c2_v1 --go
  ```

### 3B. `ff-4k-30p-og-and-12b-scope` — Full-Frame 4K 30p Open Gate & 12-Bit Scope (NTSC-Only, 62 steps each)

Test as two separate 10-second-battery-pull boots (do **NOT** pass `--pal`):

```powershell
# Boot 3B-1: Full-Frame 4K 30p Open Gate (62 steps, NTSC-only):
& $PY -B "$REPO\tools\apply_a7cii_suite.py" --mode menus-only --lab-og30p-4k --go

# Boot 3B-2 (after 10s battery pull): Full-Frame 4K 30p 12-Bit CinemaScope (62 steps, NTSC-only):
& $PY -B "$REPO\tools\apply_a7cii_suite.py" --mode menus-only --lab-scope30p-12b --go
```

- **Camera Test (each boot):** Set camera to **NTSC**, **XAVC S 4K 30p 4:2:2 10-bit** (140M works smoothly on your V30 card), enable `Cinema Lab: Video → Open Gate → 4K 3:2`, confirm 100% uncropped full-frame FOV (compare framing against Stills mode), record 10 s clip, play back in-camera, then verify `ffprobe` / `mediainfo` dimensions (`3840x2560` or `4K 3:2` / `2.39:1` scope geometry).
- **PROVEN vs. Expected Silicon Limit:**
  - **PROVEN:** Full-frame 30p live view + playable 10 s `.MP4` with zero APS-C crop, clean stop, and zero vertical tearing.
  - **Expected Silicon Limit:** If `12b` sensor readout mode (`3B-2`) stalls ISP pipe on `MOVIE REC`, pull battery for 10 s and immediately run [Recovery and Crash Diagnostics](#recovery-and-crash-diagnostics) (`run_rec_crash_diag.py --go`) to capture the exact CP assert log.
- **Telemetry Dump:**
  ```powershell
  & $PY -B "$REPO\tools\apply_a7cii_suite.py" --telemetry cp_wake_heal_lab_c2_v1 --go
  ```

### 3C. `6k-30p-12bit-cinemascope` — 6K 30p 12-Bit CinemaScope (`--lab-6k30p-scope`, NTSC-Only, 64 steps)

- **Cold boot + USB Apply (NTSC-only — do NOT pass `--pal`):**
  ```powershell
  & $PY -B "$REPO\tools\apply_a7cii_suite.py" --mode menus-only --lab-6k30p-scope --go
  ```
- **Camera Test:** Flip to **Movie** (`NTSC`, `XAVC S 4K 30p`), engage `Open Gate`, verify crisp oversampled `2.39:1` CinemaScope framing (full sensor width, reduced vertical height to stay under IMX410 readout clock), record a 5–10 s resolution-chart/high-detail clip, and inspect playback sharpness + shadow latitude.
- **PROVEN vs. Expected Silicon Limit:**
  - **PROVEN:** Live 6K-oversampled 30p CinemaScope readout locks cleanly, records playable 30p file with visibly cleaner 12-bit shadow roll-off and zero line-skipping aliasing, and stops cleanly.
  - **Expected Silicon Limit:** Any ISP FIFO overrun or CP assert on REC start → 10 s battery pull + `run_rec_crash_diag.py --go`.
- **Telemetry Dump:**
  ```powershell
  & $PY -B "$REPO\tools\apply_a7cii_suite.py" --telemetry cp_wake_heal_lab_c2_v1 --go
  ```

### 3D. `sq-240p-200p-vroi-slowmo` — S&Q 240p / 200p VROI Slow-Mo (`--lab-sq240p`, 62 steps)

- **Cold boot + USB Apply:**
  ```powershell
  # NTSC (240p target — 62 steps):
  & $PY -B "$REPO\tools\apply_a7cii_suite.py" --mode menus-only --lab-sq240p --go

  # PAL (200p target — 62 steps):
  & $PY -B "$REPO\tools\apply_a7cii_suite.py" --mode menus-only --pal --lab-sq240p --go
  ```
- **Camera Test:** Flip top mode lever to **S&Q**, set **XAVC S HD** (NOT XAVC S-I on V30 unless testing short bursts), set S&Q Frame Rate to **120fps** (NTSC) / **100fps** (PAL) which the VROI patch doubles to `240p`/`200p`, film a digital stopwatch / ceiling fan / hand drop for 5 s, and verify **10× slow-motion** (at `24p` playback) vs. stock 5×!
- **PROVEN vs. Expected Silicon Limit:**
  - **PROVEN:** Smooth 2× slower motion than stock 120p (`240` unique frames per real-world second visible on a stopwatch), playable `.MP4`, clean REC stop, no `sd_speed_unlock` refusal on V30.
  - **Expected Silicon Limit:** Expect narrower vertical VROI framing (sensor vertical skip required for 240 Hz readout) and softer HD detail; if duplicated frames occur (true 120p doubled), report as **PARTIAL** with the clip's stopwatch frame count.
- **Telemetry Dump:**
  ```powershell
  & $PY -B "$REPO\tools\apply_a7cii_suite.py" --telemetry cp_wake_heal_lab_c2_v1 --go
  ```

### 3E. `silicon-lab-120p-hfr-pal50` — 1080p Open Gate 120p, HFR, PAL 50p & Scope 120p (62 steps each)

Four isolated single-boot probes (pick `3E-1` first; run `3E-2`/`3E-3`/`3E-4` on separate 10 s battery-pull boots):

```powershell
# Boot 3E-1: 1080p Open Gate 120p (NTSC — 62 steps; add --pal for PAL 100p):
& $PY -B "$REPO\tools\apply_a7cii_suite.py" --mode menus-only --lab-og1080-120p --go

# Boot 3E-2 (optional): 1080p Open Gate HFR variant (62 steps):
& $PY -B "$REPO\tools\apply_a7cii_suite.py" --mode menus-only --lab-og1080-hfr --go

# Boot 3E-3 (PAL required): Gate 3 PAL 50p full-frame probe (62 steps):
& $PY -B "$REPO\tools\apply_a7cii_suite.py" --mode menus-only --pal --lab-gate3-pal50 --go

# Boot 3E-4 (optional): 120p CinemaScope probe (62 steps):
& $PY -B "$REPO\tools\apply_a7cii_suite.py" --mode menus-only --lab-scope120p --go
```

- **Camera Test:** Flip to **Movie**, set **XAVC S HD 120p** (for `3E-1`/`3E-2`/`3E-4`) or **XAVC S 4K 50p PAL** (for `3E-3`), engage `Open Gate`, record a 5 s clip with a moving hand/stopwatch, and check both FOV (full-frame vs. crop) and unique frame cadence.
- **PROVEN vs. Expected Silicon Limit:**
  - **PROVEN:** Live view stays clean at full-frame height/width with no blackout, playable clip matches target fps (`120p`/`100p`/`50p`) and aspect ratio, and clean stop.
  - **Expected Silicon Limit:** If the IMX410 SLVS-EC readout table hits a vertical blanking limit on `3E-1`/`3E-4`, camera may freeze on `MOVIE REC` → 10 s battery pull + `run_rec_crash_diag.py --go`.
- **Telemetry Dump:**
  ```powershell
  & $PY -B "$REPO\tools\apply_a7cii_suite.py" --telemetry cp_wake_heal_lab_c2_v1 --go
  ```

### 3F. `oversampled-58k-4k50p-and-35k-hd` — Oversampled 5.8K → 4K 50p & 3.5K HD (`--lab-58k-50p`, 64 steps)

- **Cold boot + USB Apply:**
  ```powershell
  # PAL cameras (primary 5.8K -> 4K 50p target — 64 steps):
  & $PY -B "$REPO\tools\apply_a7cii_suite.py" --mode menus-only --pal --lab-58k-50p --go

  # NTSC cameras (64 steps):
  & $PY -B "$REPO\tools\apply_a7cii_suite.py" --mode menus-only --lab-58k-50p --go
  ```
- **Camera Test:** Flip to **Movie**, select **XAVC S 4K 50p** (PAL) or **XAVC S HD**, check FOV against stock APS-C `1.5×` 4K 50p crop (expect noticeably wider `~1.2×` 5.8K oversampled FOV), record 10 s clip of fine brick/text detail, and compare aliasing/sharpness vs. stock.
- **PROVEN vs. Expected Silicon Limit:**
  - **PROVEN:** Noticeably wider FOV than stock `1.5×` APS-C crop at 4K 50p (confirm with ruler/framing mark), crisp oversampled detail, playable 50p clip, zero thermal/ISP lockup.
  - **Expected Silicon Limit:** High 4K 50p All-Intra bitrate can exceed V30 after a few seconds — use **XAVC S 4K 50p 150M/200M Long-GOP** (`~18.75–25 MB/s`) on your SanDisk V30 card to test continuous sustained recording!
- **Telemetry Dump:**
  ```powershell
  & $PY -B "$REPO\tools\apply_a7cii_suite.py" --telemetry cp_wake_heal_lab_c2_v1 --go
  ```

### 3G. `continuous-24p-internal-raw-video-lab` — Continuous 24p Internal RAW Video Lab (`--lab-raw-video`, 57 steps)

> **Wake-Heal Note:** `apply_a7cii_suite.py` automatically keeps Wake-Heal **OFF** for `--lab-raw-video` (`57` steps). Do NOT stack other `--lab-*` flags.

- **Cold boot + USB Apply:**
  ```powershell
  & $PY -B "$REPO\tools\apply_a7cii_suite.py" --mode menus-only --lab-raw-video --go
  ```
- **Camera Test (Strict 2-Stage Silicon Protocol):**
  1. Open `MENU → Cinema Lab: Frontier → RAW Video Lab` (`G04 #14`).
  2. **Stage 1 — Safe 1-Frame Probe First:** Select **Row 1 `Silicon Probe (1f)`**, exit `MENU`, trigger capture → confirm `NATV` probe card reports live DRAM/sensor stride & valid Bayer header with zero crash.
  3. **Stage 2 — Live RAW Burst Capture:** Select **Row 2 `2.3K OG 12b 24p`** (lowest bandwidth — best fit for SanDisk V30!), record a short **2–3 second burst**, wait for SD write LED to finish, then inspect `/PRIVATE/M4ROOT/RAW/` (or `/DCIM/` `.MLV` output) on PC and unpack to CinemaDNG via:
     ```powershell
     & $PY -B "$REPO\tools\mlv_to_cinemadng.py" "E:\<path-to-clip>.MLV" -o "$REPO\out\raw_video_dng"
     ```
  4. Return `RAW Video Lab` to **Row 0 `Off`**.
- **PROVEN vs. Expected Silicon Limit:**
  - **PROVEN:** `Silicon Probe (1f)` succeeds (`probe_ok = 1`) AND `2.3K OG 12b 24p` writes a decodable `.MLV` whose frames convert to viewable 12-bit `.DNG` files via `mlv_to_cinemadng.py`.
  - **Expected Silicon Limit:** **SanDisk V30 (~30–90 MB/s)** cannot sustain `3.5K LJ92 24p` indefinitely — `1–3 s` in-RAM burst flushes to SD are the expected V30 ceiling (a V90 UHS-II card is required for multi-minute RAW rolls).
- **Telemetry Dump (Stills + Mass Storage):**
  ```powershell
  & $PY -B "$REPO\tools\apply_a7cii_suite.py" --telemetry raw_video_c2_v1 --go
  ```

### 3H. Bluetooth Audio Experimental Trio (`--bt-mic`, `--bt-a2dp`, `--bt-earbud-mic` — 1 Combined USB Session!)

All **3 Bluetooth Audio `lab_rd` capabilities** consume `0 B` of CP RX cave and share the single `avcam_bt_audio_c2_v1` backend cleanly — so you can test **all three in ONE USB session**!

- **Cold boot + USB Apply:**
  ```powershell
  # NTSC (72 steps — full multi + all 3 BT audio lab modules):
  & $PY -B "$REPO\tools\apply_a7cii_suite.py" --mode multi --bt-mic --bt-a2dp --bt-earbud-mic --go

  # PAL (73 steps — full multi + PAL Wake-Heal + all 3 BT audio lab modules):
  & $PY -B "$REPO\tools\apply_a7cii_suite.py" --mode multi --pal --bt-mic --bt-a2dp --bt-earbud-mic --go

  # Minimal menus-only alternative (61 steps — lightest RAM footprint for BT testing):
  & $PY -B "$REPO\tools\apply_a7cii_suite.py" --mode menus-only --bt-mic --bt-a2dp --bt-earbud-mic --go
  ```
- **Extra Hardware Needed:** Standard Bluetooth earbuds/headphones (e.g. AirPods / Sony WF-1000XM5 / WH-1000XM5) for `3H-2` & `3H-3`, or a Sony ECM-W3 / DJI Mic / BT wireless mic for `3H-1`. *(Even with **0 BT devices**, you can still run the safe `BCM4339 SCO Probe (5s)` and `Loopback Self-Test` in `3H-3`!)*
- **Step-by-Step Camera Test (Keep only ONE BT module active at a time — return each to Row 0 `Off` before starting the next!):**
  1. **3H-1 `camera-bt-wireless-mic` (`MENU → Cinema Lab: Tools → BT Wireless Mic`, `G02 #13`):**
     - Enable **Row 1 `BT Mic On (Auto-Heal)`** (try `+6dB`/`+12dB` if gain is low), pair/connect BT mic, record 5 s Movie clip, speak into mic → verify voice recorded on clip audio track with zero BT disconnect; test **Row 4 `Force Unpair & Heal`** then return to `Off`.
     - **PROVEN vs. Silicon Limit:** Voice recorded cleanly over BT = **PROVEN**; clean `bsa_ready` + zero hang without BT mic paired = partial stack bring-up.
  2. **3H-2 `wireless-bt-a2dp-headphone-monitor` (`MENU → Cinema Lab: Frontier → BT A2DP Monitor`, `G04 #1`):**
     - Put BT headphones/earbuds in pairing mode → select **Row 1 `Scan & Pair Earbuds`** → run **Row 5 `Test 1kHz Tone -> BT`** (confirms pure A2DP SBC audio pipe independently of mic!) → switch to **Row 2 `Monitor Live (48kHz)`** (or **Row 3 `Monitor + Low-Lat`**) and speak near camera mic → verify live monitoring audio in headphones; return to `Off`.
     - **PROVEN vs. Silicon Limit:** Audible 1 kHz tone AND live mic monitoring in BT headphones = **PROVEN**. Expect ~120–200 ms SBC latency (normal Bluetooth A2DP silicon limit).
  3. **3H-3 `bt-earbud-mic-airpods-xm5` (`MENU → Cinema Lab: Frontier → BT Earbud Mic`, `G04 #2`):**
     - **Safety Order (MANDATORY):**
       1. Run **Row 5 `Loopback Self-Test`** (0 BT needed, pure-integer mSBC + CVSD + 3×/6× resampler self-test) → confirm `NATV` PASS.
       2. Run **Row 1 `BCM4339 SCO Probe (5s)`** (**STRICTLY 0 `bsa_server` RAM patches!**) → confirms whether the a7C II's BCM4339 BT chip exposes SCO-over-HCI vs. PCM routing on real silicon.
       3. Only after Row 1 succeeds cleanly, run **Row 2 `Pair / Connect Earbuds`**, then **Row 3 `Live Mic (16kHz mSBC)`** (fall back to **Row 4 `Live Mic (8kHz CVSD)`** if earbuds reject mSBC), record 5 s Movie clip speaking into earbud mic, then return to `Off`.
     - **PROVEN vs. Silicon Limit:** Row 1 probe + live earbud voice recorded in `.MP4` = **PROVEN**. If BCM4339 silicon routes SCO strictly to disconnected PCM pins (no HCI SCO payload), Row 1 probe cleanly records that hardware truth without crashing!
- **Telemetry Dump (all 3 BT modules in one USB plug, Stills + Mass Storage):**
  ```powershell
  & $PY -B "$REPO\tools\apply_a7cii_suite.py" --telemetry bt_mic_c2_v1 --go
  & $PY -B "$REPO\tools\apply_a7cii_suite.py" --telemetry bt_a2dp_mon_c2_v1 --go
  & $PY -B "$REPO\tools\apply_a7cii_suite.py" --telemetry bt_earbud_mic_c2_v1 --go
  ```

Finish Session 3 with a **10-second battery pull** so the camera returns to 100% stock firmware.
---

## Session 4: 0-USB PC-Side Studio Hub and WebUSB Proofs

Everything in Session 4 runs on your Windows PC using clips, stills, snapshots, and telemetry logs captured during Sessions 1–3 (**0 camera RAM patches**; only `4G` WebUSB optionally connects over USB-C in Chrome/Edge, and `4C` auto-restore optionally watches USB plug-in). Replace `E:\` below with your actual SD card reader drive letter (e.g. `E:\` or `F:\`).

### 4A. `camera-to-timeline-post-bridge` — Camera-to-Timeline Post Bridge (Resolve CSV / ALE / EDL / Gyroflow)

Reads your SanDisk SD card **strictly read-only** and generates DaVinci Resolve CSV, Avid ALE, CMX 3600 EDL, and Gyroflow sync sidecars from Sessions 1–3 clips + slate metadata.

```powershell
& $PY -B "$REPO\tools\cinema_post_bridge.py" `
  --sd-root "E:\" `
  --out-dir "$REPO\out\post_bridge" `
  --title "A7CII_Silicon_Marathon" `
  --par 1.0 --fps 24
```

- **PASS Criteria:** Non-empty `.csv`, `.ale`, `.edl`, and Gyroflow manifests appear in `$REPO\out\post_bridge\`; Resolve CSV opens cleanly in DaVinci Resolve (or Excel/text editor) showing real clip names, timecodes, and slate notes from your SD card.

### 4B. `forensics-doctor-fresh-setup-ci` — Fresh-Setup Verification & Forensics Doctor Diagnostics ZIP

1. **Workspace Health Check (`0` writes):**
   ```powershell
   & $PY -B "$REPO\tools\setup_workspace.py" --check
   ```
2. **Forensics Doctor on Session 1–3 Telemetry / Crash Dumps (Redacted, GitHub-Issues-Safe):**
   ```powershell
   $latestLog = Get-ChildItem "$SRC\CT6_*", "$REPO\camera_private" -Recurse -Filter "*readcheck_result.txt" -ErrorAction SilentlyContinue |
     Sort-Object LastWriteTime -Descending | Select-Object -First 1 -ExpandProperty FullName
   if ($latestLog) {
     & $PY -B "$REPO\tools\forensics_analyzer.py" $latestLog `
       --out-json "$REPO\out\forensics_report.json" `
       --out-md "$REPO\out\forensics_report.md" `
       --redact-bundle "$REPO\out\forensics_redacted.zip"
   }
   ```
3. **Studio Hub Diagnostics ZIP:** Inside Studio Hub (`4C` below), click **Diagnostics → Export Redacted Diagnostics ZIP** and confirm the exported ZIP strips serial numbers/Wi-Fi tokens while keeping module verdicts.

- **PASS Criteria:** `setup_workspace.py --check` exits `0` with all required build/apply prerequisites green; `forensics_analyzer.py` produces redacted JSON + Markdown + ZIP with zero leaked secrets.

### 4C. `directors-monitor-visual-setup-auto-restore` and Mobile Remote

Proves both **`directors-monitor-visual-setup-auto-restore`** (Studio Hub desktop/browser UI + live Director's Monitor + 1-click Auto-Restore) AND the Wi-Fi Mobile Remote half of **`sd-session-snapshot-2s-slate-mobile-remote`**.

1. **Launch Cinema Lab Studio Hub in Browser:**
   ```powershell
   & $PY -B "$REPO\apps\studio_hub\launcher.py" --browser --port 8765
   ```
   - Verify the Visual Setup Wizard, Live Director's Monitor panel, Custom LUT / Film Recipe preview, and Auto-Restore status load cleanly at `http://127.0.0.1:8765`.
   - *(Optional USB proof)* Enable **Auto-Restore** in Studio Hub, connect camera in Mass Storage after a cold boot, and confirm Studio Hub detects the camera and restores your saved session profile automatically.
2. **Launch Local Wi-Fi Bridge & Zero-Install Mobile Director's Remote (LAN):**
   ```powershell
   & $PY -B "$REPO\apps\bridge\bridge_server.py" --lan --port 8742 --sd-root "E:\" --auto-restore
   ```
   - Open the printed LAN URL (`http://<your-pc-ip>:8742`) on your phone/iPad browser (enter the one-time PIN shown in terminal) → confirm mobile Slate/Remote controls and live vitals render with zero app install.

- **PASS Criteria:** Both Studio Hub (`:8765`) and Mobile Bridge (`:8742`) serve clean UIs with zero console/HTTP 500 errors, and phone browser authenticates with PIN.

### 4D. `still-to-lut-wratten-bw-vfx-bridge` — Reference Still-to-LUT Cloner, Spectral Wratten B&W & VFX Bridge

Generates 33³ `.cube` + 48,128 B hardware `.ipsx` LUTs from any reference movie still, builds the Leica Monochrom Spectral Glass B&W / Zone System IPSX suite, preps a `.CLGR` continuity ghost, and exports 1-click Production Reports + VFX camera tracks (`.chan` for Nuke + `.py` for Blender):

```powershell
# 1. Reference Still -> 33^3 .cube + 48,128 B IPSX Hardware LUT (supply any PNG/BMP reference still):
& $PY -B "$REPO\tools\still_to_lut_cloner.py" `
  --still "$REPO\docs\site\assets\renders\astro_star_hfr_vcurve.png" `
  --title "RefLook_Test" --size 33 --input-space slog3_sgamut3cine `
  --out-cube "$REPO\out\ref_look.cube" --out-ipsx "$REPO\out\ref_look.ipsx"

# 2. Spectral Wratten B&W & Zone System IPSX LUT Suite:
& $PY -B "$REPO\tools\spectral_bw_zone_luts.py" --out-dir "$REPO\out\spectral_bw_luts"

# 3. 1-Click Production Camera Report (.ALE / .CSV / HTML) & VFX Exporter (.chan / Blender .py):
& $PY -B "$REPO\tools\production_report_and_vfx.py" `
  --shoot-dir "E:\" --out-dir "$REPO\out\vfx_bridge" --title "A7CII_VFX_Proof" --fps 24 --par 1.0

# 4. Optional: Convert a reference still to a <= 120 KiB on-camera .CLGR storyboard ghost:
& $PY -B "$REPO\tools\prep_storyboard_ref.py" "$REPO\docs\site\assets\renders\astro_star_hfr_vcurve.png" -o "$REPO\out\REF01.CLGR" --slot 1
```

*(Swap `docs\site\assets\renders\astro_star_hfr_vcurve.png` above with any favorite movie frame PNG for real color-grade matching!)*
- **PASS Criteria:** `.cube` (valid 33³ table), `.ipsx` (exact `48,128` bytes), `spectral_bw_luts\manifest.json`, HTML/ALE/CSV production report, `.chan` + Blender `.py` scripts, and `REF01.CLGR` (`<= 120 KiB`) all generate with exit code `0`.

### 4E. `beat-fuji-sooc-mist-chrome` PC SOOC Recipe Studio

Completes the PC-side half of **`beat-fuji-sooc-mist-chrome`** (camera-side Mist / Color Chrome / Grain / Clean Copy was tested in Session 1.10):

```powershell
# List all built-in Beat-Fuji SOOC recipes:
& $PY -B "$REPO\tools\sooc_recipe_studio.py" list

# Build the full SOOC Recipe Pack (.json + 33^3 .cube + 48 KB IPSX .bin):
& $PY -B "$REPO\tools\sooc_recipe_studio.py" build-pack --out "$REPO\out\sooc_pack"

# Validate the generated recipe pack:
& $PY -B "$REPO\tools\sooc_recipe_studio.py" validate "$REPO\out\sooc_pack"
```

- **PASS Criteria:** `list`, `build-pack`, and `validate` all exit `0`; `sooc_pack\` contains validated `.json`, `.cube`, and `48,128 B` `.ipsx` files ready to copy to SD (`export-sd` optional).

### 4F. `clean-photos-videos-organizer` — Read-Only SHA-256 Clean SD Organizer

Organizes your real SanDisk SD card into clean `Photos/` & `Videos/` folders (auto-pairing Sony Gyroflow XMLs, strict read-only SD access, SHA-256 bit-exact verification):

```powershell
# Step 1: Dry-run plan (0 files written):
& $PY -B "$REPO\tools\clean_media_organizer.py" `
  --source "E:\" --dest "$REPO\out\organized_sd" --group-by-date --dry-run

# Step 2: Real SHA-256-verified copy (strictly read-only on E:\):
& $PY -B "$REPO\tools\clean_media_organizer.py" `
  --source "E:\" --dest "$REPO\out\organized_sd" --mode copy --group-by-date
```

- **PASS Criteria:** Dry-run reports exact photo/video/XML counts; copy run completes with `0` SHA-256 mismatches, cleanly separates `Photos/` and `Videos/` by date, pairs every `.MP4` with its `.XML`, and leaves `E:\` 100% untouched.

### 4G. `webusb-browser-ram-loader` and CinemaDNG Validation

1. **WebUSB Zero-Install Browser RAM Loader (`webusb-browser-ram-loader`):**
   ```powershell
   & $PY -B -m http.server 8099 --bind 127.0.0.1 --directory "$REPO\tools\webusb_loader"
   ```
   - Open `http://127.0.0.1:8099` in **Google Chrome or Microsoft Edge** (WebUSB requires Chromium + localhost/HTTPS).
   - Click **Connect Camera (WebUSB)** (note: on Windows, WebUSB requires WinUSB on the camera's USB Mass Storage interface via Zadig — if using stock Windows Mass Storage driver for Python, verify the browser UI, bundle/manifest loader, and WebUSB device picker cleanly without breaking your Python Mass Storage driver!).
   - **PASS Criteria:** WebUSB UI loads at `http://127.0.0.1:8099`, parses patch manifest/payload cleanly, opens Chromium's WebUSB device chooser, and (if WinUSB-bound) completes a live read-only probe or apply with zero JS errors.
2. **CinemaDNG Sequence Validator (completes Session 1.5 `raw-nr-stack-and-cinemadng-14b`):**
   ```powershell
   & $PY -B "$REPO\tools\cinema_dng_packager.py" validate --seq-dir "E:\DCIM\100CDNG"
   ```
   *(Point `--seq-dir` at the CinemaDNG folder created in Session 1.5, or `$REPO\out\raw_video_dng` from Session 3G.)*
   - **PASS Criteria:** Validator reports `0` structural TIFF/DNG tag errors and confirms valid 14-bit/12-bit Bayer metadata ready for DaVinci Resolve.

---

## Recovery and Crash Diagnostics

If **any** camera test hangs, refuses to roll REC, or behaves unexpectedly:

1. **Wait for the red SD access LED to turn off** (never pull power during a card write).
2. **If USB Service Mode still responds**, plug in USB-C **BEFORE** pulling the battery and grab a read-only crash & hardware log dump:
   ```powershell
   & $PY -B "$SRC\run_rec_crash_diag.py" --go
   & $PY -B "$REPO\tools\parse_camera_logs.py"
   & $PY -B "$REPO\tools\apply_a7cii_suite.py" --telemetry all --go
   ```
   *(Keep `/log`, `AVCAM_ULOG`, and `klog` dumps private — use `tools/forensics_analyzer.py --redact-bundle` before sharing.)*
3. **100% Clean Cold Reset (Guaranteed Stock Restore):** Power switch `OFF` → pull the **NP-FZ100 battery for 10 full seconds** → re-insert battery → power `ON`. Every RAM patch is volatile; zero permanent flash/NVRAM writes ever occur.
4. **Optional In-Session RAM Put-Back (without battery pull):** Only when the camera is responsive in **Stills + Mass Storage**, with `Open Gate = 4K 3:2`, `FF 4K 60p = Off`, `De-Squeeze Display = Off`, and `Film Roll = Stock`:
   ```powershell
   & $PY -B "$REPO\tools\apply_a7cii_suite.py" --putback-last --go
   ```
5. For additional troubleshooting, see [TROUBLESHOOTING_AND_PERSISTENCE.md](TROUBLESHOOTING_AND_PERSISTENCE.md).

---

## Copy-Paste Marathon Scorecard (42 Items)

Fill this out as you run Sessions 1–4 (`PROVEN` / `PARTIAL` / `BLOCKED` / `NO-HW`) to promote every passing capability cleanly in `docs/site/capabilities.json` and `docs/FEATURES.md`:

```text
=== SONY a7C II (ILCE-7CM2 Ver. 2.01) SILICON PROOF MARATHON SCORECARD ===
Card: SanDisk Extreme PRO SDXC UHS-I 140 MB/s (V30) | Region: [NTSC / PAL]

--- SESSION 1: Flagship + Default-ON Sweep (11 emulator_verified) ---
[ ] 1.1  sd-v60-v90-speed-unlock                     | Result: ________ | Notes (XAVC S-I V30 burst sec):
[ ] 1.2  imola2-cinema-mastering                     | Result: ________ | Notes:
[ ] 1.3  real-spot-xs-xl-custom-af                   | Result: ________ | Notes:
[x] 1.4  rear-lcd-d65-calibration                    | Result: PROVEN   | Notes: v45.2 VOP ch=1 dirty-flag 0x0229BD10=1 reload visually confirmed on live a7C II Rear LCD
[ ] 1.5  raw-nr-stack-and-cinemadng-14b              | Result: ________ | Notes:
[ ] 1.6  astro-and-macro-lab                         | Result: ________ | Notes:
[x] 1.7  motion-and-time-lab                         | Result: PROVEN   | Notes: v45.1/v45.2 1/12800 s 14-bit E-Shutter unlock verified on live a7C II
[ ] 1.8  cine-fiz-4-point-focus-sequencer            | Result: ________ | Notes:
[ ] 1.9  sd-session-snapshot-2s-slate-mobile-remote  | Result: ________ | Notes:
[ ] 1.10 beat-fuji-sooc-mist-chrome                  | Result: ________ | Notes:
[x] 1.11 rec-focus-magnifier                         | Result: PROVEN   | Notes: v45.1 live Movie REC Focus Magnifier punch-in verified on real a7C II

--- SESSION 2: Opt-In Frontier Suite + Wave 44 Instax Print (14 emulator_verified + 1 NEW) ---
[ ] 2.1  field-auto-triggers                         | Result: ________ | Notes:
[ ] 2.2  vintage-manual-lens-bank                    | Result: ________ | Notes:
[x] 2.3  wifi-browser-gallery-lut-uploader           | Result: PROVEN   | Notes: v45.2 live Wi-Fi IP + QR + PIN unlock verified on real a7C II + phone browser
[x] 2.4  full-frame-apple-live-photo                 | Result: PROVEN   | Notes: v45.2 Full-Frame Apple Live Photo verified on live a7C II
[ ] 2.5  face-only-video-af-and-burst-throttle       | Result: ________ | Notes:
[x] 2.6  real-tone-melanin-cinema-lab                | Result: PROVEN   | Notes: v45.2 MLTX ext_peer hook + Movie Flexible ISO HW IPSX LUT/False Color verified on live a7C II
[ ] 2.7  af-pro-melanin-safe-ae                      | Result: ________ | Notes:
[ ] 2.8  usb-c-uac2-digital-mic                      | Result: ________ | Notes (USB-C mic model?):
[ ] 2.9  optical-qr-sync-and-crew-qr                 | Result: ________ | Notes:
[ ] 2.10 native-hw-srt-and-browser-monitor           | Result: ________ | Notes:
[ ] 2.11 true-anamorphic-ibis-scaling                | Result: ________ | Notes:
[ ] 2.12 timecode-jam-sync                           | Result: ________ | Notes:
[ ] 2.13 freed-virtual-production                    | Result: ________ | Notes:
[ ] 2.14 midi-lens-control                           | Result: ________ | Notes (MIDI deck model?):
[ ] 2.15 Wave 44 --instax-print (instax_print_c2_v1) | Result: ________ | Notes (Printer model / Dry-Run / Print):

--- SESSION 3: Experimental (lab_rd) Video & BT Audio Matrix (10 lab_rd) ---
[ ] 3A   unified-allfps-open-gate                    | Result: ________ | Notes:
[ ] 3B   ff-4k-30p-og-and-12b-scope                  | Result: ________ | Notes (3B-1 OG / 3B-2 12b):
[ ] 3C   6k-30p-12bit-cinemascope                    | Result: ________ | Notes:
[ ] 3D   sq-240p-200p-vroi-slowmo                    | Result: ________ | Notes:
[ ] 3E   silicon-lab-120p-hfr-pal50                  | Result: ________ | Notes (3E-1/2/3/4):
[ ] 3F   oversampled-58k-4k50p-and-35k-hd            | Result: ________ | Notes:
[ ] 3G   continuous-24p-internal-raw-video-lab       | Result: ________ | Notes (Probe / 2.3K V30 burst sec):
[ ] 3H-1 camera-bt-wireless-mic                      | Result: ________ | Notes:
[ ] 3H-2 wireless-bt-a2dp-headphone-monitor          | Result: ________ | Notes (Earbuds/Headphones model):
[ ] 3H-3 bt-earbud-mic-airpods-xm5                   | Result: ________ | Notes (Row 1 BCM4339 SCO Probe):

--- SESSION 4: 0-USB PC-Side Studio Hub & WebUSB Proofs (6 emulator_verified) ---
[ ] 4A   camera-to-timeline-post-bridge              | Result: ________ | Notes:
[ ] 4B   forensics-doctor-fresh-setup-ci             | Result: ________ | Notes:
[ ] 4C   directors-monitor-visual-setup-auto-restore | Result: ________ | Notes:
[ ] 4D   still-to-lut-wratten-bw-vfx-bridge          | Result: ________ | Notes:
[ ] 4F   clean-photos-videos-organizer               | Result: ________ | Notes:
[ ] 4G   webusb-browser-ram-loader                   | Result: ________ | Notes:
```