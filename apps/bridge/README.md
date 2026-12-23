# Sony a7C II Local Wi-Fi USB Bridge (`v3.0.0` · `apps/bridge/`)

A lightweight, pure-stdlib Python HTTP+JSON + Server-Sent Events (SSE) bridge (`BRIDGE_VERSION = "3.0.0"`, full `v30.0` schema parity with 37 modular toggles incl. Continuity Ghost / Spot IRE `G02 #15`, 14-Bit RAW Stack NR + CinemaDNG 1.4, 2-Group 28-Tool Cinema Lab, Proven `911 ms` Wake-Heal & Universal Lab Wake-Heal, `--lab-allfps`, `--lab-ff60p-2f`, `--lab-og1080-120p`, `--imola-master`, relocated `--bt-mic`, `--lab-og30p-4k`, `--lab-scope30p-12b`, `--af-spot`, Silicon Lab modes, and **100% Volatile RAM SD Session Auto-Restore** via `--auto-restore` / `--watch-auto-restore`) that lets the native **iOS / iPadOS SwiftUI Companion App** ([`apps/ios-companion/`](../ios-companion/)) safely control [`tools/apply_a7cii_suite.py`](../../tools/apply_a7cii_suite.py) on a host physically connected to the camera via USB-C:
- **macOS** laptop
- **Windows** laptop
- **$15 Pocket Raspberry Pi Zero 2 W** powered by a tiny USB-C power bank in your camera bag (connected to your iPhone's Personal Hotspot!)

---

## Security Model

1. **Localhost by Default:** Binds strictly to `127.0.0.1:8742`. Network exposure requires passing `--lan` explicitly (use ONLY on a private hotspot or trusted local Wi-Fi — never expose to the public internet).
2. **Per-Session 256-bit Bearer Token:** Every `/api/*` request requires `Authorization: Bearer <token>`, compared using constant-time `hmac.compare_digest`. Tokens are never passed in URL query strings.
3. **Strict Flag Allowlist (Zero Shell Injection):** Requests are validated against [`loader_model.py`](../desktop/loader_model.py) (`plan_from_dict` + `build_cli_args`). Unknown fields, shell metacharacters, invalid modes, and non-64-hex `--clear-result` values are rejected with `400 Bad Request`. Subprocesses always run with `shell=False`.
4. **Body Guard & Single-Job Lock:** Rejects payloads over 16 KiB (`413 Payload Too Large`) and refuses overlapping USB runs (`409 Conflict`).

---

## Running the Bridge

### Local Testing (Loopback Only)
```bash
python3 -B apps/bridge/bridge_server.py
```

### Field / Hotspot Mode (iPhone or iPad Pairing)
```bash
# macOS / Linux (use sudo if live USB apply needs libusb kernel driver detach)
sudo python3 -B apps/bridge/bridge_server.py --lan --port 8742

# Windows PowerShell
python -B apps/bridge/bridge_server.py --lan --port 8742
```

On startup, the bridge prints your one-time **Bearer Token** and **`a7cii-bridge://`** pairing URI:
```text
Bearer Token : <random-session-token>
Pairing URI  : a7cii-bridge://192.168.1.42:8742?token=<random-session-token>
```
Paste or scan that URI in the SwiftUI iOS Companion App to connect.

---

## Pocket Raspberry Pi Zero 2 W Field Setup (~$15)

1. Flash **Raspberry Pi OS Lite (64-bit)** and install `libusb-1.0-0` + `python3` + `pyusb`.
2. Configure the Pi's Wi-Fi (`nmcli` / `wpa_supplicant`) to auto-join your **iPhone Personal Hotspot**.
3. Place your offline-built local `sony-a7cii-feature-research` & `helper_c2/` workspace on the Pi SD card and create `/etc/systemd/system/a7cii-bridge.service`:
   ```ini
   [Unit]
   Description=Sony a7C II Local USB Bridge
   After=network-online.target

   [Service]
   Type=simple
   WorkingDirectory=/opt/sony-a7cii-feature-research
   ExecStart=/usr/bin/python3 -B /opt/sony-a7cii-feature-research/apps/bridge/bridge_server.py --lan --port 8742 --auto-restore --auto-restore-cooldown 60
   Restart=on-failure

   [Install]
   WantedBy=multi-user.target
   ```
4. Plug the Pi's USB-OTG data port into the a7C II, turn on your iPhone Personal Hotspot, open the iOS Companion App, and apply your Open Gate / Cinema Suite in ~20 seconds from anywhere!

---

## API Reference

| Method & Path | Auth | Purpose |
| --- | :---: | --- |
| `GET /health` | None | Minimal liveness check (`{"ok": true, "bridge_version": "..."}`) |
| `GET /api/status` | Bearer | Bridge status + live USB camera list (`054C:0E8A` / `054C:0336`) |
| `GET /api/modes` | Bearer | Full `v30.0` mode & 37-module catalog from `loader_model.py` |
| `GET /api/auto-restore` | Bearer | Auto-restore watcher status (`enabled`, `state`, `cooldown_remaining_sec`, `volatile_ram_only: true`, `nand_writes: 0`) |
| `POST /api/auto-restore` | Bearer | Live toggle (`{"enabled": true|false, "cooldown_sec": 60}`) without restarting bridge |
| `GET /api/profile` | Bearer | Load & return SHA-256-verified volatile RAM `PROFILE.JSON` (`404` if none saved) |
| `POST /api/profile` | Bearer | Validate & atomically save `PROFILE.JSON` to host store (and SD `/PRIVATE/CINEMALAB/PROFILE.JSON` if `--sd-root` mounted) |
| `POST /api/plan` | Bearer | Validate-only preview (no job): `valid`, `wake_heal_active`, `cli_args`, `total_steps`, non-fatal `warnings` (`200` or `400`) |
| `POST /api/jobs` | Bearer | Validate plan & launch `selftest` or `go` (`202 Accepted` or `400`/`409`) |
| `GET /api/jobs/<id>` | Bearer | Polling snapshot (status, step, total_steps, exit_code, lines, warnings) |
| `GET /api/jobs/<id>/events` | Bearer | Real-time SSE stream (`event: log`, `event: progress`, `event: done`) |
| `POST /api/jobs/<id>/cancel` | Bearer | Terminate active subprocess cleanly |

---

## Running Unit Tests

```bash
python -B -m unittest discover -s apps/bridge -p "test_*.py" -v
```
