# Wave 30 (`v30.0`) — Director's Hub, Visual 1-Click Setup, Zero-Click Auto-Restore & Architectural Dominance

> **Release:** `v30.0` (ILCE-7CM2 / Sony a7C II, Firmware Ver. `2.01`, `260/260` verified SHA-256 helper pins)  
> **Safety Boundary:** `0 B` written to NAND flash · `0 B` written to NVRAM · `0` paid Sony commercial licenses (`LICENSE_TYPE_*`) · `0` external CDNs · `127.0.0.1` loopback-only Studio Hub with per-session `X-Hub-Token` + `Origin` CSRF guard

---

## 1. Studio Hub `v30.0` — Four Zero-Friction Production Upgrades

Cinema Lab Studio Hub (`apps/studio_hub/`, zero pip UI dependencies, standalone Windows `.exe` / macOS `macos-15` Apple Silicon `.zip` / Linux x64 binaries) eliminates every remaining onboarding and on-set friction point while staying 100% clean-room and zero-NAND:

1. **Zero-Terminal 1-Click Visual `BODYDATA.DAT` Setup Wizard:**
   - On launch, `GET /api/status` reports path-free workspace readiness (`needs_setup`, `helpers_built`, `helpers_expected: 260`, `expected_bodydata_sha256`).
   - When `needs_setup == true`, Quick Install renders a single calm setup banner where filmmakers paste their local Sony Ver. `2.01` `BODYDATA.DAT` path, verify size (`1,139,929,560 B`) and optional SHA-256 via `POST /api/setup/check-bodydata`, and launch `POST /api/setup/run` (`tools/setup_workspace.py --profile all`, `shell=False`) with live SSE step streaming — collapsing to a green `"Workspace Ready (260 verified modules)"` pill once built.
   - Strict path-traversal (`..`), NUL-byte, and symlink rejection; zero host paths ever echoed in API payloads.

2. **Live Zero-Click Battery-Swap Auto-Restore Watch Daemon:**
   - Background USB watch daemon powered by `tools/sd_profile_sync.py` (`GET /api/profile/watch/status`, `POST /api/profile/watch/{start,stop}`).
   - After a 10–15 s NP-FZ100 battery swap, plugging USB-C back in automatically reloads the saved volatile RAM profile in ~4 seconds with anti-loop session locking, disconnect debounce, offline `--selftest` preflight, `054C:096F` stuck-PID protection, active-job mutex compliance, and clean shutdown on server exit — **`0` NAND writes, `0%` brick risk**.

3. **60fps Real-Time Pure-Browser Director's Monitor (`static/lut_lab_panel.js`):**
   - Live source switcher: **Test Chart (S-Log3)** | **Upload Still** | **Live Camera (USB-C UVC / HDMI Capture via WebRTC `getUserMedia`)** with clean `track.stop()` release on source/tab switch.
   - Side-by-side HTML5 Canvas cinema scopes (**Luma Waveform**, **RGB Parade**, **Vectorscope**, **EL Zone False Color**), live center **Spot IRE / S-Log3 Stop HUD**, **Anamorphic De-Squeeze (`1.0×`–`2.0×`)**, **Continuity Ghost / Onion-Skin Reference Grab** (`Off` / `Onion 40%` / `Split Wipe` / `Edge Diff`), and real-time tetrahedral **3D LUT** grading across all 11 Spectral LUT recipes (`17³`/`33³`/`65³` export + 1-click HW IPSX Slot `1–16` push).

4. **1-Click 14-Bit CinemaDNG 1.4 Packager & Verifier in Post Bridge:**
   - Integrated directly into Post Bridge (`POST /api/post-bridge/cdng-validate`, `POST /api/post-bridge/cdng-package`): validates `/DCIM/104CDNG/C0001` sequences (31 DNG 1.4 tags, SMPTE ST 12-1 BCD timecode continuity, 14-bit ceiling) and packages uncompressed 14-bit `.ARW` bursts + optional `SLATE.JSON` into Resolve-ready CinemaDNG 1.4 + `.edl` + `.csv` with forced PII/serial redaction.

---

## 2. Wave 30 Full-Ecosystem Harmonization (`v30.0`)

- **37 Default-ON Modular Toggles & 28 Cinema Lab Tools:** Added `ghost_overlay` (`--no-ghost-overlay`, `Cinema Lab: Tools` `G02 #15`, `13 + 15 = 28 <= 18` per group, `0` live-leaf menu leaks) and `--lab-allfps` (**Unified All-FPS 3:2 Open Gate**: `24p/25p` 12-bit + `30p` 11-bit + `50p/60p` 11-bit 4K 3:2 + `100p/120p` Winner A4 1080p 3:2) across all 6 companion apps (`studio_hub`, `desktop`, `bridge v3.0.0`, `android`, `android-bt-mic`, `ios-companion`).
- **Harmonized Universal Lab Wake-Heal CLI:** Both Flagship pools (`cp_wake_heal[_pal]_c2_v1`) and all 6 union-covered Silicon Lab modes (`--lab-allfps`, `--lab-og30p-4k`, `--lab-scope30p-12b`, `--lab-og1080-120p`, `--lab-og1080-hfr`, `--pal --lab-gate3-pal50` via `cp_wake_heal_lab_c2_v1`) run Wake-Heal **default-ON** (opt-out via `--no-wake-heal`; `--lab-wake-heal` also accepted as an explicit alias on eligible Lab modes).
- **Exact Single-Source-of-Truth Step Counts:**
  - Flagship NTSC (`--mode multi --lab-ff60p-2f`) & PAL (`--mode multi --pal`): **`53`** steps (`52` w/ `--no-wake-heal` or `--no-ghost-overlay`, **`56`** w/ `--imola-master --bt-mic`).
  - Unified All-FPS Open Gate (`--mode menus-only --lab-allfps`): **`47`** steps w/ Lab Wake-Heal (`46` w/ `--no-wake-heal`).
  - Lab Wake-Heal Silicon Modes (`--lab-og30p-4k`, `--lab-scope30p-12b`, `--lab-og1080-120p`, `--lab-og1080-hfr`, `--pal --lab-gate3-pal50`): **`46`** steps w/ Lab Wake-Heal (`45` w/ `--no-wake-heal`).
  - Other Lab Modes (`--lab-scope120p`, `--highfps-scope`): **`45`** steps · Base `menus-only`: **`41`** · Single-Res OG: **`49`** · `shutter-only`: **`1`** · `--telemetry all`: **`24`** L36 read-only checks.

---

## 3. Zero-CDN GitHub Pages Showcase & Calm Architectural Comparison

`docs/site/` (`https://ira-koze.github.io/project-a7cii/`) was updated to `v30.0` with:
- **`All (33)`** searchable cinema capability cards (adding Unified All-FPS Open Gate, Universal Lab Wake-Heal, and Continuity Ghost & Spot IRE).
- Interactive Studio Hub `v30.0` Director's Monitor preview (live mini waveform / Spot IRE / onion-skin / de-squeeze controls, zero external CDN dependencies, WCAG AA dark + light themes).
- Calm `#architecture-compare` engineering table contrasting **Volatile RAM-Only (`0 B` NAND, `0%` brick risk, `911 ms` Wake-Heal + `4 s` Auto-Restore)** against permanent flash-patching approaches, paired with `.github/workflows/release-studio-hub.yml` targeting `macos-15`, Windows x64, and Linux x64 (`v30.0`).
