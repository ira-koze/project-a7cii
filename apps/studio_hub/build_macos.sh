#!/usr/bin/env bash
# Packages Project a7C II — Cinema Lab Studio Hub into a native macOS .app bundle via PyInstaller.
#
# Prerequisites (macOS 12+, Apple Silicon or Intel):
#   brew install libusb
#   python3 -m pip install pyinstaller pywebview
#
# Zero proprietary Sony firmware, keys, or .so payloads are bundled.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PYTHON_BIN="${PYTHON_BIN:-python3}"

echo "Checking Python and PyInstaller..."
"$PYTHON_BIN" -B -c "import PyInstaller; print('PyInstaller OK:', PyInstaller.__version__)"

cd "$SCRIPT_DIR"
"$PYTHON_BIN" -B -m PyInstaller \
    --noconfirm \
    --clean \
    --windowed \
    --name "Project-a7CII-Studio-Hub" \
    --osx-bundle-identifier "org.projecta7cii.studiohub" \
    --paths "$SCRIPT_DIR" \
    --hidden-import "hub_model" \
    --hidden-import "server" \
    --add-data "static:static" \
    "launcher.py"

echo ""
echo "Build succeeded: ${SCRIPT_DIR}/dist/Project-a7CII-Studio-Hub.app"
echo "Set A7CII_MOD_ROOT or launch inside your local project-a7cii repository."
