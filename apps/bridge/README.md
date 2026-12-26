[Project a7C II](../../README.md) / [Apps](../README.md)

# Director’s Remote

Use a phone or tablet to control a session from a browser. A computer or Raspberry Pi runs the bridge and handles USB. The host needs a [prepared workspace](../../docs/BUILD.md) for camera operations.

**Phone browser → private Wi-Fi → bridge host → USB-C → Sony a7C II**

> [!WARNING]
> The bridge uses local HTTP. Pair only on a trusted private network. Anyone with network access and your pairing token can control the session. Never share the pairing URL, post the QR code or expose the bridge to the internet.

## Start on the host

From the repository root, run this command for access on the same computer. Use `python` on Windows.

```sh
python3 -B apps/bridge/bridge_server.py
```

Open [the local remote](http://127.0.0.1:8742/remote) on that computer. Leave the terminal open. The default address accepts only local connections.

## Use another device

1. Stop the local server with **Ctrl+C**. Join the host and phone to the same trusted network.
2. Start the bridge with `python3 -B apps/bridge/bridge_server.py --lan --port 8742`.
3. Open the printed remote address in Safari or Chrome on the phone. Enter the pairing token in the pairing screen. Keep it out of browser address bars and screenshots.
4. Check the selected preset and run the simulated check first. Review [setup and recovery](../../docs/SETUP.md) before any live operation.
5. When the job is finished, lock the remote and stop the bridge if you no longer need it.

<details>
<summary>Host options and Raspberry Pi</summary>

- A Raspberry Pi Zero 2 W needs its own power source. Connect the camera to its USB data port.
- Review [the Pi installer](install_pi_dongle.sh) before using it. It installs a service and stores a persistent pairing token on the host. Keep that file private.
- The `--sd-root` and `--vitals-dir` options point to a mounted card or a directory containing saved camera reports.
- The [iPhone and iPad app](../ios-companion/) is an alternative to the browser interface.

</details>

<details>
<summary>Session security and API reference</summary>

LAN clients authenticate with a token. The browser keeps it in session storage. The server restricts commands, rate-limits failed authentication and accepts one USB job at a time. Authentication does not encrypt network traffic.

| Method & Path | Auth | Purpose |
| --- | :---: | --- |
| `GET /`, `GET /remote` | Public shell | Mobile-first zero-CDN Wireless Director's Remote Web UI (LAN Pairing Gate enforced on non-loopback binds) |
| `GET /static/*` | Public asset | Strict traversal/symlink-protected `remote.css` and `remote.js` |
| `GET /health` | None | Minimal liveness check (`ok`, `bridge_version`, `suite_version`) |
| `GET /api/status` | Token | Bridge status + live USB camera list (`054C:0E8A` / `054C:0336`) |
| `GET /api/modes` | Token | Mode & modular toggle catalog from `loader_model.py` |
| `GET /api/remote/presets` | Token | Synced `v43.0` curated presets + full allowlisted flag & module catalog |
| `GET /api/remote/luts` | Token | 11 Spectral Cinema LUTs + HW slot `1..16` metadata |
| `POST /api/remote/lut-push` | Token | Push stock LUT or uploaded `.cube` (`<= 2 MB`) to RAM slot `1..16` (`shell=False`) |
| `GET /api/remote/vitals` | Token | Sanitized `VITALS_REPORT.JSON` / `THERMAL_LOG.CSV` summary or standby state (`0` PII) |
| `GET / POST /api/remote/watch` | Token | Read or toggle live Auto-Restore Watch (`--watch-auto-restore`) state |
| `GET / POST /api/remote/slate` | Token | Read or save Digital Slate (`roll`, `scene`, `take`, `lens`) |
| `GET /api/remote/screen-grab/latest` | Token | Latest `640×480` PNG viewfinder frame (`image/png`) |
| `GET /api/remote/screen-grab/meta` | Token | Viewfinder frame dimensions, source & timestamp |
| `POST /api/remote/screen-grab` | Token | Trigger live USB or offline preview `640×480` grab (`202 Accepted`) |
| `POST /api/remote/telemetry` | Token | Launch read-only telemetry probe (`202 Accepted`) |
| `POST /api/remote/putback` | Token | Verify or run Safe Put-Back (`202 Accepted`) |
| `GET / POST /api/auto-restore` | Token | Legacy iOS Companion auto-restore status / toggle |
| `GET / POST /api/profile` | Token | Load or save SHA-256-verified volatile RAM `PROFILE.JSON` |
| `POST /api/plan` | Token | Validate-only dry plan (`v43.0` modes, modules & Frontier flags) |
| `POST /api/jobs` | Token | Validate & launch `selftest` / `go` / `dry-run` (`202` / `400` / `409`) |
| `GET /api/jobs/<id>` | Token | Job snapshot (status, step, total_steps, exit_code, lines, warnings) |
| `GET /api/jobs/<id>/events` | Token | Real-time SSE stream (`event: log`, `event: progress`, `event: done`) |
| `POST /api/jobs/<id>/cancel` | Token | Terminate active subprocess cleanly |

</details>

## Run the checks

```sh
python3 -B -m unittest discover -s apps/bridge -p "test_*.py"
```

[Connection guide](../../docs/CROSS_PLATFORM_APPS.md) · [Troubleshooting](../../docs/TROUBLESHOOTING_AND_PERSISTENCE.md) · [Security](../../SECURITY.md)
