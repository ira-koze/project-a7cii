# Project a7C II — Cinema Lab Studio Hub (`v30.0`)

A zero-external-dependency local desktop Production Command Center & Mod Manager for the **Sony a7C II (`ILCE-7CM2`, Ver. 2.01)** open-source volatile RAM Cinema Lab research suite.

## Safety & Clean-Room Architecture

- **0 Bytes Written to NAND / Flash:** Never writes to `/usr/data`, camera firmware partitions, or persistent flash.
- **0 Bytes Written to NVRAM:** All modules — including **Continuity Ghost / Spot IRE**, **14-Bit RAW NR + CinemaDNG 1.4**, **4/16-Shot Pixel Shift**, **Live Film FX**, and **16-Slot 3D MLUTs** — execute purely in volatile LPDDR4 RAM.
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

## Key Capabilities (`v30.0`)

1. **First-Run Visual 1-Click `BODYDATA.DAT` Setup Wizard (Zero-Terminal Onboarding):**
   - Automatically detects workspace readiness (`needs_setup`, `helpers_built`, `helpers_expected: 260`, `expected_bodydata_sha256`) on launch.
   - Pre-checks Sony Ver. 2.01 `BODYDATA.DAT` (`1,139,929,560 B` / SHA-256) and streams `tools/setup_workspace.py --profile all` live via SSE straight into the Setup Card + Activity Drawer — collapses into a calm green `"Workspace Ready (260 verified modules)"` pill once complete.
2. **Live Zero-Click Battery-Swap Auto-Restore Watch Daemon:**
   - Background USB watch daemon powered by `tools/sd_profile_sync.py` with anti-loop session locking, disconnect debounce, offline `--selftest` preflight, `054C:096F` stuck-PID protection, active-job mutex compliance, and clean server-exit shutdown (`0 NAND writes · 0% brick risk`).
3. **60fps Real-Time Browser Director's Monitor & 3D LUT Studio:**
   - Live Video Source Switcher: **Test Chart (S-Log3)** | **Upload Still** | **Live Camera (USB-C UVC / HDMI Capture via WebRTC `getUserMedia`)** with clean `track.stop()` release on source/tab switch.
   - Side-by-side Real-Time Browser Cinema Scopes (`Off` | `Luma Waveform` | `RGB Parade` | `Vectorscope` | `EL Zone False Color`) + live Center Spot IRE / S-Log3 Stop HUD.
   - **Anamorphic De-Squeeze Selector (`1.0×` | `1.33×` | `1.5×` | `1.6×` | `1.8×` | `2.0×`)** adjusting monitor aspect ratio live.
   - **Continuity Ghost / Onion-Skin Reference Grab** (`Off` | `Onion 40%` | `Split Wipe` | `Edge Diff`) + all 11 Spectral LUT recipes, custom `.cube` live preview, `17³`/`33³`/`65³` export, and 1-click push to Camera HW IPSX Slot `1–16`.
4. **1-Click 14-Bit CinemaDNG 1.4 Packager & Verifier in Post Bridge:**
   - Validates any `/DCIM/104CDNG/C0001` sequence (31 DNG 1.4 tags, SMPTE ST 12-1 BCD TC continuity, 14-bit pixel ceiling, sidecar integrity) and packages uncompressed 14-bit `.ARW` bursts + optional `SLATE.JSON` into Resolve-ready CinemaDNG 1.4 + `.edl` + `.csv` with automatic serial redaction (0 PII).
5. **Modular Configurator (`v30.0`, 37 Modules + Unified All-FPS Open Gate + Lab Wake-Heal):**
   - Adds **`ghost_overlay`** (`--no-ghost-overlay`, `G02 #15`, 28 Cinema Lab tools across 2 overflow-safe groups) and **`--lab-allfps`** (**Unified All-FPS Open Gate 24p/30p/60p/120p**) with default-ON **Universal Lab Wake-Heal** (opt-out via `--no-wake-heal`; `--lab-wake-heal` also accepted as an explicit alias).
   - Flagship NTSC/PAL: `53` steps Wake-Heal ON / `52` with `--no-wake-heal` / `54` with `--imola-master` / `56` with `--imola-master --bt-mic` / `55` with `--af-spot --no-wake-heal`; `--mode menus-only --lab-allfps`: `47` steps with Lab Wake-Heal (`46` with `--no-wake-heal`); other Lab Wake-Heal modes (`--lab-og30p-4k`, `--lab-scope30p-12b`, `--lab-og1080-120p`, `--lab-og1080-hfr`, `--pal --lab-gate3-pal50`): `46` steps with Lab Wake-Heal (`45` with `--no-wake-heal`); `--telemetry all`: `24` read-only L36 checks.

## REST & SSE API

| Endpoint | Method | Purpose |
| --- | --- | --- |
| `/api/status`, `/api/state` | `GET` | USB connection pill, serial-masked cameras, `needs_setup` & path-free workspace readiness, watch summary, tool availability |
| `/api/setup/check-bodydata` | `POST` | Validates local `BODYDATA.DAT` size (`1,139,929,560 B`) and optional SHA-256 (rejects traversal/symlinks; requires `X-Hub-Token`) |
| `/api/setup/run` | `POST` | Launches `setup_workspace.py --bodydata ... --profile all` via `shell=False` into the SSE live job runner (`X-Hub-Token`) |
| `/api/profile/watch/status` | `GET` | Live Auto-Restore Watch daemon state (`watching`, `last_event`, `restores_count`, `saved_profile_summary`, `nand_writes: 0`) |
| `/api/profile/watch/start`, `/api/profile/watch/stop` | `POST` | Starts or cleanly stops the background Battery-Swap Auto-Restore Watch thread (`X-Hub-Token`) |
| `/api/profile/status`, `/api/auto-restore`, `/api/profile/sync-sd` | `GET` / `POST` | 100% volatile `PROFILE.JSON` status & bidirectional SD `/PRIVATE/CINEMALAB/PROFILE.JSON` sync (`X-Hub-Token` on POST) |
| `/api/presets`, `/api/safety` | `GET` | Presets, capture modes, Unified All-FPS & FF 60p engines, 37-module catalog & safety manifest |
| `/api/plan`, `/api/command` | `GET` / `POST` | Validates config and returns ordered steps, Wake-Heal / Lab Wake-Heal state, warnings & CLI commands |
| `/api/luts/recipes`, `/api/luts/generate`, `/api/luts/preview-grid` | `GET` / `POST` | Spectral LUT Lab 11-recipe catalog, `17³`/`33³`/`65³` `.cube` synthesis & `17³` Q16 preview grid |
| `/api/post-bridge/demo`, `/scan`, `/export` | `GET` / `POST` | Read-only `_SLATE.JSON` + Sony `M01.XML` scan & DaVinci CSV / Avid ALE / CMX 3600 EDL / Gyroflow export (`X-Hub-Token` on POST) |
| `/api/post-bridge/cdng-validate`, `/cdng-package` | `POST` | Validates `/DCIM/104CDNG/C0001` CinemaDNG 1.4 sequences or packages 14-bit `.ARW` bursts + `SLATE.JSON` (0 PII; `X-Hub-Token`) |
| `/api/mlut/inspect`, `/api/mlut/push`, `/api/push-mlut` | `POST` | Parses 17³/33³ `.cube` LUT and runs dry-run or live USB push to IPSX Slot 1–16 (`X-Hub-Token` on push) |
| `/api/doctor/analyze`, `/api/doctor/export-bundle` | `POST` | Forensics Doctor across 13 fault signatures & zero-PII redacted GitHub Issue bundle export (`X-Hub-Token`, 2 MiB cap) |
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

Tests all REST & SSE endpoints, First-Run `BODYDATA.DAT` Setup Wizard validation & SSE runner, Live Battery-Swap Auto-Restore Watch daemon (plug-in restore, anti-loop, `054C:096F` stuck-PID guard, busy mutex, clean shutdown), 14-Bit CinemaDNG 1.4 Packager & Verifier round-trip, Forensics Doctor redaction & 2 MiB caps, Spectral LUT Lab (11 recipes, 17³/33³/65³), Post Bridge scan/export, Wave 30 domain model (`APP_VERSION == "30.0"`, 37 modules incl. `ghost_overlay`, `--lab-allfps` + Universal Lab Wake-Heal, exact step counts & conflict guards), CSRF/origin/path-traversal/symlink security boundaries, and a strict clean-room 0-leak audit across every file in this directory.
