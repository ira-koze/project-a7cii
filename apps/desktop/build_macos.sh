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
OUT_DIR="${OUT_DIR:-}"

while [[ $# -gt 0 ]]; do
    case "$1" in
        --out-dir)
            [[ $# -ge 2 ]] || { echo "ERROR: --out-dir requires a path" >&2; exit 2; }
            OUT_DIR="$2"
            shift 2
            ;;
        *)
            echo "Unknown option: $1" >&2
            exit 2
            ;;
    esac
done

TARGET_ROOT="${OUT_DIR:-$SCRIPT_DIR}"
DIST_DIR="${TARGET_ROOT}/dist"
BUILD_DIR="${TARGET_ROOT}/build"
SPEC_DIR="${TARGET_ROOT}/spec"
mkdir -p "$DIST_DIR" "$BUILD_DIR" "$SPEC_DIR"

echo "Checking Python, tkinter, and PyInstaller..."
"$PYTHON_BIN" -B -c "import tkinter, PyInstaller; print('OK:', PyInstaller.__version__)"
APP_VERSION="$("${PYTHON_BIN}" -B -c 'import sys; sys.path.insert(0, sys.argv[1]); import loader_model; print(loader_model.APP_VERSION)' "$SCRIPT_DIR")"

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
    --distpath "$DIST_DIR" \
    --workpath "$BUILD_DIR" \
    --specpath "$SPEC_DIR" \
    --paths "$SCRIPT_DIR" \
    --hidden-import "loader_model" \
    "${EXTRA_ARGS[@]}" \
    "a7cii_loader_gui.py"

APP_BUNDLE="${DIST_DIR}/A7CII-Loader.app"
INFO_PLIST="${APP_BUNDLE}/Contents/Info.plist"
if [[ -f "$INFO_PLIST" ]]; then
    if [[ -x "/usr/libexec/PlistBuddy" ]]; then
        /usr/libexec/PlistBuddy -c "Set :CFBundleShortVersionString ${APP_VERSION}" "$INFO_PLIST" 2>/dev/null || \
            /usr/libexec/PlistBuddy -c "Add :CFBundleShortVersionString string ${APP_VERSION}" "$INFO_PLIST"
        /usr/libexec/PlistBuddy -c "Set :CFBundleVersion ${APP_VERSION}" "$INFO_PLIST" 2>/dev/null || \
            /usr/libexec/PlistBuddy -c "Add :CFBundleVersion string ${APP_VERSION}" "$INFO_PLIST"
    else
        "$PYTHON_BIN" -B -c 'import plistlib, sys; p = sys.argv[1]; v = sys.argv[2]; d = plistlib.loads(open(p, "rb").read()); d["CFBundleShortVersionString"] = v; d["CFBundleVersion"] = v; open(p, "wb").write(plistlib.dumps(d))' "$INFO_PLIST" "$APP_VERSION"
    fi
fi

if command -v codesign >/dev/null 2>&1; then
    echo "Ad-hoc signing ${APP_BUNDLE} ..."
    codesign --force --deep --sign - "${APP_BUNDLE}"
fi

echo ""
echo "Build succeeded: ${APP_BUNDLE} (v${APP_VERSION})"
echo "Note: For live USB apply on macOS, unmount the camera SD card (diskutil unmountDisk)"
echo "and run with admin privileges (sudo) so libusb can detach IOUSBMassStorageDriver."
