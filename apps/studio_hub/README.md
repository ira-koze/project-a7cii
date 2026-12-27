[Project a7C II](../../README.md) / [Apps](../README.md)

# Studio Hub

Prepare a session on your computer, choose the tools you need and check the selection before connecting your camera. Studio Hub runs locally on Windows, macOS and Linux.

**[Download the app](../../docs/SETUP.md#1-get-the-app)** · **[First session](../../docs/SETUP.md#3-check-the-preset-offline)** · [Troubleshooting](../../docs/TROUBLESHOOTING_AND_PERSISTENCE.md)

![Studio Hub showing the three Quick Install presets](../../docs/images/studio-hub.png)

## Find your way around

| View | What to do here |
| --- | --- |
| **Quick Install** | Prepare the workspace with your original Sony 2.01 update, choose a preset and run **Verify Offline**. |
| **Custom Modules** | Filter the available tools, review conflicts and check the planned configuration. Expand technical details for the command preview. |
| **Director’s Monitor** | Start with a demo frame or a still. Compare looks, preview crop guides and inspect exposure before choosing a live input. |
| **Post Bridge** | Preview a card copy, organize clips or prepare timeline exports. Check the destination and verify your copies before reusing a card. |
| **Doctor** | Review the active job, warnings and diagnostic results. Remove private information before sharing any excerpts. |

> [!IMPORTANT]
> Only use the standard camera workflow with the Sony a7C II (ILCE-7CM2) on firmware 2.01. Check the result of the offline test first. Applying, restoring or pushing settings to a camera is a separate live action. [What persists](../../SECURITY.md#what-changes-on-the-camera)

## Run from source

From the repository root with Python 3.10 or later, run

```sh
python3 -B apps/studio_hub/launcher.py --browser
```

Use `python` on Windows. Keep the terminal open while working. The app listens on `127.0.0.1`. Opening the local interface requires only the Python standard library. [Preparing a workspace](../../docs/BUILD.md) may need additional tools.

<details>
<summary>Launcher options and USB permissions</summary>

- `--port 8765` sets the local port. A value of `0` picks a free one.
- `--browser` opens the system browser. Without it, the launcher can use an installed `pywebview` window.
- `--no-open` or `--no-browser` starts the server without opening a window.
- `A7CII_MOD_ROOT` selects the local project workspace.

On macOS, launch as your regular user (never with `sudo`). When launched from Terminal, live USB actions can elevate via controlling-TTY `sudo -k -H` to preserve macOS TCC USB access while keeping Studio Hub unprivileged; without a TTY (for example, a standalone `.app`), Studio Hub falls back to `osascript` and provides Terminal guidance if macOS TCC blocks interface access.

The server checks the session token and loopback origin for sensitive requests. Never share tokens, USB identifiers or paths from session logs.

</details>

<details>
<summary>Local API and event streams</summary>

| Endpoint | Method | Purpose |
| --- | --- | --- |
| `/api/status`, `/api/state` | `GET` | USB connection pill, serial-masked cameras, `needs_setup` & path-free workspace readiness, watch summary, tool availability |
| `/api/setup/check-bodydata` | `POST` | Validates local `BODYDATA.DAT` size (`1,139,929,560 B`) and optional SHA-256 (rejects traversal/symlinks; requires `X-Hub-Token`) |
| `/api/setup/run` | `POST` | Launches `setup_workspace.py --bodydata ... --profile all` via `shell=False` into the SSE live job runner (`X-Hub-Token`) |
| `/api/profile/watch/status`, `/start`, `/stop` | `GET` / `POST` | Live Battery-Swap Auto-Restore Watch daemon (`X-Hub-Token` on POST) |
| `/api/profile/status`, `/api/auto-restore`, `/api/profile/sync-sd` | `GET` / `POST` | Local profile status and bidirectional SD `/PRIVATE/CINEMALAB/PROFILE.JSON` sync (`X-Hub-Token` on POST) |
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
| `/api/pilot-ap/status`, `/unlock`, `/lock`, `/action` | `GET` / `POST` | Optional Pilot-AP vault inside Safety & Disclaimer (2-step risk confirmation; offline build, tests and SD staging only) |

</details>

<details>
<summary>Package and test the desktop app</summary>

From `apps/studio_hub/`, choose an output directory outside the source tree.

- Windows PowerShell · `.\build_windows.ps1 -OutDir <out_dir>`
- macOS · `OUT_DIR=<out_dir> ./build_macos.sh`
- Linux · `OUT_DIR=<out_dir> ./build_linux.sh`

Run `python3 -B test_studio_hub.py` in this directory to check the server, interface and session planning. The [release workflow](../../.github/workflows/release-studio-hub.yml) packages the desktop downloads and their SHA-256 checksums. Sony firmware is never bundled.

</details>
