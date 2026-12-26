# Sony a7C II Wireless Director's Remote & USB Bridge (`v3.2.0` · `apps/bridge/`)

Zero-install, zero-CDN, pure Python 3.10+ stdlib HTTP+JSON + SSE USB Bridge & Mobile-First **Wireless Director's Remote Web UI** (`BRIDGE_VERSION = "3.2.0"`, Suite `v43.0` parity) for the Sony **ILCE-7CM2 (a7C II, Ver. 2.01)**.

Control your camera over Wi-Fi from **any iPhone, iPad, or Android browser** — no App Store install, no native app build, and zero external CDNs — or pair with the native SwiftUI companion app ([`apps/ios-companion/`](../ios-companion/)).

- **Tab 1 · `Apply`:** Live USB status (`ILCE-7CM2 · Ver. 2.01`), 1-tap `v43.0` presets (`Cinema Flagship`, `Menus & Film Tools`, `All-FPS Open Gate`, `6K 30p CinemaScope`, `JP/KR/CN → English`), live **Auto-Restore Watch** toggle (`--watch-auto-restore`), `Offline Check`, `Apply`, `Read Telemetry`, and collapsible live SSE log drawer.
- **Tab 2 · `Live`:** Wireless `640×480` read-only camera viewfinder grabber (`Grab Frame`, `Auto-Poll 1s / 2s`, `Save PNG`, and `1.0× / 1.33× / 1.6×` anamorphic preview aspect).
- **Tab 3 · `LUTs`:** 1-tap wireless push for all **11 Spectral Cinema LUTs** or any uploaded `17³`/`33³` `.cube` file (`<= 2 MB`) from iPhone/iPad Files into volatile camera RAM slots `1..16` (`0` flash writes).
- **Tab 4 · `Slate & Vitals`:** Compact Digital Slate (`Roll`, `Scene`, `Take`, `Lens`), sanitized `VITALS_REPORT.JSON` / `THERMAL_LOG.CSV` telemetry readout (Sensor `°C`, Battery `V`, SD remaining min, Thermal Shield state, `0` PII), and 1-tap `Safe Put-Back`.

---

## 3-Step $15 Raspberry Pi Zero 2 W Pocket Dongle & Wireless Remote Setup

Tape a $15 **Raspberry Pi Zero 2 W** (powered by a compact USB-C battery or D-Tap USB regulator) straight to your camera cage for a zero-solder **4-second Battery-Swap Auto-Restore Dongle + Wi-Fi Director's Remote** — zero terminal on set:

1. **Prepare the Pi (one time):**
   Flash **Raspberry Pi OS Lite (64-bit)**, join your phone's Personal Hotspot (or set Wi-Fi AP mode), and copy your locally built `sony-a7cii-feature-research` & `helper_c2/` workspace onto `/opt/sony-a7cii-feature-research`.
2. **Run the Zero-Solder One-Command Installer:**
   ```bash
   sudo bash /opt/sony-a7cii-feature-research/apps/bridge/install_pi_dongle.sh \
     --dir /opt/sony-a7cii-feature-research --port 8742
   ```
   This installs `libusb-1.0-0` + `python3-usb`, generates a persistent 32-byte cryptographically random pairing token at `/etc/a7cii-bridge/token` (`chmod 600`), installs [`a7cii-pocket-dongle.service`](a7cii-pocket-dongle.service) (`bridge_server.py --watch-auto-restore --bind 0.0.0.0 --token-file /etc/a7cii-bridge/token`), and enables automatic headless boot. *(Pass `--dry-run` to preview actions or `--rotate-token` to rotate the pairing token anytime.)*
3. **Open the Wireless Remote on iPhone, iPad, or Android:**
   Plug the Pi's USB-OTG data port into the a7C II (`USB Connection = Mass Storage`), open **`http://<pi-ip>:8742/remote`** in Safari or Chrome, and paste your pairing token (`sudo cat /etc/a7cii-bridge/token`) into the 1-step Pairing Gate. *(No app install, `0` NAND writes, `0` NVRAM writes — pull camera battery for 10 s anytime to return to 100% factory stock.)*

---

## Local Laptop Usage

```bash
# Localhost only (frictionless auto-unlock on http://127.0.0.1:8742/remote)
python -B apps/bridge/bridge_server.py

# Share over trusted local Wi-Fi / hotspot (--bind 0.0.0.0 or --lan)
python -B apps/bridge/bridge_server.py --bind 0.0.0.0 --port 8742
```

Pass `--sd-root <mounted-sd>` or `--vitals-dir <path>` to read live `VITALS_REPORT.JSON` / `THERMAL_LOG.CSV` logs and mirror slate/profile JSON to `/PRIVATE/CINEMALAB/`.

---

## Security Model

1. **Loopback by Default (`127.0.0.1`):** Network access requires explicit `--bind 0.0.0.0` or `--lan` (use ONLY on a private hotspot or trusted local Wi-Fi — never expose to the public internet).
2. **256-Bit Per-Session Token + Zero URL Token Leakage:** Every `/api/*` endpoint requires `Authorization: Bearer <token>` or `X-Bridge-Token: <token>`, verified with constant-time `hmac.compare_digest`. On LAN binds, the token is NEVER embedded in HTML and NEVER passed in query strings; the browser Pairing Gate stores it strictly in `sessionStorage` and streams SSE via authenticated `fetch()`. Failed LAN auth attempts trigger per-IP rate limiting (`429 Too Many Requests` + `Retry-After`).
3. **Strict Static Isolation & Security Headers:** `/static/*` rejects `..`, encoded traversal (`%2e%2e`, `%2f`, `%5c`), disallowed extensions, and symlinks (`403 Forbidden`). All responses enforce strict zero-CDN `Content-Security-Policy`, `X-Content-Type-Options: nosniff`, `X-Frame-Options: DENY`, `Referrer-Policy: no-referrer`, and `Cache-Control: no-store`.
4. **Strict Flag Allowlist & Single-Job Mutex:** Subprocesses always run with `shell=False` and strictly validated allowlisted flags (`v43.0` synced: `--no-rec-mag`, `--tc-jamsync`, `--freed-vp`, `--midi-fiz`, `--lab-allfps`, `--lab-6k30p-scope`, `--unlock-lang`, `--force-english`, `--no-pro-audio`, `--no-cinema-vitals`, `--no-cine-fiz`, `--no-session-snap`). Standard API requests are capped at `16 KiB`, `.cube` uploads at `2 MiB` (`413 Payload Too Large`), and overlapping USB jobs return `409 Conflict`.

---

## API Reference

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

---

## Running Unit Tests

```bash
python -B -m unittest discover -s apps/bridge -p "test_*.py" -v
```
