# Project a7C II — Cinema Lab Studio Hub

A zero-external-dependency local desktop Mod Manager & App Installer for the **Sony a7C II (`ILCE-7CM2`, Ver. 2.01)** open-source volatile RAM Cinema Lab research suite.

## Safety & Clean-Room Architecture

- **0 Bytes Written to NAND / Flash:** Never writes to `/usr/data`, camera firmware partitions, or persistent flash.
- **0 Bytes Written to NVRAM:** All modules — including **4/16-Shot Pixel Shift Multi Shooting** and **16-Slot 3D MLUTs** — execute purely in volatile LPDDR4 RAM.
- **0 Paid Sony Commercial License Bypasses:** Strictly excludes Sony commercial licenses.
- **Instant Factory Restore:** Pulling the battery for 10–15 seconds returns the camera to 100% stock.
- **Loopback-Only Security:** Binds strictly to `127.0.0.1`, protects all mutating endpoints with a per-session random `X-Hub-Token` + loopback `Origin` check, builds strictly allowlisted CLI arguments, and invokes subprocesses with `shell=False`.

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
- `--no-open` — Start the server headlessly without opening a window.
- `A7CII_MOD_ROOT=/path/to/project-a7cii` — Point Studio Hub at your local `tools/apply_a7cii_suite.py` checkout if launched from another directory.

## Key Capabilities

1. **Live Top Bar & Camera Connection Polling:**
   - Auto-polls Sony USB states: `054C:0E8A` (Mass Storage Ready), `054C:0336` (Service Mode), `054C:096F` (Replug Recovery), or `Offline Simulation · 0 USB`.
   - Instant **NTSC (24p/60p) ↔ PAL (25p/50p)** region switch that re-syncs HEVC flags, sensor rasters, Wake-Heal pools, and CLI commands.
2. **Modular Mod Configurator & Presets:**
   - Profiles: **Cinema Flagship (Recommended)**, **Gate 1 Proven Baseline**, **Menus & Tools Only**, and **Custom Build**.
   - Categorized interactive toggles across **Sensor & Video**, **Cinema Ergonomics**, **Monitoring & Optics**, and **Color & Stills** (including **Zero-NVRAM 4/16-Shot Pixel Shift**) with automatic dependency & conflict resolution.
3. **Proven "No Battery Pull" Wake-Heal Toggle (default ON; `--no-wake-heal` opt-out):**
   - Dedicated toggle for **Silicon-Proven RAM-Only Suspend-to-RAM CP Wake-Heal** (`911 ms`, `92/92` spans, `0` errors), enabled by default on eligible Flagship NTSC/PAL builds.
   - Keeps Open Gate, FF 4K 60p, Anamorphic De-Squeeze, Cine EI, and XPAN alive across Power OFF→ON and Auto-Sleep without writing to NAND or pulling the battery — or toggle OFF (`--no-wake-heal`) for classic cold-boot reset behavior.
4. **One-Click Action Deck & Synced CLI Box:**
   - **Apply Suite (1-Session USB)** with pre-flight confirmation modal, **Run Offline Selftest (0 USB)**, **Safe Put-Back (Restore Stock RAM)**, **Read-Only Telemetry Check (0 RAM Writes)**, and **640×480 Live Camera Screen Grabber**.
   - Live SSE streaming progress bar + colorized terminal log + copy-ready PowerShell / POSIX CLI command box synced to every UI switch.
5. **Drag-and-Drop `.cube` 3D MLUT USB Pusher:**
   - Parses 17³ and 33³ Adobe `.cube` files, renders a neutral-ramp tone preview strip, lets you choose volatile RAM slots `01..16`, and runs offline dry-run verification or single-shot USB push via `push_mlut_cube.py`.

## REST & SSE API

| Endpoint | Method | Purpose |
| --- | --- | --- |
| `/api/status` | `GET` | USB camera connection pill, serial-masked camera list, tool availability & driver notice |
| `/api/presets` | `GET` | Presets, capture modes, FF 60p engines, and categorized module catalog |
| `/api/safety` | `GET` | 0-NAND/0-NVRAM guarantees, pre-flight checklist, and OS USB driver guide |
| `/api/plan` | `GET` / `POST` | Validates config and returns ordered steps, CPU breakdown, Wake-Heal state & warnings |
| `/api/command` | `GET` / `POST` | Generates exact allowlisted PowerShell & POSIX CLI commands synced with UI state |
| `/api/mlut/inspect` | `POST` | Parses 17³/33³ `.cube` LUT, validates IPSX target size, returns preview swatches |
| `/api/mlut/push` | `POST` | Runs `push_mlut_cube.py` dry-run or live USB push (requires `X-Hub-Token`) |
| `/api/jobs` | `POST` | Starts selftest, apply, telemetry, put-back, or screen-grab job (requires `X-Hub-Token`) |
| `/api/jobs/<id>` | `GET` | Job snapshot with logs, progress & parsed L36 telemetry table |
| `/api/jobs/<id>/stream` | `GET` | Live Server-Sent Events (`log`, `progress`, `done`) |
| `/api/screen-grab/latest` | `GET` | Latest captured `640x480` PNG frame |

## Desktop Packaging

Zero proprietary binaries are ever bundled into packaged executables:

- **Windows:** `.\build_windows.ps1` → `dist\a7cii-studio-hub.exe`
- **macOS:** `./build_macos.sh` → `dist/Project-a7CII-Studio-Hub.app`

## Automated Verification

```bash
python -B test_studio_hub.py
```

Tests all REST & SSE endpoints, conflict guards, NTSC/PAL Wave 25 plan counts (49/48/50/51/41 steps, 33 modules + opt-in `--tune-grain`), Proven Wake-Heal default-ON / `--no-wake-heal` opt-out toggling, `.cube` parsing, PNG screen-grab rendering, CSRF/origin security boundaries, and a strict clean-room 0-leak audit across every file in this directory.
