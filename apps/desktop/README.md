# Sony a7C II Desktop Loader (Windows & macOS)

A dark-themed, zero-extra-UI-dependency desktop GUI wrapping [`tools/apply_a7cii_suite.py`](../../tools/apply_a7cii_suite.py) using Python's standard-library `tkinter`/`ttk`.

## Features

- **All 9 Verified Suite Modes:** `multi` (Live In-Camera 6-Mode `Off 16:9 / 4K 3:2 / 4K 2.4:1 / 5.7K 3:2 / 5.7K 2.4:1 / 6.9K 2.4:1` Switcher with native 4K Pro Bitrate + 5.7K/6.9K 300M/190M + stock 16M HEVC Proxy, featured default), `4k` (Auto-Safe Dual-Res), `5.7k`, `6.9k`, `6.1k` (PAL), `6.5k` (PAL), `5.7k-4x3` (PAL), `menus-only`, and `shutter-only`.
- **TV Standard & Codec Options:** `NTSC (24p)` / `PAL (25p)`, `--hevc25`, `--si-hevc`, `--legacy-4k`, plus strict 64-hex `--clear-result` support.
- **Per-Module Toggles:** Enable or skip any individual module (`--no-dsq`, `--no-focusmap-og`, `--no-shutter`, `--no-fx3`, `--no-big6`, `--no-cineei`, `--no-main-ctrl`, `--no-sleepers`, `--no-battery`, `--no-big6-pro`, `--no-cinema-pro`, `--no-frontier`, `--no-scopes`, `--no-film-rolls`, `--no-xpan`, `--no-stills-fx`, `--no-play2560`, `--no-play57proxy`). `--no-dsq` (Universal EVF/LCD/HDMI De-Squeeze) and `--no-focusmap-og` (Focus Map 45/45 Open Gate Fix) apply in Open Gate modes and `menus-only`.
- **Live USB Camera Detector:** Background-threaded detection distinguishing **`054C:0E8A` Mass Storage** vs **`054C:0336` Service Mode** across Windows PnP (`Win32_PnPEntity`), macOS `ioreg`, Linux sysfs, and `pyusb` fallback — with automatic serial number masking.
- **Offline Selftest & Live Apply:** Run simulated dry-run verification (`--selftest`, zero USB touched) or live one-session apply (`--go`) with a non-blocking step progress bar, streaming monospace console, and Stop button.

---

## Quick Run (No Build Needed)

### Windows
```powershell
python -B apps/desktop/a7cii_loader_gui.py
```
> **Windows Driver Note:** One-time install `libusb-win32` (`libusb0`) via **Zadig** for `054C:0E8A` (Mass Storage) and `054C:0336` (Service Mode after first switch). While `libusb0` is bound, Windows Explorer shows no drive letter — this is expected.

### macOS
```bash
# Install libusb once (zero Zadig needed!)
brew install libusb

# Offline dry-run selftest (no sudo needed)
python3 -B apps/desktop/a7cii_loader_gui.py

# Live USB apply (needs root so libusb can unmount via diskutil unmountDisk and detach IOUSBMassStorageDriver)
sudo python3 -B apps/desktop/a7cii_loader_gui.py
```
> **macOS Tip:** Close **Photos** and **Image Capture** before plugging in the camera so macOS can cleanly `diskutil unmountDisk /dev/diskX`.

---

## Packaging Standalone Bundles (PyInstaller)

- **Windows `.exe`:**
  ```powershell
  pip install pyinstaller
  .\apps\desktop\build_windows.ps1
  ```
- **macOS `.app`:**
  ```bash
  brew install python-tk libusb
  pip3 install pyinstaller pyusb libusb-package
  chmod +x apps/desktop/build_macos.sh
  ./apps/desktop/build_macos.sh
  ```

---

## Running Unit Tests

```bash
python -B -m unittest discover -s apps/desktop -p "test_*.py" -v
```
