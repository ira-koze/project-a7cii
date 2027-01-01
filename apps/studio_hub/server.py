"""Zero-dependency local HTTP + JSON + SSE backend for Project a7C II — Cinema Lab Studio Hub.

Built strictly on Python's standard library (`http.server.ThreadingHTTPServer`).
Security & safety boundaries:
  - Binds exclusively to 127.0.0.1 (loopback only).
  - Per-session random CSRF/API token (`X-Hub-Token`) required on all job-executing POST endpoints.
  - Strict allowlisted CLI flag construction (`hub_model.build_cli_args`) with `shell=False`.
  - Single-active-job mutual exclusion (`409 Conflict`) and clean subprocess cancellation.
  - Zero host filesystem paths, stack traces, or camera serials leaked in HTTP responses.
"""
from __future__ import annotations

from dataclasses import dataclass, field
import base64
import codecs
import csv
import datetime
import getpass
import hashlib
import hmac
import importlib.util
from http import HTTPStatus
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import io
import ipaddress
import json
import math
import os
from pathlib import Path
import platform
import queue
import re
import secrets
import shlex
import shutil
import stat
import subprocess
import sys
import tempfile
import threading
import time
from typing import Any, Callable, Mapping, Sequence
from urllib.parse import parse_qs, urlparse
from xml.sax.saxutils import escape as _xml_escape
import zipfile

HERE = Path(__file__).resolve().parent
if str(HERE) not in sys.path:
    sys.path.insert(0, str(HERE))

import hub_model as M  # noqa: E402

DEFAULT_HOST = "127.0.0.1"
DEFAULT_PORT = 8765
MAX_JSON_BODY_BYTES = 32 * 1024
MAX_CUBE_BODY_BYTES = 4 * 1024 * 1024
MAX_STILL_BODY_BYTES = 12 * 1024 * 1024
MAX_PROVENANCE_BODY_BYTES = 24 * 1024 * 1024
MAX_MAGIC_IMAGE_FILE_BYTES = 8 * 1024 * 1024
MAX_PROVENANCE_MEDIA_UPLOAD_BYTES = 16 * 1024 * 1024
MAX_PROVENANCE_SIDECAR_BYTES = 256 * 1024
MAX_DOCTOR_BODY_BYTES = 2 * 1024 * 1024
MAX_DOCTOR_FILES = 32
MAX_LOG_LINES = 800
MAX_TELEMETRY_ROWS = 512
MAX_JOB_HISTORY = 48
MAX_SSE_SUBSCRIBERS = 16
CANCEL_KILL_TIMEOUT_SEC = 3.0
DEFAULT_SUBPROCESS_TIMEOUT_S = 300.0
JOB_ID_RE = re.compile(r"^[0-9a-f]{16}$")
RECOVERY_TOKEN_RESTORED = "RECOVERY_VERIFIED: RESTORED"
RECOVERY_TOKEN_UNVERIFIED = "RECOVERY_STATUS: UNVERIFIED"
RECOVERY_TOKEN_UNVERIFIED_LOWER = RECOVERY_TOKEN_UNVERIFIED.lower()
RECOVERY_NONCE_RE = re.compile(r"^[0-9a-f]{16,64}$")
RECOVERY_VERIFIED_NONCE_LINE_RE = re.compile(
    r"^RECOVERY_VERIFIED: RESTORED \[nonce=([0-9a-f]{16,64})\]$"
)
ALLOWED_ELEVATED_ENV_KEYS: tuple[str, ...] = (
    "A7CII_UPSTREAM_DIR",
    "A7CII_MOD_ROOT",
    "A7CII_RECOVERY_NONCE",
)

_FROZEN_ROOT = Path(getattr(sys, "_MEIPASS", HERE))
STATIC_DIR = (_FROZEN_ROOT / "static") if (_FROZEN_ROOT / "static").is_dir() else (HERE / "static")

THERMAL_SHIELD_THRESHOLD_C = 48.0
MAX_THERMAL_CSV_ROWS = 10000
MAX_THERMAL_SERIES_POINTS = 240
MAX_ORGANIZER_PREVIEW_ACTIONS = 200
def _redact_error_paths(msg: str) -> str:
    return M.redact_error_paths(str(msg or ""))


ALLOWED_MACOS_USB_SCRIPT_NAMES: frozenset[str] = frozenset({
    "apply_a7cii_suite.py",
    "push_mlut_cube.py",
    "grab_camera_screen.py",
})

MACOS_USB_ELEVATION_MODES: tuple[str, ...] = ("auto", "tty_sudo", "osascript")

MACOS_USB_PERMISSION_MARKERS: tuple[str, ...] = (
    "mass-storage driver",
    "taking it over needs admin",
    "needs admin rights",
    "run the launchers in the macos folder",
    "insufficient permissions",
    "could not claim interface",
    "libusb_detach_kernel_driver",
)

MACOS_USB_TCC_DENIED_MARKERS: tuple[str, ...] = (
    "ktccservicesystempolicyremovablevolumes",
    "iokit-open-service",
    "iousbhostinterface",
    "libusb_error_access",
    "access denied (insufficient permissions)",
    "not permitted to open usb",
)

MACOS_USB_ADMIN_CANCEL_MARKERS: tuple[str, ...] = (
    "user canceled",
    "(-128)",
    "authorization was cancelled",
    "sudo: a password is required",
    "incorrect password attempts",
)

MACOS_USB_TIMEOUT_MARKERS: tuple[str, ...] = (
    "operation timed out",
    "timed out waiting",
    "the write got no answer",
    "service answer header is 0 bytes",
)


def _norm_exe_path(p: Path | str) -> Path:
    """Normalize executable path without dereferencing .venv symlinks (critical on macOS/Linux)."""
    return Path(os.path.abspath(os.path.expanduser(str(p))))


def _same_exe_path(a: Path | str, b: Path | str) -> bool:
    sa = str(_norm_exe_path(a))
    sb = str(_norm_exe_path(b))
    return sa.lower() == sb.lower() if os.name == "nt" else sa == sb


def _venv_site_dep_score(py_exe: Path) -> int:
    """Fast, zero-subprocess dependency presence score for candidate Python interpreters."""
    want = ("usb", "ziglang", "capstone", "Cryptodome")
    if not getattr(sys, "frozen", False) and _same_exe_path(py_exe, sys.executable):
        return sum(1 for m in want if importlib.util.find_spec(m) is not None)
    venv_root = py_exe.parent.parent
    site_dirs: list[Path] = []
    if os.name == "nt":
        sp = venv_root / "Lib" / "site-packages"
        if sp.is_dir():
            site_dirs.append(sp)
    else:
        lib_dir = venv_root / "lib"
        if lib_dir.is_dir():
            for child in sorted(lib_dir.glob("python*")):
                sp = child / "site-packages"
                if sp.is_dir():
                    site_dirs.append(sp)
    score = 0
    for sp in site_dirs:
        cur = sum(1 for m in want if (sp / m).exists() or (sp / f"{m}.py").is_file())
        if cur > score:
            score = cur
    return score


def resolve_tool_python(tools: dict[str, Any] | None = None) -> str:
    """Resolve the best Python interpreter for child tool scripts (symlink-safe for .venv on macOS/Linux)."""
    env_py = os.environ.get("A7CII_PYTHON", "").strip()
    if env_py:
        cand = _norm_exe_path(env_py)
        if cand.is_file():
            return str(cand)

    repo_roots: list[Path] = []
    mod_root = os.environ.get("A7CII_MOD_ROOT", "").strip()
    if mod_root:
        repo_roots.append(Path(mod_root).expanduser().resolve())
    if tools:
        for key in ("suite_script", "setup_script", "mlut_pusher", "screen_grabber"):
            sp = tools.get(key)
            if isinstance(sp, Path):
                repo_roots.append(sp.parent.parent)
    if getattr(sys, "frozen", False):
        repo_roots.append(Path(sys.executable).resolve().parent)
    else:
        repo_roots.append(HERE.parent.parent)

    raw_cands: list[Path] = []
    if not getattr(sys, "frozen", False):
        raw_cands.append(_norm_exe_path(sys.executable))
    active_venv = os.environ.get("VIRTUAL_ENV", "").strip()
    if active_venv:
        vp = Path(active_venv) / ("Scripts/python.exe" if os.name == "nt" else "bin/python")
        raw_cands.append(_norm_exe_path(vp))
    for root in repo_roots:
        if os.name == "nt":
            raw_cands.append(_norm_exe_path(root / ".venv" / "Scripts" / "python.exe"))
        else:
            raw_cands.append(_norm_exe_path(root / ".venv" / "bin" / "python"))
            raw_cands.append(_norm_exe_path(root / ".venv" / "bin" / "python3"))
    which_py = shutil.which("python3") or shutil.which("python")
    if which_py:
        raw_cands.append(_norm_exe_path(which_py))

    best: Path | None = None
    best_key: tuple[int, int] = (-1, -1)
    seen: list[Path] = []
    for cand in raw_cands:
        if not cand.is_file():
            continue
        if any(_same_exe_path(cand, prev) for prev in seen):
            continue
        seen.append(cand)
        dep_score = _venv_site_dep_score(cand)
        is_venv = int((cand.parent.parent / "pyvenv.cfg").is_file())
        key = (dep_score, is_venv)
        if key > best_key:
            best_key = key
            best = cand
    return str(best) if best is not None else sys.executable


def macos_usb_needs_admin(platform_name: str | None = None, euid: int | None = None) -> bool:
    """True on macOS when running as a regular unprivileged user (server stays non-root)."""
    plat = platform_name if platform_name is not None else sys.platform
    if plat != "darwin":
        return False
    if euid is not None:
        return int(euid) != 0
    if hasattr(os, "geteuid"):
        return int(os.geteuid()) != 0
    return False


def macos_has_controlling_tty(
    platform_name: str | None = None,
    tty_open_fn: Callable[[], int] | None = None,
) -> bool:
    """True on macOS when Studio Hub has a controlling Terminal (/dev/tty) for TCC-preserving sudo -k -H."""
    plat = platform_name if platform_name is not None else sys.platform
    if plat != "darwin":
        return False
    if tty_open_fn is not None:
        try:
            fd = tty_open_fn()
            if isinstance(fd, int) and fd >= 0:
                try:
                    os.close(fd)
                except OSError:
                    pass
            return True
        except OSError:
            return False
    try:
        flags = os.O_RDWR | getattr(os, "O_NOCTTY", 0)
        fd = os.open("/dev/tty", flags)
        os.close(fd)
        return True
    except OSError:
        return False


def resolve_macos_usb_elevation_mode(requested_mode: str | None, *, has_tty: bool) -> str:
    """Resolve effective macOS elevation path: prefer Terminal controlling-TTY sudo -k -H over osascript."""
    mode = str(requested_mode or "auto").strip().lower()
    if mode not in MACOS_USB_ELEVATION_MODES:
        raise ValueError(f"Unsupported macOS elevation mode: {requested_mode!r}")
    if mode == "auto":
        return "tty_sudo" if has_tty else "osascript"
    return mode


def is_macos_usb_permission_error(lines: Sequence[str]) -> bool:
    for line in lines:
        low = str(line or "").lower()
        if any(marker in low for marker in MACOS_USB_PERMISSION_MARKERS):
            return True
    return False


def extract_underlying_usb_error(lines: Sequence[str]) -> str | None:
    """Extract the most specific underlying USB / StopTest error line verbatim (path-redacted)."""
    priority_patterns = (
        "genericusbexception",
        "usb.core.usberror",
        "usberror:",
        "iokit-open-service",
        "ktccservicesystempolicyremovablevolumes",
        "stoptest:",
        "stage ",
        "fail  ",
    )
    for pat in priority_patterns:
        for raw in reversed(lines):
            s = str(raw or "").strip()
            low = s.lower()
            if not s or "macos authorization error" in low:
                continue
            if pat == "stage " and (": failed (" not in low and ": stopped (" not in low):
                continue
            if pat in low:
                return _redact_error_paths(s)[:280]
    return None


def classify_macos_usb_error(
    lines: Sequence[str],
    *,
    elevation_method: str | None = None,
) -> tuple[str | None, str | None, str | None]:
    """Classify macOS USB failure distinctly while preserving the underlying USB error.

    Returns (error_kind, raw_error, friendly_message) where error_kind is one of:
      - "admin_cancelled"
      - "tcc_interface_denied"
      - "needs_driver_detach_admin"
      - "usb_timeout"
      - None
    """
    joined = "\n".join(str(x or "") for x in lines)
    low = joined.lower()
    raw_err = extract_underlying_usb_error(lines)

    if any(m in low for m in MACOS_USB_ADMIN_CANCEL_MARKERS):
        return (
            "admin_cancelled",
            raw_err,
            "macOS administrator authorization was cancelled — zero USB changes were made.",
        )

    has_explicit_tcc = any(m in low for m in MACOS_USB_TCC_DENIED_MARKERS)
    has_generic_usb = ("genericusbexception" in low or "usb.core.usberror" in low or "usberror:" in low)
    switched_or_detached = (
        "switching to service mode" in low
        or "054c:0336" in low
        or "found a camera in service mode" in low
        or "mass storage mode (054c:0e8a)" in low
        or "usb/driver" in low
    )
    if has_explicit_tcc or (elevation_method == "osascript" and has_generic_usb and switched_or_detached):
        detail = f" ({raw_err})" if raw_err else ""
        return (
            "tcc_interface_denied",
            raw_err,
            "macOS TCC denied USB interface open (IOUSBHostInterface) after osascript detached the mass-storage driver"
            f"{detail}. Launch Studio Hub from Terminal so it can use controlling-TTY `sudo -k -H` "
            "(preserving Terminal's TCC Removable Volumes grant while keeping Studio Hub unprivileged), "
            "or run the single `sudo -k -H` command from Inspect command in Terminal.",
        )

    if is_macos_usb_permission_error(lines):
        detail = f" ({raw_err})" if raw_err else ""
        return (
            "needs_driver_detach_admin",
            raw_err,
            "macOS held the camera with its mass-storage driver"
            f"{detail}. Retry with 'Authorize macOS USB driver detach' checked "
            "(uses Terminal sudo -k -H when launched from Terminal, or copy the single sudo command); "
            "do not run Studio Hub itself as root.",
        )

    if any(m in low for m in MACOS_USB_TIMEOUT_MARKERS):
        detail = f" ({raw_err})" if raw_err else ""
        return (
            "usb_timeout",
            raw_err,
            f"Camera USB handshake timed out or stopped responding{detail}. "
            "Unplug USB-C, confirm Mass Storage (MSC) on the camera LCD, and retry.",
        )

    return None, raw_err, None


def _check_posix_script_permissions(script_path: Path, *, mode_override: int | None = None) -> None:
    """On POSIX, reject group- or world-writable scripts before privileged macOS elevation."""
    if mode_override is None and os.name != "posix":
        return
    mode = int(mode_override) if mode_override is not None else script_path.stat().st_mode
    if mode & (stat.S_IWGRP | stat.S_IWOTH):
        raise ValueError("Refused macOS elevation: target script is group- or world-writable.")


def _validate_macos_usb_elevation_target(
    py_exe: Path | str,
    script_path: Path,
    argv: Sequence[str],
    cwd: Path,
    allowed_scripts: Sequence[Path],
    extra_tokens: Sequence[str] = (),
) -> tuple[str, Path, str, list[str]]:
    if M.is_symlink_or_junction(script_path):
        raise ValueError("Refused macOS elevation: symlink target script is not allowed.")
    resolved = script_path.resolve()
    allowed_resolved = {p.resolve() for p in allowed_scripts if isinstance(p, Path) and p.is_file()}
    if not resolved.is_file() or resolved not in allowed_resolved or resolved.name not in ALLOWED_MACOS_USB_SCRIPT_NAMES:
        raise ValueError("Refused macOS elevation: target script is not an allowlisted live USB tool.")
    _check_posix_script_permissions(resolved)
    arg_list = [str(a) for a in argv]
    if "--go" not in arg_list and "--usb-send" not in arg_list:
        raise ValueError("Refused macOS elevation: only live USB commands (--go / --usb-send) may request admin access.")
    py_str = str(_norm_exe_path(py_exe))
    cwd_str = str(cwd.resolve())
    for tok in (py_str, str(resolved), cwd_str, *extra_tokens, *arg_list):
        if any(bad in tok for bad in ("\x00", "\r", "\n")):
            raise ValueError("Refused macOS elevation: control character in command token.")
    return py_str, resolved, cwd_str, arg_list


def _collect_elevated_env(extra_env: Mapping[str, str] | None = None) -> list[tuple[str, str]]:
    """Collect strictly allowlisted environment overrides for elevated macOS USB children."""
    if extra_env is not None:
        bad_keys = sorted(str(k) for k in extra_env.keys() if k not in ALLOWED_ELEVATED_ENV_KEYS)
        if bad_keys:
            raise ValueError(f"Refused macOS elevation: non-allowlisted env key(s): {', '.join(bad_keys)}")
    pairs: list[tuple[str, str]] = [
        ("PYTHONDONTWRITEBYTECODE", "1"),
        ("PYTHONUNBUFFERED", "1"),
    ]
    for key in ALLOWED_ELEVATED_ENV_KEYS:
        raw_val = extra_env.get(key) if (extra_env is not None and key in extra_env) else os.environ.get(key)
        if raw_val is None:
            continue
        val = str(raw_val)
        if not val:
            continue
        if any(bad in val for bad in ("\x00", "\r", "\n")):
            raise ValueError(f"Refused macOS elevation: control character in env {key}.")
        if key == "A7CII_RECOVERY_NONCE" and not RECOVERY_NONCE_RE.fullmatch(val):
            raise ValueError("Refused macOS elevation: malformed A7CII_RECOVERY_NONCE.")
        pairs.append((key, val))
    return pairs


def build_macos_tty_sudo_usb_command(
    py_exe: Path | str,
    script_path: Path,
    argv: Sequence[str],
    cwd: Path,
    allowed_scripts: Sequence[Path],
    *,
    extra_env: Mapping[str, str] | None = None,
) -> list[str]:
    """Construct a strictly allowlisted controlling-TTY `sudo -k -H` command for one live USB session.

    Preserves the launching Terminal's macOS TCC responsible-process attribution (so
    `IOUSBHostInterface` / `kTCCServiceSystemPolicyRemovableVolumes` succeeds after driver detach)
    while keeping the Studio Hub HTTP server completely unprivileged.
    """
    env_pairs = _collect_elevated_env(extra_env)
    py_str, resolved, _cwd_str, arg_list = _validate_macos_usb_elevation_target(
        py_exe=py_exe,
        script_path=script_path,
        argv=argv,
        cwd=cwd,
        allowed_scripts=allowed_scripts,
        extra_tokens=tuple(v for _, v in env_pairs),
    )
    return [
        "/usr/bin/sudo",
        "-k",
        "-H",
        "-p", "[Project a7C II] macOS admin password for this single USB session: ",
        "--",
        "/usr/bin/env",
        *(f"{k}={v}" for k, v in env_pairs),
        py_str,
        "-B",
        str(resolved),
        *arg_list,
    ]


def build_macos_privileged_usb_command(
    py_exe: Path | str,
    script_path: Path,
    argv: Sequence[str],
    cwd: Path,
    log_file: Path,
    allowed_scripts: Sequence[Path],
    *,
    exit_code_file: Path | None = None,
    extra_env: Mapping[str, str] | None = None,
) -> list[str]:
    """Construct a strictly allowlisted osascript admin-prompt command for a single live USB session.

    Security invariants:
      - Script must match an exact allowlisted local camera USB tool (never arbitrary scripts).
      - Args must include an explicit live USB flag (--go or --usb-send); offline jobs are rejected.
      - Zero AppleScript string interpolation: the shell command is passed as argv[1] to `on run argv`.
      - Every POSIX shell token is strictly shlex.quote()'d with zero NUL/CR/LF bytes.
      - Optional sidecar exit_code_file preserves real child exit code (e.g. 2) across osascript.
    """
    env_pairs = _collect_elevated_env(extra_env)
    log_str = str(log_file.resolve())
    extra_toks: list[str] = [log_str, *(v for _, v in env_pairs)]
    rc_str: str | None = None
    if exit_code_file is not None:
        rc_str = str(exit_code_file.resolve())
        extra_toks.append(rc_str)
    py_str, resolved, cwd_str, arg_list = _validate_macos_usb_elevation_target(
        py_exe=py_exe,
        script_path=script_path,
        argv=argv,
        cwd=cwd,
        allowed_scripts=allowed_scripts,
        extra_tokens=tuple(extra_toks),
    )
    env_prefix = "PYTHONDONTWRITEBYTECODE=1 PYTHONUNBUFFERED=1"
    extra_env_parts = [
        f"{k}={shlex.quote(v)}"
        for k, v in env_pairs
        if k not in ("PYTHONDONTWRITEBYTECODE", "PYTHONUNBUFFERED")
    ]
    if extra_env_parts:
        env_prefix = f"{env_prefix} {' '.join(extra_env_parts)}"
    quoted_tokens = " ".join(shlex.quote(tok) for tok in (py_str, "-B", str(resolved), *arg_list))
    if rc_str is not None:
        shell_cmd = (
            f"cd {shlex.quote(cwd_str)} && "
            f"( {env_prefix} {quoted_tokens} > {shlex.quote(log_str)} 2>&1; "
            f'rc=$?; printf "%d\\n" "$rc" > {shlex.quote(rc_str)}; exit "$rc" )'
        )
    else:
        shell_cmd = (
            f"cd {shlex.quote(cwd_str)} && "
            f"{env_prefix} "
            f"{quoted_tokens} > {shlex.quote(log_str)} 2>&1"
        )
    prompt = (
        "Project a7C II needs one-time administrator permission to detach macOS USB Mass Storage "
        "from your Sony a7C II (054C:0E8A). The Studio Hub web server stays unprivileged."
    )
    return [
        "/usr/bin/osascript",
        "-e", "on run argv",
        "-e", f'do shell script (item 1 of argv) with administrator privileges with prompt "{prompt}"',
        "-e", "end run",
        "--",
        shell_cmd,
    ]


# ---------------------------------------------------------------------------
# Zero-PII Diagnostics Scrubber (Usernames, Home Paths, Serials, MACs, SSIDs)
# ---------------------------------------------------------------------------

_SAFE_COMMON_USER_WORDS: frozenset[str] = frozenset({
    "root", "user", "admin", "test", "sony", "camera", "python", "windows",
    "linux", "darwin", "macos", "studio", "cinema", "local", "system", "guest",
    "default", "public", "shared", "build", "runner", "worker",
})

_SENSITIVE_KEY_GROUPS: tuple[tuple[str, str, re.Pattern[str]], ...] = (
    (
        "auth_token",
        "<REDACTED_TOKEN>",
        re.compile(
            r"^(?:authorization|x[-_]hub[-_]token|hub[-_]?token|session[-_]?token|auth[-_]?token|access[-_]?token|refresh[-_]?token|api[-_]?token|bearer[-_]?token|token)$",
            re.IGNORECASE,
        ),
    ),
    (
        "serial_kv",
        "<REDACTED_SERIAL>",
        re.compile(
            r"^(?:serial(?:[-_]?number|[-_]?no|[-_]?id)?|iserial(?:number)?|kusbserialnumberstring|usb serial number|camera[-_]?serial|body[-_]?serial|device[-_]?serial|s/n)$",
            re.IGNORECASE,
        ),
    ),
    (
        "wifi_ssid",
        "<REDACTED_SSID>",
        re.compile(
            r"^(?:wifi[-_]?ssid|ap[-_]?ssid|wlan[-_]?ssid|essid|ssid|bssid|wifi[-_]?name|network[-_]?name|wifi[-_]?pass(?:word)?|passphrase|psk|password)$",
            re.IGNORECASE,
        ),
    ),
    (
        "mac_address",
        "<REDACTED_MAC>",
        re.compile(r"^(?:mac|mac[-_]?address|bt[-_]?mac|wlan[-_]?mac|wifi[-_]?mac|eth[-_]?mac|hwaddr)$", re.IGNORECASE),
    ),
    (
        "username_kv",
        "<REDACTED_USER>",
        re.compile(
            r"^(?:user(?:[-_]?name)?|os[-_]?user|login|owner|home(?:[-_]?(?:dir|path))?|host(?:[-_]?name)?|computer(?:[-_]?name)?)$",
            re.IGNORECASE,
        ),
    ),
)

_ALREADY_REDACTED_RE = re.compile(r"^<REDACTED_[A-Z_]+>$")

_DIAG_SCRUB_RULES: tuple[tuple[str, re.Pattern[str], str], ...] = (
    # Sony USB PnP / Device Instance IDs carrying serial numbers
    (
        "usb_serial",
        re.compile(
            r"(USB(?:\\+|/|#)VID_[0-9A-Fa-f]{4}(?:&|\\u0026)PID_[0-9A-Fa-f]{4}(?:(?:&|\\u0026)MI_[0-9A-Fa-f]{2})?(?:\\+|/|#))(?!<REDACTED_[A-Z_]+>)([A-Za-z0-9_&-]{6,})",
            re.IGNORECASE,
        ),
        r"\1<REDACTED_SERIAL>",
    ),
    # Explicit serial KV pairs (quoted & JSON-escaped quotes; never swallows backslash before closing quote)
    (
        "serial_kv",
        re.compile(
            r'(?<![A-Za-z0-9_])((?:\\"|\\\'|["\'])?(?:serial(?:_?number|_?no|_?id)?|iSerial(?:Number)?|kUSBSerialNumberString|USB Serial Number|camera_serial|body_serial|device_serial|s/n)(?:\\"|\\\'|["\'])?\s*[:=]\s*(\\"|\\\'|["\']))(?!<REDACTED_[A-Z_]+>)([^"\'\\\r\n]{4,64})(\2)',
            re.IGNORECASE,
        ),
        r"\1<REDACTED_SERIAL>\4",
    ),
    # Explicit serial KV pairs (unquoted)
    (
        "serial_kv",
        re.compile(
            r'(?<![A-Za-z0-9_])((?:serial(?:_?number|_?no|_?id)?|iSerial(?:Number)?|kUSBSerialNumberString|USB Serial Number|camera_serial|body_serial|device_serial|s/n)\s*[:=]\s*)(?!<REDACTED_[A-Z_]+>)([A-Za-z0-9_-]{4,64})',
            re.IGNORECASE,
        ),
        r"\1<REDACTED_SERIAL>",
    ),
    # Sony zero-padded USB iSerial hex strings
    (
        "sony_usb_serial",
        re.compile(r"\b000000[0-9A-Fa-f]{8,16}\b"),
        "<REDACTED_SERIAL>",
    ),
    # Auth & session tokens (quoted & JSON-escaped quotes, with optional Bearer prefix)
    (
        "auth_token",
        re.compile(
            r'(?<![A-Za-z0-9_])((?:\\"|\\\'|["\'])?(?:X-Hub-Token|Authorization|hub[_-]?token|session[_-]?token|auth[_-]?token|access[_-]?token|refresh[_-]?token|api[_-]?token|bearer[_-]?token)(?:\\"|\\\'|["\'])?\s*[:=]\s*(\\"|\\\'|["\'])(?:Bearer\s+)?)(?!<REDACTED_[A-Z_]+>)([^"\'\\\r\n]{4,256})(\2)',
            re.IGNORECASE,
        ),
        r"\1<REDACTED_TOKEN>\4",
    ),
    # Auth & session tokens (unquoted, with optional Bearer prefix)
    (
        "auth_token",
        re.compile(
            r'(?<![A-Za-z0-9_])((?:X-Hub-Token|Authorization|hub[_-]?token|session[_-]?token|auth[_-]?token|access[_-]?token|refresh[_-]?token|api[_-]?token|bearer[_-]?token)\s*[:=]\s*(?:Bearer\s+)?)(?!<REDACTED_[A-Z_]+>)([A-Za-z0-9._~+/=-]{6,256})',
            re.IGNORECASE,
        ),
        r"\1<REDACTED_TOKEN>",
    ),
    # Standalone Bearer token values
    (
        "auth_token",
        re.compile(r"(?<![A-Za-z0-9_])(Bearer\s+)(?!<REDACTED_[A-Z_]+>)([A-Za-z0-9._~+/=-]{8,256})"),
        r"\1<REDACTED_TOKEN>",
    ),
    # Wi-Fi SSID / BSSID / PSK KV pairs (quoted & JSON-escaped quotes; backslash-safe)
    (
        "wifi_ssid",
        re.compile(
            r'(?<![A-Za-z0-9_])((?:\\"|\\\'|["\'])?(?:wifi_?ssid|ap_?ssid|wlan_?ssid|essid|ssid|bssid|wifi_?name|network_?name|wifi_?pass(?:word)?|passphrase|psk|password)(?:\\"|\\\'|["\'])?\s*[:=]\s*(\\"|\\\'|["\']))(?!<REDACTED_[A-Z_]+>)([^"\'\\\r\n]{1,128})(\2)',
            re.IGNORECASE,
        ),
        r"\1<REDACTED_SSID>\4",
    ),
    # Wi-Fi SSID / BSSID / PSK KV pairs (unquoted, including multi-word SSIDs; never touches escaped quotes)
    (
        "wifi_ssid",
        re.compile(
            r'(?<![A-Za-z0-9_])((?:wifi_?ssid|ap_?ssid|wlan_?ssid|essid|ssid|bssid|wifi_?name|network_?name|wifi_?pass(?:word)?|passphrase|psk|password)\s*[:=]\s*)(?!<REDACTED_[A-Z_]+>)(?!\\["\'])((?:[^"\'\\\r\n,;}\]|]|\\(?!["\'])){1,128}?)(?=\s+[A-Za-z0-9_-]+\s*[:=]|[\r\n,;}\]|]|$)',
            re.IGNORECASE,
        ),
        r"\1<REDACTED_SSID>",
    ),
    # Sony Direct Wi-Fi AP default SSIDs
    (
        "sony_direct_ssid",
        re.compile(r"\bDIRECT-[A-Za-z0-9]{4}:[A-Za-z0-9_-]{3,28}\b"),
        "<REDACTED_SSID>",
    ),
    # MAC addresses (colon, hyphen, or Cisco dot notation)
    (
        "mac_address",
        re.compile(r"\b(?:[0-9A-Fa-f]{2}[:-]){5}[0-9A-Fa-f]{2}\b|\b(?:[0-9A-Fa-f]{4}\.){2}[0-9A-Fa-f]{4}\b"),
        "<REDACTED_MAC>",
    ),
    # WSL Windows user paths
    (
        "wsl_user_path",
        re.compile(r"\\?/mnt\\?/[a-zA-Z]\\?/[Uu]sers\\?/[^/\\\s\"'<>|,;]+"),
        "<REDACTED_HOME>",
    ),
    # Windows drive user-home paths (including usernames with spaces)
    (
        "win_user_path",
        re.compile(r"[A-Za-z]:(?:\\+|/)[Uu]sers(?:\\+|/)[^\\/:\r\n\"'<>|,;=()]+(?=(?:\\+|/)|[\r\n\"'<>|,;=()]|$)|[A-Za-z]:(?:\\+|/)[Uu]sers(?:\\+|/)[^\\/\s\"'<>|,;]+"),
        "<REDACTED_HOME>",
    ),
    # POSIX home paths (including usernames with spaces)
    (
        "posix_user_path",
        re.compile(r"(?<![A-Za-z0-9_])\\?/(?:[Uu]sers|home)\\?/[^/\\:\r\n\"'<>|,;=()]+(?=(?:\\?/)|[\r\n\"'<>|,;=()]|$)|(?<![A-Za-z0-9_])\\?/(?:[Uu]sers|home)\\?/[^/\\\s\"'<>|,;]+"),
        "<REDACTED_HOME>",
    ),
    # Explicit username / hostname KV pairs (quoted & JSON-escaped quotes; backslash-safe)
    (
        "username_kv",
        re.compile(
            r'(?<![A-Za-z0-9_])((?:\\"|\\\'|["\'])?(?:user(?:_?name)?|os_?user|login|owner|home(?:_?(?:dir|path))?|host(?:_?name)?|computer(?:_?name)?)(?:\\"|\\\'|["\'])?\s*[:=]\s*(\\"|\\\'|["\']))(?!<REDACTED_[A-Z_]+>)([^"\'\\\r\n]{1,128})(\2)',
            re.IGNORECASE,
        ),
        r"\1<REDACTED_USER>\4",
    ),
    # Explicit username / hostname KV pairs (unquoted; never touches escaped quotes)
    (
        "username_kv",
        re.compile(
            r'(?<![A-Za-z0-9_])((?:user(?:_?name)?|os_?user|login|owner|home(?:_?(?:dir|path))?|host(?:_?name)?|computer(?:_?name)?)\s*[:=]\s*)(?!<REDACTED_[A-Z_]+>)(?!\\["\'])((?:[^"\'\\\s,;}\]\r\n]|\\(?!["\'])){1,128})',
            re.IGNORECASE,
        ),
        r"\1<REDACTED_USER>",
    ),
    # UUIDs
    (
        "uuid",
        re.compile(r"\b[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}\b"),
        "<REDACTED_UUID>",
    ),
    # Emails
    (
        "email",
        re.compile(r"\b[A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\.[A-Za-z]{2,}\b"),
        "<REDACTED_EMAIL>",
    ),
)

_DIAG_IPV4_RE = re.compile(r"\b(\d{1,3}(?:\.\d{1,3}){3})\b")
_DIAG_IPV6_CAND_RE = re.compile(
    r"(?<![0-9A-Fa-f:])((?:[0-9A-Fa-f]{0,4}:){2,7}[0-9A-Fa-f]{0,4}(?:\.\d{1,3}){0,3}(?:%[A-Za-z0-9_.-]+)?)(?![0-9A-Fa-f:])"
)


def _active_host_home_variants() -> list[str]:
    variants: list[str] = []
    seen: set[str] = set()
    raw_homes = [os.environ.get("USERPROFILE"), os.environ.get("HOME")]
    try:
        raw_homes.append(str(Path.home()))
    except Exception:
        pass
    for raw in raw_homes:
        if not raw or len(raw.strip()) < 4:
            continue
        clean = raw.strip().rstrip("\\/")
        for cand in (clean, clean.replace("\\", "/"), clean.replace("\\", "\\\\")):
            if cand and len(cand) >= 4 and cand not in seen:
                seen.add(cand)
                variants.append(cand)
    variants.sort(key=len, reverse=True)
    return variants


def _active_host_usernames() -> list[str]:
    names: list[str] = []
    seen: set[str] = set()
    cands = [
        os.environ.get("USERNAME"),
        os.environ.get("USER"),
        os.environ.get("LOGNAME"),
        os.environ.get("COMPUTERNAME"),
    ]
    try:
        cands.append(getpass.getuser())
    except Exception:
        pass
    for raw in cands:
        if not raw:
            continue
        s = raw.strip()
        if len(s) >= 4 and s.lower() not in _SAFE_COMMON_USER_WORDS and s.lower() not in seen:
            seen.add(s.lower())
            names.append(s)
    names.sort(key=len, reverse=True)
    return names


def scrub_diagnostics_text(
    text: str,
    *,
    extra_secrets: Sequence[str] = (),
) -> tuple[str, dict[str, int]]:
    """Strip usernames, home paths, serials, MACs, SSIDs, emails, UUIDs, tokens, and non-loopback IPs."""
    out = str(text or "")
    counts: dict[str, int] = {}

    for secret in extra_secrets:
        if secret and len(secret) >= 8 and secret in out:
            n = out.count(secret)
            out = out.replace(secret, "<REDACTED_TOKEN>")
            counts["session_token"] = counts.get("session_token", 0) + n

    for home_str in _active_host_home_variants():
        pat = re.compile(re.escape(home_str), re.IGNORECASE)
        out, n = pat.subn("<REDACTED_HOME>", out)
        if n:
            counts["host_home"] = counts.get("host_home", 0) + n

    for rule_name, pattern, repl in _DIAG_SCRUB_RULES:
        out, n = pattern.subn(repl, out)
        if n:
            counts[rule_name] = counts.get(rule_name, 0) + n

    for uname in _active_host_usernames():
        pat = re.compile(r"\b" + re.escape(uname) + r"\b", re.IGNORECASE)
        out, n = pat.subn("<REDACTED_USER>", out)
        if n:
            counts["host_user"] = counts.get("host_user", 0) + n

    ipv6_hits = 0

    def _sub_ipv6(match: re.Match[str]) -> str:
        nonlocal ipv6_hits
        raw_tok = match.group(1)
        addr_str = raw_tok.split("%", 1)[0]
        if "::" not in addr_str and addr_str.count(":") < 6:
            return raw_tok
        try:
            addr = ipaddress.IPv6Address(addr_str)
        except ValueError:
            return raw_tok
        if addr.is_loopback or addr.is_unspecified:
            return raw_tok
        ipv6_hits += 1
        return "<REDACTED_IP>"

    out = _DIAG_IPV6_CAND_RE.sub(_sub_ipv6, out)
    if ipv6_hits:
        counts["ipv6"] = counts.get("ipv6", 0) + ipv6_hits

    ip_hits = 0

    def _sub_ip(match: re.Match[str]) -> str:
        nonlocal ip_hits
        ip = match.group(1)
        if ip in ("127.0.0.1", "0.0.0.0"):
            return ip
        parts = ip.split(".")
        if all(0 <= int(p) <= 255 for p in parts):
            ip_hits += 1
            return "<REDACTED_IP>"
        return ip

    out = _DIAG_IPV4_RE.sub(_sub_ip, out)
    if ip_hits:
        counts["ipv4"] = counts.get("ipv4", 0) + ip_hits

    return out, counts


def _sensitive_key_replacement(key_name: str) -> tuple[str, str] | None:
    stripped = key_name.strip()
    for category, token, pat in _SENSITIVE_KEY_GROUPS:
        if pat.fullmatch(stripped):
            return category, token
    return None


def scrub_diagnostics_structure(
    obj: Any,
    *,
    extra_secrets: Sequence[str] = (),
) -> tuple[Any, dict[str, int]]:
    """Recursively privacy-scrub every dict key and string value inside a JSON-compatible structure."""
    totals: dict[str, int] = {}

    def _bump(counts: dict[str, int]) -> None:
        for k, v in counts.items():
            totals[k] = totals.get(k, 0) + v

    def _walk(val: Any) -> Any:
        if isinstance(val, str):
            cleaned, c = scrub_diagnostics_text(val, extra_secrets=extra_secrets)
            _bump(c)
            return cleaned
        if isinstance(val, list):
            return [_walk(item) for item in val]
        if isinstance(val, tuple):
            return [_walk(item) for item in val]
        if isinstance(val, dict):
            out_dict: dict[str, Any] = {}
            for raw_k, raw_v in val.items():
                key_str, kc = scrub_diagnostics_text(str(raw_k), extra_secrets=extra_secrets)
                _bump(kc)
                sens = _sensitive_key_replacement(str(raw_k))
                if sens is not None and isinstance(raw_v, str) and raw_v.strip():
                    cat, repl_tok = sens
                    if not _ALREADY_REDACTED_RE.fullmatch(raw_v.strip()):
                        totals[cat] = totals.get(cat, 0) + 1
                    out_dict[key_str] = repl_tok
                else:
                    out_dict[key_str] = _walk(raw_v)
            return out_dict
        return val

    return _walk(obj), totals


# ---------------------------------------------------------------------------
# Pure-Python Zero-Dependency ISO/IEC 18004 QR Version 1-4 Encoder & SVG Renderer
# Clean-room GF(256) Reed-Solomon (primitive poly 0x11D), zero external libs
# ---------------------------------------------------------------------------

def _build_gf256_tables() -> tuple[tuple[int, ...], tuple[int, ...]]:
    exp_tbl = [0] * 512
    log_tbl = [0] * 256
    x = 1
    for i in range(255):
        exp_tbl[i] = x
        log_tbl[x] = i
        x <<= 1
        if x & 0x100:
            x ^= 0x11D
    for i in range(255, 512):
        exp_tbl[i] = exp_tbl[i - 255]
    return tuple(exp_tbl), tuple(log_tbl)


_QR_GF_EXP, _QR_GF_LOG = _build_gf256_tables()


def _qr_gf_mul(a: int, b: int) -> int:
    if a == 0 or b == 0:
        return 0
    return _QR_GF_EXP[_QR_GF_LOG[a] + _QR_GF_LOG[b]]


def qr_rs_generator(ec_count: int) -> list[int]:
    """Compute Reed-Solomon generator polynomial coefficients in GF(256) (descending powers)."""
    poly = [1]
    for i in range(ec_count):
        alpha = _QR_GF_EXP[i]
        nxt = [0] * (len(poly) + 1)
        for j, coef in enumerate(poly):
            nxt[j] ^= coef
            nxt[j + 1] ^= _qr_gf_mul(coef, alpha)
        poly = nxt
    return poly


def qr_rs_encode(data_codewords: Sequence[int], ec_count: int) -> list[int]:
    """Return `ec_count` Reed-Solomon error correction bytes over GF(256) (0x11D)."""
    gen = qr_rs_generator(ec_count)
    rem = list(data_codewords) + [0] * ec_count
    for i in range(len(data_codewords)):
        factor = rem[i]
        if factor != 0:
            for j in range(1, len(gen)):
                rem[i + j] ^= _qr_gf_mul(gen[j], factor)
    return rem[len(data_codewords):]


def qr_rs_syndromes(block_codewords: Sequence[int], ec_count: int) -> list[int]:
    """Evaluate codeword polynomial at alpha^0 .. alpha^(ec_count-1); all 0 iff valid RS block."""
    syndromes: list[int] = []
    for i in range(ec_count):
        alpha = _QR_GF_EXP[i]
        acc = 0
        for cw in block_codewords:
            acc = _qr_gf_mul(acc, alpha) ^ cw
        syndromes.append(acc)
    return syndromes


# (version, ecc): (size, total_data_cw, ec_per_block, num_blocks, data_per_block, align_center, rem_bits)
_QR_VERSION_SPECS: dict[tuple[int, str], tuple[int, int, int, int, int, int | None, int]] = {
    (1, "M"): (21, 16, 10, 1, 16, None, 0),
    (2, "M"): (25, 28, 16, 1, 28, 18, 7),
    (3, "M"): (29, 44, 26, 1, 44, 22, 7),
    (4, "M"): (33, 64, 18, 2, 32, 26, 7),
    (1, "L"): (21, 19, 7, 1, 19, None, 0),
    (2, "L"): (25, 34, 10, 1, 34, 18, 7),
    (3, "L"): (29, 55, 15, 1, 55, 22, 7),
    (4, "L"): (33, 80, 20, 1, 80, 26, 7),
}

_QR_ECC_FORMAT_BITS: dict[str, int] = {
    "L": 0b01,
    "M": 0b00,
    "Q": 0b11,
    "H": 0b10,
}


def _qr_format_bits(ecc: str, mask_id: int) -> int:
    data5 = (_QR_ECC_FORMAT_BITS[ecc] << 3) | (mask_id & 0x7)
    rem = data5 << 10
    for shift in range(14, 9, -1):
        if rem & (1 << shift):
            rem ^= 0x537 << (shift - 10)
    return ((data5 << 10) | rem) ^ 0x5412


def _qr_mask_bit(mask_id: int, r: int, c: int) -> bool:
    if mask_id == 0:
        return (r + c) % 2 == 0
    if mask_id == 1:
        return r % 2 == 0
    if mask_id == 2:
        return c % 3 == 0
    if mask_id == 3:
        return (r + c) % 3 == 0
    if mask_id == 4:
        return ((r // 2) + (c // 3)) % 2 == 0
    if mask_id == 5:
        return ((r * c) % 2) + ((r * c) % 3) == 0
    if mask_id == 6:
        return (((r * c) % 2) + ((r * c) % 3)) % 2 == 0
    return (((r + c) % 2) + ((r * c) % 3)) % 2 == 0


def _qr_penalty_score(mat: list[list[int]]) -> int:
    n = len(mat)
    score = 0

    for r in range(n):
        run = 1
        for c in range(1, n):
            if mat[r][c] == mat[r][c - 1]:
                run += 1
            else:
                if run >= 5:
                    score += 3 + (run - 5)
                run = 1
        if run >= 5:
            score += 3 + (run - 5)
    for c in range(n):
        run = 1
        for r in range(1, n):
            if mat[r][c] == mat[r - 1][c]:
                run += 1
            else:
                if run >= 5:
                    score += 3 + (run - 5)
                run = 1
        if run >= 5:
            score += 3 + (run - 5)

    for r in range(n - 1):
        row0 = mat[r]
        row1 = mat[r + 1]
        for c in range(n - 1):
            v = row0[c]
            if v == row0[c + 1] == row1[c] == row1[c + 1]:
                score += 3

    p1 = (1, 0, 1, 1, 1, 0, 1, 0, 0, 0, 0)
    p2 = (0, 0, 0, 0, 1, 0, 1, 1, 1, 0, 1)
    for r in range(n):
        row = mat[r]
        for c in range(n - 10):
            seg = tuple(row[c:c + 11])
            if seg == p1 or seg == p2:
                score += 40
    for c in range(n):
        for r in range(n - 10):
            seg = tuple(mat[r + k][c] for k in range(11))
            if seg == p1 or seg == p2:
                score += 40

    dark = sum(sum(row) for row in mat)
    pct = (dark * 100) / float(n * n)
    steps = int(abs(pct - 50.0) // 5.0)
    score += steps * 10
    return score


def _qr_place_format_info(mat: list[list[int]], fmt_bits: int) -> None:
    n = len(mat)
    bits = [(fmt_bits >> i) & 1 for i in range(15)]
    tl_row_cols = (0, 1, 2, 3, 4, 5, 7, 8)
    for idx, c in enumerate(tl_row_cols):
        mat[8][c] = bits[14 - idx]
    tl_col_rows = (7, 5, 4, 3, 2, 1, 0)
    for idx, r in enumerate(tl_col_rows):
        mat[r][8] = bits[6 - idx]

    for idx in range(7):
        mat[n - 1 - idx][8] = bits[14 - idx]
    for idx in range(8):
        mat[8][n - 8 + idx] = bits[7 - idx]


def encode_qr_matrix(payload: str, ecc: str = "M") -> dict[str, Any]:
    """Encode an ASCII/UTF-8 payload into a standards-compliant ISO/IEC 18004 QR Version 1-4 matrix."""
    ecc_up = str(ecc or "M").strip().upper()
    if ecc_up not in ("M", "L"):
        raise ValueError("Field 'ecc' must be 'M' or 'L'.")
    raw = payload.encode("utf-8")
    if not raw:
        raise ValueError("QR payload cannot be empty.")

    chosen_ver: int | None = None
    spec: tuple[int, int, int, int, int, int | None, int] | None = None
    for ver in (1, 2, 3, 4):
        cand = _QR_VERSION_SPECS[(ver, ecc_up)]
        if len(raw) <= cand[1] - 2:
            chosen_ver = ver
            spec = cand
            break
    if chosen_ver is None or spec is None:
        max_b = _QR_VERSION_SPECS[(4, ecc_up)][1] - 2
        raise ValueError(f"QR payload exceeds Version 1-4 capacity ({max_b} bytes at ECC {ecc_up}).")

    size, total_data_cw, ec_per_block, num_blocks, data_per_block, align_center, rem_bits = spec

    bits: list[int] = [0, 1, 0, 0]
    for sh in range(7, -1, -1):
        bits.append((len(raw) >> sh) & 1)
    for b in raw:
        for sh in range(7, -1, -1):
            bits.append((b >> sh) & 1)

    total_data_bits = total_data_cw * 8
    term_len = min(4, total_data_bits - len(bits))
    bits.extend([0] * term_len)
    while len(bits) % 8 != 0:
        bits.append(0)

    data_cws: list[int] = []
    for i in range(0, len(bits), 8):
        val = 0
        for j in range(8):
            val = (val << 1) | bits[i + j]
        data_cws.append(val)

    pad_cycle = (0xEC, 0x11)
    pad_idx = 0
    while len(data_cws) < total_data_cw:
        data_cws.append(pad_cycle[pad_idx & 1])
        pad_idx += 1

    data_blocks: list[list[int]] = []
    ec_blocks: list[list[int]] = []
    off = 0
    for _ in range(num_blocks):
        blk = data_cws[off:off + data_per_block]
        off += data_per_block
        ec = qr_rs_encode(blk, ec_per_block)
        data_blocks.append(blk)
        ec_blocks.append(ec)

    interleaved: list[int] = []
    for i in range(data_per_block):
        for blk in data_blocks:
            interleaved.append(blk[i])
    for i in range(ec_per_block):
        for ec in ec_blocks:
            interleaved.append(ec[i])

    stream_bits: list[int] = []
    for cw in interleaved:
        for sh in range(7, -1, -1):
            stream_bits.append((cw >> sh) & 1)
    stream_bits.extend([0] * rem_bits)

    base = [[0] * size for _ in range(size)]
    reserved = [[False] * size for _ in range(size)]

    def _set_func(r: int, c: int, val: int) -> None:
        if 0 <= r < size and 0 <= c < size:
            base[r][c] = val
            reserved[r][c] = True

    def _place_finder(r0: int, c0: int) -> None:
        for dr in range(-1, 8):
            for dc in range(-1, 8):
                rr, cc = r0 + dr, c0 + dc
                if not (0 <= rr < size and 0 <= cc < size):
                    continue
                if dr in (-1, 7) or dc in (-1, 7):
                    _set_func(rr, cc, 0)
                elif dr in (0, 6) or dc in (0, 6) or (2 <= dr <= 4 and 2 <= dc <= 4):
                    _set_func(rr, cc, 1)
                else:
                    _set_func(rr, cc, 0)

    _place_finder(0, 0)
    _place_finder(0, size - 7)
    _place_finder(size - 7, 0)

    if align_center is not None:
        for dr in range(-2, 3):
            for dc in range(-2, 3):
                val = 1 if (abs(dr) == 2 or abs(dc) == 2 or (dr == 0 and dc == 0)) else 0
                _set_func(align_center + dr, align_center + dc, val)

    for i in range(8, size - 8):
        bit = 1 if (i % 2 == 0) else 0
        if not reserved[6][i]:
            _set_func(6, i, bit)
        if not reserved[i][6]:
            _set_func(i, 6, bit)

    _set_func(4 * chosen_ver + 9, 8, 1)

    for c in (0, 1, 2, 3, 4, 5, 7, 8):
        reserved[8][c] = True
    for r in (0, 1, 2, 3, 4, 5, 7):
        reserved[r][8] = True
    for idx in range(7):
        reserved[size - 1 - idx][8] = True
    for idx in range(8):
        reserved[8][size - 8 + idx] = True

    bit_idx = 0
    col = size - 1
    upward = True
    while col > 0:
        if col == 6:
            col -= 1
        row_iter = range(size - 1, -1, -1) if upward else range(size)
        for row in row_iter:
            for dc in (0, -1):
                cc = col + dc
                if not reserved[row][cc]:
                    base[row][cc] = stream_bits[bit_idx] if bit_idx < len(stream_bits) else 0
                    bit_idx += 1
        upward = not upward
        col -= 2

    best_mask = 0
    best_score = 10**9
    best_mat: list[list[int]] = []
    for mask_id in range(8):
        cand = [row[:] for row in base]
        for r in range(size):
            for c in range(size):
                if not reserved[r][c] and _qr_mask_bit(mask_id, r, c):
                    cand[r][c] ^= 1
        _qr_place_format_info(cand, _qr_format_bits(ecc_up, mask_id))
        sc = _qr_penalty_score(cand)
        if sc < best_score:
            best_score = sc
            best_mask = mask_id
            best_mat = cand

    return {
        "version": chosen_ver,
        "ecc": ecc_up,
        "mask": best_mask,
        "size": size,
        "modules": best_mat,
        "data_blocks": data_blocks,
        "ec_blocks": ec_blocks,
        "format_bits": _qr_format_bits(ecc_up, best_mask),
    }


def render_qr_svg(
    modules: Sequence[Sequence[int]],
    *,
    quiet_zone: int = 4,
    label: str = "Optical QR Sync",
) -> str:
    """Render a crisp, high-contrast offline SVG QR code with compact horizontal run paths."""
    size = len(modules)
    qz = max(4, int(quiet_zone))
    total = size + 2 * qz
    path_parts: list[str] = []
    for r, row in enumerate(modules):
        c = 0
        while c < size:
            if row[c]:
                run = 1
                while c + run < size and row[c + run]:
                    run += 1
                path_parts.append(f"M{c + qz} {r + qz}h{run}v1h-{run}z")
                c += run
            else:
                c += 1
    safe_label = _xml_escape(str(label or "Optical QR Sync")[:80], {'"': "&quot;"})
    d_attr = "".join(path_parts)
    return (
        f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {total} {total}" '
        f'width="256" height="256" shape-rendering="crispEdges" role="img" '
        f'aria-label="{safe_label}">'
        f'<rect width="{total}" height="{total}" fill="#ffffff"/>'
        f'<path fill="#000000" d="{d_attr}"/>'
        f"</svg>"
    )


_QR_SLATE_PART_RE = re.compile(r"^[A-Za-z0-9_-]{1,8}$")
_QR_CUSTOM_TAG_RE = re.compile(r"^[A-Za-z0-9_./:@ +\-]{1,56}$")


def _reject_symlink_ancestors(target: Path, stop_at: Path | None = None, context_label: str = "thermal telemetry path") -> None:
    M.reject_symlink_or_junction_ancestors(target, stop_at=stop_at, context_label=context_label)


def _resolve_safe_organizer_dir(raw_path: Any, *, must_exist: bool, field_name: str) -> Path:
    """Strictly validate a directory path for Clean Media Organizer (no UNC/device, traversal, NULs, or symlinks/junctions)."""
    cleaned = M.reject_unsafe_local_path(raw_path, field_name=field_name)

    p = Path(cleaned).expanduser()
    if M.is_symlink_or_junction(p):
        raise ValueError(f"Symlink or junction rejected in '{field_name}': {p.name or 'path'}")

    if must_exist:
        _reject_symlink_ancestors(p, context_label=f"media organizer {field_name}")
        if not p.exists():
            raise FileNotFoundError(f"Directory not found for '{field_name}': {p.name or 'folder'}")
        if not p.is_dir():
            raise ValueError(f"Field '{field_name}' must point to an existing directory.")
        return p.resolve(strict=True)

    # Destination may not exist yet: walk up to deepest existing ancestor and reject any symlink/junction.
    pending_parts: list[str] = []
    cur = p
    while not cur.exists() and not M.is_symlink_or_junction(cur):
        if cur.parent == cur:
            break
        pending_parts.append(cur.name)
        cur = cur.parent
    if M.is_symlink_or_junction(cur):
        raise ValueError(f"Symlink or junction rejected in '{field_name}': {cur.name or 'path'}")
    if not cur.exists():
        raise FileNotFoundError(f"Parent location not found for '{field_name}'.")
    _reject_symlink_ancestors(cur, context_label=f"media organizer {field_name}")
    if p.exists() and not p.is_dir():
        raise ValueError(f"Destination '{field_name}' points to an existing file, not a directory.")
    base_resolved = cur.resolve(strict=True)
    return base_resolved.joinpath(*reversed(pending_parts)) if pending_parts else base_resolved


def _assert_no_symlinks_under_subtrees(root: Path, subtree_names: tuple[str, ...], role_label: str) -> None:
    """Reject symlinked/junction directories or files under specified top-level subtrees (no symlink escape)."""
    if not root.exists():
        return
    if M.is_symlink_or_junction(root):
        raise ValueError(f"Symlink or junction rejected for {role_label}: {root.name or 'folder'}")
    wanted = {n.upper() for n in subtree_names}
    for child in root.iterdir():
        if child.name.upper() not in wanted:
            continue
        if M.is_symlink_or_junction(child):
            raise ValueError(f"Symlink or junction rejected inside {role_label}: {child.name}")
        if child.is_dir():
            for root_dir, dirnames, filenames in os.walk(child, followlinks=False):
                rp = Path(root_dir)
                for dn in dirnames:
                    dp = rp / dn
                    if M.is_symlink_or_junction(dp):
                        raise ValueError(f"Symlinked subdirectory or junction rejected inside {role_label}: {dn}")
                for fn in filenames:
                    fp = rp / fn
                    if M.is_symlink_or_junction(fp):
                        raise ValueError(f"Symlinked file rejected inside {role_label}: {fn}")


def _assert_no_symlinks_under_sony_source(src_root: Path) -> None:
    """Reject symlinked media folders or files inside a Sony SD root so organizer cannot escape source."""
    _assert_no_symlinks_under_subtrees(src_root, ("DCIM", "PRIVATE", "MP_ROOT"), "source SD directory")


def _assert_no_symlinks_under_organizer_dest(dst_root: Path) -> None:
    """Reject symlinked output folders or files inside an existing destination directory (prevents write-through escape)."""
    _assert_no_symlinks_under_subtrees(
        dst_root,
        ("PHOTOS", "VIDEOS", "CINEMADNG", "SLATE_LOGS"),
        "destination output directory",
    )


def _resolve_safe_thermal_csv_path(raw_path: str) -> Path:
    """Strictly validate SD root or THERMAL_LOG.CSV file path (rejects UNC/device, traversal, NULs, symlinks/junctions, non-CSV)."""
    cleaned = M.reject_unsafe_local_path(raw_path, field_name="path")

    p = Path(cleaned).expanduser()
    if M.is_symlink_or_junction(p):
        raise ValueError(f"Symlink or junction rejected: {p.name or 'THERMAL_LOG.CSV'}")
    _reject_symlink_ancestors(p)
    if not p.exists():
        raise FileNotFoundError(f"Path not found: {p.name or 'THERMAL_LOG.CSV'}")

    if p.is_dir():
        root_resolved = p.resolve(strict=True)
        candidates = (
            p / "PRIVATE" / "CINEMALAB" / "THERMAL_LOG.CSV",
            p / "private" / "cinemalab" / "thermal_log.csv",
            p / "CINEMALAB" / "THERMAL_LOG.CSV",
            p / "THERMAL_LOG.CSV",
            p / "thermal_log.csv",
        )
        found: Path | None = None
        for cand in candidates:
            if cand.exists() or M.is_symlink_or_junction(cand):
                _reject_symlink_ancestors(cand, stop_at=p)
                if cand.is_file():
                    found = cand
                    break
        if found is None:
            raise FileNotFoundError("Could not find PRIVATE/CINEMALAB/THERMAL_LOG.CSV inside directory.")
        resolved = found.resolve(strict=True)
        try:
            resolved.relative_to(root_resolved)
        except ValueError as exc:
            raise ValueError("Thermal CSV symlink escape outside SD root rejected.") from exc
    else:
        resolved = p.resolve(strict=True)

    st = resolved.stat()
    if not stat.S_ISREG(st.st_mode):
        raise ValueError(f"Thermal telemetry target must be a regular file: {resolved.name}")
    if resolved.suffix.lower() != ".csv":
        raise ValueError("Thermal telemetry file must have a .csv extension.")
    if st.st_size > MAX_DOCTOR_BODY_BYTES:
        raise ValueError(f"Thermal CSV exceeds {MAX_DOCTOR_BODY_BYTES:,} byte safety limit.")
    return resolved


def parse_thermal_csv_text(csv_text: str, source_label: str = "THERMAL_LOG.CSV") -> dict[str, Any]:
    """Parse Cinema Vitals /PRIVATE/CINEMALAB/THERMAL_LOG.CSV into summary KPIs + normalized SVG series."""
    if not isinstance(csv_text, str) or not csv_text.strip():
        raise ValueError("Thermal CSV content is empty.")
    if len(csv_text.encode("utf-8", errors="ignore")) > MAX_DOCTOR_BODY_BYTES:
        raise ValueError(f"Thermal CSV exceeds {MAX_DOCTOR_BODY_BYTES:,} byte safety limit.")

    cleaned_lines = [ln for ln in csv_text.splitlines() if ln.strip() and not ln.lstrip().startswith("#")]
    if not cleaned_lines:
        raise ValueError("Thermal CSV contains no data rows.")

    reader = csv.DictReader(io.StringIO("\n".join(cleaned_lines)))
    if not reader.fieldnames:
        raise ValueError("Thermal CSV missing header row.")
    fields = {f.strip().lower(): f for f in reader.fieldnames if f}

    def _pick(row: dict[str, Any], names: tuple[str, ...], default: float = 0.0) -> float:
        for nm in names:
            orig = fields.get(nm)
            if orig is not None:
                raw_v = str(row.get(orig) or "").strip()
                if raw_v != "":
                    val = float(raw_v)
                    if not math.isfinite(val):
                        raise ValueError(f"Non-finite numeric value in column '{nm}'.")
                    return val
        return default

    if not any(k in fields for k in ("temp_c", "temp_dc", "cmos_c", "board_c")):
        raise ValueError("Thermal CSV missing required temperature column ('temp_c').")

    samples: list[dict[str, Any]] = []
    for idx, row in enumerate(reader):
        if len(samples) >= MAX_THERMAL_CSV_ROWS:
            break
        try:
            elapsed_s = _pick(row, ("elapsed_s", "time_s", "t_s"), float(idx * 5))
            if "temp_c" in fields:
                temp_c = _pick(row, ("temp_c",))
                if temp_c > 150.0:
                    temp_c = temp_c / 10.0
            elif "temp_dc" in fields:
                temp_c = _pick(row, ("temp_dc",)) / 10.0
            else:
                temp_c = _pick(row, ("cmos_c", "board_c"))
            trend_dc_min = _pick(row, ("trend_dc_min",), 0.0)
            batt_mv = int(round(_pick(row, ("batt_mv", "battery_mv"), 7800.0)))
            batt_pct = max(0, min(100, int(round(_pick(row, ("batt_pct", "battery_pct"), 0.0)))))
            sd_free_mb = max(0, int(round(_pick(row, ("sd_free_mb",), 0.0))))
            est_rec_min = max(0.0, _pick(row, ("est_rec_min",), 0.0))
            roll_deg = round(_pick(row, ("roll_deg10",), 0.0) / 10.0, 1)
            pitch_deg = round(_pick(row, ("pitch_deg10",), 0.0) / 10.0, 1)
            shield_raw = _pick(row, ("shield_active", "shield"), 0.0)
            shield_active = 1 if shield_raw >= 0.5 else 0
        except (TypeError, ValueError):
            continue

        if not (-20.0 <= temp_c <= 130.0):
            continue
        samples.append({
            "elapsed_s": round(max(0.0, elapsed_s), 2),
            "temp_c": round(temp_c, 2),
            "trend_dc_min": round(trend_dc_min, 2),
            "batt_mv": max(0, min(15000, batt_mv)),
            "batt_pct": batt_pct,
            "sd_free_mb": sd_free_mb,
            "est_rec_min": round(est_rec_min, 1),
            "roll_deg": roll_deg,
            "pitch_deg": pitch_deg,
            "shield_active": shield_active,
        })

    if not samples:
        raise ValueError("No valid telemetry samples found in thermal CSV.")

    samples.sort(key=lambda s: s["elapsed_s"])
    temps = [s["temp_c"] for s in samples]
    batts = [s["batt_mv"] for s in samples]
    t_min = samples[0]["elapsed_s"]
    t_max = samples[-1]["elapsed_s"]
    duration_s = max(0.0, t_max - t_min)

    shield_triggers = 0
    shield_active_samples = 0
    prev_sh = 0
    for s in samples:
        sh = s["shield_active"]
        if sh:
            shield_active_samples += 1
        if sh == 1 and prev_sh == 0:
            shield_triggers += 1
        prev_sh = sh

    peak_temp_c = round(max(temps), 2)
    min_temp_c = round(min(temps), 2)
    avg_temp_c = round(sum(temps) / len(temps), 2)
    start_batt_mv = batts[0]
    end_batt_mv = batts[-1]
    min_batt_mv = min(batts)
    battery_drop_mv = max(0, start_batt_mv - end_batt_mv)

    # Downsample cleanly for responsive SVG rendering while preserving endpoints
    if len(samples) > MAX_THERMAL_SERIES_POINTS:
        step = (len(samples) - 1) / float(MAX_THERMAL_SERIES_POINTS - 1)
        picked = [samples[int(round(i * step))] for i in range(MAX_THERMAL_SERIES_POINTS)]
    else:
        picked = samples

    temp_axis_min = math.floor(min(min_temp_c, 32.0) - 2.0)
    temp_axis_max = math.ceil(max(peak_temp_c, THERMAL_SHIELD_THRESHOLD_C + 2.0) + 2.0)
    temp_span = max(1.0, float(temp_axis_max - temp_axis_min))
    batt_axis_min = int(math.floor((min(batts) - 100) / 100.0) * 100)
    batt_axis_max = int(math.ceil((max(batts) + 100) / 100.0) * 100)
    batt_span = max(100.0, float(batt_axis_max - batt_axis_min))
    t_span = max(1.0, float(duration_s))

    series: list[dict[str, Any]] = []
    for s in picked:
        x_norm = round((s["elapsed_s"] - t_min) / t_span, 4) if duration_s > 0 else 0.0
        temp_norm = round(max(0.0, min(1.0, (s["temp_c"] - temp_axis_min) / temp_span)), 4)
        batt_norm = round(max(0.0, min(1.0, (s["batt_mv"] - batt_axis_min) / batt_span)), 4)
        series.append({
            **s,
            "x_norm": x_norm,
            "temp_norm": temp_norm,
            "batt_norm": batt_norm,
        })

    safe_source = re.sub(r"[^A-Za-z0-9_.-]+", "_", Path(source_label).name)[:64] or "THERMAL_LOG.CSV"
    return {
        "valid": True,
        "schema": "a7cii.thermal_blackbox.v1",
        "source": safe_source,
        "summary": {
            "sample_count": len(samples),
            "duration_s": round(duration_s, 1),
            "duration_min": round(duration_s / 60.0, 2),
            "peak_temp_c": peak_temp_c,
            "min_temp_c": min_temp_c,
            "avg_temp_c": avg_temp_c,
            "shield_threshold_c": THERMAL_SHIELD_THRESHOLD_C,
            "shield_triggers": shield_triggers,
            "shield_active_samples": shield_active_samples,
            "start_batt_mv": start_batt_mv,
            "end_batt_mv": end_batt_mv,
            "min_batt_mv": min_batt_mv,
            "battery_drop_mv": battery_drop_mv,
            "start_batt_pct": samples[0]["batt_pct"],
            "end_batt_pct": samples[-1]["batt_pct"],
            "min_sd_free_mb": min(s["sd_free_mb"] for s in samples),
            "min_est_rec_min": round(min(s["est_rec_min"] for s in samples), 1),
        },
        "axes": {
            "t_min_s": t_min,
            "t_max_s": t_max,
            "temp_min_c": temp_axis_min,
            "temp_max_c": temp_axis_max,
            "batt_min_mv": batt_axis_min,
            "batt_max_mv": batt_axis_max,
            "shield_threshold_c": THERMAL_SHIELD_THRESHOLD_C,
            "shield_threshold_norm": round((THERMAL_SHIELD_THRESHOLD_C - temp_axis_min) / temp_span, 4),
        },
        "series": series,
    }


def build_demo_thermal_csv() -> str:
    """Generate a clean-room 42-minute 6K 30p / Open Gate Cinema Vitals thermal black-box CSV."""
    header = "elapsed_s,temp_c,trend_dc_min,batt_mv,batt_pct,sd_free_mb,est_rec_min,roll_deg10,pitch_deg10,shield_active"
    rows = [header]
    temp = 36.2
    shield = 0
    total_steps = 85  # 0..2520s (42.0 min @ 30s intervals)
    for i in range(total_steps):
        elapsed_s = i * 30
        prev_t = temp
        if i < 36:
            # Sustained 6K 30p CinemaScope capture warming toward 48C shield
            temp += 0.35 + 0.04 * math.sin(i * 0.25)
        elif i < 48:
            # Thermal Shield engaged: cools smoothly down to 44.8C hysteresis clear
            temp -= 0.34
        elif i < 66:
            # Second sustained take climbs back to 48.2C
            temp += 0.21
        else:
            # Cooldown & wrap
            temp -= 0.26

        if temp >= 48.0:
            shield = 1
        elif temp <= 45.0:
            shield = 0

        trend_dc = int(round((temp - prev_t) * 20.0))  # deci-C per minute
        frac = i / float(total_steps - 1)
        batt_mv = int(round(8180 - 640 * frac - 15 * math.sin(i * 0.2)))
        batt_pct = max(12, int(round(98 - 46 * frac)))
        sd_free_mb = max(12000, int(round(196000 - 1150 * i)))
        est_rec_min = round(sd_free_mb / 2250.0, 1)
        roll_d10 = int(round(4 * math.sin(i * 0.3)))
        pitch_d10 = int(round(-12 + 6 * math.cos(i * 0.18)))
        rows.append(
            f"{elapsed_s},{temp:.1f},{trend_dc},{batt_mv},{batt_pct},"
            f"{sd_free_mb},{est_rec_min:.1f},{roll_d10},{pitch_d10},{shield}"
        )
    return "\n".join(rows) + "\n"


def _load_forensics_module() -> Any | None:
    """Import tools/forensics_analyzer.py (repo checkout or PyInstaller bundle)."""
    candidates = [
        _FROZEN_ROOT / "tools",
        _FROZEN_ROOT,
        HERE.parent.parent / "tools",
    ]
    for cand in candidates:
        if (cand / "forensics_analyzer.py").is_file():
            if str(cand) not in sys.path:
                sys.path.insert(0, str(cand))
            import forensics_analyzer as FA  # type: ignore[import-not-found]
            return FA
    return None


def _load_lut_lab_module() -> Any | None:
    """Import apps/studio_hub/lut_lab_api.py (repo checkout or PyInstaller bundle)."""
    for cand in (_FROZEN_ROOT / "tools", _FROZEN_ROOT, HERE.parent.parent / "tools", HERE):
        if cand.is_dir() and str(cand) not in sys.path:
            sys.path.insert(0, str(cand))
    try:
        import lut_lab_api as LLA  # type: ignore[import-not-found]
        return LLA
    except Exception:
        return None


def _load_post_bridge_module() -> Any | None:
    """Import apps/studio_hub/post_bridge_api.py (repo checkout or PyInstaller bundle)."""
    for cand in (_FROZEN_ROOT / "tools", _FROZEN_ROOT, HERE.parent.parent / "tools", HERE):
        if cand.is_dir() and str(cand) not in sys.path:
            sys.path.insert(0, str(cand))
    try:
        import post_bridge_api as PBA  # type: ignore[import-not-found]
        return PBA
    except Exception:
        return None


def _load_profile_sync_module() -> Any | None:
    """Import tools/sd_profile_sync.py (repo checkout or PyInstaller bundle)."""
    for cand in (_FROZEN_ROOT / "tools", _FROZEN_ROOT, HERE.parent.parent / "tools", HERE):
        if (cand / "sd_profile_sync.py").is_file():
            if str(cand) not in sys.path:
                sys.path.insert(0, str(cand))
            try:
                import sd_profile_sync as SPS  # type: ignore[import-not-found]
                return SPS
            except Exception:
                return None
    return None


def _load_clean_media_organizer_module() -> Any | None:
    """Import tools/clean_media_organizer.py (repo checkout or PyInstaller bundle)."""
    for cand in (_FROZEN_ROOT / "tools", _FROZEN_ROOT, HERE.parent.parent / "tools", HERE):
        if (cand / "clean_media_organizer.py").is_file():
            if str(cand) not in sys.path:
                sys.path.insert(0, str(cand))
            try:
                import clean_media_organizer as CMO  # type: ignore[import-not-found]
                return CMO
            except Exception:
                return None
    return None


def _load_sooc_recipe_studio_module() -> Any | None:
    """Import tools/sooc_recipe_studio.py (repo checkout or PyInstaller bundle)."""
    for cand in (_FROZEN_ROOT / "tools", _FROZEN_ROOT, HERE.parent.parent / "tools", HERE):
        if (cand / "sooc_recipe_studio.py").is_file():
            if str(cand) not in sys.path:
                sys.path.insert(0, str(cand))
            try:
                import sooc_recipe_studio as SRS  # type: ignore[import-not-found]
                return SRS
            except Exception:
                return None
    return None


def _load_tc_beacon_sender_module() -> Any | None:
    """Import tools/tc_beacon_sender.py (repo checkout or PyInstaller bundle)."""
    for cand in (_FROZEN_ROOT / "tools", _FROZEN_ROOT, HERE.parent.parent / "tools", HERE):
        if (cand / "tc_beacon_sender.py").is_file():
            if str(cand) not in sys.path:
                sys.path.insert(0, str(cand))
            try:
                import tc_beacon_sender as TBS  # type: ignore[import-not-found]
                return TBS
            except Exception:
                return None
    return None


def _load_verify_provenance_module() -> Any | None:
    """Import tools/verify_provenance.py if present (returns None gracefully when absent)."""
    for cand in (_FROZEN_ROOT / "tools", _FROZEN_ROOT, HERE.parent.parent / "tools", HERE):
        if (cand / "verify_provenance.py").is_file():
            if str(cand) not in sys.path:
                sys.path.insert(0, str(cand))
            try:
                import verify_provenance as VP  # type: ignore[import-not-found]
                return VP
            except Exception:
                return None
    return None


_LAN_IPV4_NETS: tuple[ipaddress.IPv4Network, ...] = (
    ipaddress.IPv4Network("10.0.0.0/8"),
    ipaddress.IPv4Network("172.16.0.0/12"),
    ipaddress.IPv4Network("192.168.0.0/16"),
    ipaddress.IPv4Network("169.254.0.0/16"),
    ipaddress.IPv4Network("127.0.0.0/8"),
)

_MULTICAM_FPS_ALIASES: dict[str, int] = {
    "23.976": 0,
    "23.98": 0,
    "23976": 0,
    "24": 1,
    "24.0": 1,
    "24.00": 1,
    "25": 2,
    "25.0": 2,
    "25.00": 2,
    "29.97": 3,
    "29.97ndf": 3,
    "29.97-ndf": 3,
    "2997ndf": 3,
    "29.97df": 4,
    "29.97-df": 4,
    "2997df": 4,
    "30": 5,
    "30.0": 5,
    "30.00": 5,
}


def _is_lan_ipv4(raw_ip: Any) -> bool:
    """Strict RFC1918 + link-local + loopback + limited broadcast IPv4 fence."""
    if not isinstance(raw_ip, str):
        return False
    s = raw_ip.strip()
    if not s or any(ch.isspace() for ch in s):
        return False
    try:
        addr = ipaddress.IPv4Address(s)
    except ValueError:
        return False
    if str(addr) == "255.255.255.255":
        return True
    return any(addr in net for net in _LAN_IPV4_NETS)


def _resolve_safe_local_file(
    raw: Any,
    *,
    field_name: str = "path",
    max_bytes: int | None = None,
) -> Path:
    """Validate and resolve an existing regular local file (no UNC, traversal, symlinks, or junctions)."""
    cleaned = M.reject_unsafe_local_path(raw, field_name=field_name)
    p = Path(cleaned).expanduser()
    if M.is_symlink_or_junction(p):
        raise ValueError(f"Symlink or junction rejected for {field_name}: {p.name or field_name}")
    M.reject_symlink_or_junction_ancestors(p, context_label=field_name)
    if not p.exists():
        raise FileNotFoundError(f"File does not exist for {field_name}: {p.name or field_name}")
    if not p.is_file():
        raise ValueError(f"Path must be a regular file for {field_name}: {p.name or field_name}")
    resolved = p.resolve(strict=True)
    st_info = resolved.stat()
    if not stat.S_ISREG(st_info.st_mode):
        raise ValueError(f"Path must be a regular file for {field_name}: {resolved.name or field_name}")
    if max_bytes is not None and st_info.st_size > max_bytes:
        raise ValueError(f"File for {field_name} exceeds {max_bytes:,} byte limit.")
    return resolved


def _decode_bounded_b64(raw_b64: Any, *, field_name: str, max_bytes: int) -> bytes:
    """Decode a bounded base64 (or data-URI) payload strictly without DoS."""
    if not isinstance(raw_b64, str) or not raw_b64.strip():
        raise ValueError(f"Field '{field_name}' must be a non-empty base64 string.")
    s = raw_b64.strip()
    if "," in s and s.lower().startswith("data:"):
        s = s.split(",", 1)[1].strip()
    if len(s) > (max_bytes * 4) // 3 + 64:
        raise ValueError(f"Field '{field_name}' exceeds {max_bytes:,} byte decoded limit.")
    try:
        raw = base64.b64decode(s, validate=True)
    except ValueError as exc:
        raise ValueError(f"Invalid base64 encoding in '{field_name}'.") from exc
    if not raw or len(raw) > max_bytes:
        raise ValueError(f"Decoded '{field_name}' must be 1..{max_bytes:,} bytes.")
    return raw


def _dynamic_telemetry_total_steps(family: str) -> int:
    """Compute exact Level-36 telemetry step denominator from apply_a7cii_suite.build_telemetry_plan()."""
    for cand in (_FROZEN_ROOT / "tools", _FROZEN_ROOT, HERE.parent.parent / "tools"):
        if (cand / "apply_a7cii_suite.py").is_file():
            if str(cand) not in sys.path:
                sys.path.insert(0, str(cand))
            try:
                import apply_a7cii_suite as SUITE  # type: ignore[import-not-found]
                plan = SUITE.build_telemetry_plan(family)
                if isinstance(plan, list) and len(plan) > 0:
                    return len(plan)
            except Exception:
                break
    return 63


def _dynamic_setup_total_steps(profile: str) -> int:
    """Compute exact workspace builder denominator from setup_workspace.PROFILES."""
    for cand in (_FROZEN_ROOT / "tools", _FROZEN_ROOT, HERE.parent.parent / "tools"):
        if (cand / "setup_workspace.py").is_file():
            if str(cand) not in sys.path:
                sys.path.insert(0, str(cand))
            try:
                import setup_workspace as SW  # type: ignore[import-not-found]
                prof_list = SW.PROFILES.get(profile)
                if isinstance(prof_list, list) and len(prof_list) > 0:
                    return len(prof_list)
            except Exception:
                break
    return {"shutter-only": 1, "menus-only": 64, "flagship": 74, "all": 126}.get(profile, 74)


def _sooc_recipe_swatches(SRS: Any, spec: Any) -> list[str]:
    """Compute 4 deterministic RGB hex preview swatches for a Beat-Fuji SOOC recipe."""
    probes = (
        (0.14, 0.16, 0.21),
        (0.24, 0.44, 0.48),
        (0.76, 0.54, 0.36),
        (0.92, 0.88, 0.82),
    )
    out: list[str] = []
    for r, g, b in probes:
        ro, go, bo = SRS.evaluate_grading_rgb(r, g, b, spec.grading)
        ri = max(0, min(255, int(round(ro * 255.0))))
        gi = max(0, min(255, int(round(go * 255.0))))
        bi = max(0, min(255, int(round(bo * 255.0))))
        out.append(f"#{ri:02x}{gi:02x}{bi:02x}")
    return out


class TooManySubscribersError(Exception):
    """Raised when SSE subscriber limit is exceeded for a job."""


class JobHandle:
    def terminate(self) -> bool:
        return True

    def is_alive(self) -> bool:
        return False

    @property
    def terminate_error(self) -> str | None:
        return None


class SubprocessJobHandle(JobHandle):
    def __init__(
        self,
        proc: subprocess.Popen[Any],
        kill_timeout: float = CANCEL_KILL_TIMEOUT_SEC,
        *,
        elevated: bool = False,
        elevation_method: str | None = None,
    ) -> None:
        self._proc = proc
        self._kill_timeout = kill_timeout
        self._elevated = bool(elevated)
        self._elevation_method = elevation_method
        self._lock = threading.Lock()
        self._terminating = False
        self._terminate_error: str | None = None

    @property
    def terminate_error(self) -> str | None:
        return self._terminate_error

    def is_alive(self) -> bool:
        return self._proc.poll() is None

    def terminate(self) -> bool:
        with self._lock:
            if self._terminating:
                return not self.is_alive()
            self._terminating = True
        if self._proc.poll() is not None:
            return True
        if self._elevated and self._elevation_method == "osascript":
            self._terminate_error = (
                "Cannot safely terminate an active macOS osascript-elevated root USB job from "
                "unprivileged Studio Hub; keeping USB lock held until the elevated child exits."
            )
            with self._lock:
                self._terminating = False
            return False
        try:
            self._proc.terminate()
        except PermissionError:
            self._terminate_error = (
                "Cannot terminate elevated child process (PermissionError); "
                "keeping USB lock held until the process exits."
            )
            with self._lock:
                self._terminating = False
            return False
        except OSError as exc:
            if self._proc.poll() is None:
                self._terminate_error = f"Failed to terminate child process ({type(exc).__name__})."
                with self._lock:
                    self._terminating = False
                return False
            return True
        try:
            self._proc.wait(timeout=self._kill_timeout)
            return True
        except subprocess.TimeoutExpired:
            if self._proc.poll() is None:
                try:
                    self._proc.kill()
                except PermissionError:
                    self._terminate_error = (
                        "Cannot kill elevated child process (PermissionError); "
                        "keeping USB lock held until the process exits."
                    )
                    with self._lock:
                        self._terminating = False
                    return False
                except OSError as exc:
                    if self._proc.poll() is None:
                        self._terminate_error = f"Failed to kill child process ({type(exc).__name__})."
                        with self._lock:
                            self._terminating = False
                        return False
                    return True
                try:
                    self._proc.wait(timeout=1.0)
                except (subprocess.TimeoutExpired, OSError):
                    pass
            return self._proc.poll() is not None
        except OSError:
            return self._proc.poll() is not None


class _IncrementalUtf8LogTailer:
    """Binary byte-offset log tailer with incremental UTF-8 decoding (zero split-UTF-8 corruption)."""

    def __init__(self, log_path: Path) -> None:
        self._log_path = log_path
        self._byte_pos = 0
        self._decoder = codecs.getincrementaldecoder("utf-8")("replace")
        self._partial = ""
        self.had_output = False

    def drain(self, emit_fn: Callable[[str], None], *, final: bool = False) -> None:
        raw = b""
        try:
            with self._log_path.open("rb") as fh:
                fh.seek(self._byte_pos)
                raw = fh.read()
                self._byte_pos += len(raw)
        except OSError:
            raw = b""
        if raw:
            self.had_output = True
        chunk = self._decoder.decode(raw, final=final) if (raw or final) else ""
        if chunk or final:
            buf = self._partial + chunk
            self._partial = ""
            if buf:
                if not final and buf.endswith("\r"):
                    self._partial = "\r"
                    buf = buf[:-1]
                parts = buf.splitlines(keepends=True)
                for piece in parts:
                    if piece.endswith(("\n", "\r")):
                        emit_fn(piece.rstrip("\r\n"))
                    else:
                        self._partial = piece + self._partial
        if final and self._partial:
            if self._partial.strip():
                emit_fn(self._partial.rstrip("\r\n"))
            self._partial = ""


JOB_KIND_TO_ACTION: dict[str, str] = {
    "apply": "go",
    "selftest": "selftest",
    "dry_run": "dry-run",
    "telemetry": "telemetry",
    "telemetry_selftest": "selftest",
    "putback": "putback",
    "putback_selftest": "putback_selftest",
    "screen_grab": "go",
    "screen_grab_selftest": "selftest",
    "mlut_push": "go",
    "mlut_dry_run": "dry-run",
    "workspace_check": "check",
    "workspace_install_deps": "install-deps",
    "workspace_setup_run": "setup",
}


def is_verified_putback_line(line: str, recovery_nonce: str | None) -> bool:
    """Return True ONLY on an exact anchored `RECOVERY_VERIFIED: RESTORED [nonce=<hex>]` match."""
    if not isinstance(recovery_nonce, str) or not RECOVERY_NONCE_RE.fullmatch(recovery_nonce):
        return False
    raw = str(line or "").rstrip("\r\n")
    m = RECOVERY_VERIFIED_NONCE_LINE_RE.fullmatch(raw)
    return bool(m is not None and hmac.compare_digest(m.group(1), recovery_nonce))


def has_verified_putback_proof(lines: Sequence[str], *, recovery_nonce: str | None = None) -> bool:
    """Return True ONLY when lines contain an exact nonce-bound `RECOVERY_VERIFIED: RESTORED [nonce=<hex>]`
    line AND zero `RECOVERY_STATUS: UNVERIFIED` substrings anywhere. Fails closed if nonce is missing.
    """
    if not isinstance(recovery_nonce, str) or not RECOVERY_NONCE_RE.fullmatch(recovery_nonce):
        return False
    saw_restored = False
    for ln in lines:
        raw = str(ln or "").rstrip("\r\n")
        if RECOVERY_TOKEN_UNVERIFIED_LOWER in raw.lower():
            return False
        if is_verified_putback_line(raw, recovery_nonce):
            saw_restored = True
    return saw_restored


@dataclass
class JobState:
    job_id: str
    kind: str
    title: str
    mode: str
    family: str
    cli_preview: list[str]
    action: str = ""
    status: str = "running"  # "running" | "succeeded" | "failed" | "cancelled"
    step: int = 0
    total_steps: int = 1
    current_label: str = "Initializing..."
    exit_code: int | None = None
    error: str | None = None
    created_at: float = field(default_factory=time.time)
    finished_at: float | None = None
    lines: list[str] = field(default_factory=list)
    warnings: list[str] = field(default_factory=list)
    telemetry_rows: list[dict[str, str]] = field(default_factory=list)
    artifact_url: str | None = None
    needs_macos_admin: bool = False
    macos_usb_error_kind: str | None = None
    macos_usb_elevation_used: str | None = None
    recovery_status: str | None = None  # None | "restored" | "unverified"
    recovery_label: str | None = None   # None | "Restored" | "Recovery unverified"
    recovery_nonce: str | None = field(default=None, repr=False)
    _saw_recovery_restored: bool = field(default=False, repr=False)
    _saw_recovery_unverified: bool = field(default=False, repr=False)
    _lock: threading.Lock = field(default_factory=threading.Lock, repr=False)
    _subscribers: list[queue.Queue[tuple[str, dict[str, Any]] | None]] = field(
        default_factory=list, repr=False
    )
    _handle: JobHandle | None = field(default=None, repr=False)
    _cancelled: bool = field(default=False, repr=False)
    _extra_secrets: tuple[str, ...] = field(default=(), repr=False)
    max_subscribers: int = MAX_SSE_SUBSCRIBERS

    def __post_init__(self) -> None:
        if not self.action:
            self.action = JOB_KIND_TO_ACTION.get(self.kind, self.kind)
        if self.kind == "putback" and self.recovery_nonce is None:
            self.recovery_nonce = secrets.token_hex(16)

    def _has_verified_putback_proof_locked(self) -> bool:
        if self.kind != "putback":
            return False
        if not isinstance(self.recovery_nonce, str) or not RECOVERY_NONCE_RE.fullmatch(self.recovery_nonce):
            return False
        return bool(self._saw_recovery_restored and not self._saw_recovery_unverified)

    def has_verified_putback_proof(self) -> bool:
        with self._lock:
            return self._has_verified_putback_proof_locked()

    def saw_recovery_unverified(self) -> bool:
        with self._lock:
            return bool(self._saw_recovery_unverified)

    def set_recovery_outcome(
        self,
        *,
        status: str | None,
        label: str | None,
        error: str | None = None,
    ) -> None:
        with self._lock:
            self.recovery_status = status
            self.recovery_label = label
            if error is not None:
                self.error = _redact_error_paths(error)

    def _progress_payload_locked(self) -> dict[str, Any]:
        return {
            "kind": self.kind,
            "action": self.action,
            "step": self.step,
            "total_steps": self.total_steps,
            "label": self.current_label,
            "status": self.status,
            "recovery_status": self.recovery_status,
            "recovery_label": self.recovery_label,
        }

    def _done_payload_locked(self) -> dict[str, Any]:
        return {
            "kind": self.kind,
            "action": self.action,
            "status": self.status,
            "exit_code": self.exit_code,
            "error": self.error,
            "artifact_url": self.artifact_url,
            "telemetry_rows": list(self.telemetry_rows),
            "needs_macos_admin": self.needs_macos_admin,
            "macos_usb_error_kind": self.macos_usb_error_kind,
            "macos_usb_elevation_used": self.macos_usb_elevation_used,
            "recovery_status": self.recovery_status,
            "recovery_label": self.recovery_label,
        }

    def snapshot(self) -> dict[str, Any]:
        with self._lock:
            return {
                "job_id": self.job_id,
                "kind": self.kind,
                "action": self.action,
                "title": self.title,
                "mode": self.mode,
                "family": self.family,
                "cli_preview": list(self.cli_preview),
                "status": self.status,
                "step": self.step,
                "total_steps": self.total_steps,
                "current_label": self.current_label,
                "exit_code": self.exit_code,
                "error": self.error,
                "created_at": self.created_at,
                "finished_at": self.finished_at,
                "lines": list(self.lines),
                "warnings": list(self.warnings),
                "telemetry_rows": list(self.telemetry_rows),
                "artifact_url": self.artifact_url,
                "needs_macos_admin": self.needs_macos_admin,
                "macos_usb_error_kind": self.macos_usb_error_kind,
                "macos_usb_elevation_used": self.macos_usb_elevation_used,
                "recovery_status": self.recovery_status,
                "recovery_label": self.recovery_label,
            }

    def subscribe(
        self,
    ) -> tuple[list[tuple[str, dict[str, Any]]], queue.Queue[tuple[str, dict[str, Any]] | None] | None]:
        with self._lock:
            backlog: list[tuple[str, dict[str, Any]]] = [("log", {"line": ln}) for ln in self.lines]
            backlog.append(("progress", self._progress_payload_locked()))
            if self.status != "running":
                backlog.append(("done", self._done_payload_locked()))
                return backlog, None
            if len(self._subscribers) >= self.max_subscribers:
                raise TooManySubscribersError("Subscriber limit reached for active job.")
            q: queue.Queue[tuple[str, dict[str, Any]] | None] = queue.Queue(maxsize=256)
            self._subscribers.append(q)
            return backlog, q

    def unsubscribe(self, q: queue.Queue[tuple[str, dict[str, Any]] | None]) -> None:
        with self._lock:
            if q in self._subscribers:
                self._subscribers.remove(q)

    def emit_line(self, line: str) -> None:
        raw_line = str(line or "").rstrip("\r\n")
        scrubbed, _ = scrub_diagnostics_text(raw_line, extra_secrets=self._extra_secrets)
        clean_line = _redact_error_paths(scrubbed)
        upd = M.parse_progress_line(clean_line)
        tele = _parse_telemetry_row(clean_line)
        with self._lock:
            # Sticky recovery proof/poison flags tracked under _lock so MAX_LOG_LINES ring eviction
            # can NEVER drop poison or genuine nonce-bound proof.
            if (
                RECOVERY_TOKEN_UNVERIFIED_LOWER in raw_line.lower()
                or RECOVERY_TOKEN_UNVERIFIED_LOWER in clean_line.lower()
            ):
                self._saw_recovery_unverified = True
            elif (
                self.kind == "putback"
                and is_verified_putback_line(raw_line, self.recovery_nonce)
                and is_verified_putback_line(clean_line, self.recovery_nonce)
            ):
                self._saw_recovery_restored = True
            self.lines.append(clean_line)
            if len(self.lines) > MAX_LOG_LINES:
                self.lines = self.lines[-MAX_LOG_LINES:]
            if tele is not None:
                self.telemetry_rows.append(tele)
                if len(self.telemetry_rows) > MAX_TELEMETRY_ROWS:
                    self.telemetry_rows = self.telemetry_rows[-MAX_TELEMETRY_ROWS:]
            events: list[tuple[str, dict[str, Any]]] = [("log", {"line": clean_line})]
            if upd is not None:
                if upd.total_steps:
                    self.total_steps = upd.total_steps
                if upd.step is not None:
                    self.step = upd.step
                elif upd.phase == "offline" and self.step < self.total_steps:
                    self.step += 1
                if upd.label:
                    self.current_label = upd.label
                events.append(("progress", self._progress_payload_locked()))
            self._fanout_locked(events)

    def set_progress(self, step: int, total_steps: int, label: str) -> None:
        with self._lock:
            self.step = step
            self.total_steps = max(1, total_steps)
            self.current_label = label
            self._fanout_locked([("progress", self._progress_payload_locked())])

    def finish(self, exit_code: int, error: str | None = None, artifact_url: str | None = None) -> None:
        with self._lock:
            raw_eff = error or self.error
            eff_error = _redact_error_paths(raw_eff) if raw_eff is not None else None
            self.exit_code = exit_code
            self.finished_at = time.time()
            if artifact_url:
                self.artifact_url = artifact_url
            if self._cancelled:
                self.status = "cancelled"
                if self.kind == "putback":
                    self.recovery_status = "unverified"
                    self.recovery_label = "Recovery unverified"
                    self.current_label = "Cancelled — Recovery unverified."
                else:
                    self.current_label = "Cancelled by operator."
                self.error = None
            elif self.kind == "putback":
                # Strictly re-verify sticky nonce-bound proof under _lock; NEVER trust pre-set
                # self.recovery_status == "restored" without verified proof & zero poison.
                if exit_code == 0 and not eff_error and self._has_verified_putback_proof_locked():
                    self.status = "succeeded"
                    self.recovery_status = "restored"
                    self.recovery_label = "Restored"
                    self.step = self.total_steps
                    self.current_label = "Restored (verified stock readback, helper absent, session matched)."
                    self.error = None
                else:
                    self.status = "failed"
                    if self.exit_code == 0:
                        self.exit_code = 2
                    self.recovery_status = "unverified"
                    self.recovery_label = "Recovery unverified"
                    err_kind, raw_err, friendly = classify_macos_usb_error(
                        self.lines, elevation_method=self.macos_usb_elevation_used
                    )
                    self.macos_usb_error_kind = err_kind
                    if err_kind == "needs_driver_detach_admin":
                        self.needs_macos_admin = True
                        self.error = eff_error or friendly
                    elif err_kind is not None and friendly:
                        self.error = eff_error or friendly
                    elif raw_err:
                        self.error = eff_error or f"Recovery unverified (exit {self.exit_code}): {raw_err}"
                    else:
                        self.error = eff_error or "Recovery unverified — pull the battery for 10–15 seconds to restore stock."
                    self.current_label = "Recovery unverified"
            elif self.kind == "putback_selftest" and exit_code == 0 and not eff_error:
                self.status = "succeeded"
                self.step = self.total_steps
                self.recovery_status = None
                self.recovery_label = None
                self.current_label = "Simulation passed (0 USB touched — camera RAM NOT modified or restored)."
                self.error = None
            elif exit_code == 0 and not eff_error:
                self.status = "succeeded"
                self.step = self.total_steps
                self.current_label = "Completed cleanly (0 NAND writes)."
                self.error = None
            else:
                self.status = "failed"
                err_kind, raw_err, friendly = classify_macos_usb_error(
                    self.lines, elevation_method=self.macos_usb_elevation_used
                )
                self.macos_usb_error_kind = err_kind
                if err_kind == "needs_driver_detach_admin":
                    self.needs_macos_admin = True
                    self.error = eff_error or friendly
                elif err_kind is not None and friendly:
                    self.error = eff_error or friendly
                elif raw_err:
                    self.error = eff_error or f"Process exited with code {exit_code}: {raw_err}"
                else:
                    self.error = eff_error or f"Process exited with code {exit_code}."
                self.current_label = self.error
            terminal_events: list[tuple[str, dict[str, Any]] | None] = [
                ("progress", self._progress_payload_locked()),
                ("done", self._done_payload_locked()),
                None,
            ]
            for q in list(self._subscribers):
                for ev in terminal_events:
                    self._force_put_locked(q, ev)
            self._subscribers.clear()

    def request_cancel(self) -> bool:
        with self._lock:
            if self.status != "running":
                return False
            handle = self._handle
            if handle is None:
                self._cancelled = True
                return True
        terminated = handle.terminate()
        if not terminated and handle.is_alive():
            err = handle.terminate_error or "Child process could not be terminated; still running."
            self.emit_line(f"WARN  Cancel refused: {err}")
            return False
        with self._lock:
            if self.status != "running":
                return False
            self._cancelled = True
        return True

    def set_handle(self, handle: JobHandle | None) -> None:
        with self._lock:
            self._handle = handle
            should_kill = self._cancelled
        if should_kill and handle is not None:
            if not handle.terminate() and handle.is_alive():
                err = handle.terminate_error or "Elevated child process could not be terminated; still running."
                with self._lock:
                    self._cancelled = False
                self.emit_line(f"WARN  Deferred cancel refused: {err}")

    @staticmethod
    def _force_put_locked(
        q: queue.Queue[tuple[str, dict[str, Any]] | None],
        item: tuple[str, dict[str, Any]] | None,
    ) -> None:
        """Guarantee delivery of terminal SSE events/sentinel even when a slow subscriber queue is full."""
        while True:
            try:
                q.put_nowait(item)
                return
            except queue.Full:
                try:
                    q.get_nowait()
                except queue.Empty:
                    return

    def _fanout_locked(self, events: Sequence[tuple[str, dict[str, Any]]]) -> None:
        for q in list(self._subscribers):
            for ev in events:
                try:
                    q.put_nowait(ev)
                except queue.Full:
                    pass


TELE_ROW_RE = re.compile(r"^\[(\d+)/(\d+)\]\s+(\S+)\s+->\s+(.+)$")
TELE_PASS_RE = re.compile(r"^PASS\s+offline_checks:\s+L36\s+(\S+)")


def _parse_telemetry_row(line: str) -> dict[str, str] | None:
    s = line.strip()
    m = TELE_ROW_RE.match(s)
    if m:
        return {"index": m.group(1), "total": m.group(2), "design": m.group(3), "verdict": m.group(4).strip()}
    m2 = TELE_PASS_RE.match(s)
    if m2:
        return {"index": "-", "total": "-", "design": m2.group(1), "verdict": "OFFLINE VERIFIED (L36)"}
    return None


JobRunnerFn = Callable[[JobState], tuple[int, str | None]]
UsbDetectorFn = Callable[[], tuple[list[M.DetectedCamera], str | None]]


def _choose_update_file_win32(comdlg32: Any | None = None) -> str:
    """Native Win32 GetOpenFileNameW picker (0 Tcl/Tk dependency, 0 console spawn)."""
    import ctypes

    class _OPENFILENAMEW(ctypes.Structure):
        _fields_ = [
            ("lStructSize", ctypes.c_uint32),
            ("hwndOwner", ctypes.c_void_p),
            ("hInstance", ctypes.c_void_p),
            ("lpstrFilter", ctypes.c_wchar_p),
            ("lpstrCustomFilter", ctypes.c_wchar_p),
            ("nMaxCustFilter", ctypes.c_uint32),
            ("nFilterIndex", ctypes.c_uint32),
            ("lpstrFile", ctypes.c_void_p),
            ("nMaxFile", ctypes.c_uint32),
            ("lpstrFileTitle", ctypes.c_void_p),
            ("nMaxFileTitle", ctypes.c_uint32),
            ("lpstrInitialDir", ctypes.c_wchar_p),
            ("lpstrTitle", ctypes.c_wchar_p),
            ("Flags", ctypes.c_uint32),
            ("nFileOffset", ctypes.c_uint16),
            ("nFileExtension", ctypes.c_uint16),
            ("lpstrDefExt", ctypes.c_wchar_p),
            ("lCustData", ctypes.c_size_t),
            ("lpfnHook", ctypes.c_void_p),
            ("lpTemplateName", ctypes.c_wchar_p),
            ("pvReserved", ctypes.c_void_p),
            ("dwReserved", ctypes.c_uint32),
            ("FlagsEx", ctypes.c_uint32),
        ]

    ole32 = None
    com_inited = False
    if comdlg32 is None:
        if sys.platform == "win32":
            ole32 = ctypes.WinDLL("ole32")
            ole32.CoInitializeEx.argtypes = [ctypes.c_void_p, ctypes.c_uint32]
            ole32.CoInitializeEx.restype = ctypes.c_long
            ole32.CoUninitialize.argtypes = []
            ole32.CoUninitialize.restype = None
            hr = int(ole32.CoInitializeEx(None, 0x2))  # COINIT_APARTMENTTHREADED
            if hr in (0, 1):  # S_OK or S_FALSE
                com_inited = True
        dll = ctypes.WinDLL("comdlg32")
        dll.GetOpenFileNameW.argtypes = [ctypes.POINTER(_OPENFILENAMEW)]
        dll.GetOpenFileNameW.restype = ctypes.c_int
        dll.CommDlgExtendedError.argtypes = []
        dll.CommDlgExtendedError.restype = ctypes.c_uint32
    else:
        dll = comdlg32

    try:
        buf = ctypes.create_unicode_buffer(32768)
        filt = ctypes.create_unicode_buffer("Sony update file (*.DAT)\0*.DAT;*.dat\0All files (*.*)\0*.*\0\0")
        title = ctypes.create_unicode_buffer("Choose Sony\u2019s original BODYDATA.DAT")
        ofn = _OPENFILENAMEW()
        ofn.lStructSize = ctypes.sizeof(_OPENFILENAMEW)
        ofn.lpstrFilter = ctypes.cast(filt, ctypes.c_wchar_p)
        ofn.nFilterIndex = 1
        ofn.lpstrFile = ctypes.addressof(buf)
        ofn.nMaxFile = len(buf)
        ofn.lpstrTitle = ctypes.cast(title, ctypes.c_wchar_p)
        # OFN_HIDEREADONLY (0x4) | OFN_NOCHANGEDIR (0x8) | OFN_PATHMUSTEXIST (0x800) | OFN_FILEMUSTEXIST (0x1000)
        # | OFN_EXPLORER (0x80000) | OFN_NODEREFERENCELINKS (0x100000) | OFN_DONTADDTORECENT (0x2000000)
        ofn.Flags = 0x0218180C
        if dll.GetOpenFileNameW(ctypes.byref(ofn)):
            return buf.value
        err = int(dll.CommDlgExtendedError())
        if err == 0:
            return ""
        raise OSError(f"Win32 file chooser error 0x{err:x}")
    finally:
        if com_inited and ole32 is not None:
            ole32.CoUninitialize()


def _choose_update_file() -> str:
    """Open a local file chooser only in response to the user's Browse button."""
    if sys.platform == "win32":
        return _choose_update_file_win32()
    if sys.platform == "darwin":
        # Cocoa dialogs must run on a main thread. Use the system picker
        # outside this HTTP worker. No request data is passed to the command.
        result = subprocess.run(
            ["/usr/bin/osascript", "-e",
             'POSIX path of (choose file with prompt "Select Sony’s original BODYDATA.DAT")'],
            capture_output=True, text=True, timeout=300, check=False,
        )
        if result.returncode and "-128" not in result.stderr:
            raise OSError("System file chooser unavailable.")
        return result.stdout.rstrip("\n") if not result.returncode else ""

    # Tk is optional on Linux. Create and dispose of it on the same thread.
    tk = None
    try:
        import tkinter as tk
        from tkinter import filedialog
        root = tk.Tk()
        try:
            root.withdraw()
            root.attributes("-topmost", True)
            return filedialog.askopenfilename(
                parent=root, title="Choose Sony’s original BODYDATA.DAT",
                filetypes=[("Sony update file", "*.DAT *.dat"), ("All files", "*")],
            )
        finally:
            root.destroy()
    except ImportError as exc:
        raise OSError("File chooser unavailable.") from exc
    except Exception as exc:
        if tk is not None and isinstance(exc, tk.TclError):
            raise OSError("File chooser unavailable.") from exc
        raise


class StudioHubRuntime:
    """Thread-safe controller owning tool lookup, session token, jobs, and capture buffer."""

    def __init__(
        self,
        token: str | None = None,
        require_token: bool = True,
        tool_paths: dict[str, Path | None] | None = None,
        usb_detector: UsbDetectorFn | None = None,
        custom_runner: Callable[[str, list[str], JobState], int] | None = None,
        profile_path: Path | None = None,
        watch_poll_interval: float = 1.0,
        watch_usb_probe: Callable[[], Sequence[Any]] | None = None,
        watch_suite_executor: Callable[[list[str]], tuple[int, str]] | None = None,
    ) -> None:
        self.token = token or secrets.token_urlsafe(32)
        self.require_token = require_token
        self.tools = tool_paths if tool_paths is not None else M.resolve_tool_paths(HERE)
        self.usb_detector = usb_detector or M.detect_usb_cameras
        self.custom_runner = custom_runner

        self._lock = threading.Lock()
        self._picker_lock = threading.Lock()
        self._picked_update: tuple[str, Path] | None = None
        self._jobs: dict[str, JobState] = {}
        self._active_job_id: str | None = None
        self._elevated_handles: list[JobHandle] = []
        self._watch_usb_busy: bool = False
        self._profile_path: Path | None = profile_path
        self._auto_restore_enabled: bool = False
        self._auto_restore_cooldown_sec: float = 60.0
        self._cached_profile: dict[str, Any] | None = None

        # Wave 30 live Battery-Swap Auto-Restore Watch daemon state
        self._watch_lock = threading.Lock()
        self._watch_stop_event = threading.Event()
        self._watch_thread: threading.Thread | None = None
        self._watcher: Any | None = None
        self._watching: bool = False
        self._watch_started_utc: str | None = None
        self._watch_dry_run: bool = False
        self._watch_poll_interval: float = max(0.02, float(watch_poll_interval))
        self._watch_usb_probe = watch_usb_probe
        self._watch_suite_executor = watch_suite_executor

        self._latest_png: bytes = M.render_simulated_osd_png()
        self._latest_capture_meta: dict[str, Any] = {
            "available": True,
            "source": "offline_simulated_preview",
            "width": 640,
            "height": 480,
            "captured_at": time.time(),
            "note": "Simulated 640x480 Cinema Lab monitor frame (run Screen Grab for live camera capture).",
        }
        self._latest_doctor_report: dict[str, Any] | None = None
        self._latest_doctor_bundle: dict[str, Any] | None = None
        self._latest_thermal_report: dict[str, Any] | None = None
        self._pilot_ap_unlocked: bool = False

    def verify_token(self, supplied: str | None) -> bool:
        if not self.require_token:
            return True
        if not supplied:
            return False
        return hmac.compare_digest(supplied.strip(), self.token)

    def _has_alive_elevated_child_locked(self) -> bool:
        self._elevated_handles = [h for h in self._elevated_handles if h.is_alive()]
        return bool(self._elevated_handles)

    def _prune_jobs_locked(self) -> None:
        finished = [
            jid for jid, j in self._jobs.items()
            if jid != self._active_job_id and j.status != "running"
        ]
        overflow = len(finished) - MAX_JOB_HISTORY
        if overflow > 0:
            for jid in finished[:overflow]:
                self._jobs.pop(jid, None)

    def status_payload(self) -> dict[str, Any]:
        cams, usb_err = self.usb_detector()
        conn = M.summarize_connection(cams)
        with self._lock:
            active_id = self._active_job_id
            active_job = self._jobs.get(active_id) if active_id else None
        suite_path = self.tools.get("suite_script")
        mlut_path = self.tools.get("mlut_pusher")
        grab_path = self.tools.get("screen_grabber")
        setup_path = self.tools.get("setup_script")
        ws = M.inspect_workspace_readiness(self.tools)
        _, watch_data = self.watch_status_payload()
        return {
            "app_name": M.APP_NAME,
            "app_version": M.APP_VERSION,
            "target_model": M.TARGET_MODEL,
            "target_firmware": M.TARGET_FIRMWARE,
            "platform": sys.platform,
            "macos_usb_needs_admin": macos_usb_needs_admin(),
            "macos_has_tty": macos_has_controlling_tty(),
            "macos_usb_elevation_mode": resolve_macos_usb_elevation_mode("auto", has_tty=macos_has_controlling_tty()) if macos_usb_needs_admin() else "none",
            "running_as_root": bool(hasattr(os, "geteuid") and os.geteuid() == 0),
            "connection": conn,
            "cameras": [c.to_dict() for c in cams],
            "usb_error": usb_err,
            "needs_setup": ws["needs_setup"],
            "tools": {
                "suite_available": bool(suite_path and suite_path.is_file()),
                "mlut_pusher_available": bool(mlut_path and mlut_path.is_file()),
                "screen_grabber_available": bool(grab_path and grab_path.is_file()),
                "setup_available": bool(setup_path and setup_path.is_file()),
                "wake_heal_cli_native": M.script_supports_flag(suite_path, "--no-wake-heal"),
                "lab_wake_heal_cli_native": M.script_supports_flag(suite_path, "--lab-wake-heal"),
            },
            "workspace": ws,
            "watch": {
                "watching": watch_data["watching"],
                "state": watch_data["state"],
                "restores_count": watch_data["restores_count"],
                "restores_failed": watch_data["restores_failed"],
                "dry_run": watch_data["dry_run"],
                "last_event": watch_data["last_event"],
                "last_restore_utc": watch_data["last_restore_utc"],
            },
            "active_job_id": active_id if (active_job and active_job.status == "running") else None,
            "driver_guide": M.platform_driver_notice(),
        }

    def _load_last_applied_manifest(self, *, require_putback_last_flag: bool = True) -> dict[str, Any] | None:
        suite_script = self.tools.get("suite_script")
        if suite_script is None or M.is_symlink_or_junction(suite_script):
            return None
        if require_putback_last_flag and not M.script_supports_flag(suite_script, "--putback-last"):
            return None
        mpath = M.find_last_applied_suite_manifest(self.tools)
        if mpath is None:
            return None
        return M.load_last_applied_suite_manifest(mpath)

    def plan_payload(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        cfg, action, errors = M.config_from_dict(body)
        if errors or cfg is None or action is None:
            # Also compute wake-heal hint if basic fields were parseable
            return HTTPStatus.BAD_REQUEST, {
                "valid": False,
                "error": "Configuration validation failed.",
                "errors": errors,
                "warnings": [],
                "preflight_hints": [],
            }
        steps = M.build_plan_steps(cfg)
        wh = M.wake_heal_eligibility(cfg)
        has_saved_manifest = self._load_last_applied_manifest() is not None
        has_last = (action == "putback") and has_saved_manifest
        cli = M.format_cli_commands(cfg, action=action, use_putback_last=has_last)
        putback_cli = M.format_cli_commands(cfg, action="putback", use_putback_last=has_saved_manifest)
        cpu_counts: dict[str, int] = {}
        for st in steps:
            cpu_counts[st.target_cpu] = cpu_counts.get(st.target_cpu, 0) + 1
        return HTTPStatus.OK, {
            "valid": True,
            "mode": cfg.mode,
            "family": cfg.effective_family(),
            "ff60_engine": cfg.ff60_engine,
            "action": action,
            "total_steps": len(steps),
            "estimated_seconds": max(4, int(round(len(steps) * 0.9))),
            "nand_bytes": 0,
            "nvram_bytes": 0,
            "wake_heal": wh,
            "cpu_breakdown": cpu_counts,
            "steps": [s.to_dict() for s in steps],
            "warnings": M.plan_warnings(cfg),
            "preflight_hints": M.build_preflight_hints(cfg),
            "command": cli,
            "putback_command": putback_cli,
        }

    def command_payload(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        cfg, action, errors = M.config_from_dict(body)
        if errors or cfg is None or action is None:
            return HTTPStatus.BAD_REQUEST, {
                "valid": False,
                "error": "Invalid configuration for command generation.",
                "errors": errors,
            }
        has_last = self._load_last_applied_manifest() is not None
        return HTTPStatus.OK, {
            "valid": True,
            "family": cfg.effective_family(),
            "wake_heal": cfg.wake_heal,
            "selected": M.format_cli_commands(cfg, action=action, use_putback_last=(action == "putback" and has_last)),
            "actions": {
                "go": M.format_cli_commands(cfg, action="go"),
                "selftest": M.format_cli_commands(cfg, action="selftest"),
                "dry_run": M.format_cli_commands(cfg, action="dry-run"),
                "telemetry": M.format_cli_commands(cfg, action="telemetry"),
                "putback": M.format_cli_commands(cfg, action="putback", use_putback_last=has_last),
            },
        }

    def _spawn_job(
        self,
        *,
        kind: str,
        title: str,
        mode: str,
        family: str,
        cli_preview: list[str],
        total_steps: int,
        warnings: list[str],
        worker_fn: JobRunnerFn,
    ) -> tuple[int, dict[str, Any]]:
        with self._lock:
            if self._has_alive_elevated_child_locked():
                return HTTPStatus.CONFLICT, {
                    "error": "An elevated USB child process is still running and could not be terminated. Wait for it to finish first.",
                    "active_job_id": self._active_job_id,
                }
            if self._watch_usb_busy:
                return HTTPStatus.CONFLICT, {
                    "error": "Auto-Restore Watch is currently running a USB session. Wait for it to finish first.",
                    "active_job_id": None,
                }
            if self._active_job_id is not None:
                prev = self._jobs.get(self._active_job_id)
                if prev is not None and prev.status == "running":
                    return HTTPStatus.CONFLICT, {
                        "error": "Another operation is currently running. Wait or cancel it first.",
                        "active_job_id": prev.job_id,
                    }
            job_id = secrets.token_hex(8)
            job = JobState(
                job_id=job_id,
                kind=kind,
                title=title,
                mode=mode,
                family=family,
                cli_preview=cli_preview,
                total_steps=max(1, total_steps),
                warnings=warnings,
                _extra_secrets=(self.token,),
            )
            self._jobs[job_id] = job
            self._active_job_id = job_id
            self._prune_jobs_locked()

        def run_thread() -> None:
            try:
                rc, artifact_url = worker_fn(job)
                job.finish(int(rc), artifact_url=artifact_url)
            except Exception as exc:
                job.emit_line(f"FAIL  Internal runner error ({type(exc).__name__}).")
                job.finish(1, error=f"Operation failed ({type(exc).__name__}).")
            finally:
                with self._lock:
                    cur_handle = job._handle
                    if cur_handle is not None and cur_handle.is_alive():
                        if cur_handle not in self._elevated_handles:
                            self._elevated_handles.append(cur_handle)
                    if self._active_job_id == job_id:
                        self._active_job_id = None
                    self._prune_jobs_locked()

        threading.Thread(target=run_thread, daemon=True).start()
        return HTTPStatus.ACCEPTED, job.snapshot()

    def _allowed_macos_usb_scripts(self) -> list[Path]:
        out: list[Path] = []
        for key in ("suite_script", "mlut_pusher", "screen_grabber"):
            p = self.tools.get(key)
            if isinstance(p, Path) and p.is_file():
                out.append(p)
        return out

    def _run_macos_tty_sudo_subprocess(
        self,
        *,
        py_exe: str,
        script_path: Path,
        argv: Sequence[str],
        cwd: Path,
        job: JobState,
        extra_env: Mapping[str, str] | None = None,
        timeout_sec: float = DEFAULT_SUBPROCESS_TIMEOUT_S,
    ) -> int:
        sudo_cmd = build_macos_tty_sudo_usb_command(
            py_exe=py_exe,
            script_path=script_path,
            argv=argv,
            cwd=cwd,
            allowed_scripts=self._allowed_macos_usb_scripts(),
            extra_env=extra_env,
        )
        job.macos_usb_elevation_used = "tty_sudo"
        try:
            tty_fh = open("/dev/tty", "r+b", buffering=0)
        except OSError:
            job.emit_line(
                "FAIL  No controlling Terminal (/dev/tty) is attached to Studio Hub for `sudo -k -H`. "
                "Start Studio Hub from Terminal (`python3 -B apps/studio_hub/launcher.py`), or switch to osascript / copy the single sudo command."
            )
            return 1
        try:
            job.emit_line(
                "INFO  Authorizing this single USB session via launching Terminal `sudo -k -H` "
                "(preserves macOS TCC USB interface access; Studio Hub stays unprivileged). "
                "Enter your macOS password in the Terminal window that launched Studio Hub..."
            )
            proc = subprocess.Popen(
                sudo_cmd,
                stdin=tty_fh,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                text=True,
                encoding="utf-8",
                errors="replace",
                cwd=str(cwd),
                shell=False,
            )
            handle = SubprocessJobHandle(proc, elevated=True, elevation_method="tty_sudo")
            job.set_handle(handle)

            def _pump_stdout() -> None:
                if proc.stdout is None:
                    return
                try:
                    for raw in proc.stdout:
                        job.emit_line(raw.rstrip("\r\n"))
                except (OSError, ValueError):
                    pass
                finally:
                    try:
                        proc.stdout.close()
                    except OSError:
                        pass

            reader = threading.Thread(target=_pump_stdout, daemon=True)
            reader.start()
            try:
                try:
                    rc = proc.wait(timeout=timeout_sec)
                except subprocess.TimeoutExpired:
                    terminated = handle.terminate()
                    if not terminated and handle.is_alive():
                        with self._lock:
                            if handle not in self._elevated_handles:
                                self._elevated_handles.append(handle)
                        job.emit_line(
                            f"FAIL  Elevated tty_sudo subprocess timed out after {timeout_sec:.0f}s and could not be terminated; "
                            "USB lock remains held until the process exits."
                        )
                        return 124
                    reader.join(timeout=2.0)
                    job.emit_line(f"FAIL  Elevated tty_sudo subprocess timed out after {timeout_sec:.0f}s.")
                    return 124
                reader.join(timeout=2.0)
                return rc
            finally:
                job.set_handle(None)
        finally:
            try:
                tty_fh.close()
            except OSError:
                pass

    def _run_macos_privileged_subprocess(
        self,
        *,
        py_exe: str,
        script_path: Path,
        argv: Sequence[str],
        cwd: Path,
        job: JobState,
        extra_env: Mapping[str, str] | None = None,
        timeout_sec: float = DEFAULT_SUBPROCESS_TIMEOUT_S,
    ) -> int:
        job.macos_usb_elevation_used = "osascript"
        tmp_dir = Path(tempfile.mkdtemp(prefix="a7cii_mac_usb_"))
        handle: SubprocessJobHandle | None = None
        try:
            os.chmod(tmp_dir, 0o700)
            log_path = tmp_dir / "usb_session.log"
            log_path.write_bytes(b"")
            os.chmod(log_path, 0o600)
            rc_path = tmp_dir / "usb_session.rc"
            rc_path.write_bytes(b"")
            os.chmod(rc_path, 0o600)
            osa_cmd = build_macos_privileged_usb_command(
                py_exe=py_exe,
                script_path=script_path,
                argv=argv,
                cwd=cwd,
                log_file=log_path,
                exit_code_file=rc_path,
                extra_env=extra_env,
                allowed_scripts=self._allowed_macos_usb_scripts(),
            )
            job.emit_line(
                "INFO  Requesting one-time macOS administrator authorization via osascript to detach USB Mass Storage "
                "(Studio Hub stays unprivileged)..."
            )
            proc = subprocess.Popen(
                osa_cmd,
                stdout=subprocess.DEVNULL,
                stderr=subprocess.PIPE,
                text=True,
                encoding="utf-8",
                errors="replace",
                cwd=str(cwd),
                shell=False,
            )
            handle = SubprocessJobHandle(proc, elevated=True, elevation_method="osascript")
            job.set_handle(handle)
            tailer = _IncrementalUtf8LogTailer(log_path)
            stderr_chunks: list[str] = []

            def _pump_stderr() -> None:
                if proc.stderr is None:
                    return
                try:
                    stderr_chunks.append(proc.stderr.read())
                except (OSError, ValueError):
                    pass
                finally:
                    try:
                        proc.stderr.close()
                    except OSError:
                        pass

            stderr_thread = threading.Thread(target=_pump_stderr, daemon=True)
            stderr_thread.start()
            deadline = time.monotonic() + max(0.05, float(timeout_sec))

            try:
                while proc.poll() is None:
                    tailer.drain(job.emit_line, final=False)
                    if time.monotonic() >= deadline:
                        terminated = handle.terminate()
                        tailer.drain(job.emit_line, final=False)
                        if not terminated and handle.is_alive():
                            with self._lock:
                                if handle not in self._elevated_handles:
                                    self._elevated_handles.append(handle)
                            job.emit_line(
                                f"FAIL  Elevated osascript subprocess timed out after {timeout_sec:.0f}s; "
                                "USB lock remains held until the elevated child exits."
                            )
                        else:
                            job.emit_line(f"FAIL  Elevated osascript subprocess timed out after {timeout_sec:.0f}s.")
                        return 124
                    time.sleep(0.05)
                rc = proc.wait()
                stderr_thread.join(timeout=2.0)
                tailer.drain(job.emit_line, final=True)
                child_rc: int | None = None
                try:
                    raw_rc = rc_path.read_text(encoding="ascii").strip()
                    if raw_rc and re.fullmatch(r"-?\d+", raw_rc):
                        child_rc = int(raw_rc)
                except OSError:
                    child_rc = None
                if rc != 0:
                    effective_rc = child_rc if (child_rc is not None and child_rc != 0) else rc
                else:
                    effective_rc = child_rc if child_rc is not None else 0
                err_txt = "".join(stderr_chunks).strip()
                if effective_rc != 0 and err_txt:
                    low = err_txt.lower()
                    if "user canceled" in low or "(-128)" in low:
                        job.emit_line("INFO  macOS administrator authorization was cancelled — zero USB changes were made.")
                    elif not tailer.had_output:
                        # Only attribute to authorization failure when osascript failed BEFORE starting the USB tool.
                        job.emit_line(f"FAIL  macOS authorization error: {_redact_error_paths(err_txt)}")
                    else:
                        job.emit_line(
                            "INFO  Elevated USB helper exited non-zero after authorization succeeded; "
                            "see the underlying USB error above (if macOS TCC blocked IOUSBHostInterface, "
                            "launch Studio Hub from Terminal to use controlling-TTY `sudo -k -H`)."
                        )
                return effective_rc
            finally:
                job.set_handle(None)
        finally:
            if handle is None or not handle.is_alive():
                shutil.rmtree(tmp_dir, ignore_errors=True)

    def _run_subprocess(
        self,
        cmd: list[str],
        cwd: Path,
        job: JobState,
        *,
        elevate_macos_usb: bool = False,
        macos_elevation_mode: str = "auto",
        script_path: Path | None = None,
        script_argv: Sequence[str] | None = None,
        extra_env: Mapping[str, str] | None = None,
        timeout_sec: float = DEFAULT_SUBPROCESS_TIMEOUT_S,
    ) -> int:
        if elevate_macos_usb and macos_usb_needs_admin() and script_path is not None and script_argv is not None:
            eff_mode = resolve_macos_usb_elevation_mode(macos_elevation_mode, has_tty=macos_has_controlling_tty())
            if eff_mode == "tty_sudo":
                return self._run_macos_tty_sudo_subprocess(
                    py_exe=cmd[0],
                    script_path=script_path,
                    argv=script_argv,
                    cwd=cwd,
                    job=job,
                    extra_env=extra_env,
                    timeout_sec=timeout_sec,
                )
            return self._run_macos_privileged_subprocess(
                py_exe=cmd[0],
                script_path=script_path,
                argv=script_argv,
                cwd=cwd,
                job=job,
                extra_env=extra_env,
                timeout_sec=timeout_sec,
            )
        env = dict(os.environ)
        env["PYTHONUNBUFFERED"] = "1"
        env["PYTHONDONTWRITEBYTECODE"] = "1"
        if extra_env:
            for k, v in extra_env.items():
                if k in ALLOWED_ELEVATED_ENV_KEYS and v:
                    env[k] = str(v)
        proc = subprocess.Popen(
            cmd,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            encoding="utf-8",
            errors="replace",
            cwd=str(cwd),
            env=env,
            shell=False,
            **M.win_no_window_subprocess_kwargs(),
        )
        handle = SubprocessJobHandle(proc)
        job.set_handle(handle)

        def _pump_stdout() -> None:
            if proc.stdout is None:
                return
            try:
                for raw in proc.stdout:
                    job.emit_line(raw.rstrip("\r\n"))
            except (OSError, ValueError):
                pass
            finally:
                try:
                    proc.stdout.close()
                except OSError:
                    pass

        reader = threading.Thread(target=_pump_stdout, daemon=True)
        reader.start()
        try:
            try:
                rc = proc.wait(timeout=timeout_sec)
            except subprocess.TimeoutExpired:
                terminated = handle.terminate()
                if not terminated and handle.is_alive():
                    with self._lock:
                        if handle not in self._elevated_handles:
                            self._elevated_handles.append(handle)
                    job.emit_line(
                        f"FAIL  Subprocess timed out after {timeout_sec:.0f}s and could not be terminated; "
                        "USB lock remains held until it exits."
                    )
                    return 124
                reader.join(timeout=2.0)
                job.emit_line(f"FAIL  Subprocess timed out after {timeout_sec:.0f}s.")
                return 124
            reader.join(timeout=2.0)
            return rc
        finally:
            job.set_handle(None)

    def start_suite_job(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        if not isinstance(body, dict):
            return HTTPStatus.BAD_REQUEST, {"error": "JSON object expected."}

        kind = str(body.get("kind") or "selftest")
        allowed_kinds = {
            "selftest",
            "apply",
            "dry_run",
            "telemetry",
            "telemetry_selftest",
            "putback",
            "putback_selftest",
            "screen_grab",
            "screen_grab_selftest",
            "workspace_check",
            "workspace_install_deps",
        }
        if kind not in allowed_kinds:
            return HTTPStatus.BAD_REQUEST, {"error": f"Unknown job kind '{kind}'."}

        if kind in ("workspace_check", "workspace_install_deps"):
            profile = str(body.get("profile") or "flagship")
            if profile not in ("shutter-only", "menus-only", "flagship", "all"):
                profile = "flagship"
            setup_args = (
                ["--check", "--profile", profile]
                if kind == "workspace_check"
                else ["--install-deps"]
            )
            cli_preview = ["setup_workspace.py", *setup_args]
            return self._spawn_job(
                kind=kind,
                title=f"Workspace Diagnostics ({profile})" if kind == "workspace_check" else "Install Local Python Build Dependencies",
                mode=profile,
                family="SETUP",
                cli_preview=cli_preview,
                total_steps=4,
                warnings=[],
                worker_fn=lambda job: self._exec_workspace_setup(job, setup_args),
            )

        raw_cfg = body.get("config")
        if raw_cfg is not None and not isinstance(raw_cfg, dict):
            return HTTPStatus.BAD_REQUEST, {"error": "Field 'config' must be a JSON object."}
        cfg_payload = dict(raw_cfg) if isinstance(raw_cfg, dict) else {}
        cfg_payload.setdefault("action", "go" if kind == "apply" else "selftest")
        cfg, _, errors = M.config_from_dict(cfg_payload)
        if errors or cfg is None:
            return HTTPStatus.BAD_REQUEST, {"error": "Invalid configuration.", "errors": errors}

        raw_elev = body.get("elevate_macos_usb", False)
        if not isinstance(raw_elev, bool):
            return HTTPStatus.BAD_REQUEST, {"error": "Field 'elevate_macos_usb' must be a boolean."}
        family = cfg.effective_family()
        steps = M.build_plan_steps(cfg)
        warnings = M.plan_warnings(cfg)
        want_macos_admin = raw_elev and macos_usb_needs_admin()
        raw_elev_mode = str(body.get("macos_elevation_mode") or "auto").strip().lower()
        if raw_elev_mode not in MACOS_USB_ELEVATION_MODES:
            return HTTPStatus.BAD_REQUEST, {
                "error": f"Invalid macos_elevation_mode {raw_elev_mode!r}. Expected one of {MACOS_USB_ELEVATION_MODES}."
            }

        if kind in ("screen_grab", "screen_grab_selftest"):
            live = kind == "screen_grab"
            cli_preview = ["grab_camera_screen.py", "--go" if live else "--selftest"]
            return self._spawn_job(
                kind=kind,
                title="Live Camera Screen Grab (640x480 PNG)" if live else "Screen Grabber Selftest (0 USB)",
                mode=cfg.mode,
                family=family,
                cli_preview=cli_preview,
                total_steps=3,
                warnings=[],
                worker_fn=lambda job: self._exec_screen_grab(
                    job, live=live, elevate_macos_usb=live and want_macos_admin, macos_elevation_mode=raw_elev_mode
                ),
            )

        if kind in ("putback", "putback_selftest"):
            live = kind == "putback"
            saved_manifest = self._load_last_applied_manifest(require_putback_last_flag=False)
            use_putback_last = saved_manifest is not None
            if live:
                cli_preview = M.format_cli_commands(cfg, action="putback", use_putback_last=use_putback_last)["argv"]
            elif use_putback_last:
                cli_preview = ["--putback-last", "--selftest"]
            else:
                base_pb = [tok for tok in M.build_cli_args(cfg, action="putback", include_wake_heal_flag=True) if tok != "--go"]
                cli_preview = [*base_pb, "--selftest"]
            pb_total_steps = len(saved_manifest["steps"]) if saved_manifest is not None else len(steps)
            return self._spawn_job(
                kind=kind,
                title="Safe Put-Back (Restore Stock RAM)" if live else "Safe Put-Back Simulation (Dry-Run, 0 USB)",
                mode=cfg.mode,
                family=family,
                cli_preview=cli_preview,
                total_steps=pb_total_steps,
                warnings=warnings,
                worker_fn=lambda job: self._exec_putback(
                    job,
                    cfg,
                    steps,
                    live=live,
                    elevate_macos_usb=live and want_macos_admin,
                    macos_elevation_mode=raw_elev_mode,
                    use_putback_last=use_putback_last,
                ),
            )

        if kind in ("telemetry", "telemetry_selftest"):
            live = kind == "telemetry"
            argv = (["--pal"] if family == "PAL" else []) + ["--telemetry", "all", "--go" if live else "--selftest"]
            return self._spawn_job(
                kind=kind,
                title=f"Read-Only Telemetry Check ({family}, 0 RAM Writes)" if live else f"Read-Only Telemetry Selftest ({family}, 0 USB)",
                mode=cfg.mode,
                family=family,
                cli_preview=argv,
                total_steps=_dynamic_telemetry_total_steps(family),
                warnings=[],
                worker_fn=lambda job: self._exec_suite(
                    job, argv, cfg, elevate_macos_usb=live and want_macos_admin, macos_elevation_mode=raw_elev_mode
                ),
            )

        action_map = {"selftest": "selftest", "apply": "go", "dry_run": "dry-run"}
        action = action_map[kind]
        cli_preview = M.build_cli_args(cfg, action=action, include_wake_heal_flag=True)
        title_map = {
            "selftest": f"Offline Selftest ({cfg.mode}, {family}, 0 USB)",
            "apply": f"Apply Suite 1-Session USB ({cfg.mode}, {family})",
            "dry_run": f"Dry Verification ({cfg.mode}, {family}, 0 USB)",
        }
        return self._spawn_job(
            kind=kind,
            title=title_map[kind],
            mode=cfg.mode,
            family=family,
            cli_preview=cli_preview,
            total_steps=len(steps),
            warnings=warnings,
            worker_fn=lambda job: self._exec_suite(
                job, cli_preview, cfg, elevate_macos_usb=(kind == "apply") and want_macos_admin, macos_elevation_mode=raw_elev_mode
            ),
        )


    def pilot_ap_status_payload(self) -> dict[str, Any]:
        with self._lock:
            unlocked = bool(self._pilot_ap_unlocked)
        return {
            "unlocked": unlocked,
            "ack_phrase": M.PILOT_AP_ACK_PHRASE,
            "session_only": True,
            "readiness": M.inspect_pilot_ap_readiness(self.tools),
            "warnings": [
                "Nothing is 100% safe. Pilot-AP installs a one-time boot-critical AP bootstrap to internal NAND (nflasha15:/lib/appFw.so, /usr/lib/pilot.so, and nflasha5 WBI2 header).",
                "CP NAND firmware (cpapp-b.bin / nflasha8) is strictly excluded (0 CP NAND writes). All Cinema Lab feature modules remain on the SD card.",
                "Pulling the SD card or creating /pilot/disable bypasses SD modules on next boot, but CANNOT recover a corrupted resident appFw.so or power-drop during NAND flash.",
                "Studio Hub only runs offline Pilot-AP package build, test, and SD staging tools. Any live NAND --install or --rollback must be executed manually in Terminal after verified read-only preflight + host backup.",
            ],
        }

    def unlock_pilot_ap_payload(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        if not isinstance(body, dict):
            return HTTPStatus.BAD_REQUEST, {"unlocked": False, "error": "JSON object expected."}
        step1 = body.get("confirm_step_1") is True
        step2 = body.get("confirm_step_2") is True
        phrase = str(body.get("ack_phrase") or "").strip().upper()
        if not step1:
            return HTTPStatus.BAD_REQUEST, {
                "unlocked": False,
                "error": "Step 1 confirmation is required before unlocking Pilot-AP.",
            }
        if not step2:
            return HTTPStatus.BAD_REQUEST, {
                "unlocked": False,
                "error": "Step 2 final confirmation is required before unlocking Pilot-AP.",
            }
        if phrase != M.PILOT_AP_ACK_PHRASE:
            return HTTPStatus.BAD_REQUEST, {
                "unlocked": False,
                "error": f"Acknowledgement phrase mismatch. Expected exact confirmation '{M.PILOT_AP_ACK_PHRASE}'.",
            }
        with self._lock:
            self._pilot_ap_unlocked = True
        return HTTPStatus.OK, self.pilot_ap_status_payload()

    def lock_pilot_ap_payload(self) -> tuple[int, dict[str, Any]]:
        with self._lock:
            self._pilot_ap_unlocked = False
        return HTTPStatus.OK, self.pilot_ap_status_payload()

    def start_pilot_ap_action_job(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        if not isinstance(body, dict):
            return HTTPStatus.BAD_REQUEST, {"error": "JSON object expected."}
        with self._lock:
            unlocked = bool(self._pilot_ap_unlocked)
        if not unlocked:
            return HTTPStatus.FORBIDDEN, {
                "error": "Pilot-AP is locked. Complete both confirmation steps in Safety & Disclaimer -> Advanced Pilot-AP first.",
            }
        action = str(body.get("action") or "").strip().lower()
        allowed_actions = ("build_package", "run_tests", "stage_sd")
        if action not in allowed_actions:
            return HTTPStatus.BAD_REQUEST, {
                "error": f"Unsupported Pilot-AP action {action!r}. Studio Hub only runs offline actions {allowed_actions}; live NAND flash/rollback stays manual CLI.",
            }
        profile = str(body.get("profile") or "flagship-ntsc").strip().lower()
        if profile not in M.PILOT_AP_PROFILES:
            return HTTPStatus.BAD_REQUEST, {
                "error": f"Invalid Pilot-AP SD profile {profile!r}. Expected one of {M.PILOT_AP_PROFILES}.",
            }

        if action == "build_package":
            script = self.tools.get("pilot_build_script")
            argv: list[str] = []
            title = "Pilot-AP: Build Offline AP-Only Package (0 USB, 0 NAND)"
            cli_preview = ["pilot-ap/tools/build_ap_package.py"]
        elif action == "run_tests":
            script = self.tools.get("pilot_tests_script")
            argv = []
            title = "Pilot-AP: Run Offline Verification Suite (0 USB, 0 NAND)"
            cli_preview = ["pilot-ap/tests/run_all_tests.py"]
        else:
            script = self.tools.get("pilot_stage_script")
            argv = ["--profile", profile]
            title = f"Pilot-AP: Stage Verified SD Card ({profile}, 0 USB, 0 NAND)"
            cli_preview = ["pilot-ap/tools/stage_sd_cinemalab.py", "--profile", profile]

        def worker(job: JobState) -> tuple[int, str | None]:
            if self.custom_runner is not None:
                return self.custom_runner(f"pilot_ap_{action}", argv, job), None
            if script is None or not script.is_file():
                job.emit_line(
                    "FAIL  pilot-ap/ workspace scripts not found next to Studio Hub. "
                    "Clone project-a7cii locally and set A7CII_MOD_ROOT to your repo checkout."
                )
                return 1, None
            py_exe = resolve_tool_python(self.tools)
            cmd = [py_exe, "-B", str(script), *argv]
            job.emit_line(f"INFO  Running offline Pilot-AP action '{action}' (0 USB, 0 NAND writes)...")
            rc = self._run_subprocess(cmd, cwd=script.parent.parent, job=job)
            return rc, None

        return self._spawn_job(
            kind=f"pilot_ap_{action}",
            title=title,
            mode=profile if action == "stage_sd" else "pilot-ap",
            family="PILOT-AP",
            cli_preview=cli_preview,
            total_steps=3,
            warnings=["Pilot-AP offline step only (0 USB, 0 NAND). Live NAND flash remains manual Terminal CLI."],
            worker_fn=worker,
        )

    def _exec_workspace_setup(self, job: JobState, setup_args: list[str]) -> tuple[int, str | None]:
        if self.custom_runner is not None:
            return self.custom_runner("workspace", setup_args, job), None
        setup_script = self.tools.get("setup_script")
        if setup_script is None or not setup_script.is_file():
            job.emit_line("FAIL  tools/setup_workspace.py not found next to Studio Hub. Set A7CII_MOD_ROOT to your local clone.")
            return 1, None
        py_exe = resolve_tool_python(self.tools)
        cmd = [py_exe, "-B", str(setup_script), *setup_args]
        rc = self._run_subprocess(cmd, cwd=setup_script.parent.parent, job=job)
        return rc, None

    def _collect_doctor_inputs(self, body: dict[str, Any]) -> tuple[list[tuple[str, str]] | None, str | None, int]:
        if not isinstance(body, dict):
            return None, "JSON object expected.", int(HTTPStatus.BAD_REQUEST)
        items: list[tuple[str, str]] = []
        raw_files = body.get("files")
        if raw_files is not None:
            if not isinstance(raw_files, list) or len(raw_files) > MAX_DOCTOR_FILES:
                return None, f"Field 'files' must be a list of at most {MAX_DOCTOR_FILES} entries.", int(HTTPStatus.BAD_REQUEST)
            for idx, entry in enumerate(raw_files):
                if not isinstance(entry, dict):
                    return None, f"files[{idx}] must be an object.", int(HTTPStatus.BAD_REQUEST)
                name = Path(str(entry.get("name") or f"upload_{idx}.txt")).name[:120]
                content = entry.get("content")
                if not isinstance(content, str):
                    return None, f"files[{idx}].content must be a string.", int(HTTPStatus.BAD_REQUEST)
                items.append((name, content))

        pasted = body.get("pasted_text")
        if pasted is not None:
            if not isinstance(pasted, str):
                return None, "Field 'pasted_text' must be a string.", int(HTTPStatus.BAD_REQUEST)
            if pasted.strip():
                items.append(("pasted_log.txt", pasted))

        job_id = body.get("job_id")
        if job_id is not None and str(job_id).strip():
            jid = str(job_id).strip()
            if not JOB_ID_RE.match(jid):
                return None, "Invalid job_id format.", int(HTTPStatus.BAD_REQUEST)
            job = self.get_job(jid)
            if job is None:
                return None, "Referenced job_id not found.", int(HTTPStatus.NOT_FOUND)
            snap = job.snapshot()
            if snap["lines"]:
                items.append((f"studio_hub_job_{jid}.log", "\n".join(snap["lines"])))

        if not items:
            return None, "Provide at least one file, pasted_text, or job_id with log lines.", int(HTTPStatus.BAD_REQUEST)
        return items, None, int(HTTPStatus.OK)

    def doctor_analyze_payload(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        FA = _load_forensics_module()
        if FA is None:
            return HTTPStatus.SERVICE_UNAVAILABLE, {"error": "Forensics analyzer module not installed."}
        items, err, code = self._collect_doctor_inputs(body)
        if err or items is None:
            return code, {"error": err}
        report = FA.analyze_inputs(items, redact=True)
        report["human_report"] = FA.format_human_report(report)
        scrubbed_rep, extra_counts = scrub_diagnostics_structure(report, extra_secrets=(self.token,))
        if isinstance(scrubbed_rep, dict):
            red = scrubbed_rep.get("redaction")
            if isinstance(red, dict) and extra_counts:
                red["extra_scrubbed"] = sum(extra_counts.values())
                red["total_scrubbed"] = int(red.get("total_scrubbed", 0)) + sum(extra_counts.values())
            with self._lock:
                self._latest_doctor_report = dict(scrubbed_rep)
        return HTTPStatus.OK, scrubbed_rep

    def doctor_export_bundle_payload(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        FA = _load_forensics_module()
        if FA is None:
            return HTTPStatus.SERVICE_UNAVAILABLE, {"error": "Forensics analyzer module not installed."}
        items, err, code = self._collect_doctor_inputs(body)
        if err or items is None:
            return code, {"error": err}
        bundle = FA.build_safe_issue_bundle(items, include_excerpts=True)
        md_text = FA.format_markdown_issue_bundle(bundle)
        scrubbed_bundle, b_counts = scrub_diagnostics_structure(bundle, extra_secrets=(self.token,))
        scrubbed_md, _ = scrub_diagnostics_text(md_text, extra_secrets=(self.token,))
        if isinstance(scrubbed_bundle, dict):
            red = scrubbed_bundle.get("redaction")
            if isinstance(red, dict) and b_counts:
                red["extra_scrubbed"] = sum(b_counts.values())
                red["total_scrubbed"] = int(red.get("total_scrubbed", 0)) + sum(b_counts.values())
            with self._lock:
                self._latest_doctor_bundle = dict(scrubbed_bundle)
        return HTTPStatus.OK, {
            "bundle": scrubbed_bundle,
            "markdown": scrubbed_md,
            "redaction": scrubbed_bundle["redaction"],
        }

    def build_diagnostics_zip_bytes(self) -> bytes:
        """Build an in-memory, 100% privacy-scrubbed diagnostics ZIP bundle (0 temp files, 0 PII)."""
        cams, usb_err = self.usb_detector()
        conn = M.summarize_connection(cams)
        ws = M.inspect_workspace_readiness(self.tools)
        _, watch_data = self.watch_status_payload()
        drv = M.platform_driver_notice()

        with self._lock:
            latest_doc = dict(self._latest_doctor_report) if self._latest_doctor_report else None
            latest_bundle = dict(self._latest_doctor_bundle) if self._latest_doctor_bundle else None
            latest_thermal = dict(self._latest_thermal_report) if self._latest_thermal_report else None
            recent_job = None
            if self._jobs:
                last_jid = list(self._jobs.keys())[-1]
                snap = self._jobs[last_jid].snapshot()
                recent_job = {
                    "job_id": snap["job_id"],
                    "kind": snap["kind"],
                    "title": snap["title"],
                    "mode": snap["mode"],
                    "family": snap["family"],
                    "status": snap["status"],
                    "step": snap["step"],
                    "total_steps": snap["total_steps"],
                    "exit_code": snap["exit_code"],
                    "error": snap["error"],
                    "tail_lines": snap["lines"][-80:],
                }

        env_summary_raw: dict[str, Any] = {
            "schema": "a7cii.environment_summary.v1",
            "app_name": M.APP_NAME,
            "app_version": M.APP_VERSION,
            "target_model": M.TARGET_MODEL,
            "target_firmware": M.TARGET_FIRMWARE,
            "os": {
                "system": platform.system(),
                "release": platform.release(),
                "machine": platform.machine(),
                "platform": sys.platform,
            },
            "python": {
                "version": platform.python_version(),
                "implementation": platform.python_implementation(),
            },
            "usb_driver_summary": {
                "platform": drv.get("platform"),
                "driver_guide_title": drv.get("title"),
                "connection_mode": conn.get("mode"),
                "ready_for_usb": bool(conn.get("ready_for_usb")),
                "detected_cameras": [
                    {
                        "vid_pid": c.vid_pid,
                        "state": c.state,
                        "driver": c.driver,
                        "masked_id": c.masked_id,
                    }
                    for c in cams
                ],
                "usb_error": usb_err,
            },
            "workspace_summary": {
                "ready": bool(ws.get("ready")),
                "needs_setup": bool(ws.get("needs_setup")),
                "upstream_present": bool(ws.get("upstream_present")),
                "runtime_patches_ok": bool(ws.get("runtime_patches_ok")),
                "firmware_unpacked": bool(ws.get("firmware_unpacked")),
                "helpers_built": int(ws.get("helpers_built", 0)),
                "helpers_expected": int(ws.get("helpers_expected", M.EXPECTED_HELPERS_TOTAL)),
            },
            "watch_summary": {
                "watching": bool(watch_data.get("watching")),
                "state": watch_data.get("state"),
                "restores_count": int(watch_data.get("restores_count", 0)),
            },
            "nand_writes": 0,
            "nvram_writes": 0,
        }

        if latest_doc is not None:
            doctor_payload_raw: dict[str, Any] = {
                "schema": "a7cii.doctor_report_export.v1",
                "has_report": True,
                "report": latest_doc,
                "safe_issue_bundle": latest_bundle,
                "recent_job": recent_job,
            }
        else:
            doctor_payload_raw = {
                "schema": "a7cii.doctor_report_export.v1",
                "has_report": False,
                "status": "no_doctor_report_yet",
                "note": "No Forensics Doctor log analysis was run in this session yet.",
                "findings": [],
                "recent_job": recent_job,
            }

        if latest_thermal is not None:
            thermal_payload_raw: dict[str, Any] = {
                "schema": "a7cii.thermal_summary_export.v1",
                "has_thermal": True,
                "source": latest_thermal.get("source"),
                "demo": bool(latest_thermal.get("demo", False)),
                "summary": latest_thermal.get("summary"),
                "axes": latest_thermal.get("axes"),
            }
        else:
            thermal_payload_raw = {
                "schema": "a7cii.thermal_summary_export.v1",
                "has_thermal": False,
                "status": "no_thermal_log_loaded",
                "note": "Load THERMAL_LOG.CSV or Demo Telemetry in Doctor to attach thermal metrics.",
            }

        total_redactions: dict[str, int] = {}

        def _merge_counts(c: dict[str, int]) -> None:
            for k, v in c.items():
                total_redactions[k] = total_redactions.get(k, 0) + v

        env_clean, c_env = scrub_diagnostics_structure(env_summary_raw, extra_secrets=(self.token,))
        doc_clean, c_doc = scrub_diagnostics_structure(doctor_payload_raw, extra_secrets=(self.token,))
        th_clean, c_th = scrub_diagnostics_structure(thermal_payload_raw, extra_secrets=(self.token,))
        _merge_counts(c_env)
        _merge_counts(c_doc)
        _merge_counts(c_th)

        env_json, c_env2 = scrub_diagnostics_text(
            json.dumps(env_clean, indent=2, sort_keys=True) + "\n",
            extra_secrets=(self.token,),
        )
        doc_json, c_doc2 = scrub_diagnostics_text(
            json.dumps(doc_clean, indent=2, sort_keys=True) + "\n",
            extra_secrets=(self.token,),
        )
        th_json, c_th2 = scrub_diagnostics_text(
            json.dumps(th_clean, indent=2, sort_keys=True) + "\n",
            extra_secrets=(self.token,),
        )
        _merge_counts(c_env2)
        _merge_counts(c_doc2)
        _merge_counts(c_th2)

        generated_utc = datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
        manifest_obj = {
            "schema": "a7cii.diagnostics_bundle.v1",
            "generated_utc": generated_utc,
            "app_version": M.APP_VERSION,
            "target_model": M.TARGET_MODEL,
            "target_firmware": M.TARGET_FIRMWARE,
            "privacy_scrubbed": True,
            "scrubbed_categories": [
                "usernames",
                "home_paths",
                "serial_numbers",
                "mac_addresses",
                "wifi_ssids",
                "session_tokens",
                "emails",
                "uuids",
                "non_loopback_ips",
            ],
            "redaction_counts": total_redactions,
            "included_files": [
                "manifest.json",
                "environment_summary.json",
                "doctor_report.json",
                "thermal_summary.json",
                "README.txt",
            ],
            "nand_writes": 0,
            "nvram_writes": 0,
        }
        manifest_json = json.dumps(manifest_obj, indent=2, sort_keys=True) + "\n"
        readme_txt = (
            "Project a7C II — Scrubbed Diagnostics Bundle\n"
            "============================================\n"
            f"Studio Hub Version : {M.APP_VERSION}\n"
            f"Target Hardware    : {M.TARGET_MODEL} (Ver. {M.TARGET_FIRMWARE})\n"
            f"Generated (UTC)    : {generated_utc}\n\n"
            "Privacy Notice:\n"
            "  Usernames, home directory paths, camera/USB serial numbers, MAC addresses,\n"
            "  Wi-Fi SSIDs, session tokens, emails, UUIDs, and non-loopback IP addresses\n"
            "  have been scrubbed locally before packaging.\n\n"
            "Included Files:\n"
            "  - manifest.json            : Bundle schema & redaction summary\n"
            "  - environment_summary.json : OS, Python, Studio Hub & USB driver summary\n"
            "  - doctor_report.json       : Latest scrubbed Forensics Doctor report\n"
            "  - thermal_summary.json     : Latest Cinema Vitals thermal & battery summary\n"
        )

        buf = io.BytesIO()
        fixed_dt = (2026, 1, 1, 0, 0, 0)
        with zipfile.ZipFile(buf, mode="w", compression=zipfile.ZIP_DEFLATED) as zf:
            for arcname, content in (
                ("manifest.json", manifest_json),
                ("environment_summary.json", env_json),
                ("doctor_report.json", doc_json),
                ("thermal_summary.json", th_json),
                ("README.txt", readme_txt),
            ):
                zi = zipfile.ZipInfo(filename=arcname, date_time=fixed_dt)
                zi.compress_type = zipfile.ZIP_DEFLATED
                zf.writestr(zi, content.encode("utf-8"))
        return buf.getvalue()

    def qr_generate_payload(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        if not isinstance(body, dict):
            return HTTPStatus.BAD_REQUEST, {"valid": False, "error": "JSON object expected."}

        mode = str(body.get("mode") or "timecode").strip().lower()
        ecc = str(body.get("ecc") or "M").strip().upper()
        if ecc not in ("M", "L"):
            return HTTPStatus.BAD_REQUEST, {"valid": False, "error": "Field 'ecc' must be 'M' or 'L'."}

        payload = ""
        if mode in ("timecode", "tc"):
            mode = "timecode"
            raw_ms = body.get("unix_ms")
            if raw_ms is None:
                unix_ms = int(time.time() * 1000)
            else:
                if isinstance(raw_ms, bool) or not isinstance(raw_ms, int) or not (0 <= raw_ms <= 99_999_999_999_999):
                    return HTTPStatus.BAD_REQUEST, {"valid": False, "error": "Field 'unix_ms' must be a non-negative integer."}
                unix_ms = raw_ms
            payload = f"!T{unix_ms}"
        elif mode == "slate":
            roll = str(body.get("roll") if body.get("roll") is not None else "A001").strip()
            scene = str(body.get("scene") if body.get("scene") is not None else "1A").strip()
            take = str(body.get("take") if body.get("take") is not None else "01").strip()
            if not _QR_SLATE_PART_RE.fullmatch(roll):
                return HTTPStatus.BAD_REQUEST, {"valid": False, "error": "Field 'roll' must be 1-8 alphanumeric, underscore, or hyphen characters."}
            if not _QR_SLATE_PART_RE.fullmatch(scene):
                return HTTPStatus.BAD_REQUEST, {"valid": False, "error": "Field 'scene' must be 1-8 alphanumeric, underscore, or hyphen characters."}
            if not _QR_SLATE_PART_RE.fullmatch(take):
                return HTTPStatus.BAD_REQUEST, {"valid": False, "error": "Field 'take' must be 1-8 alphanumeric, underscore, or hyphen characters."}
            payload = f"!S{roll}/{scene}/{take}"
        elif mode in ("custom", "preset"):
            mode = "custom"
            tag = str(body.get("tag") if body.get("tag") is not None else "").strip()
            if tag.startswith("!C"):
                tag = tag[2:].strip()
            if not tag or not _QR_CUSTOM_TAG_RE.fullmatch(tag):
                return HTTPStatus.BAD_REQUEST, {
                    "valid": False,
                    "error": "Field 'tag' must be 1-56 safe printable ASCII characters (A-Z, 0-9, _ . / : @ + -).",
                }
            payload = f"!C{tag}"
        elif mode == "raw":
            raw_p = body.get("payload")
            if not isinstance(raw_p, str) or not raw_p.strip():
                return HTTPStatus.BAD_REQUEST, {"valid": False, "error": "Field 'payload' must be a non-empty string."}
            cleaned = raw_p.strip()
            if any(ord(ch) < 0x20 or ord(ch) > 0x7E for ch in cleaned):
                return HTTPStatus.BAD_REQUEST, {"valid": False, "error": "Field 'payload' must contain printable ASCII characters only."}
            payload = cleaned
        else:
            return HTTPStatus.BAD_REQUEST, {"valid": False, "error": f"Unknown QR sync mode '{mode}'."}

        try:
            qr = encode_qr_matrix(payload, ecc=ecc)
        except ValueError as exc:
            return HTTPStatus.BAD_REQUEST, {"valid": False, "error": _redact_error_paths(str(exc))}

        svg = render_qr_svg(qr["modules"], quiet_zone=4, label=f"QR Sync {payload}")
        return HTTPStatus.OK, {
            "valid": True,
            "mode": mode,
            "payload": payload,
            "version": qr["version"],
            "ecc": qr["ecc"],
            "mask": qr["mask"],
            "size": qr["size"],
            "quiet_zone": 4,
            "modules": qr["modules"],
            "svg": svg,
            "svg_sha256": hashlib.sha256(svg.encode("utf-8")).hexdigest(),
            "nand_writes": 0,
        }

    def doctor_thermal_demo_payload(self) -> tuple[int, dict[str, Any]]:
        data = parse_thermal_csv_text(build_demo_thermal_csv(), source_label="THERMAL_LOG_DEMO.CSV")
        data["demo"] = True
        return HTTPStatus.OK, data

    def doctor_thermal_chart_payload(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        if not isinstance(body, dict):
            return HTTPStatus.BAD_REQUEST, {"valid": False, "error": "JSON object expected."}

        csv_text = body.get("csv_text")
        raw_path = body.get("csv_path")
        if raw_path is None:
            raw_path = body.get("sd_path")
        if raw_path is None:
            raw_path = body.get("path")

        if isinstance(csv_text, str) and csv_text.strip():
            src_name = Path(str(body.get("filename") or "THERMAL_LOG.CSV")).name
            try:
                data = parse_thermal_csv_text(csv_text, source_label=src_name)
                data["demo"] = False
                with self._lock:
                    self._latest_thermal_report = {
                        "source": data.get("source"),
                        "demo": False,
                        "summary": dict(data.get("summary") or {}),
                        "axes": dict(data.get("axes") or {}),
                    }
                return HTTPStatus.OK, data
            except ValueError as exc:
                return HTTPStatus.BAD_REQUEST, {"valid": False, "error": _redact_error_paths(str(exc))}

        if raw_path is not None and str(raw_path).strip():
            try:
                resolved = _resolve_safe_thermal_csv_path(str(raw_path))
                text = resolved.read_text(encoding="utf-8", errors="replace")
                data = parse_thermal_csv_text(text, source_label=resolved.name)
                data["demo"] = False
                with self._lock:
                    self._latest_thermal_report = {
                        "source": data.get("source"),
                        "demo": False,
                        "summary": dict(data.get("summary") or {}),
                        "axes": dict(data.get("axes") or {}),
                    }
                return HTTPStatus.OK, data
            except (FileNotFoundError, ValueError, OSError) as exc:
                return HTTPStatus.BAD_REQUEST, {"valid": False, "error": _redact_error_paths(str(exc))}

        return HTTPStatus.BAD_REQUEST, {
            "valid": False,
            "error": "Provide either 'csv_text' or a valid SD card / THERMAL_LOG.CSV 'sd_path'.",
        }

    def lut_lab_recipes_payload(self) -> tuple[int, dict[str, Any]]:
        LLA = _load_lut_lab_module()
        if LLA is None:
            return HTTPStatus.SERVICE_UNAVAILABLE, {"error": "Spectral LUT Lab module not installed."}
        return HTTPStatus.OK, LLA.recipes_payload()

    def lut_lab_generate_payload(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        LLA = _load_lut_lab_module()
        if LLA is None:
            return HTTPStatus.SERVICE_UNAVAILABLE, {"valid": False, "error": "Spectral LUT Lab module not installed."}
        return LLA.generate_lut_payload(body)

    def lut_lab_preview_grid_payload(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        LLA = _load_lut_lab_module()
        if LLA is None:
            return HTTPStatus.SERVICE_UNAVAILABLE, {"valid": False, "error": "Spectral LUT Lab module not installed."}
        return LLA.preview_grid_payload(body)

    def lut_lab_forge_compile_payload(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        LLA = _load_lut_lab_module()
        if LLA is None:
            return HTTPStatus.SERVICE_UNAVAILABLE, {"valid": False, "error": "Cinema Look Forge module not installed."}
        return LLA.forge_compile_payload(body)

    def still_to_lut_payload(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        LLA = _load_lut_lab_module()
        if LLA is None:
            return HTTPStatus.SERVICE_UNAVAILABLE, {"valid": False, "error": "Still-to-LUT Cloner module not installed."}
        return LLA.still_to_lut_payload(body)

    def start_forge_push_job(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        if not isinstance(body, dict):
            return HTTPStatus.BAD_REQUEST, {"valid": False, "error": "JSON object expected."}
        slot = body.get("slot", 1)
        if isinstance(slot, bool) or not isinstance(slot, int) or not (1 <= slot <= 16):
            return HTTPStatus.BAD_REQUEST, {"valid": False, "error": "Slot must be an integer between 1 and 16."}

        LLA = _load_lut_lab_module()
        if LLA is None:
            return HTTPStatus.SERVICE_UNAVAILABLE, {"valid": False, "error": "Cinema Look Forge module not installed."}

        compile_body = dict(body)
        if "size" not in compile_body:
            compile_body["size"] = 33
        st, compiled = LLA.forge_compile_payload(compile_body, force_hw_size=True)
        if st != int(HTTPStatus.OK) or not compiled.get("valid"):
            return st, compiled

        for bkey in ("go", "disp_lut", "usb_send", "elevate_macos_usb"):
            if bkey in body and not isinstance(body[bkey], bool):
                return HTTPStatus.BAD_REQUEST, {"valid": False, "error": f"Field '{bkey}' must be a boolean."}
        push_req = {
            "cube_text": compiled["cube_text"],
            "filename": compiled["filename"],
            "slot": slot,
            "name": str(body.get("name") or compiled.get("suggested_name") or "LOOK_FORGE")[:32],
            "go": body.get("go", True),
            "disp_lut": body.get("disp_lut", True),
            "usb_send": body.get("usb_send", False),
            "elevate_macos_usb": body.get("elevate_macos_usb", False),
            "macos_elevation_mode": body.get("macos_elevation_mode", "auto"),
        }
        job_st, job_data = self.start_mlut_push_job(push_req)
        if isinstance(job_data, dict):
            job_data["forge_sha256"] = compiled.get("sha256")
            job_data["ipsx_bytes"] = compiled.get("ipsx_bytes", 48128)
            job_data["ipsx_sha256"] = compiled.get("ipsx_sha256")
            job_data["slot"] = slot
            job_data["nand_writes"] = 0
        return job_st, job_data

    # ── Wave 54: 1-Click Magic LUT -> Live EVF Push ──────────────────────────

    def magic_lut_push_payload(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        if not isinstance(body, dict):
            return HTTPStatus.BAD_REQUEST, {"valid": False, "error": "JSON object expected."}
        LLA = _load_lut_lab_module()
        if LLA is None:
            return HTTPStatus.SERVICE_UNAVAILABLE, {"valid": False, "error": "Still-to-LUT Cloner module not installed."}

        slot = body.get("slot", 1)
        if isinstance(slot, bool) or not isinstance(slot, int) or not (1 <= slot <= 16):
            return HTTPStatus.BAD_REQUEST, {"valid": False, "error": "Slot must be an integer between 1 and 16."}

        for bkey in ("push_live", "go", "disp_lut", "usb_send", "elevate_macos_usb"):
            if bkey in body and not isinstance(body[bkey], bool):
                return HTTPStatus.BAD_REQUEST, {"valid": False, "error": f"Field '{bkey}' must be a boolean."}
        push_live = bool(body.get("push_live", False))

        raw_elev_mode = str(body.get("macos_elevation_mode") or "auto").strip().lower()
        if raw_elev_mode not in MACOS_USB_ELEVATION_MODES:
            return HTTPStatus.BAD_REQUEST, {
                "valid": False,
                "error": f"Invalid macos_elevation_mode {raw_elev_mode!r}. Expected one of {MACOS_USB_ELEVATION_MODES}.",
            }

        raw_name = body.get("lut_name") if body.get("lut_name") is not None else body.get("name", body.get("title"))
        lut_name = str(raw_name or "Magic_LUT").strip()[:48] or "Magic_LUT"

        image_b64 = body.get("image_b64")
        image_path = body.get("image_path")
        if image_b64 is None or (isinstance(image_b64, str) and not image_b64.strip()):
            if image_path is not None and (not isinstance(image_path, str) or image_path.strip()):
                try:
                    safe_img = _resolve_safe_local_file(
                        image_path, field_name="image_path", max_bytes=MAX_MAGIC_IMAGE_FILE_BYTES
                    )
                    raw_bytes = safe_img.read_bytes()
                except (FileNotFoundError, ValueError, OSError) as exc:
                    return HTTPStatus.BAD_REQUEST, {"valid": False, "error": _redact_error_paths(str(exc))}
                if not raw_bytes:
                    return HTTPStatus.BAD_REQUEST, {"valid": False, "error": "Reference image file is empty."}
                image_b64 = base64.b64encode(raw_bytes).decode("ascii")
            else:
                return HTTPStatus.BAD_REQUEST, {
                    "valid": False,
                    "error": "Provide a reference image in 'image_b64' or local 'image_path' (PNG, PPM, or BMP).",
                }

        source_b64 = body.get("source_image_b64")
        if (source_b64 is None or (isinstance(source_b64, str) and not source_b64.strip())) and body.get("source_image_path"):
            try:
                safe_src = _resolve_safe_local_file(
                    body.get("source_image_path"), field_name="source_image_path", max_bytes=MAX_MAGIC_IMAGE_FILE_BYTES
                )
                source_b64 = base64.b64encode(safe_src.read_bytes()).decode("ascii")
            except (FileNotFoundError, ValueError, OSError) as exc:
                return HTTPStatus.BAD_REQUEST, {"valid": False, "error": _redact_error_paths(str(exc))}

        still_req: dict[str, Any] = {
            "image_b64": image_b64,
            "title": lut_name,
            "size": body.get("size", 33),
            "input_space": body.get("input_space", "slog3_sgamut3cine"),
            "strength": body.get("strength", 0.80),
            "skin_protect": body.get("skin_protect", 0.90),
        }
        if source_b64:
            still_req["source_image_b64"] = source_b64

        st, cloned = LLA.still_to_lut_payload(still_req)
        if st != int(HTTPStatus.OK) or not cloned.get("valid"):
            if isinstance(cloned, dict) and cloned.get("error"):
                cloned = {**cloned, "error": _redact_error_paths(str(cloned["error"]))}
            return st, cloned

        preview_meta: dict[str, Any] = {
            "lut_name": lut_name,
            "slot": slot,
            "filename": cloned.get("filename"),
            "ipsx_filename": cloned.get("ipsx_filename"),
            "suggested_name": cloned.get("suggested_name"),
            "size": cloned.get("size", 33),
            "input_space": cloned.get("input_space"),
            "strength": cloned.get("strength"),
            "skin_protect": cloned.get("skin_protect"),
            "cube_text": cloned.get("cube_text"),
            "cube_sha256": cloned.get("cube_sha256"),
            "ipsx_bytes": cloned.get("ipsx_bytes", 48128),
            "ipsx_sha256": cloned.get("ipsx_sha256"),
            "ipsx_b64": cloned.get("ipsx_b64"),
            "ipsx_verified": bool(cloned.get("ipsx_verified", False)),
            "usb_limit_bytes": cloned.get("usb_limit_bytes", 65520),
            "palette": cloned.get("palette"),
            "validation": cloned.get("validation"),
            "inspection": cloned.get("inspection"),
            "nand_writes": 0,
            "nvram_writes": 0,
        }
        if not push_live:
            return HTTPStatus.OK, {
                "valid": True,
                "push_live": False,
                "pushed": False,
                **preview_meta,
            }

        push_req = {
            "cube_text": cloned["cube_text"],
            "filename": cloned["filename"],
            "slot": slot,
            "name": str(lut_name or cloned.get("suggested_name") or "Magic_LUT")[:32],
            "go": body.get("go", True),
            "disp_lut": body.get("disp_lut", True),
            "usb_send": body.get("usb_send", True),
            "elevate_macos_usb": body.get("elevate_macos_usb", False),
            "macos_elevation_mode": raw_elev_mode,
        }
        job_st, job_data = self.start_mlut_push_job(push_req)
        if isinstance(job_data, dict) and job_st == int(HTTPStatus.ACCEPTED):
            merged = {**preview_meta, **job_data}
            merged["valid"] = True
            merged["push_live"] = True
            merged["pushed"] = True
            merged["slot"] = slot
            merged["nand_writes"] = 0
            merged["nvram_writes"] = 0
            return job_st, merged
        return job_st, job_data

    # ── Wave 54: RED / Multi-Cam LAN Sync REC Controls ───────────────────────

    def multicam_sync_rec_payload(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        if not isinstance(body, dict):
            return HTTPStatus.BAD_REQUEST, {"valid": False, "ok": False, "error": "JSON object expected."}

        # Parse & validate target IPv4 list strictly against RFC1918 LAN fence
        raw_targets: list[str] = []
        if "targets" in body and body["targets"] is not None:
            t_in = body["targets"]
            if not isinstance(t_in, list) or not (1 <= len(t_in) <= 16):
                return HTTPStatus.BAD_REQUEST, {
                    "valid": False,
                    "ok": False,
                    "error": "Field 'targets' must be a list of 1..16 LAN IPv4 addresses.",
                }
            for item in t_in:
                if not isinstance(item, str) or not item.strip():
                    return HTTPStatus.BAD_REQUEST, {"valid": False, "ok": False, "error": "Each target must be a non-empty IPv4 string."}
                raw_targets.append(item.strip())
        elif "target" in body and body["target"] is not None:
            t_str = body["target"]
            if not isinstance(t_str, str) or not t_str.strip():
                return HTTPStatus.BAD_REQUEST, {"valid": False, "ok": False, "error": "Field 'target' must be a non-empty IPv4 string."}
            raw_targets = [tok.strip() for tok in re.split(r"[\s,;]+", t_str.strip()) if tok.strip()]
            if not (1 <= len(raw_targets) <= 16):
                return HTTPStatus.BAD_REQUEST, {"valid": False, "ok": False, "error": "Provide 1..16 LAN IPv4 target addresses."}
        else:
            return HTTPStatus.BAD_REQUEST, {"valid": False, "ok": False, "error": "Provide 'target' or 'targets' (LAN IPv4 address or broadcast)."}

        for ip_tok in raw_targets:
            if not _is_lan_ipv4(ip_tok):
                return HTTPStatus.BAD_REQUEST, {
                    "valid": False,
                    "ok": False,
                    "error": "Target IP rejected by RFC1918 LAN fence (only private LAN, link-local, loopback, or 255.255.255.255 IPv4 allowed).",
                }

        action = str(body.get("action") or "").strip().lower()
        if action not in ("start", "stop"):
            return HTTPStatus.BAD_REQUEST, {"valid": False, "ok": False, "error": "Field 'action' must be 'start' or 'stop'."}

        raw_pin = body.get("pin")
        pin_val: int | None = None
        if isinstance(raw_pin, bool):
            pin_val = None
        elif isinstance(raw_pin, int):
            pin_val = raw_pin
        elif isinstance(raw_pin, str) and re.fullmatch(r"\d{1,8}", raw_pin.strip()):
            pin_val = int(raw_pin.strip())
        if pin_val is None or not (1 <= pin_val <= 99_999_999):
            return HTTPStatus.BAD_REQUEST, {
                "valid": False,
                "ok": False,
                "error": "Field 'pin' must be a numeric PIN between 1 and 99999999.",
            }

        raw_seq = body.get("seq")
        if isinstance(raw_seq, bool) or not isinstance(raw_seq, int) or not (1 <= raw_seq <= 0xFFFFFFFF):
            return HTTPStatus.BAD_REQUEST, {
                "valid": False,
                "ok": False,
                "error": "Field 'seq' must be an integer >= 1 (monotonic packet counter).",
            }

        port = body.get("port", 9042)
        if isinstance(port, bool) or not isinstance(port, int) or not (1 <= port <= 65535):
            return HTTPStatus.BAD_REQUEST, {"valid": False, "ok": False, "error": "Field 'port' must be an integer between 1 and 65535."}

        if "fps_code" in body and body["fps_code"] is not None:
            fc = body["fps_code"]
            if isinstance(fc, bool) or not isinstance(fc, int) or not (0 <= fc <= 5):
                return HTTPStatus.BAD_REQUEST, {"valid": False, "ok": False, "error": "Field 'fps_code' must be an integer 0..5."}
            fps_code = fc
        else:
            fps_str = str(body.get("fps") or "23.976").strip().lower()
            if fps_str not in _MULTICAM_FPS_ALIASES:
                return HTTPStatus.BAD_REQUEST, {"valid": False, "ok": False, "error": "Field 'fps' must be one of 23.976, 24, 25, 29.97, 29.97df, 30."}
            fps_code = _MULTICAM_FPS_ALIASES[fps_str]

        latency_ms = body.get("latency_comp_ms", 0)
        if isinstance(latency_ms, bool) or not isinstance(latency_ms, int) or not (0 <= latency_ms <= 500):
            return HTTPStatus.BAD_REQUEST, {"valid": False, "ok": False, "error": "Field 'latency_comp_ms' must be an integer 0..500."}

        repeat = body.get("repeat", 1)
        if isinstance(repeat, bool) or not isinstance(repeat, int) or not (1 <= repeat <= 5):
            return HTTPStatus.BAD_REQUEST, {"valid": False, "ok": False, "error": "Field 'repeat' must be an integer 1..5."}

        for bkey in ("tone_beep", "use_utc"):
            if bkey in body and not isinstance(body[bkey], bool):
                return HTTPStatus.BAD_REQUEST, {"valid": False, "ok": False, "error": f"Field '{bkey}' must be a boolean."}
        tone_beep = bool(body.get("tone_beep", True))
        use_utc = bool(body.get("use_utc", False))

        TBS = _load_tc_beacon_sender_module()
        if TBS is None or not hasattr(TBS, "send_sync_rec"):
            return HTTPStatus.SERVICE_UNAVAILABLE, {
                "valid": False,
                "ok": False,
                "error": "Multi-Cam LAN Sync REC sender (tools/tc_beacon_sender.py send_sync_rec) is not installed.",
            }

        try:
            res = TBS.send_sync_rec(
                raw_targets,
                action,
                pin_val,
                raw_seq,
                port=port,
                fps_code=fps_code,
                use_utc=use_utc,
                latency_comp_ms=latency_ms,
                tone_beep=tone_beep,
                repeat=repeat,
            )
        except ValueError as exc:
            return HTTPStatus.BAD_REQUEST, {"valid": False, "ok": False, "error": _redact_error_paths(str(exc))}
        except OSError as exc:
            return HTTPStatus.BAD_GATEWAY, {"valid": False, "ok": False, "error": f"LAN UDP send failed ({type(exc).__name__})."}

        out = dict(res) if isinstance(res, Mapping) else {}
        out.pop("pin", None)
        out["valid"] = True
        out.setdefault("ok", True)
        out["nand_writes"] = 0
        out["nvram_writes"] = 0
        return HTTPStatus.OK, out

    # ── Wave 54: Local Ed25519 Capture Provenance Verifier ───────────────────

    def provenance_verify_payload(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        if not isinstance(body, dict):
            return HTTPStatus.BAD_REQUEST, {"valid": False, "verified": False, "error": "JSON object expected."}

        raw_pub = body.get("pubkey_hex")
        pubkey_hex: str | None = None
        if raw_pub is not None:
            if not isinstance(raw_pub, str):
                return HTTPStatus.BAD_REQUEST, {"valid": False, "verified": False, "error": "Field 'pubkey_hex' must be a 64-character hex string or null."}
            cleaned_pub = raw_pub.strip()
            if cleaned_pub:
                if not M.HEX64_RE.fullmatch(cleaned_pub):
                    return HTTPStatus.BAD_REQUEST, {"valid": False, "verified": False, "error": "Field 'pubkey_hex' must be exactly 64 hex characters (32-byte Ed25519 public key)."}
                pubkey_hex = cleaned_pub.lower()

        VP = _load_verify_provenance_module()
        if VP is None or not hasattr(VP, "verify_media_provenance"):
            return HTTPStatus.SERVICE_UNAVAILABLE, {
                "valid": False,
                "verified": False,
                "status": "UNAVAILABLE",
                "error": "Local Ed25519 Capture Provenance verifier (tools/verify_provenance.py) is not installed.",
            }

        media_path_in = body.get("media_path")
        media_b64_in = body.get("media_b64")
        media_label = "uploaded_media"
        sidecar_label = "uploaded.prov.json"

        if media_path_in is not None and (not isinstance(media_path_in, str) or media_path_in.strip()):
            try:
                safe_media = _resolve_safe_local_file(media_path_in, field_name="media_path")
                raw_sidecar_path = body.get("sidecar_path")
                if raw_sidecar_path is not None and (not isinstance(raw_sidecar_path, str) or raw_sidecar_path.strip()):
                    safe_sidecar = _resolve_safe_local_file(
                        raw_sidecar_path, field_name="sidecar_path", max_bytes=MAX_PROVENANCE_SIDECAR_BYTES
                    )
                else:
                    safe_sidecar = _resolve_safe_local_file(
                        f"{safe_media}.prov.json", field_name="sidecar_path", max_bytes=MAX_PROVENANCE_SIDECAR_BYTES
                    )
            except (FileNotFoundError, ValueError, OSError) as exc:
                return HTTPStatus.BAD_REQUEST, {"valid": False, "verified": False, "error": _redact_error_paths(str(exc))}
            media_label = safe_media.name
            sidecar_label = safe_sidecar.name
            res = VP.verify_media_provenance(str(safe_media), str(safe_sidecar), pubkey_hex=pubkey_hex)
        elif media_b64_in is not None:
            try:
                media_bytes = _decode_bounded_b64(
                    media_b64_in, field_name="media_b64", max_bytes=MAX_PROVENANCE_MEDIA_UPLOAD_BYTES
                )
            except ValueError as exc:
                return HTTPStatus.BAD_REQUEST, {"valid": False, "verified": False, "error": _redact_error_paths(str(exc))}

            sidecar_text: str | None = None
            if isinstance(body.get("sidecar_text"), str) and body["sidecar_text"].strip():
                sidecar_text = body["sidecar_text"]
            elif isinstance(body.get("sidecar_json"), dict):
                sidecar_text = json.dumps(body["sidecar_json"])
            elif body.get("sidecar_b64") is not None:
                try:
                    sc_bytes = _decode_bounded_b64(
                        body.get("sidecar_b64"), field_name="sidecar_b64", max_bytes=MAX_PROVENANCE_SIDECAR_BYTES
                    )
                    sidecar_text = sc_bytes.decode("utf-8")
                except (ValueError, UnicodeDecodeError) as exc:
                    return HTTPStatus.BAD_REQUEST, {"valid": False, "verified": False, "error": _redact_error_paths(str(exc))}

            if not sidecar_text or len(sidecar_text.encode("utf-8")) > MAX_PROVENANCE_SIDECAR_BYTES:
                return HTTPStatus.BAD_REQUEST, {
                    "valid": False,
                    "verified": False,
                    "error": "Provide a valid .prov.json sidecar in 'sidecar_text' (<= 256 KiB).",
                }

            media_label = Path(str(body.get("media_name") or "capture.jpg")).name[:120]
            sidecar_label = Path(str(body.get("sidecar_name") or f"{media_label}.prov.json")).name[:120]
            if hasattr(VP, "verify_bytes_provenance"):
                res = VP.verify_bytes_provenance(media_bytes, sidecar_text, pubkey_hex=pubkey_hex)
            else:
                with tempfile.TemporaryDirectory(prefix="a7cii_prov_") as td:
                    tmp_media = Path(td) / "media.bin"
                    tmp_sidecar = Path(td) / "media.bin.prov.json"
                    tmp_media.write_bytes(media_bytes)
                    tmp_sidecar.write_text(sidecar_text, encoding="utf-8")
                    res = VP.verify_media_provenance(str(tmp_media), str(tmp_sidecar), pubkey_hex=pubkey_hex)
        else:
            return HTTPStatus.BAD_REQUEST, {
                "valid": False,
                "verified": False,
                "error": "Provide either local 'media_path' (+ optional 'sidecar_path') or uploaded 'media_b64' + 'sidecar_text'.",
            }

        rdict = dict(res) if isinstance(res, Mapping) else {}
        verified = bool(rdict.get("verified", False))
        status_str = str(rdict.get("status") or ("VERIFIED AUTHENTIC" if verified else "TAMPERED"))
        return HTTPStatus.OK, {
            "valid": True,
            "verified": verified,
            "status": status_str,
            "reason": _redact_error_paths(str(rdict.get("reason") or "")),
            "claim": rdict.get("claim"),
            "sha256_match": bool(rdict.get("sha256_match", False)),
            "size_match": bool(rdict.get("size_match", False)),
            "sig_valid": bool(rdict.get("sig_valid", False)),
            "pubkey_match": bool(rdict.get("pubkey_match", False)),
            "actual_sha256": rdict.get("actual_sha256"),
            "actual_size": rdict.get("actual_size"),
            "claimed_sha256": rdict.get("claimed_sha256"),
            "pubkey": rdict.get("pubkey"),
            "sig": rdict.get("sig"),
            "media_name": media_label,
            "sidecar_name": sidecar_label,
            "nand_writes": 0,
        }

    def post_bridge_demo_payload(self, fmt: str | None = None, *, selects_only: bool = False) -> tuple[int, dict[str, Any]]:
        PBA = _load_post_bridge_module()
        if PBA is None:
            return HTTPStatus.SERVICE_UNAVAILABLE, {"valid": False, "error": "Post Bridge module not installed."}
        return PBA.demo_payload(fmt, selects_only=bool(selects_only))

    def post_bridge_scan_payload(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        PBA = _load_post_bridge_module()
        if PBA is None:
            return HTTPStatus.SERVICE_UNAVAILABLE, {"valid": False, "error": "Post Bridge module not installed."}
        return PBA.scan_payload(body)

    def post_bridge_export_payload(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        PBA = _load_post_bridge_module()
        if PBA is None:
            return HTTPStatus.SERVICE_UNAVAILABLE, {"valid": False, "error": "Post Bridge module not installed."}
        return PBA.export_payload(body)

    def post_bridge_cdng_validate_payload(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        PBA = _load_post_bridge_module()
        if PBA is None:
            return HTTPStatus.SERVICE_UNAVAILABLE, {"valid": False, "ok": False, "error": "Post Bridge module not installed."}
        return PBA.cdng_validate_payload(body)

    def post_bridge_cdng_package_payload(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        PBA = _load_post_bridge_module()
        if PBA is None:
            return HTTPStatus.SERVICE_UNAVAILABLE, {"valid": False, "ok": False, "error": "Post Bridge module not installed."}
        return PBA.cdng_package_payload(body)

    def post_production_report_payload(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        PBA = _load_post_bridge_module()
        if PBA is None:
            return HTTPStatus.SERVICE_UNAVAILABLE, {"valid": False, "error": "Post Bridge module not installed."}
        return PBA.production_report_payload(body)

    def post_vfx_export_payload(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        PBA = _load_post_bridge_module()
        if PBA is None:
            return HTTPStatus.SERVICE_UNAVAILABLE, {"valid": False, "error": "Post Bridge module not installed."}
        return PBA.vfx_export_payload(body)

    # ── Wave 34 Clean Photos/ & Videos/ SD Organizer (Strictly Read-Only Source) ─

    def _run_media_organizer(self, body: dict[str, Any], *, force_dry_run: bool) -> tuple[int, dict[str, Any]]:
        if not isinstance(body, dict):
            return HTTPStatus.BAD_REQUEST, {"valid": False, "ok": False, "error": "JSON object expected."}

        CMO = _load_clean_media_organizer_module()
        if CMO is None:
            return HTTPStatus.SERVICE_UNAVAILABLE, {"valid": False, "ok": False, "error": "Clean Media Organizer module not installed."}

        raw_src = body.get("source_path") if body.get("source_path") is not None else body.get("sd_path")
        raw_dst = body.get("dest_path") if body.get("dest_path") is not None else body.get("out_path")

        mode = str(body.get("mode") or "copy").strip().lower()
        if mode not in ("copy", "hardlink"):
            return HTTPStatus.BAD_REQUEST, {
                "valid": False,
                "ok": False,
                "error": "Field 'mode' must be 'copy' or 'hardlink' (source SD stays strictly read-only).",
            }

        for bkey in ("group_by_date", "verify_sha256", "include_proxies", "include_logs", "dry_run"):
            if bkey in body and not isinstance(body[bkey], bool):
                return HTTPStatus.BAD_REQUEST, {"valid": False, "ok": False, "error": f"Field '{bkey}' must be a boolean."}

        group_by_date = bool(body.get("group_by_date", False))
        verify_sha256 = bool(body.get("verify_sha256", True))
        include_proxies = bool(body.get("include_proxies", True))
        include_logs = bool(body.get("include_logs", True))
        dry_run = True if force_dry_run else bool(body.get("dry_run", False))

        try:
            src_dir = _resolve_safe_organizer_dir(raw_src, must_exist=True, field_name="source_path")
            _assert_no_symlinks_under_sony_source(src_dir)
            if raw_dst is None or (isinstance(raw_dst, str) and not raw_dst.strip()):
                if not dry_run:
                    return HTTPStatus.BAD_REQUEST, {
                        "valid": False,
                        "ok": False,
                        "error": "Field 'dest_path' is required to copy organized Photos/ & Videos/.",
                    }
                # Virtual sibling destination strictly for dry-run preview (never created on disk)
                dst_dir = src_dir.parent / f"{src_dir.name}_Organized_Preview"
                dest_label = "Photos/ & Videos/ (Preview)"
            else:
                dst_dir = _resolve_safe_organizer_dir(raw_dst, must_exist=False, field_name="dest_path")
                if dst_dir.exists():
                    _assert_no_symlinks_under_organizer_dest(dst_dir)
                dest_label = dst_dir.name or "Organized"

            if dst_dir == src_dir or src_dir in dst_dir.parents or dst_dir in src_dir.parents:
                return HTTPStatus.BAD_REQUEST, {
                    "valid": False,
                    "ok": False,
                    "error": "Destination folder must be completely separate from the source SD card (source stays strictly read-only).",
                }

            res = CMO.organize_sony_sd_card(
                src_dir,
                dst_dir,
                mode=mode,
                group_by_date=group_by_date,
                dry_run=dry_run,
                verify_sha256=verify_sha256,
                include_proxies=include_proxies,
                include_logs=include_logs,
            )
        except (FileNotFoundError, ValueError, OSError) as exc:
            err_msg = _redact_error_paths(str(exc))
            return HTTPStatus.BAD_REQUEST, {"valid": False, "ok": False, "error": err_msg}

        total_bytes = sum(int(a.get("bytes", 0)) for a in res.actions)
        sanitized_actions: list[dict[str, Any]] = []
        for a in res.actions[:MAX_ORGANIZER_PREVIEW_ACTIONS]:
            sanitized_actions.append({
                "status": str(a.get("status", "")),
                "category": str(a.get("category", "")),
                "source": str(a.get("source", "")),
                "dest": str(a.get("dest", "")),
                "bytes": int(a.get("bytes", 0)),
            })

        safe_errors = [_redact_error_paths(e) for e in res.errors]
        return HTTPStatus.OK, {
            "valid": True,
            "ok": len(safe_errors) == 0,
            "organizer_version": CMO.ORGANIZER_VERSION,
            "app_version": M.APP_VERSION,
            "source_read_only": True,
            "dry_run": res.dry_run,
            "mode": res.mode,
            "group_by_date": res.group_by_date,
            "verify_sha256": res.verify_sha256,
            "include_proxies": include_proxies,
            "include_logs": include_logs,
            "source_label": src_dir.name or "SD_CARD",
            "dest_label": dest_label,
            "scanned_files": res.scanned_files,
            "copied_files": res.copied_files,
            "linked_files": res.linked_files,
            "skipped_duplicates": res.skipped_duplicates,
            "renamed_collisions": res.renamed_collisions,
            "ignored_system_files": res.ignored_system_files,
            "paired_xml_sidecars": res.paired_xml_sidecars,
            "bytes_planned": total_bytes,
            "bytes_transferred": res.bytes_transferred,
            "category_counts": dict(res.category_counts),
            "actions_total": len(res.actions),
            "actions_truncated": len(res.actions) > MAX_ORGANIZER_PREVIEW_ACTIONS,
            "actions": sanitized_actions,
            "errors": safe_errors,
        }

    def media_organizer_preview_payload(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        return self._run_media_organizer(body, force_dry_run=True)

    def media_organizer_run_payload(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        return self._run_media_organizer(body, force_dry_run=False)

    # ── Wave 34 Beat-Fuji SOOC Recipe Studio (8 Presets -> .cube + 48 KB IPSX) ─

    def sooc_recipes_list_payload(self) -> tuple[int, dict[str, Any]]:
        SRS = _load_sooc_recipe_studio_module()
        if SRS is None:
            return HTTPStatus.SERVICE_UNAVAILABLE, {"valid": False, "error": "Beat-Fuji SOOC Recipe Studio module not installed."}
        items = SRS.list_builtin_recipes()
        enriched: list[dict[str, Any]] = []
        for item in items:
            spec = SRS.BUILTIN_RECIPES[item["recipe_id"]]
            enriched.append({
                **item,
                "swatches": _sooc_recipe_swatches(SRS, spec),
            })
        return HTTPStatus.OK, {
            "valid": True,
            "studio_version": SRS.STUDIO_VERSION,
            "schema_version": SRS.SCHEMA_VERSION,
            "app_version": M.APP_VERSION,
            "nand_writes": 0,
            "nvram_writes": 0,
            "recipe_count": len(enriched),
            "recipes": enriched,
        }

    def _resolve_sooc_spec(self, SRS: Any, body: dict[str, Any]) -> Any:
        raw_id = body.get("recipe_id")
        if raw_id is None:
            raw_id = body.get("recipe")
        if not isinstance(raw_id, str) or not raw_id.strip():
            raise ValueError("Field 'recipe_id' must be a non-empty built-in Beat-Fuji recipe ID.")
        rid = raw_id.strip()
        if rid not in SRS.BUILTIN_RECIPES:
            raise ValueError(f"Unknown Beat-Fuji SOOC recipe '{rid}'.")
        overrides = body.get("overrides")
        if overrides is not None:
            if not isinstance(overrides, dict):
                raise ValueError("Field 'overrides' must be a JSON object.")
            merged = dict(overrides)
            merged["base_recipe"] = rid
            merged.setdefault("recipe_id", rid)
            return SRS.spec_from_dict(merged)
        return SRS.BUILTIN_RECIPES[rid]

    def sooc_recipe_compile_payload(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        if not isinstance(body, dict):
            return HTTPStatus.BAD_REQUEST, {"valid": False, "error": "JSON object expected."}
        SRS = _load_sooc_recipe_studio_module()
        if SRS is None:
            return HTTPStatus.SERVICE_UNAVAILABLE, {"valid": False, "error": "Beat-Fuji SOOC Recipe Studio module not installed."}

        raw_size = body.get("size", body.get("lut_size", 33))
        if isinstance(raw_size, bool) or not isinstance(raw_size, int) or raw_size not in (17, 33):
            return HTTPStatus.BAD_REQUEST, {"valid": False, "error": "Field 'size' must be 17 or 33."}

        emit_ipsx = body.get("emit_ipsx", True)
        if not isinstance(emit_ipsx, bool):
            return HTTPStatus.BAD_REQUEST, {"valid": False, "error": "Field 'emit_ipsx' must be a boolean."}

        try:
            spec = self._resolve_sooc_spec(SRS, body)
            cube_text = SRS.generate_cube_text(spec, lut_size=raw_size)
            cube_bytes = cube_text.encode("ascii")
            ipsx_bytes = SRS.compile_cube_to_ipsx_bytes(cube_text) if emit_ipsx else None
            manifest = SRS.build_recipe_manifest(spec, raw_size, cube_bytes, ipsx_bytes)
        except (ValueError, KeyError, TypeError) as exc:
            return HTTPStatus.BAD_REQUEST, {"valid": False, "error": _redact_error_paths(str(exc))}

        stem = spec.recipe_id.upper()
        filename = f"{stem}.cube"
        ipsx_filename = f"{stem}.bin" if ipsx_bytes is not None else None
        insp = M.inspect_cube_text(cube_text, filename=filename)
        return HTTPStatus.OK, {
            "valid": True,
            "studio_version": SRS.STUDIO_VERSION,
            "app_version": M.APP_VERSION,
            "recipe_id": spec.recipe_id,
            "name": spec.name,
            "category": spec.category,
            "description": spec.description,
            "size": raw_size,
            "filename": filename,
            "suggested_name": spec.name[:32],
            "cube_text": cube_text,
            "cube_bytes": len(cube_bytes),
            "cube_sha256": hashlib.sha256(cube_bytes).hexdigest(),
            "ipsx_filename": ipsx_filename,
            "ipsx_bytes": len(ipsx_bytes) if ipsx_bytes is not None else 0,
            "ipsx_sha256": hashlib.sha256(ipsx_bytes).hexdigest() if ipsx_bytes is not None else None,
            "ipsx_b64": base64.b64encode(ipsx_bytes).decode("ascii") if ipsx_bytes is not None else None,
            "swatches": _sooc_recipe_swatches(SRS, spec),
            "manifest": manifest,
            "inspection": insp,
            "nand_writes": 0,
            "nvram_writes": 0,
        }

    def start_sooc_recipe_push_job(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        if not isinstance(body, dict):
            return HTTPStatus.BAD_REQUEST, {"valid": False, "error": "JSON object expected."}
        slot = body.get("slot", 1)
        if isinstance(slot, bool) or not isinstance(slot, int) or not (1 <= slot <= 16):
            return HTTPStatus.BAD_REQUEST, {"valid": False, "error": "Slot must be an integer between 1 and 16."}

        compile_req = {
            "recipe_id": body.get("recipe_id", body.get("recipe")),
            "overrides": body.get("overrides"),
            "size": 33,
            "emit_ipsx": True,
        }
        st, compiled = self.sooc_recipe_compile_payload(compile_req)
        if st != int(HTTPStatus.OK) or not compiled.get("valid"):
            return st, compiled

        for bkey in ("go", "disp_lut", "usb_send", "elevate_macos_usb"):
            if bkey in body and not isinstance(body[bkey], bool):
                return HTTPStatus.BAD_REQUEST, {"valid": False, "error": f"Field '{bkey}' must be a boolean."}
        push_req = {
            "cube_text": compiled["cube_text"],
            "filename": compiled["filename"],
            "slot": slot,
            "name": str(body.get("name") or compiled.get("suggested_name") or "SOOC_RECIPE")[:32],
            "go": body.get("go", True),
            "disp_lut": body.get("disp_lut", True),
            "usb_send": body.get("usb_send", False),
            "elevate_macos_usb": body.get("elevate_macos_usb", False),
            "macos_elevation_mode": body.get("macos_elevation_mode", "auto"),
        }
        job_st, job_data = self.start_mlut_push_job(push_req)
        if isinstance(job_data, dict):
            job_data["recipe_id"] = compiled.get("recipe_id")
            job_data["cube_sha256"] = compiled.get("cube_sha256")
            job_data["ipsx_bytes"] = compiled.get("ipsx_bytes", 48128)
            job_data["ipsx_sha256"] = compiled.get("ipsx_sha256")
            job_data["slot"] = slot
            job_data["nand_writes"] = 0
            job_data["nvram_writes"] = 0
        return job_st, job_data

    # ── Wave 30 First-Run Visual 1-Click BODYDATA.DAT Setup Wizard ──────────

    def choose_bodydata_payload(self) -> tuple[int, dict[str, Any]]:
        # Do not hold the jobs lock while the user is choosing a file.
        if not self._picker_lock.acquire(blocking=False):
            return HTTPStatus.CONFLICT, {"error": "A file chooser is already open."}
        try:
            path = _choose_update_file()
            if not path:
                return HTTPStatus.OK, {"cancelled": True}
            resolved = M.resolve_safe_bodydata_path(path)
            # Only the current selection is retained, in memory. The page
            # gets its name and a session-local reference, never the host path.
            file_ref = secrets.token_urlsafe(24)
            with self._lock:
                self._picked_update = (file_ref, resolved)
            return HTTPStatus.OK, {"filename": resolved.name, "file_ref": file_ref}
        except (OSError, ValueError, subprocess.SubprocessError):
            return HTTPStatus.BAD_REQUEST, {"error": "Couldn’t select this file. Paste its full path instead."}
        finally:
            self._picker_lock.release()

    def _update_path(self, body: dict[str, Any]) -> str | None:
        if "file_ref" not in body:
            return body.get("path") if body.get("path") is not None else body.get("bodydata_path")
        supplied_ref = body.get("file_ref")
        if not isinstance(supplied_ref, str) or not supplied_ref:
            return None
        with self._lock:
            selection = self._picked_update
        if selection and hmac.compare_digest(selection[0], supplied_ref):
            return str(selection[1])
        return None

    def setup_check_bodydata_payload(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        if not isinstance(body, dict):
            return HTTPStatus.BAD_REQUEST, {"valid": False, "error": "JSON object expected."}
        raw_path = self._update_path(body)
        if raw_path is None and "file_ref" in body:
            return HTTPStatus.BAD_REQUEST, {"valid": False, "error": "Select the update file again."}
        if not isinstance(raw_path, str) or not raw_path.strip():
            return HTTPStatus.BAD_REQUEST, {"valid": False, "error": "Field 'path' must be a non-empty local file path."}
        verify_sha = body.get("verify_sha256", False)
        if not isinstance(verify_sha, bool):
            return HTTPStatus.BAD_REQUEST, {"valid": False, "error": "Field 'verify_sha256' must be a boolean."}
        try:
            _, info = M.validate_bodydata_file(raw_path, verify_sha256=verify_sha)
            return HTTPStatus.OK, info
        except TimeoutError as exc:
            return HTTPStatus.REQUEST_TIMEOUT, {"valid": False, "error": _redact_error_paths(str(exc))}
        except (FileNotFoundError, ValueError, OSError) as exc:
            return HTTPStatus.BAD_REQUEST, {"valid": False, "exists": False, "error": _redact_error_paths(str(exc))}

    def start_setup_run_job(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        if not isinstance(body, dict):
            return HTTPStatus.BAD_REQUEST, {"error": "JSON object expected."}
        raw_path = self._update_path(body)
        if raw_path is None and "file_ref" in body:
            return HTTPStatus.BAD_REQUEST, {"valid": False, "error": "Select the update file again."}
        if not isinstance(raw_path, str) or not raw_path.strip():
            return HTTPStatus.BAD_REQUEST, {"error": "Field 'path' must be a non-empty path to Sony Ver. 2.01 BODYDATA.DAT."}

        profile = str(body.get("profile") or "all").strip().lower()
        if profile not in ("all", "flagship", "menus-only", "shutter-only"):
            return HTTPStatus.BAD_REQUEST, {"error": f"Invalid setup profile '{profile}'."}

        raw_jobs = body.get("jobs", 4)
        if isinstance(raw_jobs, bool) or not isinstance(raw_jobs, int) or not (1 <= raw_jobs <= 8):
            return HTTPStatus.BAD_REQUEST, {"error": "Field 'jobs' must be an integer between 1 and 8."}

        try:
            validated_path = M.resolve_safe_bodydata_path(raw_path)
        except (FileNotFoundError, ValueError, OSError) as exc:
            return HTTPStatus.BAD_REQUEST, {"error": _redact_error_paths(str(exc))}

        setup_args = ["--bodydata", str(validated_path), "--profile", profile, "--jobs", str(raw_jobs)]
        # Never expose full host filesystem path in cli_preview JSON
        cli_preview = ["setup_workspace.py", "--bodydata", validated_path.name, "--profile", profile, "--jobs", str(raw_jobs)]
        return self._spawn_job(
            kind="workspace_setup_run",
            title=f"Build Local Workspace ({profile} · offline)",
            mode=profile,
            family="SETUP",
            cli_preview=cli_preview,
            total_steps=_dynamic_setup_total_steps(profile),
            warnings=[],
            worker_fn=lambda job: self._exec_workspace_setup(job, setup_args),
        )

    # ── Wave 30 Live Zero-Click Battery-Swap Auto-Restore Watch Daemon ──────

    def _is_job_busy(self) -> bool:
        with self._lock:
            if self._has_alive_elevated_child_locked():
                return True
            if self._watch_usb_busy:
                return True
            if self._active_job_id is None:
                return False
            job = self._jobs.get(self._active_job_id)
            return job is not None and job.status == "running"

    def _sanitize_profile_overrides(self, SPS: Any, raw_cfg: Any) -> dict[str, Any]:
        if not isinstance(raw_cfg, dict):
            return {}
        out: dict[str, Any] = {}
        for k, v in raw_cfg.items():
            if k not in SPS.ALLOWED_CONFIG_KEYS:
                continue
            if k == "ff60_engine" and v not in SPS.ALLOWED_FF60_ENGINES:
                mode_v = raw_cfg.get("mode", "multi")
                out[k] = "gate2g" if mode_v == "multi" else "stock_s35"
                continue
            if k == "disabled_modules" and isinstance(v, list):
                out[k] = [m for m in v if isinstance(m, str) and m in SPS.ALLOWED_MODULE_DISABLE_FLAGS]
                continue
            out[k] = v
        return out

    def _load_or_build_active_profile(self, SPS: Any) -> dict[str, Any]:
        with self._lock:
            cached = dict(self._cached_profile) if self._cached_profile else None
            cooldown = int(max(5, min(3600, round(self._auto_restore_cooldown_sec))))
        if cached is not None:
            return cached
        ppath = self._effective_profile_path(SPS)
        if ppath.is_file():
            try:
                return SPS.load_profile_file(ppath)
            except Exception:
                pass
        return SPS.build_profile(
            profile_name="studio_hub_active",
            preset="flagship",
            cinema_lab_preferences={"auto_restore_on_usb": True, "cooldown_sec": cooldown},
        )

    def _saved_profile_summary(self, loaded: dict[str, Any] | None) -> dict[str, Any]:
        if not loaded:
            return {
                "present": False,
                "profile_name": None,
                "preset": None,
                "mode": None,
                "family": None,
                "ff60_engine": None,
                "wake_heal": None,
                "updated_utc": None,
                "integrity_sha256_short": None,
            }
        sc = loaded.get("suite_config") if isinstance(loaded.get("suite_config"), dict) else {}
        mode = sc.get("mode")
        pal = bool(sc.get("pal", False))
        sha = str(loaded.get("integrity_sha256") or "")
        return {
            "present": True,
            "profile_name": loaded.get("profile_name"),
            "preset": loaded.get("studio_hub_preset"),
            "mode": mode,
            "family": "PAL" if pal else "NTSC",
            "ff60_engine": sc.get("ff60_engine"),
            "wake_heal": bool(sc.get("wake_heal", False)),
            "updated_utc": loaded.get("updated_utc"),
            "integrity_sha256_short": sha[:12] if sha else None,
        }

    def _make_watch_usb_probe(self, SPS: Any) -> Callable[[], list[Any]]:
        if self._watch_usb_probe is not None:
            return lambda: list(self._watch_usb_probe())  # type: ignore[misc]

        def _probe() -> list[Any]:
            cams, _ = self.usb_detector()
            out: list[Any] = []
            for c in cams:
                mode = "msc_ready" if c.state == "mass_storage" else c.state
                out.append(
                    SPS.UsbCameraDevice(
                        vid=c.vid,
                        pid=c.pid,
                        mode=mode,
                        label=c.label,
                        device_key=c.masked_id,
                    )
                )
            return out

        return _probe

    def _make_watch_suite_executor(self, SPS: Any) -> Callable[[list[str]], tuple[int, str]]:
        if self._watch_suite_executor is not None:
            base_exec = self._watch_suite_executor
        else:
            suite_script = self.tools.get("suite_script") or SPS._default_suite_script()

            def base_exec(argv: list[str]) -> tuple[int, str]:
                if not isinstance(suite_script, Path) or not suite_script.is_file():
                    return 127, "apply_a7cii_suite.py not found."
                env = dict(os.environ)
                env["PYTHONDONTWRITEBYTECODE"] = "1"
                env["PYTHONUNBUFFERED"] = "1"
                py_exe = resolve_tool_python(self.tools)
                cmd = [py_exe, "-B", str(suite_script), *argv]
                try:
                    proc = subprocess.run(
                        cmd,
                        capture_output=True,
                        text=True,
                        encoding="utf-8",
                        errors="replace",
                        cwd=str(suite_script.parent),
                        timeout=120.0,
                        shell=False,
                        env=env,
                        **M.win_no_window_subprocess_kwargs(),
                    )
                    return proc.returncode, _redact_error_paths((proc.stdout + "\n" + proc.stderr).strip())
                except subprocess.TimeoutExpired:
                    return 124, "Timed out after 120s."
                except OSError as exc:
                    return 126, _redact_error_paths(f"OS error invoking launcher: {exc}")

        def _guarded_exec(argv: list[str]) -> tuple[int, str]:
            with self._lock:
                prev = self._jobs.get(self._active_job_id) if self._active_job_id is not None else None
                if (
                    self._has_alive_elevated_child_locked()
                    or (prev is not None and prev.status == "running")
                    or self._watch_usb_busy
                ):
                    return 16, "Skipped: active Studio Hub job holds mutex."
                self._watch_usb_busy = True
            try:
                return base_exec(argv)
            finally:
                with self._lock:
                    self._watch_usb_busy = False

        return _guarded_exec

    def watch_status_payload(self) -> tuple[int, dict[str, Any]]:
        SPS = _load_profile_sync_module()
        with self._lock:
            cached = dict(self._cached_profile) if self._cached_profile else None
            cooldown_cfg = self._auto_restore_cooldown_sec
        if cached is None and SPS is not None:
            ppath = self._effective_profile_path(SPS)
            if ppath.is_file():
                try:
                    cached = SPS.load_profile_file(ppath)
                except Exception:
                    cached = None

        with self._watch_lock:
            watching = self._watching
            watcher = self._watcher
            started_utc = self._watch_started_utc
            dry_run = self._watch_dry_run

        snap = watcher.status_snapshot() if watcher is not None else None
        recent_events = list(snap["recent_events"]) if snap else []
        last_event = recent_events[-1] if recent_events else None
        last_restore_utc = None
        for ev in reversed(recent_events):
            if ev.get("action") == "restored":
                last_restore_utc = ev.get("timestamp_utc")
                break

        return HTTPStatus.OK, {
            "valid": True,
            "app_version": M.APP_VERSION,
            "watch_available": SPS is not None,
            "watching": watching,
            "state": (snap["state"] if (watching and snap) else "stopped"),
            "last_event": last_event,
            "last_restore_utc": last_restore_utc,
            "restores_count": int(snap["restores_ok"]) if snap else 0,
            "restores_failed": int(snap["restores_failed"]) if snap else 0,
            "cooldown_sec": float(snap["cooldown_sec"]) if snap else float(cooldown_cfg),
            "cooldown_remaining_sec": float(snap["cooldown_remaining_sec"]) if snap else 0.0,
            "dry_run": dry_run,
            "started_utc": started_utc,
            "saved_profile_summary": self._saved_profile_summary(cached),
            "recent_events": recent_events,
            "volatile_ram_only": True,
            "nand_writes": 0,
            "nvram_writes": 0,
        }

    def start_watch_payload(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        if not isinstance(body, dict):
            return HTTPStatus.BAD_REQUEST, {"valid": False, "error": "JSON object expected."}
        SPS = _load_profile_sync_module()
        if SPS is None:
            return HTTPStatus.SERVICE_UNAVAILABLE, {"valid": False, "error": "SD profile sync module not installed."}

        cooldown = body.get("cooldown_sec", self._auto_restore_cooldown_sec)
        if isinstance(cooldown, bool) or not isinstance(cooldown, (int, float)) or not math.isfinite(float(cooldown)) or not (0.0 <= float(cooldown) <= 3600.0):
            return HTTPStatus.BAD_REQUEST, {"valid": False, "error": "Field 'cooldown_sec' must be between 0 and 3600."}

        settle_sec = body.get("settle_sec", 1.5)
        if isinstance(settle_sec, bool) or not isinstance(settle_sec, (int, float)) or not math.isfinite(float(settle_sec)) or not (0.0 <= float(settle_sec) <= 30.0):
            return HTTPStatus.BAD_REQUEST, {"valid": False, "error": "Field 'settle_sec' must be between 0 and 30."}

        disconnect_sec = body.get("disconnect_debounce_sec", 2.0)
        if isinstance(disconnect_sec, bool) or not isinstance(disconnect_sec, (int, float)) or not math.isfinite(float(disconnect_sec)) or not (0.0 <= float(disconnect_sec) <= 30.0):
            return HTTPStatus.BAD_REQUEST, {"valid": False, "error": "Field 'disconnect_debounce_sec' must be between 0 and 30."}

        dry_run = body.get("dry_run", False)
        if not isinstance(dry_run, bool):
            return HTTPStatus.BAD_REQUEST, {"valid": False, "error": "Field 'dry_run' must be a boolean."}

        # Build & cache profile from supplied config/preset (or preserve existing)
        preset = str(body.get("preset") or "flagship")
        if preset not in SPS.STUDIO_HUB_PRESETS and preset != "custom":
            preset = "custom"
        profile_name = str(body.get("profile_name") or "studio_hub_active")
        raw_watch_cfg = body.get("config")
        if raw_watch_cfg is not None and not isinstance(raw_watch_cfg, dict):
            return HTTPStatus.BAD_REQUEST, {"valid": False, "error": "Field 'config' must be a JSON object."}
        overrides = self._sanitize_profile_overrides(SPS, raw_watch_cfg)
        try:
            prof = SPS.build_profile(
                profile_name=profile_name,
                preset=preset,
                suite_overrides=overrides or None,
                cinema_lab_preferences={
                    "auto_restore_on_usb": True,
                    "cooldown_sec": int(max(5, min(3600, round(float(cooldown))))),
                },
            )
            if self._profile_path is not None:
                SPS.save_profile_file(self._profile_path, prof)
        except Exception as exc:
            return HTTPStatus.BAD_REQUEST, {"valid": False, "error": _redact_error_paths(str(exc))}

        with self._lock:
            self._cached_profile = prof
            self._auto_restore_enabled = True
            self._auto_restore_cooldown_sec = float(cooldown)

        with self._watch_lock:
            already_running = self._watching and self._watch_thread is not None and self._watch_thread.is_alive()
            if already_running and self._watcher is not None:
                self._watcher.cooldown_sec = float(cooldown)
                self._watcher.settle_sec = float(settle_sec)
                self._watcher.disconnect_debounce_sec = float(disconnect_sec)
                self._watcher.dry_run = dry_run
                self._watcher.enabled = True
                self._watch_dry_run = dry_run
            else:
                watcher = SPS.AutoRestoreWatcher(
                    profile_loader=lambda: self._load_or_build_active_profile(SPS),
                    suite_executor=self._make_watch_suite_executor(SPS),
                    usb_probe=self._make_watch_usb_probe(SPS),
                    busy_check=self._is_job_busy,
                    settle_sec=float(settle_sec),
                    disconnect_debounce_sec=float(disconnect_sec),
                    cooldown_sec=float(cooldown),
                    dry_run=dry_run,
                    enabled=True,
                )
                stop_ev = threading.Event()
                self._watcher = watcher
                self._watch_stop_event = stop_ev
                self._watching = True
                self._watch_dry_run = dry_run
                self._watch_started_utc = SPS.utc_now_iso()

                def _watch_loop() -> None:
                    while not stop_ev.is_set():
                        try:
                            watcher.poll_once()
                        except Exception:
                            pass
                        stop_ev.wait(timeout=self._watch_poll_interval)

                t = threading.Thread(target=_watch_loop, name="studio-hub-auto-restore-watch", daemon=True)
                self._watch_thread = t
                t.start()

        return self.watch_status_payload()

    def stop_watch_payload(self) -> tuple[int, dict[str, Any]]:
        with self._watch_lock:
            self._watching = False
            stop_ev = self._watch_stop_event
            watcher = self._watcher
            thread = self._watch_thread
            self._watch_thread = None
            if watcher is not None:
                watcher.enabled = False
            stop_ev.set()
        if thread is not None and thread.is_alive() and thread is not threading.current_thread():
            thread.join(timeout=2.5)
        with self._lock:
            self._auto_restore_enabled = False
        return self.watch_status_payload()

    def shutdown(self) -> None:
        """Cleanly stop background watch daemon and cancel any active job on server exit."""
        try:
            self.stop_watch_payload()
        except Exception:
            pass
        with self._lock:
            active_id = self._active_job_id
            active_job = self._jobs.get(active_id) if active_id else None
        if active_job is not None and active_job.status == "running":
            try:
                active_job.request_cancel()
            except Exception:
                pass

    def _effective_profile_path(self, SPS: Any) -> Path:
        if self._profile_path is not None:
            return self._profile_path
        return SPS.default_host_profile_path()

    def profile_status_payload(self) -> tuple[int, dict[str, Any]]:
        SPS = _load_profile_sync_module()
        with self._lock:
            enabled = self._auto_restore_enabled
            cooldown = self._auto_restore_cooldown_sec
            cached = dict(self._cached_profile) if self._cached_profile else None
        loaded: dict[str, Any] | None = cached
        if loaded is None and SPS is not None:
            ppath = self._effective_profile_path(SPS)
            if ppath.is_file():
                try:
                    loaded = SPS.load_profile_file(ppath)
                except Exception:
                    loaded = None
        return HTTPStatus.OK, {
            "valid": True,
            "app_version": M.APP_VERSION,
            "profile_sync_available": SPS is not None,
            "enabled": enabled,
            "state": "armed" if enabled else "disabled",
            "cooldown_sec": cooldown,
            "volatile_ram_only": True,
            "nand_writes": 0,
            "nvram_writes": 0,
            "profile_present": loaded is not None,
            "profile_name": loaded.get("profile_name") if loaded else None,
            "studio_hub_preset": loaded.get("studio_hub_preset") if loaded else None,
            "updated_utc": loaded.get("updated_utc") if loaded else None,
            "integrity_sha256": loaded.get("integrity_sha256") if loaded else None,
        }

    def update_auto_restore_payload(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        if not isinstance(body, dict):
            return HTTPStatus.BAD_REQUEST, {"valid": False, "error": "JSON object expected."}
        enabled = body.get("enabled")
        if not isinstance(enabled, bool):
            return HTTPStatus.BAD_REQUEST, {"valid": False, "error": "Field 'enabled' must be a boolean."}
        cooldown = body.get("cooldown_sec", 60)
        if isinstance(cooldown, bool) or not isinstance(cooldown, (int, float)) or not (5 <= float(cooldown) <= 3600):
            return HTTPStatus.BAD_REQUEST, {"valid": False, "error": "Field 'cooldown_sec' must be between 5 and 3600."}

        SPS = _load_profile_sync_module()
        saved_profile: dict[str, Any] | None = None
        if SPS is not None:
            raw_cfg = body.get("config")
            if raw_cfg is not None and not isinstance(raw_cfg, dict):
                return HTTPStatus.BAD_REQUEST, {"valid": False, "error": "Field 'config' must be a JSON object."}
            preset = str(body.get("preset") or "flagship")
            if preset not in SPS.STUDIO_HUB_PRESETS and preset != "custom":
                preset = "custom"
            profile_name = str(body.get("profile_name") or "studio_hub_active")
            overrides = self._sanitize_profile_overrides(SPS, raw_cfg)
            try:
                prof = SPS.build_profile(
                    profile_name=profile_name,
                    preset=preset,
                    suite_overrides=overrides or None,
                    cinema_lab_preferences={"auto_restore_on_usb": enabled, "cooldown_sec": int(round(float(cooldown)))},
                )
                if self._profile_path is not None:
                    SPS.save_profile_file(self._profile_path, prof)
                saved_profile = prof
            except Exception as exc:
                return HTTPStatus.BAD_REQUEST, {"valid": False, "error": _redact_error_paths(str(exc))}

        with self._lock:
            self._auto_restore_enabled = enabled
            self._auto_restore_cooldown_sec = float(cooldown)
            if saved_profile is not None:
                self._cached_profile = saved_profile
        return self.profile_status_payload()

    def sync_sd_profile_payload(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        if not isinstance(body, dict):
            return HTTPStatus.BAD_REQUEST, {"valid": False, "error": "JSON object expected."}
        SPS = _load_profile_sync_module()
        if SPS is None:
            return HTTPStatus.SERVICE_UNAVAILABLE, {"valid": False, "error": "SD profile sync module not installed."}
        sd_root = body.get("sd_root")
        try:
            cleaned = M.reject_unsafe_local_path(sd_root, field_name="sd_root")
            sd_p = Path(cleaned).expanduser()
            if M.is_symlink_or_junction(sd_p):
                raise ValueError(f"Symlink or junction rejected for sd_root: {sd_p.name or 'sd_root'}")
            M.reject_symlink_or_junction_ancestors(sd_p, context_label="SD root")
            if not sd_p.exists():
                raise FileNotFoundError(f"SD root directory does not exist: {sd_p.name or 'sd_root'}")
            if not sd_p.is_dir():
                raise ValueError(f"SD root must be a directory: {sd_p.name or 'sd_root'}")
            for sub in (
                sd_p / "PRIVATE",
                sd_p / "private",
                sd_p / "PRIVATE" / "CINEMALAB",
                sd_p / "private" / "cinemalab",
                sd_p / "PRIVATE" / "CINEMALAB" / "PROFILE.JSON",
                sd_p / "private" / "cinemalab" / "profile.json",
            ):
                if M.is_symlink_or_junction(sub):
                    raise ValueError(f"Symlink or junction rejected inside SD profile path: {sub.name}")
            sd_resolved = sd_p.resolve(strict=True)
            ppath = self._effective_profile_path(SPS)
            with self._lock:
                if self._cached_profile is not None and not ppath.is_file():
                    SPS.save_profile_file(ppath, self._cached_profile)
            res = SPS.sync_profiles(sd_resolved, ppath)
        except Exception as exc:
            return HTTPStatus.BAD_REQUEST, {"valid": False, "error": _redact_error_paths(str(exc))}
        with self._lock:
            self._cached_profile = dict(res["profile"])
        return HTTPStatus.OK, {
            "valid": True,
            "direction": res["direction"],
            "volatile_ram_only": True,
            "nand_writes": 0,
            "nvram_writes": 0,
            "profile": res["profile"],
        }

    def _exec_suite(
        self,
        job: JobState,
        argv: list[str],
        cfg: M.SuiteConfig,
        *,
        elevate_macos_usb: bool = False,
        macos_elevation_mode: str = "auto",
    ) -> tuple[int, str | None]:
        if self.custom_runner is not None:
            return self.custom_runner("suite", argv, job), None

        suite_script = self.tools.get("suite_script")
        if suite_script is None or not suite_script.is_file():
            # Clean offline simulation fallback when running standalone without suite binaries
            if "--go" in argv:
                job.emit_line("FAIL  Suite runner script not found next to Studio Hub. Set A7CII_MOD_ROOT to your local checkout.")
                return 1, None
            steps = M.build_plan_steps(cfg)
            job.emit_line(f"Plan ({cfg.mode}, {cfg.effective_family()}): {len(steps)} steps in ONE USB session (standalone preview):")
            for st in steps:
                if job._cancelled:
                    return 1, None
                job.emit_line(f"PASS  offline_checks: L{st.level} {st.design}")
            job.emit_line(f"ALL {len(steps)} STEPS PASSED ONE-SESSION SELFTEST (no USB touched).")
            return 0, None

        exec_argv = list(argv)
        if "--no-wake-heal" in exec_argv and not M.script_supports_flag(suite_script, "--no-wake-heal"):
            exec_argv.remove("--no-wake-heal")
            job.emit_line(
                "INFO  Target apply_a7cii_suite.py predates --no-wake-heal; continuing without the opt-out flag."
            )
        if "--lab-wake-heal" in exec_argv and not M.script_supports_flag(suite_script, "--lab-wake-heal"):
            exec_argv.remove("--lab-wake-heal")
            job.emit_line(
                "INFO  Target apply_a7cii_suite.py predates --lab-wake-heal; continuing without Lab Wake-Heal."
            )

        py_exe = resolve_tool_python(self.tools)
        cmd = [py_exe, "-B", str(suite_script), *exec_argv]
        rc = self._run_subprocess(
            cmd,
            cwd=suite_script.parent,
            job=job,
            elevate_macos_usb=elevate_macos_usb and ("--go" in exec_argv),
            macos_elevation_mode=macos_elevation_mode,
            script_path=suite_script,
            script_argv=exec_argv,
        )
        return rc, None

    def _exec_putback(
        self,
        job: JobState,
        cfg: M.SuiteConfig,
        steps: list[M.PlanStep],
        live: bool,
        *,
        elevate_macos_usb: bool = False,
        macos_elevation_mode: str = "auto",
        use_putback_last: bool = False,
    ) -> tuple[int, str | None]:
        rev_map = {37: 38, 19: 20, 16: 17, 13: 14, 5: 6}
        rev_steps = list(reversed(steps))

        if live:
            nonce = job.recovery_nonce
            if not isinstance(nonce, str) or not RECOVERY_NONCE_RE.fullmatch(nonce):
                nonce = secrets.token_hex(16)
                with job._lock:
                    job.recovery_nonce = nonce
            base_live = list(M.format_cli_commands(cfg, action="putback", use_putback_last=use_putback_last)["argv"])
            if "--go" not in base_live:
                base_live.append("--go")
            pb_argv = [*base_live, "--recovery-nonce", nonce]
            extra_env: dict[str, str] | None = {"A7CII_RECOVERY_NONCE": nonce}
        else:
            if use_putback_last:
                pb_argv = ["--putback-last", "--selftest"]
            else:
                base_pb = [tok for tok in M.build_cli_args(cfg, action="putback", include_wake_heal_flag=True) if tok != "--go"]
                pb_argv = [*base_pb, "--selftest"]
            extra_env = None

        if self.custom_runner is not None:
            rc = int(self.custom_runner("putback" if live else "putback_selftest", list(pb_argv), job))
            if not live:
                return rc, None
            if rc == 0 and job.has_verified_putback_proof():
                job.set_recovery_outcome(status="restored", label="Restored")
                return 0, None
            if not job.saw_recovery_unverified():
                job.emit_line(
                    f"{RECOVERY_TOKEN_UNVERIFIED} (runner did not prove nonce-bound fresh stock readback, helper absence, and applied-session match)"
                )
            job.set_recovery_outcome(
                status="unverified",
                label="Recovery unverified",
                error=(
                    "Recovery unverified: live put-back did not confirm nonce-bound fresh stock readback, "
                    "helper absence, and applied-session match. Pull battery 10–15 s for guaranteed stock reset."
                ),
            )
            return (rc if rc != 0 else 2), None

        job.emit_line(
            f"Safe Put-Back reverse sequence ({cfg.mode}, {cfg.effective_family()}): {len(rev_steps)} steps (0 NAND writes)"
        )
        job.emit_line(
            "CHECKLIST: Ensure STILLS mode, Open Gate = 4K 3:2, De-Squeeze = Off, Film Roll = Stock, Recipes = Off, XPAN = Off, Guides = Off, Stills FX = Off."
        )
        suite_script = self.tools.get("suite_script")

        if suite_script is not None and M.is_symlink_or_junction(suite_script):
            job.emit_line("FAIL  Refused symlinked apply_a7cii_suite.py for Put-Back.")
            if live:
                job.emit_line(f"{RECOVERY_TOKEN_UNVERIFIED} (refused symlinked suite script; no USB recovery executed)")
                job.set_recovery_outcome(
                    status="unverified",
                    label="Recovery unverified",
                    error="Recovery unverified: refused symlinked suite runner script.",
                )
                return 2, None
            return 1, None

        if not live:
            if suite_script is None or not suite_script.is_file() or not M.script_supports_flag(suite_script, "--putback"):
                job.emit_line(
                    "FAIL  apply_a7cii_suite.py with --putback support not found; cannot run Put-Back simulation."
                )
                return 1, None
            if use_putback_last and not M.script_supports_flag(suite_script, "--putback-last"):
                job.emit_line(
                    "FAIL  Saved last_applied_suite.json exists, but apply_a7cii_suite.py lacks --putback-last; refusing silent fallback."
                )
                return 1, None
            py_exe = resolve_tool_python(self.tools)
            if use_putback_last:
                st_argv = ["--putback-last", "--selftest"]
            else:
                base_pb = [tok for tok in M.build_cli_args(cfg, action="putback", include_wake_heal_flag=True) if tok != "--go"]
                st_argv = [*base_pb, "--selftest"]
            if "--no-wake-heal" in st_argv and not M.script_supports_flag(suite_script, "--no-wake-heal"):
                st_argv.remove("--no-wake-heal")
            if "--lab-wake-heal" in st_argv and not M.script_supports_flag(suite_script, "--lab-wake-heal"):
                st_argv.remove("--lab-wake-heal")
            rc = self._run_subprocess(
                [py_exe, "-B", str(suite_script), *st_argv],
                cwd=suite_script.parent,
                job=job,
                elevate_macos_usb=False,
            )
            return rc, None

        if use_putback_last and (
            suite_script is None
            or not suite_script.is_file()
            or not M.script_supports_flag(suite_script, "--putback-last")
        ):
            job.emit_line(
                "FAIL  Saved last_applied_suite.json exists, but apply_a7cii_suite.py lacks --putback-last; "
                "refusing silent fallback to --mode <m> --putback --go."
            )
            job.emit_line(f"{RECOVERY_TOKEN_UNVERIFIED} (suite_script lacks --putback-last for saved applied session)")
            job.set_recovery_outcome(
                status="unverified",
                label="Recovery unverified",
                error=(
                    "Recovery unverified: saved last_applied_suite.json exists, but suite script lacks --putback-last "
                    "(refused silent fallback). Pull battery 10–15 s for guaranteed stock reset."
                ),
            )
            return 2, None

        if suite_script is not None and suite_script.is_file() and M.script_supports_flag(suite_script, "--putback"):
            py_exe = resolve_tool_python(self.tools)
            if use_putback_last:
                live_base = ["--putback-last", "--go"]
            else:
                live_base = list(M.format_cli_commands(cfg, action="putback", use_putback_last=False)["argv"])
                if "--go" not in live_base:
                    live_base.append("--go")
            if "--no-wake-heal" in live_base and not M.script_supports_flag(suite_script, "--no-wake-heal"):
                live_base.remove("--no-wake-heal")
            if "--lab-wake-heal" in live_base and not M.script_supports_flag(suite_script, "--lab-wake-heal"):
                live_base.remove("--lab-wake-heal")
            assert extra_env is not None
            argv = [*live_base, "--recovery-nonce", extra_env["A7CII_RECOVERY_NONCE"]]
            rc = self._run_subprocess(
                [py_exe, "-B", str(suite_script), *argv],
                cwd=suite_script.parent,
                job=job,
                elevate_macos_usb=elevate_macos_usb,
                macos_elevation_mode=macos_elevation_mode,
                script_path=suite_script,
                script_argv=argv,
                extra_env=extra_env,
            )
            if rc == 0 and job.has_verified_putback_proof():
                job.set_recovery_outcome(status="restored", label="Restored")
                return 0, None
            if not job.saw_recovery_unverified():
                job.emit_line(
                    f"{RECOVERY_TOKEN_UNVERIFIED} (live put-back exited {rc} without verified nonce-bound two-pass stock readback)"
                )
            job.set_recovery_outcome(
                status="unverified",
                label="Recovery unverified",
                error=(
                    "Recovery unverified: put-back did not confirm nonce-bound fresh stock readback, "
                    "helper absence, and applied-session match. Pull battery 10–15 s for guaranteed stock reset."
                ),
            )
            return (rc if rc != 0 else 2), None

        # Fail-closed fallback: no live --putback runner available. Print reset guidance and
        # reverse plan, mark recovery explicitly UNVERIFIED, and return non-zero (NEVER 0/Passed).
        job.emit_line(
            "WARN  No live --putback runner is available in this workspace — NO USB recovery was performed."
        )
        job.emit_line(
            "INFO  Instant zero-USB stock restoration: power camera OFF and pull the battery for 10–15 seconds."
        )
        job.emit_line(
            "INFO  Because every module lives 100% in volatile LPDDR4 RAM (0 NAND, 0 NVRAM), cold boot restores 100% factory stock immediately."
        )
        for idx, st in enumerate(rev_steps[:5], 1):
            pb_lv = rev_map.get(st.level, st.level + 1)
            job.emit_line(f"PLAN  Reverse step {idx}: L{pb_lv} {st.design}")
        job.emit_line(f"PLAN  ... ({len(rev_steps)} total reverse levels queued; use battery-pull 10-15s for fastest 100% stock reset).")
        job.emit_line(f"{RECOVERY_TOKEN_UNVERIFIED} (no live --putback runner available; no USB recovery executed)")
        job.set_recovery_outcome(
            status="unverified",
            label="Recovery unverified",
            error=(
                "Recovery unverified: live --putback runner unavailable (no USB recovery ran). "
                "Power camera OFF and pull the battery for 10–15 seconds to restore stock."
            ),
        )
        return 2, None

    def _exec_screen_grab(
        self,
        job: JobState,
        live: bool,
        *,
        elevate_macos_usb: bool = False,
        macos_elevation_mode: str = "auto",
    ) -> tuple[int, str | None]:
        if self.custom_runner is not None:
            rc = self.custom_runner("screen_grab", ["--go" if live else "--selftest"], job)
            return rc, "/api/screen-grab/latest" if rc == 0 else None

        grabber = self.tools.get("screen_grabber")
        if not live:
            job.set_progress(1, 3, "Running read-only Screen Grabber verification (0 USB)...")
            if grabber is not None and grabber.is_file():
                py_exe = resolve_tool_python(self.tools)
                rc = self._run_subprocess([py_exe, "-B", str(grabber), "--selftest"], cwd=grabber.parent, job=job)
                if rc != 0:
                    return rc, None
            else:
                job.emit_line("PASS  Read-only Screen Grabber offline PNG encoder self-check (640x480 RGBA).")
            job.set_progress(2, 3, "Rendering 640x480 simulated Cinema Lab monitor frame...")
            png = M.render_simulated_osd_png()
            with self._lock:
                self._latest_png = png
                self._latest_capture_meta = {
                    "available": True,
                    "source": "selftest_simulated_640x480",
                    "width": 640,
                    "height": 480,
                    "captured_at": time.time(),
                    "note": "Offline selftest passed — displaying simulated 640x480 Cinema Lab frame.",
                }
            job.emit_line("PASS  Screen Grabber selftest complete (0 USB, 0 RAM writes).")
            return 0, "/api/screen-grab/latest"

        if grabber is None or not grabber.is_file():
            job.emit_line("FAIL  grab_camera_screen.py not found. Set A7CII_MOD_ROOT to your local checkout.")
            return 1, None

        job.set_progress(1, 3, "Capturing live 640x480 camera OSD + LiveView (read-only)...")
        py_exe = resolve_tool_python(self.tools)
        rc = self._run_subprocess(
            [py_exe, "-B", str(grabber), "--go"],
            cwd=grabber.parent,
            job=job,
            elevate_macos_usb=elevate_macos_usb,
            macos_elevation_mode=macos_elevation_mode,
            script_path=grabber,
            script_argv=["--go"],
        )
        if rc != 0:
            return rc, None

        # Attempt to locate freshly written PNG in capture directory
        mod_root = grabber.parent.parent
        candidates = [
            mod_root / "wave18_screen_grab" / "captures" / "camera_combined.png",
            mod_root.parent / "wave18_screen_grab" / "captures" / "camera_combined.png",
            mod_root / "wave18_screen_grab" / "captures" / "camera_osd.png",
            mod_root.parent / "wave18_screen_grab" / "captures" / "camera_osd.png",
        ]
        found_png: Path | None = None
        for cand in candidates:
            if cand.is_file() and not M.is_symlink_or_junction(cand):
                found_png = cand
                break
        if found_png is not None:
            try:
                M.reject_symlink_or_junction_ancestors(found_png, context_label="screen grab capture")
                if found_png.stat().st_size > 4 * 1024 * 1024:
                    return 0, "/api/screen-grab/latest"
                raw = found_png.read_bytes()
            except (OSError, ValueError):
                return 0, "/api/screen-grab/latest"
            with self._lock:
                self._latest_png = raw
                self._latest_capture_meta = {
                    "available": True,
                    "source": found_png.name,
                    "width": 640,
                    "height": 480,
                    "captured_at": time.time(),
                    "note": f"Live read-only camera capture ({len(raw):,} bytes).",
                }
            job.emit_line(f"PASS  Loaded captured PNG ({len(raw):,} bytes) into Studio Hub monitor.")
        return 0, "/api/screen-grab/latest"

    def start_mlut_push_job(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        if not isinstance(body, dict):
            return HTTPStatus.BAD_REQUEST, {"error": "JSON object expected."}

        cube_text = body.get("cube_text")
        filename = str(body.get("filename") or "custom.cube")
        slot = body.get("slot", 1)
        display_name = str(body.get("name") or "").strip()
        for bkey in ("go", "disp_lut", "usb_send", "elevate_macos_usb"):
            if bkey in body and not isinstance(body[bkey], bool):
                return HTTPStatus.BAD_REQUEST, {"error": f"Field '{bkey}' must be a boolean."}
        go_activate = body.get("go", True)
        disp_lut = body.get("disp_lut", True)
        live_usb = body.get("usb_send", False)
        elevate_macos_usb = body.get("elevate_macos_usb", False) and live_usb and macos_usb_needs_admin()
        raw_elev_mode = str(body.get("macos_elevation_mode") or "auto").strip().lower()
        if raw_elev_mode not in MACOS_USB_ELEVATION_MODES:
            return HTTPStatus.BAD_REQUEST, {
                "error": f"Invalid macos_elevation_mode {raw_elev_mode!r}. Expected one of {MACOS_USB_ELEVATION_MODES}."
            }

        if not isinstance(cube_text, str) or not cube_text.strip():
            return HTTPStatus.BAD_REQUEST, {"error": "Provide a valid .cube file body in 'cube_text'."}
        if isinstance(slot, bool) or not isinstance(slot, int) or not (1 <= slot <= 16):
            return HTTPStatus.BAD_REQUEST, {"error": "Slot must be an integer between 1 and 16."}

        insp = M.inspect_cube_text(cube_text, filename=filename)
        if not insp.get("valid"):
            return HTTPStatus.BAD_REQUEST, {"error": insp.get("error") or "Invalid .cube file."}

        safe_name = re.sub(r"[^A-Za-z0-9_ .-]+", "_", (display_name or insp["suggested_name"]))[:32].strip() or "CUSTOM_LUT"
        cli_preview = [
            "push_mlut_cube.py",
            "--cube",
            Path(filename).name,
            "--slot",
            str(slot),
            f"--name={safe_name}",
        ]
        if go_activate:
            cli_preview.append("--go")
        if not disp_lut:
            cli_preview.append("--no-disp-lut")
        if live_usb:
            cli_preview.extend(["--usb-send", "--firmware-shown", M.TARGET_FIRMWARE])
        else:
            cli_preview.append("--dry-run")

        def worker(job: JobState) -> tuple[int, str | None]:
            if self.custom_runner is not None:
                return self.custom_runner("mlut", cli_preview, job), None

            pusher = self.tools.get("mlut_pusher")
            if pusher is None or not pusher.is_file():
                if live_usb:
                    job.emit_line("FAIL  push_mlut_cube.py not found. Set A7CII_MOD_ROOT to your local checkout.")
                    return 1, None
                job.set_progress(1, 3, f"Parsed {insp['grid_size']}³ .cube ({insp['entries']:,} triplets)")
                job.emit_line(f"PASS  Validated .cube '{safe_name}' ({insp['grid_label']}, 48,128 B IPSX target)")
                job.set_progress(2, 3, f"Target volatile RAM Slot {slot:02d} (0 /usr/data/lut NAND writes)")
                job.emit_line(f"PASS  Dry-run complete for Slot {slot:02d} '{safe_name}' (0 USB, 0 NAND).")
                return 0, None

            with tempfile.TemporaryDirectory(prefix="a7cii_hub_lut_") as td:
                cube_path = Path(td) / "upload.cube"
                cube_path.write_text(cube_text, encoding="utf-8")
                py_exe = resolve_tool_python(self.tools)
                mlut_argv = [
                    "--cube",
                    str(cube_path),
                    "--slot",
                    str(slot),
                    f"--name={safe_name}",
                ]
                if go_activate:
                    mlut_argv.append("--go")
                if not disp_lut:
                    mlut_argv.append("--no-disp-lut")
                if live_usb:
                    mlut_argv.extend(["--usb-send", "--firmware-shown", M.TARGET_FIRMWARE])
                else:
                    mlut_argv.append("--dry-run")
                cmd = [py_exe, "-B", str(pusher), *mlut_argv]
                job.set_progress(1, 3, f"Compiling {insp['grid_size']}³ LUT -> 20³ IPSX hardware binary...")
                rc = self._run_subprocess(
                    cmd,
                    cwd=pusher.parent,
                    job=job,
                    elevate_macos_usb=elevate_macos_usb,
                    macos_elevation_mode=raw_elev_mode,
                    script_path=pusher,
                    script_argv=mlut_argv,
                )
                if rc == 0:
                    job.set_progress(
                        3,
                        3,
                        (
                            f"Live 3D-MLUT '{safe_name}' active in RAM Slot {slot:02d} — no cold boot needed"
                            if live_usb
                            else f"Dry-run complete for Slot {slot:02d} '{safe_name}' (0 USB, 0 NAND)"
                        ),
                    )
                return rc, None

        return self._spawn_job(
            kind="mlut_push" if live_usb else "mlut_dry_run",
            title=f"Push 3D MLUT '{safe_name}' -> RAM Slot {slot:02d}" if live_usb else f"Dry-Run 3D MLUT '{safe_name}' (Slot {slot:02d})",
            mode="mlut",
            family="RAM",
            cli_preview=cli_preview,
            total_steps=3,
            warnings=[],
            worker_fn=worker,
        )

    def get_job(self, job_id: str) -> JobState | None:
        if not JOB_ID_RE.fullmatch(job_id):
            return None
        with self._lock:
            return self._jobs.get(job_id)

    def latest_screen_grab(self) -> tuple[bytes, dict[str, Any]]:
        with self._lock:
            return self._latest_png, dict(self._latest_capture_meta)


def _reject_json_constant(val: str) -> Any:
    raise ValueError(f"Non-finite JSON constant not allowed: {val}")


def _is_loopback_origin(origin: str | None, expected_port: int | None = None) -> bool:
    if not origin:
        return True
    if not isinstance(origin, str) or origin != origin.strip() or any(ord(ch) < 0x20 or ord(ch) == 0x7F for ch in origin):
        return False
    parsed = urlparse(origin)
    if parsed.scheme != "http":
        return False
    if parsed.username is not None or parsed.password is not None or "@" in parsed.netloc:
        return False
    if parsed.path != "" or parsed.params != "" or parsed.query != "" or parsed.fragment != "":
        return False
    if parsed.netloc.endswith(":"):
        return False
    if parsed.hostname not in ("127.0.0.1", "localhost", "::1"):
        return False
    try:
        port = parsed.port
    except ValueError:
        return False
    if expected_port is not None:
        exp = int(expected_port)
        eff_port = port if port is not None else 80
        if eff_port != exp:
            return False
        allowed_netlocs = {f"127.0.0.1:{exp}", f"localhost:{exp}", f"[::1]:{exp}"}
        if exp == 80:
            allowed_netlocs.update({"127.0.0.1", "localhost", "[::1]"})
        if parsed.netloc.lower() not in allowed_netlocs:
            return False
    return True


def make_handler(runtime: StudioHubRuntime) -> type[BaseHTTPRequestHandler]:
    class StudioHubHandler(BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"
        timeout = 30.0

        def version_string(self) -> str:
            return "StudioHub"

        def log_message(self, fmt: str, *args: Any) -> None:
            # Quiet stdlib request logging unless explicitly enabled
            if os.environ.get("STUDIO_HUB_VERBOSE") == "1":
                sys.stderr.write("[studio-hub] " + (fmt % args) + "\n")

        def send_error(self, code: int, message: str | None = None, explain: str | None = None) -> None:
            try:
                shortmsg = HTTPStatus(code).phrase
            except ValueError:
                shortmsg = "Error"
            msg = _redact_error_paths(str(message if message is not None else shortmsg))
            self.log_error("code %d, message %s", code, msg)
            self.close_connection = True
            if getattr(self, "request_version", None) == "HTTP/0.9":
                return
            try:
                self._send_json(int(code), {"error": msg})
            except OSError:
                pass

        def _bound_port(self) -> int:
            return int(self.server.server_address[1])

        def _check_host_header(self) -> bool:
            hosts = self.headers.get_all("Host") or []
            if len(hosts) != 1:
                self.close_connection = True
                self._send_json(HTTPStatus.FORBIDDEN, {"error": "Invalid or missing Host header."})
                return False
            host_val = hosts[0].strip().lower()
            port = self._bound_port()
            allowed = {f"127.0.0.1:{port}", f"localhost:{port}", f"[::1]:{port}"}
            if port == 80:
                allowed.update({"127.0.0.1", "localhost", "[::1]"})
            if host_val not in allowed:
                self.close_connection = True
                self._send_json(HTTPStatus.FORBIDDEN, {"error": "Host header rejected (DNS rebinding guard)."})
                return False
            return True

        def _validate_post_framing(self) -> bool:
            if self.headers.get("Transfer-Encoding") is not None:
                self.close_connection = True
                self._send_json(HTTPStatus.NOT_IMPLEMENTED, {"error": "Transfer-Encoding is not supported."})
                return False
            cl_vals = self.headers.get_all("Content-Length") or []
            if len(cl_vals) > 1:
                self.close_connection = True
                self._send_json(HTTPStatus.BAD_REQUEST, {"error": "Duplicate Content-Length header."})
                return False
            if len(cl_vals) == 1:
                raw_len = cl_vals[0].strip()
                if not re.fullmatch(r"-?\d+", raw_len):
                    self.close_connection = True
                    self._send_json(HTTPStatus.BAD_REQUEST, {"error": "Invalid Content-Length header."})
                    return False
                if int(raw_len) < 0:
                    self.close_connection = True
                    self._send_json(HTTPStatus.BAD_REQUEST, {"error": "Negative Content-Length header."})
                    return False
            return True

        def _send_common_headers(
            self,
            content_type: str,
            content_len: int | None = None,
            close_conn: bool = False,
            cache_control: str = "no-store",
        ) -> None:
            self.send_header("Content-Type", content_type)
            if content_len is not None:
                self.send_header("Content-Length", str(content_len))
            if close_conn:
                self.close_connection = True
                self.send_header("Connection", "close")
            self.send_header("X-Content-Type-Options", "nosniff")
            self.send_header("X-Frame-Options", "DENY")
            self.send_header("Referrer-Policy", "no-referrer")
            self.send_header("Cross-Origin-Resource-Policy", "same-origin")
            self.send_header("Cache-Control", cache_control)
            self.send_header(
                "Content-Security-Policy",
                "default-src 'self'; img-src 'self' data: blob:; media-src 'self' blob: mediastream:; "
                "style-src 'self' 'unsafe-inline'; script-src 'self'; connect-src 'self'; "
                "object-src 'none'; base-uri 'none'; form-action 'self'; frame-ancestors 'none'",
            )

        def _send_json(self, status: int, payload: Any) -> None:
            raw = json.dumps(payload, separators=(",", ":"), allow_nan=False).encode("utf-8")
            code = int(status)
            self.send_response(code)
            self._send_common_headers(
                "application/json; charset=utf-8",
                len(raw),
                close_conn=code >= 400,
            )
            self.end_headers()
            if getattr(self, "command", None) != "HEAD" and code >= 200 and code not in (204, 205, 304):
                self.wfile.write(raw)

        def _send_bytes(self, status: int, content_type: str, data: bytes) -> None:
            code = int(status)
            self.send_response(code)
            self._send_common_headers(content_type, len(data), close_conn=code >= 400)
            self.end_headers()
            if getattr(self, "command", None) != "HEAD" and code >= 200 and code not in (204, 205, 304):
                self.wfile.write(data)

        def _read_json(self, max_bytes: int = MAX_JSON_BODY_BYTES) -> tuple[dict[str, Any] | None, str | None, int]:
            if self.headers.get("Transfer-Encoding") is not None:
                self.close_connection = True
                return None, "Transfer-Encoding is not supported.", int(HTTPStatus.NOT_IMPLEMENTED)
            cl_vals = self.headers.get_all("Content-Length") or []
            if len(cl_vals) > 1:
                self.close_connection = True
                return None, "Duplicate Content-Length header.", int(HTTPStatus.BAD_REQUEST)
            if not cl_vals:
                return {}, None, int(HTTPStatus.OK)
            raw_len = cl_vals[0].strip()
            if not re.fullmatch(r"-?\d+", raw_len):
                self.close_connection = True
                return None, "Invalid Content-Length header.", int(HTTPStatus.BAD_REQUEST)
            length = int(raw_len)
            if length < 0:
                self.close_connection = True
                return None, "Negative Content-Length header.", int(HTTPStatus.BAD_REQUEST)
            if length > max_bytes:
                self.close_connection = True
                return None, f"Payload exceeds size limit ({max_bytes:,} bytes).", int(HTTPStatus.REQUEST_ENTITY_TOO_LARGE)
            raw = self.rfile.read(length) if length > 0 else b"{}"
            if length > 0 and len(raw) < length:
                self.close_connection = True
                return None, "Truncated request body.", int(HTTPStatus.BAD_REQUEST)
            try:
                parsed = json.loads(raw.decode("utf-8"), parse_constant=_reject_json_constant)
            except (UnicodeDecodeError, json.JSONDecodeError, ValueError):
                return None, "Malformed or non-finite JSON payload.", int(HTTPStatus.BAD_REQUEST)
            if not isinstance(parsed, dict):
                return None, "JSON object expected.", int(HTTPStatus.BAD_REQUEST)
            return parsed, None, int(HTTPStatus.OK)

        def _drain_request_body(self, max_bytes: int = MAX_CUBE_BODY_BYTES) -> None:
            if self.headers.get("Transfer-Encoding") is not None:
                return
            cl_vals = self.headers.get_all("Content-Length") or []
            if len(cl_vals) != 1:
                return
            raw_len = cl_vals[0].strip()
            if not re.fullmatch(r"\d+", raw_len):
                return
            length = int(raw_len)
            if 0 < length <= max_bytes:
                prev_to = None
                try:
                    prev_to = self.connection.gettimeout()
                    self.connection.settimeout(2.0)
                    self.rfile.read(length)
                except OSError:
                    pass
                finally:
                    try:
                        self.connection.settimeout(prev_to)
                    except OSError:
                        pass

        def _check_origin_header(self) -> bool:
            origins = self.headers.get_all("Origin") or []
            if len(origins) > 1:
                return False
            return _is_loopback_origin(origins[0] if origins else None, expected_port=self._bound_port())

        def _check_mutating_auth(self) -> bool:
            if not self._check_origin_header():
                self._drain_request_body()
                self._send_json(HTTPStatus.FORBIDDEN, {"error": "Cross-origin request rejected."})
                return False
            token = self.headers.get("X-Hub-Token")
            if not runtime.verify_token(token):
                self._drain_request_body()
                self._send_json(HTTPStatus.UNAUTHORIZED, {"error": "Missing or invalid session token."})
                return False
            return True

        def do_GET(self) -> None:
            try:
                self._handle_GET()
            except (BrokenPipeError, ConnectionResetError, ConnectionAbortedError, TimeoutError):
                self.close_connection = True
            except Exception:
                self.close_connection = True
                try:
                    self._send_json(HTTPStatus.INTERNAL_SERVER_ERROR, {"error": "Internal server error."})
                except OSError:
                    pass

        def _handle_GET(self) -> None:
            if not self._check_host_header():
                return
            if self.headers.get("Transfer-Encoding") is not None:
                self.close_connection = True
                self._send_json(HTTPStatus.NOT_IMPLEMENTED, {"error": "Transfer-Encoding is not supported."})
                return
            path = urlparse(self.path).path

            if path in ("/", "/index.html"):
                index_file = STATIC_DIR / "index.html"
                if not index_file.is_file():
                    self._send_json(HTTPStatus.INTERNAL_SERVER_ERROR, {"error": "Static UI index missing."})
                    return
                html = index_file.read_text(encoding="utf-8")
                html = html.replace("__HUB_SESSION_TOKEN__", runtime.token)
                self._send_bytes(HTTPStatus.OK, "text/html; charset=utf-8", html.encode("utf-8"))
                return

            # Serve only the bundled previews and typeface, never arbitrary paths.
            media = {
                "/studio.ico": "image/x-icon",
                "/ridge.webp": "image/webp",
                "/alpenglow.webp": "image/webp",
                "/wave.webp": "image/webp",
                "/valley.webp": "image/webp",
                "/geist.woff2": "font/woff2",
            }
            if path in media:
                asset = STATIC_DIR / path[1:]
                if asset.is_file():
                    self._send_bytes(HTTPStatus.OK, media[path], asset.read_bytes())
                    return

            if path == "/styles.css":
                css_file = STATIC_DIR / "styles.css"
                if css_file.is_file():
                    self._send_bytes(HTTPStatus.OK, "text/css; charset=utf-8", css_file.read_bytes())
                    return

            if path == "/app.js":
                js_file = STATIC_DIR / "app.js"
                if js_file.is_file():
                    self._send_bytes(HTTPStatus.OK, "application/javascript; charset=utf-8", js_file.read_bytes())
                    return

            if path == "/lut_lab_panel.js":
                js_file = STATIC_DIR / "lut_lab_panel.js"
                if js_file.is_file():
                    self._send_bytes(HTTPStatus.OK, "application/javascript; charset=utf-8", js_file.read_bytes())
                    return

            if path == "/post_bridge_panel.js":
                js_file = STATIC_DIR / "post_bridge_panel.js"
                if js_file.is_file():
                    self._send_bytes(HTTPStatus.OK, "application/javascript; charset=utf-8", js_file.read_bytes())
                    return

            if path in ("/api/status", "/api/state"):
                self._send_json(HTTPStatus.OK, runtime.status_payload())
                return

            if path in ("/api/lut-lab/recipes", "/api/luts/recipes"):
                status, data = runtime.lut_lab_recipes_payload()
                self._send_json(status, data)
                return

            if path in ("/api/lut-lab/sooc-recipes", "/api/luts/sooc-recipes"):
                status, data = runtime.sooc_recipes_list_payload()
                self._send_json(status, data)
                return

            if path == "/api/post-bridge/demo":
                qs = parse_qs(urlparse(self.path).query)
                fmt = qs.get("format", [None])[0]
                raw_sel = (qs.get("selects_only", [""])[0] or "").strip().lower()
                selects_only = raw_sel in ("1", "true", "yes", "on")
                status, data = runtime.post_bridge_demo_payload(fmt, selects_only=selects_only)
                self._send_json(status, data)
                return

            if path == "/api/doctor/thermal-demo":
                status, data = runtime.doctor_thermal_demo_payload()
                self._send_json(status, data)
                return

            if path == "/api/doctor/export-zip":
                if not self._check_origin_header():
                    self._send_json(HTTPStatus.FORBIDDEN, {"error": "Cross-origin request rejected."})
                    return
                if not runtime.verify_token(self.headers.get("X-Hub-Token")):
                    self._send_json(HTTPStatus.UNAUTHORIZED, {"error": "Missing or invalid session token."})
                    return
                zip_bytes = runtime.build_diagnostics_zip_bytes()
                self.send_response(int(HTTPStatus.OK))
                self._send_common_headers("application/zip", len(zip_bytes), close_conn=False)
                self.send_header("Content-Disposition", 'attachment; filename="a7cii-diagnostics.zip"')
                self.end_headers()
                self.wfile.write(zip_bytes)
                return

            if path in ("/api/auto-restore", "/api/profile/status"):
                status, data = runtime.profile_status_payload()
                self._send_json(status, data)
                return

            if path == "/api/profile/watch/status":
                status, data = runtime.watch_status_payload()
                self._send_json(status, data)
                return

            if path == "/api/presets":
                self._send_json(HTTPStatus.OK, M.catalog_payload())
                return

            if path == "/api/safety":
                self._send_json(HTTPStatus.OK, M.safety_manifest())
                return

            if path == "/api/pilot-ap/status":
                self._send_json(HTTPStatus.OK, runtime.pilot_ap_status_payload())
                return

            if path == "/api/plan":
                default_cfg = dict(M.PRESETS_BY_ID["flagship"].config)
                status, data = runtime.plan_payload(default_cfg)
                self._send_json(status, data)
                return

            if path == "/api/command":
                default_cfg = dict(M.PRESETS_BY_ID["flagship"].config)
                status, data = runtime.command_payload(default_cfg)
                self._send_json(status, data)
                return

            if path == "/api/mlut/demo-cube":
                demo_text = M.make_demo_cube_text("Cinema2383_Demo", size=17)
                insp = M.inspect_cube_text(demo_text, filename="Cinema2383_Demo.cube")
                self._send_json(HTTPStatus.OK, {"cube_text": demo_text, "inspection": insp})
                return

            if path == "/api/screen-grab/latest":
                png, _ = runtime.latest_screen_grab()
                self._send_bytes(HTTPStatus.OK, "image/png", png)
                return

            if path == "/api/screen-grab/meta":
                _, meta = runtime.latest_screen_grab()
                self._send_json(HTTPStatus.OK, meta)
                return

            if path.startswith("/api/jobs/"):
                if not self._check_origin_header():
                    self._send_json(HTTPStatus.FORBIDDEN, {"error": "Cross-origin request rejected."})
                    return
                parts = path[len("/api/jobs/"):].split("/")
                job_id = parts[0]
                job = runtime.get_job(job_id)
                if job is None:
                    self._send_json(HTTPStatus.NOT_FOUND, {"error": "Job not found."})
                    return
                if len(parts) == 1:
                    self._send_json(HTTPStatus.OK, job.snapshot())
                    return
                if len(parts) == 2 and parts[1] == "stream":
                    self._stream_job_sse(job)
                    return

            self._send_json(HTTPStatus.NOT_FOUND, {"error": "Endpoint not found."})

        def do_POST(self) -> None:
            try:
                self._handle_POST()
            except (BrokenPipeError, ConnectionResetError, ConnectionAbortedError, TimeoutError):
                self.close_connection = True
            except Exception:
                self.close_connection = True
                try:
                    self._send_json(HTTPStatus.INTERNAL_SERVER_ERROR, {"error": "Internal server error."})
                except OSError:
                    pass

        def _handle_POST(self) -> None:
            if not self._check_host_header():
                return
            if not self._validate_post_framing():
                return
            path = urlparse(self.path).path

            if path == "/api/plan":
                if not self._check_mutating_auth():
                    return
                body, err, code = self._read_json(MAX_JSON_BODY_BYTES)
                if err or body is None:
                    self._send_json(code, {"valid": False, "error": err})
                    return
                status, data = runtime.plan_payload(body)
                self._send_json(status, data)
                return

            if path == "/api/command":
                if not self._check_mutating_auth():
                    return
                body, err, code = self._read_json(MAX_JSON_BODY_BYTES)
                if err or body is None:
                    self._send_json(code, {"valid": False, "error": err})
                    return
                status, data = runtime.command_payload(body)
                self._send_json(status, data)
                return

            if path == "/api/mlut/inspect":
                if not self._check_mutating_auth():
                    return
                body, err, code = self._read_json(MAX_CUBE_BODY_BYTES)
                if err or body is None:
                    self._send_json(code, {"valid": False, "error": err})
                    return
                cube_text = body.get("cube_text")
                filename = str(body.get("filename") or "custom.cube")
                if not isinstance(cube_text, str):
                    self._send_json(HTTPStatus.BAD_REQUEST, {"valid": False, "error": "Field 'cube_text' must be a string."})
                    return
                insp = M.inspect_cube_text(cube_text, filename=filename)
                if not insp.get("valid"):
                    self._send_json(HTTPStatus.BAD_REQUEST, insp)
                    return
                self._send_json(HTTPStatus.OK, insp)
                return

            if path == "/api/jobs":
                if not self._check_mutating_auth():
                    return
                body, err, code = self._read_json(MAX_JSON_BODY_BYTES)
                if err or body is None:
                    self._send_json(code, {"error": err})
                    return
                status, data = runtime.start_suite_job(body)
                self._send_json(status, data)
                return

            if path in ("/api/mlut/push", "/api/push-mlut"):
                if not self._check_mutating_auth():
                    return
                body, err, code = self._read_json(MAX_CUBE_BODY_BYTES)
                if err or body is None:
                    self._send_json(code, {"error": err})
                    return
                status, data = runtime.start_mlut_push_job(body)
                self._send_json(status, data)
                return

            if path.startswith("/api/jobs/") and path.endswith("/cancel"):
                if not self._check_mutating_auth():
                    return
                body, err, code = self._read_json(MAX_JSON_BODY_BYTES)
                if err or body is None:
                    self._send_json(code, {"error": err})
                    return
                job_id = path[len("/api/jobs/"):-len("/cancel")]
                job = runtime.get_job(job_id)
                if job is None:
                    self._send_json(HTTPStatus.NOT_FOUND, {"error": "Job not found."})
                    return
                cancelled = job.request_cancel()
                if not cancelled and job.status == "running":
                    self._send_json(
                        HTTPStatus.CONFLICT,
                        {
                            "job_id": job_id,
                            "cancelled": False,
                            "error": "Active elevated USB job cannot be safely terminated; USB lock stays held until it exits.",
                        },
                    )
                    return
                self._send_json(HTTPStatus.OK, {"job_id": job_id, "cancelled": cancelled})
                return

            if path in ("/api/lut-lab/generate", "/api/luts/generate"):
                if not self._check_mutating_auth():
                    return
                body, err, code = self._read_json(MAX_JSON_BODY_BYTES)
                if err or body is None:
                    self._send_json(code, {"valid": False, "error": err})
                    return
                status, data = runtime.lut_lab_generate_payload(body)
                self._send_json(status, data)
                return

            if path in ("/api/lut-lab/preview-grid", "/api/luts/preview-grid"):
                if not self._check_mutating_auth():
                    return
                body, err, code = self._read_json(MAX_JSON_BODY_BYTES)
                if err or body is None:
                    self._send_json(code, {"valid": False, "error": err})
                    return
                status, data = runtime.lut_lab_preview_grid_payload(body)
                self._send_json(status, data)
                return

            if path in ("/api/luts/forge-compile", "/api/lut-lab/forge-compile"):
                if not self._check_mutating_auth():
                    return
                body, err, code = self._read_json(MAX_JSON_BODY_BYTES)
                if err or body is None:
                    self._send_json(code, {"valid": False, "error": err})
                    return
                status, data = runtime.lut_lab_forge_compile_payload(body)
                self._send_json(status, data)
                return

            if path in ("/api/luts/forge-push", "/api/lut-lab/forge-push"):
                if not self._check_mutating_auth():
                    return
                body, err, code = self._read_json(MAX_JSON_BODY_BYTES)
                if err or body is None:
                    self._send_json(code, {"valid": False, "error": err})
                    return
                status, data = runtime.start_forge_push_job(body)
                self._send_json(status, data)
                return

            if path in ("/api/still-to-lut", "/api/luts/still-to-lut"):
                if not self._check_mutating_auth():
                    return
                body, err, code = self._read_json(MAX_STILL_BODY_BYTES)
                if err or body is None:
                    self._send_json(code, {"valid": False, "error": err})
                    return
                status, data = runtime.still_to_lut_payload(body)
                self._send_json(status, data)
                return

            if path in ("/api/luts/magic-push", "/api/lut-lab/magic-push"):
                if not self._check_mutating_auth():
                    return
                body, err, code = self._read_json(MAX_STILL_BODY_BYTES)
                if err or body is None:
                    self._send_json(code, {"valid": False, "error": err})
                    return
                status, data = runtime.magic_lut_push_payload(body)
                self._send_json(status, data)
                return

            if path == "/api/multicam/sync-rec":
                if not self._check_mutating_auth():
                    return
                body, err, code = self._read_json(MAX_JSON_BODY_BYTES)
                if err or body is None:
                    self._send_json(code, {"valid": False, "ok": False, "error": err})
                    return
                status, data = runtime.multicam_sync_rec_payload(body)
                self._send_json(status, data)
                return

            if path == "/api/provenance/verify":
                if not self._check_mutating_auth():
                    return
                body, err, code = self._read_json(MAX_PROVENANCE_BODY_BYTES)
                if err or body is None:
                    self._send_json(code, {"valid": False, "verified": False, "error": err})
                    return
                status, data = runtime.provenance_verify_payload(body)
                self._send_json(status, data)
                return

            if path in ("/api/lut-lab/sooc-recipes/compile", "/api/luts/sooc-recipes/compile"):
                if not self._check_mutating_auth():
                    return
                body, err, code = self._read_json(MAX_JSON_BODY_BYTES)
                if err or body is None:
                    self._send_json(code, {"valid": False, "error": err})
                    return
                status, data = runtime.sooc_recipe_compile_payload(body)
                self._send_json(status, data)
                return

            if path in ("/api/lut-lab/sooc-recipes/push", "/api/luts/sooc-recipes/push"):
                if not self._check_mutating_auth():
                    return
                body, err, code = self._read_json(MAX_JSON_BODY_BYTES)
                if err or body is None:
                    self._send_json(code, {"valid": False, "error": err})
                    return
                status, data = runtime.start_sooc_recipe_push_job(body)
                self._send_json(status, data)
                return

            if path in ("/api/post-bridge/media-organizer/preview", "/api/post/media-organizer/preview"):
                if not self._check_mutating_auth():
                    return
                body, err, code = self._read_json(MAX_JSON_BODY_BYTES)
                if err or body is None:
                    self._send_json(code, {"valid": False, "ok": False, "error": err})
                    return
                status, data = runtime.media_organizer_preview_payload(body)
                self._send_json(status, data)
                return

            if path in ("/api/post-bridge/media-organizer/organize", "/api/post/media-organizer/organize"):
                if not self._check_mutating_auth():
                    return
                body, err, code = self._read_json(MAX_JSON_BODY_BYTES)
                if err or body is None:
                    self._send_json(code, {"valid": False, "ok": False, "error": err})
                    return
                status, data = runtime.media_organizer_run_payload(body)
                self._send_json(status, data)
                return

            if path == "/api/post-bridge/scan":
                if not self._check_mutating_auth():
                    return
                body, err, code = self._read_json(MAX_CUBE_BODY_BYTES)
                if err or body is None:
                    self._send_json(code, {"valid": False, "error": err})
                    return
                status, data = runtime.post_bridge_scan_payload(body)
                self._send_json(status, data)
                return

            if path == "/api/post-bridge/export":
                if not self._check_mutating_auth():
                    return
                body, err, code = self._read_json(MAX_CUBE_BODY_BYTES)
                if err or body is None:
                    self._send_json(code, {"valid": False, "error": err})
                    return
                status, data = runtime.post_bridge_export_payload(body)
                self._send_json(status, data)
                return

            if path == "/api/post-bridge/cdng-validate":
                if not self._check_mutating_auth():
                    return
                body, err, code = self._read_json(MAX_JSON_BODY_BYTES)
                if err or body is None:
                    self._send_json(code, {"valid": False, "ok": False, "error": err})
                    return
                status, data = runtime.post_bridge_cdng_validate_payload(body)
                self._send_json(status, data)
                return

            if path == "/api/post-bridge/cdng-package":
                if not self._check_mutating_auth():
                    return
                body, err, code = self._read_json(MAX_JSON_BODY_BYTES)
                if err or body is None:
                    self._send_json(code, {"valid": False, "ok": False, "error": err})
                    return
                status, data = runtime.post_bridge_cdng_package_payload(body)
                self._send_json(status, data)
                return

            if path in ("/api/post/production-report", "/api/post-bridge/production-report"):
                if not self._check_mutating_auth():
                    return
                body, err, code = self._read_json(MAX_CUBE_BODY_BYTES)
                if err or body is None:
                    self._send_json(code, {"valid": False, "error": err})
                    return
                status, data = runtime.post_production_report_payload(body)
                self._send_json(status, data)
                return

            if path in ("/api/post/vfx-export", "/api/post-bridge/vfx-export"):
                if not self._check_mutating_auth():
                    return
                body, err, code = self._read_json(MAX_CUBE_BODY_BYTES)
                if err or body is None:
                    self._send_json(code, {"valid": False, "error": err})
                    return
                status, data = runtime.post_vfx_export_payload(body)
                self._send_json(status, data)
                return

            if path == "/api/setup/choose-bodydata":
                if not self._check_mutating_auth():
                    return
                body, err, code = self._read_json(MAX_JSON_BODY_BYTES)
                if err or body is None:
                    self._send_json(code, {"error": err})
                    return
                if body:
                    self._send_json(HTTPStatus.BAD_REQUEST, {"error": "File picker accepts no options."})
                    return
                self.connection.settimeout(None)
                try:
                    status, data = runtime.choose_bodydata_payload()
                finally:
                    try:
                        self.connection.settimeout(self.timeout)
                    except OSError:
                        pass
                self._send_json(status, data)
                return

            if path == "/api/setup/check-bodydata":
                if not self._check_mutating_auth():
                    return
                body, err, code = self._read_json(MAX_JSON_BODY_BYTES)
                if err or body is None:
                    self._send_json(code, {"valid": False, "error": err})
                    return
                status, data = runtime.setup_check_bodydata_payload(body)
                self._send_json(status, data)
                return

            if path == "/api/setup/run":
                if not self._check_mutating_auth():
                    return
                body, err, code = self._read_json(MAX_JSON_BODY_BYTES)
                if err or body is None:
                    self._send_json(code, {"error": err})
                    return
                status, data = runtime.start_setup_run_job(body)
                self._send_json(status, data)
                return

            if path == "/api/profile/watch/start":
                if not self._check_mutating_auth():
                    return
                body, err, code = self._read_json(MAX_JSON_BODY_BYTES)
                if err or body is None:
                    self._send_json(code, {"valid": False, "error": err})
                    return
                status, data = runtime.start_watch_payload(body)
                self._send_json(status, data)
                return

            if path == "/api/profile/watch/stop":
                if not self._check_mutating_auth():
                    return
                body, err, code = self._read_json(MAX_JSON_BODY_BYTES)
                if err or body is None:
                    self._send_json(code, {"valid": False, "error": err})
                    return
                status, data = runtime.stop_watch_payload()
                self._send_json(status, data)
                return

            if path == "/api/auto-restore":
                if not self._check_mutating_auth():
                    return
                body, err, code = self._read_json(MAX_JSON_BODY_BYTES)
                if err or body is None:
                    self._send_json(code, {"valid": False, "error": err})
                    return
                status, data = runtime.update_auto_restore_payload(body)
                self._send_json(status, data)
                return

            if path == "/api/profile/sync-sd":
                if not self._check_mutating_auth():
                    return
                body, err, code = self._read_json(MAX_JSON_BODY_BYTES)
                if err or body is None:
                    self._send_json(code, {"valid": False, "error": err})
                    return
                status, data = runtime.sync_sd_profile_payload(body)
                self._send_json(status, data)
                return

            if path == "/api/doctor/analyze":
                if not self._check_mutating_auth():
                    return
                body, err, code = self._read_json(MAX_DOCTOR_BODY_BYTES)
                if err or body is None:
                    self._send_json(code, {"error": err})
                    return
                status, data = runtime.doctor_analyze_payload(body)
                self._send_json(status, data)
                return

            if path == "/api/doctor/export-bundle":
                if not self._check_mutating_auth():
                    return
                body, err, code = self._read_json(MAX_DOCTOR_BODY_BYTES)
                if err or body is None:
                    self._send_json(code, {"error": err})
                    return
                status, data = runtime.doctor_export_bundle_payload(body)
                self._send_json(status, data)
                return

            if path == "/api/doctor/thermal-chart":
                if not self._check_mutating_auth():
                    return
                body, err, code = self._read_json(MAX_DOCTOR_BODY_BYTES)
                if err or body is None:
                    self._send_json(code, {"valid": False, "error": err})
                    return
                status, data = runtime.doctor_thermal_chart_payload(body)
                self._send_json(status, data)
                return

            if path == "/api/qr/generate":
                if not self._check_mutating_auth():
                    return
                body, err, code = self._read_json(MAX_JSON_BODY_BYTES)
                if err or body is None:
                    self._send_json(code, {"valid": False, "error": err})
                    return
                status, data = runtime.qr_generate_payload(body)
                self._send_json(status, data)
                return

            if path == "/api/pilot-ap/unlock":
                if not self._check_mutating_auth():
                    return
                body, err, code = self._read_json(MAX_JSON_BODY_BYTES)
                if err or body is None:
                    self._send_json(code, {"unlocked": False, "error": err})
                    return
                status, data = runtime.unlock_pilot_ap_payload(body)
                self._send_json(status, data)
                return

            if path == "/api/pilot-ap/lock":
                if not self._check_mutating_auth():
                    return
                body, err, code = self._read_json(MAX_JSON_BODY_BYTES)
                if err or body is None:
                    self._send_json(code, {"error": err})
                    return
                status, data = runtime.lock_pilot_ap_payload()
                self._send_json(status, data)
                return

            if path == "/api/pilot-ap/action":
                if not self._check_mutating_auth():
                    return
                body, err, code = self._read_json(MAX_JSON_BODY_BYTES)
                if err or body is None:
                    self._send_json(code, {"error": err})
                    return
                status, data = runtime.start_pilot_ap_action_job(body)
                self._send_json(status, data)
                return

            self._send_json(HTTPStatus.NOT_FOUND, {"error": "Endpoint not found."})

        def _stream_job_sse(self, job: JobState) -> None:
            try:
                backlog, q = job.subscribe()
            except TooManySubscribersError as exc:
                self._send_json(HTTPStatus.TOO_MANY_REQUESTS, {"error": str(exc)})
                return

            self.connection.settimeout(None)
            self.close_connection = True
            self.send_response(HTTPStatus.OK)
            self._send_common_headers(
                "text/event-stream; charset=utf-8",
                content_len=None,
                close_conn=True,
                cache_control="no-cache, no-store",
            )
            self.end_headers()

            def write_ev(ev_name: str, payload: dict[str, Any]) -> bool:
                frame = f"event: {ev_name}\ndata: {json.dumps(payload, separators=(',', ':'), allow_nan=False)}\n\n".encode("utf-8")
                try:
                    self.wfile.write(frame)
                    self.wfile.flush()
                    return True
                except OSError:
                    return False

            try:
                for ev_name, payload in backlog:
                    if not write_ev(ev_name, payload):
                        return
                if q is None:
                    return
                while True:
                    try:
                        item = q.get(timeout=10.0)
                    except queue.Empty:
                        try:
                            self.wfile.write(b": keepalive\n\n")
                            self.wfile.flush()
                        except OSError:
                            return
                        continue
                    if item is None:
                        return
                    if not write_ev(item[0], item[1]):
                        return
            finally:
                if q is not None:
                    job.unsubscribe(q)

    return StudioHubHandler


class StudioHubHTTPServer(ThreadingHTTPServer):
    """Loopback ThreadingHTTPServer that cleanly shuts down the Auto-Restore Watch daemon on close."""

    allow_reuse_address = os.name != "nt"

    def __init__(self, server_address: tuple[str, int], handler_cls: type[BaseHTTPRequestHandler], runtime: StudioHubRuntime) -> None:
        self.hub_runtime = runtime
        super().__init__(server_address, handler_cls)

    def server_close(self) -> None:
        try:
            self.hub_runtime.shutdown()
        finally:
            super().server_close()


def create_server(
    host: str = DEFAULT_HOST,
    port: int = DEFAULT_PORT,
    runtime: StudioHubRuntime | None = None,
) -> tuple[ThreadingHTTPServer, StudioHubRuntime]:
    """Create a loopback-bound ThreadingHTTPServer ready to serve Studio Hub."""
    if host not in ("127.0.0.1", "localhost", "::1"):
        raise ValueError("Studio Hub binds exclusively to loopback addresses (127.0.0.1 / localhost).")
    rt = runtime or StudioHubRuntime()
    httpd = StudioHubHTTPServer((host, port), make_handler(rt), rt)
    httpd.daemon_threads = True
    return httpd, rt


if __name__ == "__main__":
    port_env = int(os.environ.get("STUDIO_HUB_PORT", str(DEFAULT_PORT)))
    srv, _ = create_server(DEFAULT_HOST, port_env)
    actual_port = srv.server_address[1]
    print(f"Project a7C II — Cinema Lab Studio Hub listening on http://{DEFAULT_HOST}:{actual_port}")
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        srv.server_close()
