#!/usr/bin/env bash
# Packages Project a7C II — Cinema Lab Studio Hub v45.2 into a native macOS .app bundle via PyInstaller.
#
# Prerequisites (macOS 12+, Apple Silicon or Intel):
#   brew install libusb
#   python3 -m pip install pyinstaller pywebview
#
# Usage:
#   ./build_macos.sh
#   OUT_DIR=/tmp/studio-hub-out ./build_macos.sh
#   ./build_macos.sh --out-dir /tmp/studio-hub-out
#
# Zero proprietary Sony firmware, keys, or .so payloads are bundled.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/../.." && pwd)"
TOOLS_DIR="${REPO_ROOT}/tools"
PYTHON_BIN="${PYTHON_BIN:-python3}"
OUT_DIR="${OUT_DIR:-}"

while [[ $# -gt 0 ]]; do
    case "$1" in
        --out-dir)
            if [[ $# -lt 2 || -z "${2:-}" ]]; then
                echo "Error: --out-dir requires a non-empty path argument." >&2
                exit 2
            fi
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

echo "Checking Python and PyInstaller..."
"$PYTHON_BIN" -B -c "import PyInstaller; print('PyInstaller OK:', PyInstaller.__version__)"

cd "$SCRIPT_DIR"
"$PYTHON_BIN" -B -m PyInstaller \
    --noconfirm \
    --clean \
    --windowed \
    --name "Project-a7CII-Studio-Hub" \
    --osx-bundle-identifier "org.projecta7cii.studiohub" \
    --distpath "$DIST_DIR" \
    --workpath "$BUILD_DIR" \
    --specpath "$SPEC_DIR" \
    --paths "$SCRIPT_DIR" \
    --paths "$TOOLS_DIR" \
    --hidden-import "hub_model" \
    --hidden-import "server" \
    --hidden-import "lut_lab_api" \
    --hidden-import "lut_lab_generator" \
    --hidden-import "ipsx_cube_compiler" \
    --hidden-import "post_bridge_api" \
    --hidden-import "cinema_post_bridge" \
    --hidden-import "cinema_dng_packager" \
    --hidden-import "sd_profile_sync" \
    --hidden-import "forensics_analyzer" \
    --hidden-import "still_to_lut_cloner" \
    --hidden-import "production_report_and_vfx" \
    --hidden-import "spectral_bw_zone_luts" \
    --hidden-import "clean_media_organizer" \
    --hidden-import "sooc_recipe_studio" \
    --hidden-import "qr_labs_gen" \
    --add-data "${SCRIPT_DIR}/static:static" \
    --add-data "${TOOLS_DIR}/forensics_analyzer.py:tools" \
    --add-data "${TOOLS_DIR}/lut_lab_generator.py:tools" \
    --add-data "${TOOLS_DIR}/ipsx_cube_compiler.py:tools" \
    --add-data "${TOOLS_DIR}/cinema_post_bridge.py:tools" \
    --add-data "${TOOLS_DIR}/cinema_dng_packager.py:tools" \
    --add-data "${TOOLS_DIR}/sd_profile_sync.py:tools" \
    --add-data "${TOOLS_DIR}/still_to_lut_cloner.py:tools" \
    --add-data "${TOOLS_DIR}/production_report_and_vfx.py:tools" \
    --add-data "${TOOLS_DIR}/spectral_bw_zone_luts.py:tools" \
    --add-data "${TOOLS_DIR}/clean_media_organizer.py:tools" \
    --add-data "${TOOLS_DIR}/sooc_recipe_studio.py:tools" \
    --add-data "${TOOLS_DIR}/qr_labs_gen.py:tools" \
    "${SCRIPT_DIR}/launcher.py"

APP_VERSION="$("$PYTHON_BIN" -B -c "import sys; sys.path.insert(0, sys.argv[1]); import hub_model; print(hub_model.APP_VERSION)" "$SCRIPT_DIR")"
if [[ -z "$APP_VERSION" ]]; then
    echo "Error: failed to read APP_VERSION from hub_model.py" >&2
    exit 1
fi

INFO_PLIST="${DIST_DIR}/Project-a7CII-Studio-Hub.app/Contents/Info.plist"
if [[ -f "$INFO_PLIST" && -x /usr/libexec/PlistBuddy ]]; then
    echo "Stamping Info.plist version ${APP_VERSION}..."
    /usr/libexec/PlistBuddy -c "Set :CFBundleShortVersionString ${APP_VERSION}" "$INFO_PLIST" 2>/dev/null \
        || /usr/libexec/PlistBuddy -c "Add :CFBundleShortVersionString string ${APP_VERSION}" "$INFO_PLIST"
    /usr/libexec/PlistBuddy -c "Set :CFBundleVersion ${APP_VERSION}" "$INFO_PLIST" 2>/dev/null \
        || /usr/libexec/PlistBuddy -c "Add :CFBundleVersion string ${APP_VERSION}" "$INFO_PLIST"
fi

# Apple Silicon arm64 requires at least an ad-hoc Mach-O signature to launch without SIGKILL
if command -v codesign >/dev/null 2>&1; then
    echo "Ad-hoc signing ${DIST_DIR}/Project-a7CII-Studio-Hub.app ..."
    codesign --force --deep --sign - "${DIST_DIR}/Project-a7CII-Studio-Hub.app"
fi

echo ""
echo "Build succeeded: ${DIST_DIR}/Project-a7CII-Studio-Hub.app"
echo "If downloaded from the web, clear quarantine before first open: xattr -cr Project-a7CII-Studio-Hub.app"
echo "Set A7CII_MOD_ROOT or launch inside your local project-a7cii repository."
