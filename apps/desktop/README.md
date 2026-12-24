# Sony a7C II Desktop Loader (`v32.0` · Windows, macOS & Linux)

A dark-themed, zero-extra-UI-dependency desktop GUI wrapping [`tools/apply_a7cii_suite.py`](../../tools/apply_a7cii_suite.py) using Python's standard-library `tkinter`/`ttk`.

## Features (`v32.0` Parity)

- **All 9 Verified Suite Modes:** `multi` (Cinema Lab v32.0 Flagship 6-Mode Switcher with Gate 2G v2 `--lab-ff60p-2f`, native 4K Pro Bitrate + 5.7K/6.9K 300M/190M + stock 16M HEVC Proxy, 11-Stock Spectral 3D-MLUT v4, Motion Lab, 14-Bit RAW Stack NR + CinemaDNG 1.4, Continuity Ghost / Spot IRE `G02 #15`, 2-Group 33-Tool Cinema Lab, and Proven `911 ms` Wake-Heal — `53` steps ON / `52` with `--no-wake-heal` or `--no-ghost-overlay` / `54` with `--imola-master` / `56` with `--imola-master --bt-mic` / `55` with `--af-spot --no-wake-heal`), `4k`, `5.7k`, `6.9k`, `6.1k` (PAL), `6.5k` (PAL), `5.7k-4x3` (PAL), `menus-only` (`41` steps; `47` steps with Wave 30 `--lab-allfps` + Lab Wake-Heal; `46` steps with `--lab-og1080-120p`, `--lab-og30p-4k`, `--lab-scope30p-12b`, `--lab-og1080-hfr`, `--lab-gate3-pal50` + Lab Wake-Heal; `45` steps with `--lab-scope120p` / `--highfps-scope`), and `shutter-only` (`1` step).
- **TV Standard, Wake-Heal & Lab/Codec Options:** `NTSC (24p/60p)` / `PAL (25p/50p)`, RAM-only CP Wake-Heal & Universal Lab Wake-Heal (`--no-wake-heal` opt-out), `--lab-allfps`, `--lab-6k30p-scope`, `--lab-sq240p`, `--lab-ff60p-2f`, `--imola-master`, legacy `--tune-grain`, `--bt-mic`, `--af-spot`, `--lab-og1080-120p`, `--lab-og30p-4k`, `--lab-scope30p-12b`, `--lab-og1080-hfr`, `--lab-gate3-pal50`, `--lab-scope120p`, `--hevc25`, `--hevc30`, `--pro-bitrate`, `--si-hevc`, `--legacy-4k`, plus strict 64-hex `--clear-result` support.
- **All 43 Default-ON Per-Module Toggles:** Including Wave 21–30 modules (`--no-pixel-shift`, `--no-sd-unlock`, `--no-digital-slate`, `--no-lcd-cal`, `--no-precap-timeshift`, `--no-evf-debounce`, `--no-cinema-textures`, `--no-astro-macro`, `--no-film-fx-live`, `--no-motion-lab`, `--no-raw-stack`, `--no-ghost-overlay`, `--no-pro-audio`, `--no-cinema-vitals`, `--no-cine-fiz`, `--no-session-snap`, `--no-hw-ctrl`, `--no-vertical-ntsc`, `--no-play-cinema`), **11-Stock Spectral 3D-MLUT v4**, **Scopes v4.1** (3-IPC persistent DMM `scope_dmm_yield`), and **>3× faster 61 KB bulk Film Rolls switching**.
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
