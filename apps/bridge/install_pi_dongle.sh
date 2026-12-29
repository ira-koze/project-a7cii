#!/usr/bin/env bash
# Zero-Solder $15 Raspberry Pi Zero 2 W Pocket Dongle Installer
# Turns a headless Raspberry Pi into a 4-second Battery-Swap Auto-Restore Dongle
# + Zero-Install Wi-Fi Cinema Director's Remote for Sony ILCE-7CM2 (Ver. 2.01).
#
# Safety guarantees:
#   - 100% volatile camera RAM only (0 NAND writes, 0 NVRAM writes)
#   - Auto-generates a 32-byte cryptographically random pairing token stored chmod 600
#   - Use ONLY on a private hotspot or trusted local Wi-Fi (never expose publicly)
#
# Usage:
#   sudo bash apps/bridge/install_pi_dongle.sh [--dir /opt/sony-a7cii-feature-research] [--port 8742] [--rotate-token] [--dry-run]

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DEFAULT_REPO_DIR="$(cd "${SCRIPT_DIR}/../.." && pwd)"
INSTALL_DIR="${DEFAULT_REPO_DIR}"
PORT="8742"
COOLDOWN="60"
TOKEN_DIR="/etc/a7cii-bridge"
TOKEN_FILE="${TOKEN_DIR}/token"
SERVICE_USER="a7cii-bridge"
SERVICE_GROUP="a7cii-bridge"
STATE_DIR="/var/lib/a7cii-bridge"
PROFILE_PATH="${STATE_DIR}/profile.json"
UDEV_RULE="/etc/udev/rules.d/99-a7cii-bridge.rules"
SERVICE_NAME="a7cii-pocket-dongle.service"
SERVICE_SRC="${SCRIPT_DIR}/${SERVICE_NAME}"
SERVICE_DEST="/etc/systemd/system/${SERVICE_NAME}"
ROTATE_TOKEN=0
DRY_RUN=0

usage() {
  cat <<'EOF'
Usage: sudo bash install_pi_dongle.sh [OPTIONS]

Options:
  --dir <path>       Workspace directory containing apps/bridge/ (default: current repo root)
  --port <port>      TCP listen port for Director's Remote (default: 8742)
  --cooldown <sec>   Auto-Restore anti-loop cooldown seconds (default: 60)
  --rotate-token     Regenerate the 32-byte random pairing token (chmod 600)
  --dry-run          Print planned actions without modifying the system
  -h, --help         Show this help message
EOF
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --dir)
      [[ $# -ge 2 ]] || { echo "ERROR: --dir requires a path" >&2; exit 2; }
      INSTALL_DIR="$2"
      shift 2
      ;;
    --port)
      [[ $# -ge 2 ]] || { echo "ERROR: --port requires an integer" >&2; exit 2; }
      PORT="$2"
      shift 2
      ;;
    --cooldown)
      [[ $# -ge 2 ]] || { echo "ERROR: --cooldown requires an integer" >&2; exit 2; }
      COOLDOWN="$2"
      shift 2
      ;;
    --rotate-token)
      ROTATE_TOKEN=1
      shift
      ;;
    --dry-run)
      DRY_RUN=1
      shift
      ;;
    -h|--help)
      usage
      exit 0
      ;;
    *)
      echo "ERROR: Unknown option: $1" >&2
      usage >&2
      exit 2
      ;;
  esac
done

if ! [[ "${PORT}" =~ ^[0-9]+$ ]] || (( PORT < 1 || PORT > 65535 )); then
  echo "ERROR: --port must be an integer between 1 and 65535." >&2
  exit 2
fi

if ! [[ "${COOLDOWN}" =~ ^[0-9]+$ ]] || (( COOLDOWN < 5 || COOLDOWN > 3600 )); then
  echo "ERROR: --cooldown must be an integer between 5 and 3600." >&2
  exit 2
fi

if [[ -z "${INSTALL_DIR}" || "${INSTALL_DIR}" == *$'\n'* || "${INSTALL_DIR}" == *$'\r'* || "${INSTALL_DIR}" == *"%"* ]]; then
  echo "ERROR: Invalid --dir path (control characters or '%' are not allowed)." >&2
  exit 2
fi

if [[ ! -d "${INSTALL_DIR}" ]]; then
  echo "ERROR: Workspace directory does not exist: ${INSTALL_DIR}" >&2
  exit 1
fi

INSTALL_DIR="$(cd "${INSTALL_DIR}" && pwd -P)"
if [[ "${INSTALL_DIR}" == *$'\n'* || "${INSTALL_DIR}" == *$'\r'* || ! "${INSTALL_DIR}" =~ ^/[A-Za-z0-9._/-]+$ || "/${INSTALL_DIR}/" == *"/../"* ]]; then
  echo "ERROR: Canonical --dir must match ^/[A-Za-z0-9._/-]+$ with no whitespace, quotes, newlines, or %." >&2
  exit 2
fi

BRIDGE_PY="${INSTALL_DIR}/apps/bridge/bridge_server.py"
if [[ -L "${BRIDGE_PY}" || ! -f "${BRIDGE_PY}" ]]; then
  echo "ERROR: Missing ${BRIDGE_PY}. Point --dir to your local sony-a7cii-feature-research workspace." >&2
  exit 1
fi

if [[ ! -f "${SERVICE_SRC}" ]]; then
  echo "ERROR: Missing systemd template ${SERVICE_SRC}." >&2
  exit 1
fi

if (( DRY_RUN == 1 )); then
  echo "[DRY-RUN] Would install libusb-1.0-0, python3, python3-usb via apt-get"
  echo "[DRY-RUN] Would create unprivileged system user ${SERVICE_USER} and Sony USB udev rule ${UDEV_RULE} (054c:0e8a, 054c:0336)"
  echo "[DRY-RUN] Would create ${TOKEN_DIR} (chmod 700, ${SERVICE_USER}:${SERVICE_GROUP}) and 32-byte random token at ${TOKEN_FILE} (chmod 600)"
  echo "[DRY-RUN] Would render hardened ${SERVICE_DEST} pointing to \"${BRIDGE_PY}\" (--watch-auto-restore --bind 0.0.0.0 --port ${PORT} --profile-path ${PROFILE_PATH})"
  echo "[DRY-RUN] Would enable and restart ${SERVICE_NAME} via systemctl"
  exit 0
fi

if [[ "${EUID:-$(id -u)}" -ne 0 ]]; then
  echo "ERROR: Run with sudo: sudo bash $0" >&2
  exit 1
fi

echo "==> Installing system USB transport dependencies (libusb + python3 + pyusb)..."
if command -v apt-get >/dev/null 2>&1; then
  apt-get update -qq
  DEBIAN_FRONTEND=noninteractive apt-get install -y -qq libusb-1.0-0 python3 python3-usb
else
  echo "WARN: apt-get not found; ensure libusb-1.0, python3, and pyusb are installed manually." >&2
fi

echo "==> Provisioning dedicated unprivileged service account (${SERVICE_USER}) and Sony USB udev rule..."
if ! id -u "${SERVICE_USER}" >/dev/null 2>&1; then
  useradd --system --no-create-home --shell /usr/sbin/nologin --user-group "${SERVICE_USER}"
fi

if [[ -L "${UDEV_RULE}" ]]; then
  echo "ERROR: Refusing to write through symlink ${UDEV_RULE}." >&2
  exit 1
fi
cat > "${UDEV_RULE}" <<EOF
# Grant unprivileged ${SERVICE_USER} service access to Sony a7C II USB PIDs only (0 NAND writes)
SUBSYSTEM=="usb", ATTR{idVendor}=="054c", ATTR{idProduct}=="0e8a", MODE="0660", GROUP="${SERVICE_GROUP}"
SUBSYSTEM=="usb", ATTR{idVendor}=="054c", ATTR{idProduct}=="0336", MODE="0660", GROUP="${SERVICE_GROUP}"
EOF
chmod 644 "${UDEV_RULE}"
if command -v udevadm >/dev/null 2>&1; then
  udevadm control --reload-rules || true
  udevadm trigger --subsystem-match=usb --attr-match=idVendor=054c || true
fi

echo "==> Provisioning 32-byte cryptographic pairing token (${TOKEN_FILE}, chmod 600)..."
if [[ -L "${TOKEN_DIR}" || -L "${TOKEN_FILE}" ]]; then
  echo "ERROR: Refusing to operate on symlink token path (${TOKEN_DIR} / ${TOKEN_FILE})." >&2
  exit 1
fi
mkdir -p "${TOKEN_DIR}"
if [[ -L "${TOKEN_DIR}" || -L "${TOKEN_FILE}" ]]; then
  echo "ERROR: Refusing to operate on symlink token path (${TOKEN_DIR} / ${TOKEN_FILE})." >&2
  exit 1
fi
chown "${SERVICE_USER}:${SERVICE_GROUP}" "${TOKEN_DIR}"
chmod 700 "${TOKEN_DIR}"
if [[ ! -f "${TOKEN_FILE}" || "${ROTATE_TOKEN}" -eq 1 ]]; then
  (
    umask 077
    TMP_TOK="$(mktemp "${TOKEN_DIR}/token.XXXXXX")"
    PYTHONDONTWRITEBYTECODE=1 python3 -B -c 'import secrets; print(secrets.token_urlsafe(32))' > "${TMP_TOK}"
    chown "${SERVICE_USER}:${SERVICE_GROUP}" "${TMP_TOK}"
    chmod 600 "${TMP_TOK}"
    mv -f "${TMP_TOK}" "${TOKEN_FILE}"
  )
fi
if [[ -L "${TOKEN_FILE}" ]]; then
  echo "ERROR: Refusing to chmod symlink ${TOKEN_FILE}." >&2
  exit 1
fi
chown "${SERVICE_USER}:${SERVICE_GROUP}" "${TOKEN_FILE}"
chmod 600 "${TOKEN_FILE}"

echo "==> Installing hardened systemd unit ${SERVICE_DEST}..."
if [[ -L "${SERVICE_DEST}" ]]; then
  echo "ERROR: Refusing to write through symlink ${SERVICE_DEST}." >&2
  exit 1
fi
cat > "${SERVICE_DEST}" <<EOF
[Unit]
Description=Sony a7C II Pocket Auto-Restore Dongle & Wireless Director's Remote
After=network-online.target
Wants=network-online.target

[Service]
Type=simple
User=${SERVICE_USER}
Group=${SERVICE_GROUP}
StateDirectory=a7cii-bridge
StateDirectoryMode=0700
WorkingDirectory=${INSTALL_DIR}
Environment=PYTHONDONTWRITEBYTECODE=1
Environment=PYTHONUNBUFFERED=1
ExecStart=/usr/bin/python3 -B "${BRIDGE_PY}" --watch-auto-restore --bind 0.0.0.0 --port ${PORT} --token-file ${TOKEN_FILE} --profile-path ${PROFILE_PATH} --auto-restore-cooldown ${COOLDOWN}
Restart=on-failure
RestartSec=3
NoNewPrivileges=true
PrivateTmp=true
ProtectHome=read-only
ProtectSystem=strict
ProtectKernelTunables=true
ProtectKernelModules=true
ProtectControlGroups=true
RestrictSUIDSGID=true
UMask=0077

[Install]
WantedBy=multi-user.target
EOF
chmod 644 "${SERVICE_DEST}"

if command -v systemctl >/dev/null 2>&1; then
  systemctl daemon-reload
  systemctl enable "${SERVICE_NAME}"
  systemctl restart "${SERVICE_NAME}"
else
  echo "WARN: systemctl not available; start manually with ExecStart from ${SERVICE_DEST}." >&2
fi

PI_IP="$(hostname -I 2>/dev/null | awk '{print $1}')"
PI_IP="${PI_IP:-<pi-ip>}"

echo ""
echo "========================================================================"
echo "Sony a7C II Pocket Auto-Restore Dongle & Wireless Remote INSTALLED"
echo "========================================================================"
echo "Web Remote   : http://${PI_IP}:${PORT}/remote"
echo "Pairing Token: stored chmod 600 at ${TOKEN_FILE}"
echo "View Token   : sudo cat ${TOKEN_FILE}"
echo "Service Logs : sudo journalctl -u ${SERVICE_NAME} -f"
echo "Safety       : 100% volatile RAM only (0 NAND, 0 NVRAM writes)"
echo "========================================================================"
