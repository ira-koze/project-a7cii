# Project a7C II — Cinema Lab Studio Hub (`v33.2`)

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

## Key Capabilities (`v33.2`)

1. **First-Run Visual 1-Click `BODYDATA.DAT` Setup Wizard (Zero-Terminal Onboarding):**
   - Automatically detects workspace readiness (`needs_setup`, `helpers_built`, `helpers_expected: 301`, `expected_bodydata_sha256`) on launch.
   - Pre-checks Sony Ver. 2.01 `BODYDATA.DAT` (`1,139,929,560 B` / SHA-256) and streams `tools/setup_workspace.py --profile all` (`82` builders / `295` helpers) live via SSE straight into the Setup Card + Activity Drawer — collapses into a calm green `"Workspace Ready (295 verified modules)"` pill once complete.
2. **1-Click "Film & Stills" Quick Mode + Live Auto-Restore Watch Daemon:**
   - Dedicated `26`-step (`~24 s`) stills-first Quick Mode with live 6-slot Creative Look Shelf (Stock / Fuji-Ricoh / Kodak-Cine), Aspect6 Stills Crop preview, Smart Proxy Auto-Gate, Hardware Cinema Control (Bokeh-Safe Hybrid Shutter + 120 Hz EVF), Native Vertical Display, and drag-and-drop `.cube` RAM push.
   - Background USB watch daemon powered by `tools/sd_profile_sync.py` (pairing with in-camera `SESSION_STATE.BIN` SD Session Snapshot) with anti-loop session locking, disconnect debounce, offline `--selftest` preflight, `054C:096F` stuck-PID protection, active-job mutex compliance, and clean server-exit shutdown (`0 NAND writes · 0% brick risk`).
3. **60fps Director's Monitor, Cinema Look Forge & Movie-Still → 48 KB IPSX LUT Cloner:**
   - Live Video Source Switcher: **Test Chart (S-Log3)** | **Upload Still** | **Live Camera (USB-C UVC / HDMI Capture via WebRTC `getUserMedia`)** with clean `track.stop()` release on source/tab switch.
   - Real-Time Browser Cinema Scopes (`Off` | `Luma Waveform` | `RGB Parade` | `Vectorscope` | `EL Zone False Color`), Anamorphic De-Squeeze (`1.0×`..`2.0×`), Continuity Ghost (`Off` | `Onion 40%` | `Split Wipe` | `Edge Diff`), and Center Spot IRE / S-Log3 Stop HUD.
   - **17 Built-In Recipes** (`11` parametric cinema/CST recipes + `6` Wave 32 Leica Monochrom Wratten B&W `#25A/#21/#8/#11`, Ansel Adams Zone System I–X, and 14-Bit RAW Highlight Headroom presets) + **Movie-Still → 48 KB IPSX LUT Cloner** (`POST /api/still-to-lut`, pure-stdlib OKLab transfer + 123° skin protection) + 1-click push to Camera HW IPSX Slot `1–16`.
4. **Post Bridge: 1-Click Production Camera Report, Blender/Nuke VFX Exporter & CinemaDNG 1.4:**
   - Generates self-contained zero-CDN dark/light print-ready HTML Camera Reports, Avid/Resolve `.ALE`, Shot-Log `.CSV`, Nuke/Houdini `.chan` tracks, and 1-click Blender 4.x `.py` camera importers pre-configured with exact Sony IMX710 gates (`35.6 × 23.8 mm`).
   - Validates any `/DCIM/104CDNG/C0001` CinemaDNG 1.4 sequence (31 tags, SMPTE ST 12-1 BCD TC, 14-bit pixels) and packages uncompressed `.ARW` bursts + `SLATE.JSON` with zero PII.
5. **Modular Configurator (`v33.2`, 46 Modules + 34 Cinema Lab Tools + Smart Proxy Auto-Gate + `--lab-sq240p` & `95.54%-FF` 120p):**
   - Includes default-ON **`proxy_autogate`** (`--no-proxy-autogate`, Wave 32.1 Smart Proxy Auto-Gate + `ExcMgr` Wake-Resume Crash Guard), **`hw_ctrl`** (`--no-hw-ctrl`, `G01 #15`: Front Physical REC Tally LED, Auto Bokeh-Safe Hybrid Shutter, Thermal LCD Auto-Dim, Force 120 Hz EVF), **`vertical_ntsc`** (`--no-vertical-ntsc`, Tab 7 G06 0-NVRAM Native Vertical Display + NTSC/PAL Wake-Resume Popup Skip), upgraded **`raw_stack`** v3 NEON (`+41.62 dB` ghost suppression), upgraded **`--lab-og1080-120p`** v2 (`95.54%-FF` NTSC / `100.00%-FF` PAL), and **`--lab-sq240p`** (`239.76p` 10× NTSC `1280×544` & `200p` 8× PAL `1280×720` V-ROI S&Q + Normal at 0 overclock + S&Q 10-bit 4:2:2).
   - Flagship NTSC/PAL: `62` steps Wake-Heal ON / `61` with `--no-wake-heal` / `65` with `--imola-master --bt-mic`; Film & Stills: `26` steps; `--mode menus-only --lab-sq240p`: `53` steps with Lab Wake-Heal (`52` with `--no-wake-heal`); `--mode menus-only --lab-allfps`: `54` steps with Lab Wake-Heal; `--telemetry all`: `30` read-only L36 checks.

## REST & SSE API

| Endpoint | Method | Purpose |
| --- | --- | --- |
| `/api/status`, `/api/state` | `GET` | USB connection pill, serial-masked cameras, `needs_setup` & path-free workspace readiness, watch summary, tool availability |
| `/api/setup/check-bodydata` | `POST` | Validates local `BODYDATA.DAT` size (`1,139,929,560 B`) and optional SHA-256 (rejects traversal/symlinks; requires `X-Hub-Token`) |
| `/api/setup/run` | `POST` | Launches `setup_workspace.py --bodydata ... --profile all` via `shell=False` into the SSE live job runner (`X-Hub-Token`) |
| `/api/profile/watch/status`, `/start`, `/stop` | `GET` / `POST` | Live Battery-Swap Auto-Restore Watch daemon (`X-Hub-Token` on POST) |
| `/api/profile/status`, `/api/auto-restore`, `/api/profile/sync-sd` | `GET` / `POST` | 100% volatile `PROFILE.JSON` status & bidirectional SD `/PRIVATE/CINEMALAB/PROFILE.JSON` sync (`X-Hub-Token` on POST) |
| `/api/presets`, `/api/safety` | `GET` | Presets, capture modes, FF 60p / All-FPS / S&Q 240p engines, 44-module catalog & safety manifest |
| `/api/plan`, `/api/command` | `GET` / `POST` | Validates config and returns ordered steps, Wake-Heal / Lab Wake-Heal state, warnings & CLI commands |
| `/api/luts/recipes`, `/generate`, `/preview-grid`, `/forge-compile`, `/forge-push` | `GET` / `POST` | Spectral LUT Lab 17-recipe catalog (11 cinema + 6 Wratten B&W / Zone I–X / RAW Headroom), Look Forge & 1-click HW push |
| `/api/still-to-lut` | `POST` | Wave 32 pure-stdlib Movie-Still → 33³ `.cube` + 48,128 B Sony IPSX + 6-swatch OKLab palette (`X-Hub-Token`) |
| `/api/post/production-report`, `/api/post/vfx-export` | `POST` | Wave 32 1-click HTML/ALE/CSV Production Camera Report + Nuke `.chan` / Blender 4.x `.py` VFX camera exporter (`X-Hub-Token`) |
| `/api/post-bridge/demo`, `/scan`, `/export`, `/cdng-validate`, `/cdng-package` | `GET` / `POST` | Read-only `_SLATE.JSON` + Sony `M01.XML` scan, Resolve/ALE/EDL/FCPXML/Gyroflow export & CinemaDNG 1.4 (`X-Hub-Token` on POST) |
| `/api/mlut/inspect`, `/api/mlut/push`, `/api/push-mlut` | `POST` | Parses 17³/33³ `.cube` LUT and runs dry-run or live USB push to IPSX Slot 1–16 (`X-Hub-Token` on push) |
| `/api/doctor/analyze`, `/export-bundle`, `/thermal-demo`, `/thermal-chart` | `GET` / `POST` | Forensics Doctor (13 fault signatures, zero-PII export) & Thermal Black-Box SVG chart (`X-Hub-Token` on POST) |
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
