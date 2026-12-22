#!/usr/bin/env bash
# Packages the Sony a7C II Desktop Loader GUI into a native macOS .app bundle via PyInstaller.
#
# Prerequisites (macOS 12+, Apple Silicon or Intel):
#   brew install python-tk libusb
#   python3 -m pip install pyinstaller pyusb libusb-package
#
# Zero proprietary Sony firmware, keys, or .so payloads are bundled.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PYTHON_BIN="${PYTHON_BIN:-python3}"

echo "Checking Python, tkinter, and PyInstaller..."
"$PYTHON_BIN" -B -c "import tkinter, PyInstaller; print('OK:', PyInstaller.__version__)"

EXTRA_ARGS=()
if LIBUSB_DYLIB="$("$PYTHON_BIN" -B -c "import libusb_package; p = libusb_package.find_library(); print(p or '')" 2>/dev/null)" && [[ -n "$LIBUSB_DYLIB" && -f "$LIBUSB_DYLIB" ]]; then
    echo "Bundling libusb dylib from libusb-package: $LIBUSB_DYLIB"
    EXTRA_ARGS+=(--add-binary "${LIBUSB_DYLIB}:.")
elif [[ -f "/opt/homebrew/opt/libusb/lib/libusb-1.0.dylib" ]]; then
    echo "Bundling Homebrew Apple Silicon libusb-1.0.dylib"
    EXTRA_ARGS+=(--add-binary "/opt/homebrew/opt/libusb/lib/libusb-1.0.dylib:.")
elif [[ -f "/usr/local/opt/libusb/lib/libusb-1.0.dylib" ]]; then
    echo "Bundling Homebrew Intel libusb-1.0.dylib"
    EXTRA_ARGS+=(--add-binary "/usr/local/opt/libusb/lib/libusb-1.0.dylib:.")
else
    echo "Note: libusb-1.0.dylib not found locally; install via 'brew install libusb' at runtime."
fi

cd "$SCRIPT_DIR"
"$PYTHON_BIN" -B -m PyInstaller \
    --noconfirm \
    --clean \
    --windowed \
    --name "A7CII-Loader" \
    --osx-bundle-identifier "org.a7ciiresearch.loader" \
    --paths "$SCRIPT_DIR" \
    --hidden-import "loader_model" \
    "${EXTRA_ARGS[@]}" \
    "a7cii_loader_gui.py"

echo ""
echo "Build succeeded: ${SCRIPT_DIR}/dist/A7CII-Loader.app"
echo "Note: For live USB apply on macOS, unmount the camera SD card (diskutil unmountDisk)"
echo "and run with admin privileges (sudo) so libusb can detach IOUSBMassStorageDriver."
