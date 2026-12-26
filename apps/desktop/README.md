[Project a7C II](../../README.md) / [Apps](../README.md)

# Classic desktop loader

A small Python interface for selecting camera tools and checking a session on Windows, macOS or Linux. If you want a packaged app, the setup wizard, monitoring or timeline exports, [use Studio Hub](../studio_hub/).

## Run locally

Use Python 3.10 or later with Tk support. From the repository root, run

```sh
python3 -B apps/desktop/a7cii_loader_gui.py
```

On Windows, use `python` instead of `python3`. The loader expects a [local workspace](../../docs/BUILD.md). Keep USB disconnected until the simulated check passes.

- Match the video region to the camera and review the selected mode.
- Confirm the body and firmware before connecting. The loader targets **ILCE-7CM2, Ver. 2.01**.
- For USB detection or permissions issues, see [connection checks](../../docs/TROUBLESHOOTING_AND_PERSISTENCE.md#the-camera-is-missing). Close other camera software before trying again.

## Check the desktop model

```sh
python3 -B -m unittest discover -s apps/desktop -p "test_*.py"
```

<details>
<summary>Packaging with PyInstaller</summary>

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


</details>

[Session checklist](../../docs/SETUP.md) · [Safety](../../SECURITY.md)
