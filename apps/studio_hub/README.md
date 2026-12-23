# Project a7C II — Cinema Lab Studio Hub (`v29.0`)

A zero-external-dependency local desktop Mod Manager & App Installer for the **Sony a7C II (`ILCE-7CM2`, Ver. 2.01)** open-source volatile RAM Cinema Lab research suite.

## Safety & Clean-Room Architecture

- **0 Bytes Written to NAND / Flash:** Never writes to `/usr/data`, camera firmware partitions, or persistent flash.
- **0 Bytes Written to NVRAM:** All modules — including **4/16-Shot Pixel Shift Multi Shooting**, **Live Film FX**, and **16-Slot 3D MLUTs** — execute purely in volatile LPDDR4 RAM.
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
- `--no-open` / `--no-browser` — Start the server headlessly without opening a window.
- `A7CII_MOD_ROOT=/path/to/project-a7cii` — Point Studio Hub at your local `tools/apply_a7cii_suite.py` checkout if launched from another directory.

## Key Capabilities (`v29.0`)

1. **Calm 5-View Dark-Cinema Interface, Workspace Readiness & USB Auto-Restore:**
   - Dedicated views: **Quick Install**, **Custom Modules**, **LUT Lab**, **Post Bridge**, and **Doctor** (plus Safety & Disclaimer).
   - Auto-polls Sony USB states (`054C:0E8A`, `054C:0336`, `054C:096F`, `Offline Sim`) and syncs `PROFILE.JSON` (`0 NAND`) for USB Auto-Restore after battery swaps.
   - **First-Run Workspace Setup Card** verifies upstream tools and compiled `.so` helpers (`250/250` pins) without exposing host paths.
2. **Modular Mod Configurator & Presets (36 Default-ON Toggles + Wave 29 Zero-Leak & CinemaDNG Lab Modes):**
   - Upgrades **`raw_stack_c2_v1` v2** with **Row #5 `CinemaDNG Seq (14b)`** (`/DCIM/104CDNG/`, 31 DNG 1.4 tags + SMPTE BCD TC), rebuilds `scope_osd` & `ff60p_menu` on dead-owner `0x5AB4B08` (`0` live stock-menu leaks), fixes `og30p_4k`/`scope30p_12b`/`og1080_120p`/`og1080_hfr` (`fr=8/9`, `rec_ff+6=0x101b`, `orig_dp[0x0c]`, live `evffill`), and preserves the overflow-safe **2-Group Cinema Lab Hub** (`G01` 13 + `G02` 14 = 27 tools, `<= 18`).
3. **Proven "No Battery Pull" Wake-Heal Toggle (default ON; `--no-wake-heal` opt-out):**
   - `52` steps Flagship NTSC/PAL ON / `51` with `--no-wake-heal` / `53` with `--imola-master` / `55` with `--imola-master --bt-mic` / `54` with `--af-spot --no-wake-heal`.
4. **Live Canvas Spectral LUT Lab (`v28.0`, 11 Recipes, `17³`/`33³`/`65³`) & Post Bridge:**
   - Real-time 6-tetrahedron Canvas LUT grading + split-wipe + live mini RGB Parade scope + 1-click USB push to IPSX Slot `01..16`.
   - **Post Bridge:** Read-only scan of `_SLATE.JSON` + Sony `M01.XML` exporting DaVinci Resolve `.csv`, Avid `.ale`, CMX 3600 `.edl`, and Gyroflow `.json`.
5. **Forensics Doctor (13 Signatures) & Read-Only L36 Telemetry (23 Checks):**
   - Includes Signature #13 (`PREFLIGHT_SITE_MISMATCH`) and zero-PII redacted GitHub Issue diagnostic bundle export.

## REST & SSE API

| Endpoint | Method | Purpose |
| --- | --- | --- |
| `/api/status`, `/api/state` | `GET` | USB camera connection pill, serial-masked camera list, path-free workspace readiness, tool availability & driver notice |
| `/api/presets` | `GET` | Presets, capture modes, FF 60p / 30p engines, and categorized 35-module catalog |
| `/api/safety` | `GET` | 0-NAND/0-NVRAM guarantees, pre-flight checklist, and OS USB driver guide |
| `/api/plan` | `GET` / `POST` | Validates config and returns ordered steps, CPU breakdown, Wake-Heal state & warnings |
| `/api/command` | `GET` / `POST` | Generates exact allowlisted PowerShell & POSIX CLI commands synced with UI state |
| `/api/luts/recipes`, `/api/lut-lab/recipes` | `GET` | Spectral LUT Lab `v28.0` 11-recipe catalog & parameter bounds |
| `/api/luts/generate`, `/api/lut-lab/generate` | `POST` | Synthesizes custom parametric `17³`/`33³`/`65³` `.cube` LUT + neutral preview swatches |
| `/api/luts/preview-grid`, `/api/lut-lab/preview-grid` | `POST` | Fast `17³` quantized Q16 RGB grid for Canvas sync |
| `/api/post-bridge/demo` | `GET` | Offline Open Gate + Anamorphic Post Bridge demo (`?format=csv\|ale\|edl\|gyroflow_json`) |
| `/api/post-bridge/scan`, `/api/post-bridge/export` | `POST` | Read-only `_SLATE.JSON` + Sony `M01.XML` scan & Resolve/ALE/EDL/Gyroflow export (`X-Hub-Token`) |
| `/api/profile/status`, `/api/auto-restore` | `GET` / `POST` | 100% volatile `PROFILE.JSON` status & USB Auto-Restore toggle (`X-Hub-Token` on POST) |
| `/api/profile/sync-sd` | `POST` | Bidirectional SD `/PRIVATE/CINEMALAB/PROFILE.JSON` sync (`X-Hub-Token`) |
| `/api/mlut/inspect` | `POST` | Parses 17³/33³ `.cube` LUT, validates IPSX target size, returns preview swatches |
| `/api/mlut/push`, `/api/push-mlut` | `POST` | Runs `push_mlut_cube.py` dry-run or live USB push (requires `X-Hub-Token`) |
| `/api/doctor/analyze` | `POST` | Analyzes uploaded/pasted/job logs across 13 fault signatures with PII redaction (requires `X-Hub-Token`, 2 MiB cap) |
| `/api/doctor/export-bundle` | `POST` | Exports unconditionally PII-redacted Markdown + JSON GitHub Issue bundle (requires `X-Hub-Token`) |
| `/api/jobs` | `POST` | Starts selftest, apply, telemetry, put-back, screen-grab, or workspace check job (requires `X-Hub-Token`) |
| `/api/jobs/<id>` | `GET` | Job snapshot with logs, progress & parsed L36 telemetry table |
| `/api/jobs/<id>/stream` | `GET` | Live Server-Sent Events (`log`, `progress`, `done`) |
| `/api/screen-grab/latest` | `GET` | Latest captured `640x480` PNG frame |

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

Tests all REST & SSE endpoints, Forensics Doctor redaction & 2 MiB caps, Spectral LUT Lab v28.0 (11 recipes, 17³/33³/65³, preview-grid), Post Bridge scan/export, SD Profile Auto-Restore, path-free workspace readiness, conflict guards, NTSC/PAL Wave 28 plan counts (`52`/`51`/`53`/`54`/`55`/`44`/`40`/`48`/`1` steps, `36` modules including `raw_stack` + opt-in `--lab-og1080-120p`, `--imola-master`, `--bt-mic`, `--lab-og30p-4k`, `--lab-scope30p-12b` & `--af-spot`), `23` L36 telemetry checks, Proven Wake-Heal default-ON / `--no-wake-heal` opt-out toggling, `.cube` parsing, PNG screen-grab rendering, CSRF/origin security boundaries, and a strict clean-room 0-leak audit across every file in this directory.
