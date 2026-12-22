#!/usr/bin/env bash
# setup_wsl2_a7c2_qemu.sh — Reproducible WSL2 Ubuntu 24.04 setup for Layer 2 (`chocotan/a7c2-qemu`)
#
# Usage (inside WSL2 Ubuntu):
#   export A7CII_MOD_ROOT=/mnt/<drive>/path/to/your/mod-root      # holds unpacked_201/
#   export A7CII_QEMU_BENCH=$A7CII_MOD_ROOT/qemu-bench            # optional; holds a7c2-qemu/ clone
#   bash setup_wsl2_a7c2_qemu.sh [--fdat /path/to/fdat.dec]
#
# Note: Layer 1 (`qemu-aarch64-static` + `guest_smoke_runner_aarch64`) runs 100% unprivileged
# with zero sudo packages required. Run this script only when provisioning full Layer 2
# `qemu-system-aarch64` dual-VM Sony kernel + GUI menu emulation.
set -euo pipefail

BENCH_DIR="${A7CII_QEMU_BENCH:-${A7CII_MOD_ROOT:?set A7CII_MOD_ROOT (or A7CII_QEMU_BENCH)}/qemu-bench}"
QEMU_REPO="${BENCH_DIR}/a7c2-qemu"   # your own clone of chocotan/a7c2-qemu (not redistributed here)
FDAT_PATH=""

while [[ $# -gt 0 ]]; do
  case "$1" in
    --fdat)
      FDAT_PATH="$2"
      shift 2
      ;;
    *)
      echo "Unknown option: $1" >&2
      exit 2
      ;;
  esac
done

echo "=== [1/4] Installing Ubuntu 24.04 host build & runtime packages for a7c2-qemu ==="
sudo apt-get update
sudo apt-get install -y \
  bubblewrap ninja-build meson pkg-config flex bison clang lld cpio dosfstools \
  gcc-aarch64-linux-gnu binutils-aarch64-linux-gnu \
  libglib2.0-dev libpixman-1-dev libseccomp-dev libgtk-3-dev libsdl2-dev \
  libjpeg-dev libavcodec-dev libavformat-dev libavutil-dev libswscale-dev \
  python3-pil python3-gi python3-pyelftools python3-capstone gir1.2-gtk-3.0 \
  curl xz-utils

cd "${QEMU_REPO}"

echo "=== [2/4] Verifying host toolchain via tools/check-host.sh ==="
bash ./tools/check-host.sh

echo "=== [3/4] Fetching upstream QEMU source archive & building custom Sony QEMU ==="
VENDOR_DIR="${QEMU_REPO}/source/vendor"
mkdir -p "${VENDOR_DIR}"
QEMU_TARBALL="${VENDOR_DIR}/qemu-11.1.2.tar.xz"
if [[ ! -f "${QEMU_TARBALL}" ]]; then
  echo "Downloading qemu-11.1.2.tar.xz to ${QEMU_TARBALL} ..."
  curl -fL "https://download.qemu.org/qemu-11.1.2.tar.xz" -o "${QEMU_TARBALL}"
fi

python3 -B ./tools/check-source.py
bash ./build-qemu.sh

echo "=== [4/4] Importing Ver. 2.01 firmware assets (if --fdat provided) ==="
UNPACKED_TAR_ROOT="${A7CII_MOD_ROOT:-${BENCH_DIR}/..}/unpacked_201/firmware.tar_unpacked"
if [[ -n "${FDAT_PATH}" ]]; then
  python3 -B ./runtime/analysis/prepare-assets.py \
    --firmware-root "${UNPACKED_TAR_ROOT}" \
    --fdat "${FDAT_PATH}" \
    --runtime "${QEMU_REPO}/runtime"
  python3 -B ./runtime/analysis/prepare-assets.py \
    --runtime "${QEMU_REPO}/runtime" \
    --check-runtime
  echo "Layer 2 a7c2-qemu build and Ver. 2.01 runtime import COMPLETE."
else
  echo "QEMU build complete. To import Ver. 2.01 runtime assets, pass --fdat /path/to/decrypted_201.fdat"
  echo "(Note: unpacked_201/firmware.tar_unpacked already matches 19/19 prepare-assets.py SHA-256 pins;"
  echo " prepare-assets.py also requires the 512-byte UDTRFIRM FDAT header SHA ee176eb36cadf11d...)."
fi
