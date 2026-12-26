# Project a7C II — Cinema Lab Studio Hub (`v43.0`)

A zero-external-dependency local desktop Production Command Center & Mod Manager for the **Sony a7C II (`ILCE-7CM2`, Ver. 2.01)** open-source volatile RAM Cinema Lab research suite.

## Safety & Clean-Room Architecture

- **0 Bytes Written to NAND / Flash:** Never writes to `/usr/data`, camera firmware partitions, or persistent flash.
- **0 Bytes Written to NVRAM:** All modules — including **Hardware Cinema Control**, **Native Vertical Display + NTSC Popup Skip**, **Continuity Ghost / Spot IRE**, **14-Bit RAW NR v3 + CinemaDNG 1.4**, **4/16-Shot Pixel Shift**, **Live Film FX**, and **16-Slot 3D MLUTs** — execute purely in volatile LPDDR4 RAM.
- **0 Paid Sony Commercial License Bypasses:** Strictly excludes Sony commercial licenses.
- **Instant Factory Restore:** Pulling the battery for 10–15 seconds returns the camera to 100% stock.
- **Loopback-Only Security:** Binds strictly to `127.0.0.1`, protects all mutating and local-path endpoints with a per-session random `X-Hub-Token` + loopback `Origin` check, rejects path traversal (`..`) & symlinks, builds strictly allowlisted CLI arguments, and invokes subprocesses with `shell=False`.

## Quick Start (Zero External Packages)

Requires Python 3.10+ (standard library only):

```bash
python3 -B launcher.py
```

On Windows PowerShell:

```powershell
python -B launcher.py
```

Optional flags:

- `--port 8765` — Bind a custom loopback port (`0` selects a free ephemeral port).
- `--browser` — Open directly in your system browser instead of an optional `pywebview` native window.
- `--no-open` / `--no-browser` — Start the server headlessly without opening a window.
- `A7CII_MOD_ROOT=/path/to/project-a7cii` — Point Studio Hub at your local `tools/apply_a7cii_suite.py` checkout if launched from another directory.
- **macOS USB access (least-privilege):** Always start Studio Hub as your regular user (never run `launcher.py` with `sudo`). When you confirm a live USB action (`Apply`, `Put-Back`, `Telemetry`, `MLUT Push`, `Screen Grab`), macOS prompts once via its native Administrator dialog to detach Apple's mass-storage driver from `054C:0E8A` for that single command only — the Studio Hub web server remains unprivileged.

## Key Capabilities (`v43.0`)

1. **First-Run Visual 1-Click `BODYDATA.DAT` Setup Wizard (Zero-Terminal Onboarding):**
   - Automatically detects workspace readiness (`needs_setup`, `helpers_built`, `helpers_expected: 385`, `expected_bodydata_sha256`) on launch.
   - Pre-checks Sony Ver. 2.01 `BODYDATA.DAT` (`1,139,929,560 B` / SHA-256) and streams `tools/setup_workspace.py --profile all` live via SSE straight into the Setup Card + Activity Drawer — collapses into a green `"Workspace Ready"` pill once complete.
2. **3-Path Quick Install (`Cinema Flagship` · `Film & Stills` · `Custom Pick`) + Live Auto-Restore Watch Daemon:**
   - Everyday view hides hex addresses, cave budgets, and raw CLI commands behind a `"Technical details & CLI"` toggle while letting users pick **Cinema Flagship**, **Film & Stills**, or **Custom Pick** (with 2-click modular quick-picks including **No-Crop 4K 50p/60p Minimal** and **No-Crop 4K 50p/60p + Wake-Heal**).
   - Dedicated `26`-step (`~24 s`) stills-first Quick Mode with live 6-slot Creative Look Shelf (Stock / Fuji-Ricoh / Kodak-Cine), Aspect6 Stills Crop preview, Smart Proxy Auto-Gate, Hardware Cinema Control (Bokeh-Safe Hybrid Shutter + 120 Hz EVF), Native Vertical Display, and drag-and-drop `.cube` RAM push.
   - Background USB watch daemon powered by `tools/sd_profile_sync.py` (pairing with in-camera `SESSION_STATE.BIN` SD Session Snapshot) with anti-loop session locking, disconnect debounce, offline `--selftest` preflight, `054C:096F` stuck-PID protection, active-job mutex compliance, and clean server-exit shutdown (`0 NAND writes · 0% brick risk`).
3. **Distraction-Free 60fps Director's Monitor, Cinema Look Forge & Movie-Still → 48 KB IPSX LUT Cloner:**
   - Opens straight to a full-width live monitor canvas with one compact control bar (`Demo` / `Still` / `Connect Camera`, `Scope`, `Look`, and 4 drawer toggles: `Overlays`, `Look Forge`, `Clone Still`, `SOOC Recipes`).
   - All secondary panels — Anamorphic De-Squeeze (`1.0×`..`2.0×`), Continuity Ghost (`Onion 40%` / `Split Wipe` / `Edge Diff`), Cinema Look Forge grading + Wratten B&W / Zone I–X gallery, Movie-Still → 48 KB IPSX LUT Cloner, Beat-Fuji & Melanin SOOC Recipe Studio (`12` recipes), Manual `.cube` RAM Pusher, and Camera Screen Grabber — stay cleanly collapsed in drawers until opened.
   - WebRTC `getUserMedia` USB-C UVC / HDMI live capture with clean `track.stop()` release on source/tab switch, real-time scopes (`Luma Waveform`, `RGB Parade`, `Vectorscope`, `EL Zone False Color`), and Center Spot IRE / S-Log3 Stop HUD.
4. **Post Bridge: Clean `Photos/` & `Videos/` SD Organizer, Production Reports, Blender/Nuke VFX & CinemaDNG 1.4:**
   - **Clean `Photos/` & `Videos/` SD Organizer:** Copies Sony SD cards (`DCIM/` + `M4ROOT/CLIP/`) into tidy `Photos/` and `Videos/` folders with automatic Gyroflow XML pairing and SHA-256 verification while keeping the source SD card 100% read-only (with dry-run preview & symlink/traversal guards).
   - Generates self-contained zero-CDN dark/light print-ready HTML Camera Reports, Avid/Resolve `.ALE`, Shot-Log `.CSV`, Nuke/Houdini `.chan` tracks, and 1-click Blender 4.x `.py` camera importers pre-configured with exact Sony IMX710 gates (`35.6 × 23.8 mm`).
   - Validates any `/DCIM/104CDNG/C0001` CinemaDNG 1.4 sequence (31 tags, SMPTE ST 12-1 BCD TC, 14-bit pixels) and packages uncompressed `.ARW` bursts + `SLATE.JSON` with zero PII.
5. **Modular Configurator (`v43.0`, 53 Default Modules incl. Wave 43 Movie-REC Focus Magnifier, 6-Tile Command Deck & `1/12800 s` E-Shutter + 17 Opt-In Frontier Flags, 385 Pins):**
   - Includes default-ON **`rec_mag`** (Wave 43 Live Focus Magnifier During Movie REC, `G01 #17`, opt-out `--no-rec-mag`), **`proxy_autogate`**, **`hw_ctrl`**, **`vertical_ntsc`**, **`raw_stack`** v3 NEON, **`ddx_badpixel`**, **`auto_recog`**, **`focus_hold`**, **`ultra_hdr`**, **`ibis_assist`**, **`menu_icons_ux`**, plus Wave 35–43 opt-in **`--tc-jamsync`** (Dual-Mode Studio Timecode Jam-Sync: 3.5 mm SMPTE 12M LTC + LAN UDP `:9042` beacon + TOD RTC, `G04 #15`), **`--freed-vp`** (Native `FreeD` D1 60 Hz Virtual Production UDP + REC-stop `SMPTE RIS camdkit` JSON, `G04 #16`), **`--midi-fiz`** (Zero-Motor USB-C MIDI / HID Cinema FIZ via signed `snd-usbmidi-lib.ko` + `usbhid.ko`, `G04 #17`), **`--bt-a2dp`**, **`--lab-58k-50p`**, **`--bt-earbud-mic`**, **`--field-triggers`**, **`--vintage-lens`**, **`--wifi-gallery`**, **`--apple-live-photo`**, **`--face-af-burst`**, **`--melanin-lab`**, **`--af-pro`**, **`--usb-mic`**, **`--qr-labs`**, **`--srt-monitor`**, and **`--anamorphic-ibis`**.
   - Flagship NTSC (`--mode multi`): `68` steps baseline (`69` with Gate 2G + Wake-Heal ON; PAL Flagship `69` Wake-Heal ON / `68` `--no-wake-heal`; `72` with `--imola-master --bt-mic`; `87` Studio Hub Frontier Opt-In / `90` full CLI MAX Frontier); Film & Stills: `28` steps; `--mode menus-only --lab-58k-50p`: `64` steps with Lab Wake-Heal (`63` with `--no-wake-heal`).

## REST & SSE API

| Endpoint | Method | Purpose |
| --- | --- | --- |
| `/api/status`, `/api/state` | `GET` | USB connection pill, serial-masked cameras, `needs_setup` & path-free workspace readiness, watch summary, tool availability |
| `/api/setup/check-bodydata` | `POST` | Validates local `BODYDATA.DAT` size (`1,139,929,560 B`) and optional SHA-256 (rejects traversal/symlinks; requires `X-Hub-Token`) |
| `/api/setup/run` | `POST` | Launches `setup_workspace.py --bodydata ... --profile all` via `shell=False` into the SSE live job runner (`X-Hub-Token`) |
| `/api/profile/watch/status`, `/start`, `/stop` | `GET` / `POST` | Live Battery-Swap Auto-Restore Watch daemon (`X-Hub-Token` on POST) |
| `/api/profile/status`, `/api/auto-restore`, `/api/profile/sync-sd` | `GET` / `POST` | 100% volatile `PROFILE.JSON` status & bidirectional SD `/PRIVATE/CINEMALAB/PROFILE.JSON` sync (`X-Hub-Token` on POST) |
| `/api/presets`, `/api/safety` | `GET` | Presets, capture modes, FF 60p / All-FPS / S&Q 240p engines, 53-module catalog & safety manifest |
| `/api/plan`, `/api/command` | `GET` / `POST` | Validates config and returns ordered steps, Wake-Heal / Lab Wake-Heal state, warnings & CLI commands |
| `/api/luts/recipes`, `/generate`, `/preview-grid`, `/forge-compile`, `/forge-push` | `GET` / `POST` | Spectral LUT Lab 17-recipe catalog (11 cinema + 6 Wratten B&W / Zone I–X / RAW Headroom), Look Forge & 1-click HW push |
| `/api/still-to-lut` | `POST` | Pure-stdlib Movie-Still → 33³ `.cube` + 48,128 B Sony IPSX + 6-swatch OKLab palette (`X-Hub-Token`) |
| `/api/lut-lab/sooc-recipes`, `/compile`, `/push` | `GET` / `POST` | Beat-Fuji & Melanin SOOC Recipe Studio: 12 film & Melanin recipes → 33³ `.cube` + 48,128 B IPSX `.bin` + RAM Slot 1–16 push (`X-Hub-Token` on POST) |
| `/api/post-bridge/media-organizer/preview`, `/organize` | `POST` | Clean `Photos/` & `Videos/` SD Card Organizer — dry-run preview & atomic SHA-256 copy, strictly read-only on source SD (`X-Hub-Token`) |
| `/api/post/production-report`, `/api/post/vfx-export` | `POST` | Wave 32 1-click HTML/ALE/CSV Production Camera Report + Nuke `.chan` / Blender 4.x `.py` VFX camera exporter (`X-Hub-Token`) |
| `/api/post-bridge/demo`, `/scan`, `/export`, `/cdng-validate`, `/cdng-package` | `GET` / `POST` | Read-only `_SLATE.JSON` + Sony `M01.XML` scan, Resolve/ALE/EDL/FCPXML/Gyroflow export & CinemaDNG 1.4 (`X-Hub-Token` on POST) |
| `/api/mlut/inspect`, `/api/mlut/push`, `/api/push-mlut` | `POST` | Parses 17³/33³ `.cube` LUT and runs dry-run or live USB push to IPSX Slot 1–16 (`X-Hub-Token` on push) |
| `/api/doctor/analyze`, `/export-bundle`, `/export-zip`, `/thermal-demo`, `/thermal-chart` | `GET` / `POST` | Forensics Doctor (13 fault signatures, zero-PII JSON & Diagnostics ZIP export) & Thermal Black-Box SVG chart (`X-Hub-Token` on POST) |
| `/api/qr/generate` | `POST` | Zero-dependency ISO/IEC 18004 QR SVG generator for Optical QR Sync (`!T` timecode, `!S` slate, `!C` preset; `X-Hub-Token`) |
| `/api/jobs`, `/api/jobs/<id>`, `/api/jobs/<id>/stream` | `POST` / `GET` | Starts jobs (`X-Hub-Token`), inspects snapshots, and streams live SSE (`log`, `progress`, `done`) |
| `/api/screen-grab/latest`, `/api/screen-grab/meta` | `GET` | Latest captured `640x480` PNG frame & metadata |

## One-Click Standalone Packaging

Pre-built standalone binaries are published automatically via GitHub Releases (`release-studio-hub.yml`) with verified `SHA256SUMS.txt`. Zero proprietary Sony binaries are ever bundled into packaged executables.

Build locally (pass `-OutDir` / `OUT_DIR` to keep the source tree completely clean):

- **Windows:** `.\build_windows.ps1 -OutDir <out_dir>` → `<out_dir>\dist\a7cii-studio-hub-windows-x64.exe`
- **macOS:** `OUT_DIR=<out_dir> ./build_macos.sh` → `<out_dir>/dist/Project-a7CII-Studio-Hub.app`
- **Linux:** `OUT_DIR=<out_dir> ./build_linux.sh` → `<out_dir>/dist/a7cii-studio-hub-linux-x64`

## Automated Verification

```bash
python -B test_studio_hub.py
```
