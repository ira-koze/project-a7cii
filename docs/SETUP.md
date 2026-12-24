# Setup Guide — Project a7C II (`ILCE-7CM2`, Ver. `2.01`)

> **Clean-Room Policy:** GitHub intentionally contains **zero** Sony firmware binaries (`BODYDATA.DAT`), extracted Sony `.so`/`.bin` files, decryption keys, or prebuilt `helper_c2/*.so` modules. Every helper is compiled locally and offline on your own computer from clean-room sources + your own official Sony Ver. `2.01` `BODYDATA.DAT`.
>
> **Volatile RAM Only (`0` NAND Writes):** Every runtime module loads strictly into volatile camera LPDDR4 RAM over USB Service Mode. Removing the NP-FZ100 battery for 10–15 seconds restores 100% factory firmware in RAM.

---

## 1. Requirements

- **Camera:** Sony **ILCE-7CM2 (a7C II)** running official firmware **Ver. `2.01`** (verify in `Setup -> Setup Option -> Version`).
- **Official Sony Update File:** Official Ver. `2.01` `BODYDATA.DAT`:
  - Exact size: `1,139,929,560` bytes
  - Exact SHA-256: `eb4943e6099754d64deaef5047942e9bfe258f232d0b7bc39fa23b3cd10e1e31`
- **Host OS:** macOS (Apple Silicon or Intel), Windows 10/11, or Linux (x86_64 or arm64).
- **Tools:**
  - **Python 3.10+** (`python3` on macOS/Linux, `python` on Windows)
  - **Git** (`git` on `PATH`)
  - **No manual C compiler install needed:** `tools/setup_workspace.py --install-deps` installs `ziglang` + `capstone` inside a local `.venv` for cross-platform AArch64 & Cortex-R5 compilation.
- **Data-capable USB-C cable** connected directly to your computer (avoid unpowered hubs).

---

## 2. Platform USB Prerequisites

### macOS (Apple Silicon & Intel)
```bash
brew install libusb
```
- Close **Photos**, **Image Capture**, **Imaging Edge Desktop**, or any app that auto-claims USB Mass Storage / PTP cameras.
- If macOS blocks USB access in Terminal/iTerm, grant access or run the live `--go` command with `sudo` only if `pyusb` reports a permission error.

### Linux (Ubuntu / Debian / Fedora / Arch)
Install `libusb` (`sudo apt install libusb-1.0-0` / `sudo dnf install libusb1` / `sudo pacman -S libusb`) and add a udev rule so non-root users can access Sony MSC & Service Mode devices:
```bash
sudo tee /etc/udev/rules.d/99-sony-a7cii.rules >/dev/null <<'EOF'
SUBSYSTEM=="usb", ATTR{idVendor}=="054c", ATTR{idProduct}=="0e8a", MODE="0666"
SUBSYSTEM=="usb", ATTR{idVendor}=="054c", ATTR{idProduct}=="0336", MODE="0666"
EOF
sudo udevadm control --reload-rules && sudo udevadm trigger
```

### Windows 10 / 11
- Close **Imaging Edge Desktop**, **Creators' App**, or any background camera tether utility.
- The built-in Windows USB Mass Storage driver handles `054C:0E8A`.
- On first transition to Service Mode (`054C:0336`), if `pyusb` reports `No backend available` or `Access denied`, install **WinUSB** for `054C:0336` ONLY (never replace `054C:0E8A`!) using [Zadig](https://zadig.akeo.ie/) or use the `libusb-1.0.dll` bundled by upstream `a7cii-open-gate-test`.

---

## 3. One-Time Workspace Bootstrap & Local Build

### 3.1 Clone the Repository
```bash
git clone https://github.com/ira-koze/project-a7cii.git
cd project-a7cii
```

### 3.2 Install Python Build & USB Dependencies (`.venv`)
```bash
# macOS / Linux
python3 -B tools/setup_workspace.py --install-deps

# Windows PowerShell
python -B tools\setup_workspace.py --install-deps
```
This installs `ziglang`, `capstone`, `pyusb`, `pycryptodomex`, and `pyyaml` into `./.venv/`. Both `setup_workspace.py` and `apply_a7cii_suite.py` automatically discover `./.venv/`.

### 3.3 Bootstrap Upstream Transport, Unpack Ver. `2.01`, and Compile Local Helpers
```bash
# macOS / Linux (Recommended: Flagship NTSC + PAL + Wake-Heal + Menus + 4K/5.7K/6.9K, ~60s)
python3 -B tools/setup_workspace.py \
  --bodydata /path/to/BODYDATA.DAT \
  --profile flagship \
  --jobs 4

# Windows PowerShell
python -B tools\setup_workspace.py `
  --bodydata C:\path\to\BODYDATA.DAT `
  --profile flagship `
  --jobs 4
```

**Fast / Full Profile Options:**
- `--profile shutter-only` — 1 builder (`2` `.so` helpers, ~3 s): fastest way to test your setup end-to-end.
- `--profile menus-only` — 51 builders (`187` `.so` helpers, ~72 s): full Wave 32 33-tool 2-Group Cinema Lab menu suite (`G01=15, G02=18`) + Setup Native Vertical Display without Open Gate playback overrides.
- `--profile flagship` — 62 builders (`215` `.so` helpers, ~70 s): Flagship NTSC (`--mode multi --lab-ff60p-2f`), Flagship PAL (`--mode multi --pal`), Film & Stills Quick Mode, Proven Wake-Heal, Menus-Only, `4k`, `5.7k`, `6.9k`, `shutter-only`, and `--telemetry all`.
- `--profile all` — 81 builders (`292` `.so` helpers across `127` designs, ~90 s): every single Wave 1–32 mode, opt-in flag (`--unlock-lang`, `--force-english`, `--imola-master`, `--bt-mic`, `--tune-grain`, `--af-spot`, `--pro-bitrate`, `--precap`), PAL `6.1k`/`6.5k`/`5.7k-4x3`, and Lab R&D mode (`--lab-sq240p`, `--lab-6k30p-scope`, `--lab-allfps`, `--lab-og1080-120p`, `--lab-og30p-4k`, `--lab-scope30p-12b`, `--lab-og1080-hfr`, `--lab-gate3-pal50`, `--lab-scope120p`, `--highfps-scope`).

**Already unpacked Ver. `2.01` elsewhere?** Skip `--bodydata` and pass `--unpacked-dir /path/to/unpacked_201`.

**What gets fetched & pinned automatically:**
- **USB Service Mode Transport:** [`ArcaneLantern/a7cii-open-gate-test`](https://github.com/ArcaneLantern/a7cii-open-gate-test) pinned at commit `b5268518fcbbc1e2f92074c4a2d6edd0cf47bfe0` into `./a7cii-open-gate-test/`, plus 2 clean-room unified patches from `tools/patches/` (`upstream_readcheck_batch_l16.patch` and `upstream_ct6_level36_regex.patch`) and `tools/src/readcheck_avdec_og_v2.c`.
- **Firmware Unpacker (only when `--bodydata` is passed):** [`DavidBuchanan314/fwtool.py`](https://github.com/DavidBuchanan314/fwtool.py) (`a7iv` branch, pinned at commit `3955d7890fc38daf942bb52827599bfe35de4a14`) into `./.fwtool_a7iv/`.

> **Never commit** `./unpacked_201/`, `./a7cii-open-gate-test/`, `./.build_work/`, `./.fwtool_a7iv/`, `./.venv/`, `local_pins.json`, or `BODYDATA.DAT` to Git (all are ignored by `.gitignore`).

---

## 4. Verify Offline Before Connecting USB (`--selftest`)

Always run the offline simulated-camera selftest first (zero USB traffic):
```bash
# Check workspace health
python3 -B tools/setup_workspace.py --check --profile flagship

# Run 59-step Flagship NTSC + Proven Wake-Heal simulated-camera selftest
python3 -B tools/apply_a7cii_suite.py --mode multi --lab-ff60p-2f --selftest
```
You must see:
```text
ALL 59 STEPS PASSED ONE-SESSION SELFTEST (no USB touched).
```

> **About `local_pins.json` vs `--strict-pins`:**
> Every locally built `.so` is audited by `setup_workspace.py` for valid AArch64 ELF64 structure, `DT_SONAME=libJit.so`, size `<= 65,520 B`, and SHA-256 integrity, then recorded in `helper_c2/local_pins.json`. On reference `ziglang 0.17.1`, `292/292` Wave 32 helpers compile and verify cleanly offline. If your installed `ziglang` version produces different valid hashes, `apply_a7cii_suite.py` verifies them against `local_pins.json` automatically; tampered or unverified `.so` files are always rejected. Pass `--strict-pins` to require exact upstream `CUSTOM_PINS` hashes (for CI / release gates).

---

## 5. Camera Preparation & First Live USB Session

1. Charge your NP-FZ100 battery to at least 40%.
2. Cold-boot the camera (if previously loaded, pull the battery for 10–15 seconds first).
3. Turn the top mode dial to **STILLS** (never Movie or S&Q during USB apply).
4. In camera menus, set **Setup → USB → USB Connection Mode = Mass Storage**.
5. Connect the camera directly via USB-C and wait until the mass-storage drive mounts.
6. Apply your verified profile in **one single USB session**:
   ```bash
   python3 -B tools/apply_a7cii_suite.py --mode multi --lab-ff60p-2f --go
   ```
   Or launch the visual manager:
   ```bash
   python3 -B apps/studio_hub/launcher.py
   ```

---

## 6. Returning to 100% Factory Stock

1. If you enabled **Cine EI** (`Log Shooting`), switch **Log Shooting** back to **Off** or **Flexible ISO** first (prevents Sony's native NVRAM setting from persisting across battery pull).
2. Power the camera off and remove the NP-FZ100 battery for **10–15 seconds**.
3. Reinsert the battery and power on — executable camera RAM is 100% stock Ver. `2.01`.

---

## 7. Path Overrides & Troubleshooting

- **Custom directory locations:** `apply_a7cii_suite.py` and all builders honor:
  - `A7CII_UPSTREAM_DIR` — explicit path to `a7cii-open-gate-test` (otherwise searches `<repo>/a7cii-open-gate-test`, `<repo>/tools/a7cii-open-gate-test`, `<A7CII_MOD_ROOT>/a7cii-open-gate-{kit-v1,test}`)
  - `A7CII_UNPACKED_DIR` — explicit path to `unpacked_201`
  - `A7CII_MOD_ROOT` — shared workspace root holding `unpacked_201/` and `a7cii-open-gate-test/`
- **Missing upstream repo / missing `.so` / missing `pycryptodomex`:** `apply_a7cii_suite.py` prints a structured pre-flight panel with exact copy-paste commands instead of crashing. Run `python3 -B tools/setup_workspace.py --check` anytime to see every status check on one screen.
