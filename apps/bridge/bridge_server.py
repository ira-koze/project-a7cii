"""Local HTTP+JSON + SSE USB Bridge & Zero-Install Wireless Director's Remote for Sony a7C II.

Runs on macOS, Windows, or a $15 pocket Raspberry Pi Zero 2 W plugged into the a7C II over USB-C.
100% Python 3.10+ standard library (zero external dependencies, zero external CDNs).

Security controls:
  - Binds to 127.0.0.1 by default; requires explicit --lan or --bind 0.0.0.0 for LAN / hotspot
    access (use only on a private hotspot or trusted local Wi-Fi).
  - Requires a cryptographically random per-session 256-bit token (constant-time hmac.compare_digest)
    via `Authorization: Bearer <token>` or `X-Bridge-Token: <token>` on every /api/* endpoint.
    Tokens are NEVER accepted in URL query strings and NEVER injected into HTML on LAN binds.
  - Strict path traversal & symlink prevention on /static/* plus strict CSP, X-Frame-Options: DENY,
    X-Content-Type-Options: nosniff, and Referrer-Policy: no-referrer on all responses.
  - Strict allowlist of validated apply_a7cii_suite.py / push_mlut_cube.py / grab_camera_screen.py
    flags with `shell=False` always (zero shell or command injection surface).
  - Bounded JSON request sizes (16 KiB standard API; 2 MiB max for .cube LUT uploads) and
    single-active-job mutual exclusion (409 Conflict).
  - Never returns stack traces, tokens, serial numbers, or host filesystem paths in responses.
"""
from __future__ import annotations

import argparse
import ast
import csv
from dataclasses import dataclass, field
from datetime import datetime, timezone
import hmac
from http import HTTPStatus
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import inspect
import io
import json
import math
import os
from pathlib import Path
import queue
import re
import secrets
import socket
import stat
import struct
import subprocess
import sys
import tempfile
import threading
import time
from typing import Any, Callable, Mapping, Sequence
from urllib.parse import unquote, urlparse
import zlib

HERE = Path(__file__).resolve().parent
DESKTOP_DIR = HERE.parent / "desktop"
TOOLS_DIR = HERE.parent.parent / "tools"
for _p in (DESKTOP_DIR, TOOLS_DIR):
    if str(_p) not in sys.path:
        sys.path.insert(0, str(_p))

import loader_model as M  # noqa: E402
try:
    import sd_profile_sync as S  # noqa: E402
except ImportError:  # pragma: no cover - optional fallback if tools/ unavailable
    S = None  # type: ignore[assignment]

BRIDGE_VERSION = "3.2.0"
SUITE_VERSION = "44.4"
TARGET_MODEL = "ILCE-7CM2"
TARGET_FIRMWARE = "2.01"

DEFAULT_HOST = "127.0.0.1"
DEFAULT_PORT = 8742
MAX_BODY_BYTES = 16 * 1024
MAX_LUT_BODY_BYTES = 2 * 1024 * 1024  # Strict 2 MiB upper bound for .cube LUT uploads
MAX_VITALS_FILE_BYTES = 512 * 1024
MAX_SCREEN_GRAB_BYTES = 4 * 1024 * 1024  # Strict 4 MiB cap for live viewfinder PNG reads
MAX_LAST_APPLIED_BYTES = 256 * 1024
MAX_LOG_LINES = 500
MAX_JOB_HISTORY = 64
MAX_SSE_SUBSCRIBERS = 16
MAX_CONCURRENT_CONNECTIONS = 32
HANDLER_SOCKET_TIMEOUT_SEC = 15.0
AUTH_FAIL_WINDOW_SEC = 60.0
AUTH_FAIL_MAX_ATTEMPTS = 10
AUTH_GLOBAL_FAIL_MAX = 100
AUTH_LOCKOUT_SEC = 60.0
AUTH_TRACKED_IPS_MAX = 256
CANCEL_KILL_TIMEOUT_SEC = 3.0
DEFAULT_SUBPROCESS_TIMEOUT_SEC = 600.0
DEFAULT_TELEMETRY_STEPS = 58
JOB_ID_RE = re.compile(r"^[0-9a-f]{16}$")

LOOPBACK_HOSTS = frozenset({"127.0.0.1", "localhost", "::1", "[::1]"})
LOOPBACK_HOST_HEADER_RE = re.compile(r"^(127\.0\.0\.1|localhost|\[::1\])(?::(\d{1,5}))?$", re.IGNORECASE)

STATIC_DIR = HERE / "static"
STATIC_CONTENT_TYPES: dict[str, str] = {
    ".css": "text/css; charset=utf-8",
    ".js": "application/javascript; charset=utf-8",
    ".svg": "image/svg+xml",
    ".png": "image/png",
}

CSP_HEADER = (
    "default-src 'self'; "
    "script-src 'self'; "
    "style-src 'self'; "
    "img-src 'self' blob: data:; "
    "connect-src 'self'; "
    "font-src 'self'; "
    "object-src 'none'; "
    "base-uri 'none'; "
    "form-action 'self'; "
    "frame-ancestors 'none'"
)

# ---------------------------------------------------------------------------
# Wave 31 (v31.0) synced flag/module/preset/LUT catalogs
# ---------------------------------------------------------------------------

V31_EXTRA_MODULES: tuple[dict[str, str], ...] = (
    {
        "key": "pro_audio_lab",
        "cli_flag": "--no-pro-audio",
        "label": "Pro Audio Lab (VU + Phase + 1 kHz + SMPTE LTC)",
        "slot": "G02 #16",
    },
    {
        "key": "cinema_vitals",
        "cli_flag": "--no-cinema-vitals",
        "label": "Cinema Vitals HUD + 48°C Thermal Shield + Black Box",
        "slot": "G02 #17",
    },
    {
        "key": "cine_fiz",
        "cli_flag": "--no-cine-fiz",
        "label": "4-Point Programmable Cinema FIZ Focus Cue Sequencer",
        "slot": "G02 #18",
    },
    {
        "key": "session_snap",
        "cli_flag": "--no-session-snap",
        "label": "SD-Card Session Snapshot (Quick Save / Restore)",
        "slot": "G01 #14",
    },
)
V31_EXTRA_MODULE_FLAGS: dict[str, str] = {m["key"]: m["cli_flag"] for m in V31_EXTRA_MODULES}

V31_SUPPORTED_FLAGS: tuple[str, ...] = (
    "--lab-allfps",
    "--lab-6k30p-scope",
    "--unlock-lang",
    "--force-english",
    "--no-pro-audio",
    "--no-cinema-vitals",
    "--no-cine-fiz",
    "--no-session-snap",
    "--lab-sq240p",
    "--no-hw-ctrl",
    "--no-swipe-clean-ui",
    "--no-shutter-sound",
    "--no-vertical-ntsc",
    "--no-proxy-autogate",
    "--lab-scope120p",
    "--lab-raw-video",
    "--no-ddx",
    "--no-auto-recog",
    "--no-focus-hold",
    "--no-ultra-hdr",
    "--no-ibis-assist",
    "--no-menu-icons",
    "--unfilter-lens",
    "--arcade",
    "--bt-a2dp",
    "--lab-58k-50p",
    "--bt-earbud-mic",
    "--field-triggers",
    "--vintage-lens",
    "--wifi-gallery",
    "--apple-live-photo",
    "--face-af-burst",
    "--melanin-lab",
    "--af-pro",
    "--usb-mic",
    "--qr-labs",
    "--srt-monitor",
    "--anamorphic-ibis",
    "--no-rec-mag",
    "--tc-jamsync",
    "--freed-vp",
    "--midi-fiz",
    "--instax-print",
)

REMOTE_PRESETS: tuple[dict[str, Any], ...] = (
    {
        "id": "flagship",
        "label": "Cinema Flagship",
        "badge": "6-Mode OG · 60p",
        "summary": "Live 6-mode Open Gate, 100% FF 4K 60p, full Cinema Lab & 911 ms Wake-Heal.",
        "plan": {
            "mode": "multi",
            "lab_ff60p_2f": True,
            "wake_heal": True,
            "pal": False,
        },
        "cli_preview": ["--mode", "multi", "--lab-ff60p-2f", "--go"],
    },
    {
        "id": "menus_only",
        "label": "Menus & Film Tools",
        "badge": "Stock 16:9",
        "summary": "Stock 16:9 video + Pro Bitrate, Shutter Angle, Cine EI, Scopes, MLUTs & Vitals.",
        "plan": {
            "mode": "menus-only",
            "pro_bitrate": True,
            "wake_heal": False,
            "pal": False,
        },
        "cli_preview": ["--mode", "menus-only", "--pro-bitrate", "--no-wake-heal", "--go"],
    },
    {
        "id": "allfps",
        "label": "All-FPS Open Gate",
        "badge": "24/30/60/120p",
        "summary": "Unified 3:2 Open Gate across 24p, 30p, 60p 4K & 120p 1080p + Lab Wake-Heal.",
        "plan": {
            "mode": "menus-only",
            "lab_allfps": True,
            "wake_heal": True,
            "pal": False,
        },
        "cli_preview": ["--mode", "menus-only", "--lab-allfps", "--go"],
    },
    {
        "id": "scope_6k30p",
        "label": "6K 30p CinemaScope",
        "badge": "12-Bit · 5760×2400",
        "summary": "Unbinned 12-bit 6K 2.40:1 CinemaScope @ 29.97p (+12.23 ms margin) + Lab Wake-Heal.",
        "plan": {
            "mode": "menus-only",
            "lab_6k30p_scope": True,
            "wake_heal": True,
            "pal": False,
        },
        "cli_preview": ["--mode", "menus-only", "--lab-6k30p-scope", "--go"],
    },
    {
        "id": "lang_english",
        "label": "JP/KR/CN → English",
        "badge": "34 Languages",
        "summary": "Cinema Flagship + unlocks all 34 Ver. 2.01 languages & switches UI to English in RAM.",
        "plan": {
            "mode": "multi",
            "lab_ff60p_2f": True,
            "force_english": True,
            "wake_heal": True,
            "pal": False,
        },
        "cli_preview": ["--mode", "multi", "--lab-ff60p-2f", "--force-english", "--go"],
    },
)

SPECTRAL_CINEMA_LUTS: tuple[dict[str, str], ...] = (
    {
        "id": "kodak_2383_d65",
        "label": "Kodak 2383 D65",
        "category": "print",
        "filename": "a7cii_kodak_2383_d65_33.cube",
        "input_space": "S-Log3 / S-Gamut3.Cine",
        "tone": "amber",
    },
    {
        "id": "kodak_2383_d55",
        "label": "Kodak 2383 D55 Warm",
        "category": "print",
        "filename": "a7cii_kodak_2383_d55_33.cube",
        "input_space": "S-Log3 / S-Gamut3.Cine",
        "tone": "copper",
    },
    {
        "id": "fuji_3513di",
        "label": "Fuji 3513DI",
        "category": "print",
        "filename": "a7cii_fuji_3513di_33.cube",
        "input_space": "S-Log3 / S-Gamut3.Cine",
        "tone": "emerald",
    },
    {
        "id": "arri_reveal_709",
        "label": "ARRI Reveal 709",
        "category": "cinema",
        "filename": "a7cii_arri_reveal_709_33.cube",
        "input_space": "S-Log3 / S-Gamut3.Cine",
        "tone": "silver",
    },
    {
        "id": "cinestill_800t",
        "label": "CineStill 800T",
        "category": "tungsten",
        "filename": "a7cii_cinestill_800t_33.cube",
        "input_space": "S-Log3 / S-Gamut3.Cine",
        "tone": "cyan",
    },
    {
        "id": "kodak_trix_400",
        "label": "Kodak Tri-X 400",
        "category": "mono",
        "filename": "a7cii_kodak_trix_400_33.cube",
        "input_space": "S-Log3 / S-Gamut3.Cine",
        "tone": "mono",
    },
    {
        "id": "mono_clip_check",
        "label": "Mono Clip Check",
        "category": "exposure",
        "filename": "a7cii_mono_clip_check_33.cube",
        "input_space": "S-Log3 / S-Gamut3.Cine",
        "tone": "crimson",
    },
    {
        "id": "slog3_to_rec709_cst",
        "label": "S-Log3 → Rec.709 CST",
        "category": "utility",
        "filename": "a7cii_slog3_to_rec709_cst_33.cube",
        "input_space": "S-Log3 / S-Gamut3.Cine",
        "tone": "lime",
    },
    {
        "id": "slog3_to_acescct_utility",
        "label": "S-Log3 → ACEScct",
        "category": "utility",
        "filename": "a7cii_slog3_to_acescct_utility_33.cube",
        "input_space": "S-Log3 / S-Gamut3.Cine",
        "tone": "violet",
    },
    {
        "id": "open_filmic_rolloff",
        "label": "Open Filmic Roll-Off",
        "category": "filmic",
        "filename": "a7cii_open_filmic_rolloff_33.cube",
        "input_space": "S-Log3 / S-Gamut3.Cine",
        "tone": "gold",
    },
    {
        "id": "kodak_2383_neutral_print",
        "label": "Kodak 2383 Neutral",
        "category": "print",
        "filename": "a7cii_kodak_2383_neutral_print_33.cube",
        "input_space": "S-Log3 / S-Gamut3.Cine",
        "tone": "sand",
    },
)

UTILITY_EXPOSURE_LUTS: tuple[dict[str, str], ...] = (
    {
        "id": "false_color_slog3",
        "label": "False Color S-Log3",
        "category": "exposure",
        "filename": "a7cii_FalseColor_SLOG3.cube",
        "input_space": "S-Log3 / S-Gamut3.Cine",
        "tone": "crimson",
    },
    {
        "id": "false_color_rec709",
        "label": "False Color Rec.709",
        "category": "exposure",
        "filename": "a7cii_FalseColor_REC709.cube",
        "input_space": "Rec.709",
        "tone": "crimson",
    },
)

ALL_STOCK_LUTS_BY_ID: dict[str, dict[str, str]] = {
    item["id"]: item for item in (*SPECTRAL_CINEMA_LUTS, *UTILITY_EXPOSURE_LUTS)
}


def _utc_now_iso() -> str:
    return datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def _is_symlink_or_junction(path: Path) -> bool:
    """Return True if path is a POSIX symlink or Windows NTFS junction/reparse point."""
    try:
        if path.is_symlink():
            return True
        is_junc = getattr(os.path, "isjunction", None)
        if callable(is_junc) and is_junc(path):
            return True
        st = path.lstat()
        attrs = getattr(st, "st_file_attributes", 0)
        if attrs & getattr(stat, "FILE_ATTRIBUTE_REPARSE_POINT", 0x400):
            return True
    except OSError:
        pass
    return False


def _has_symlink_between(path: Path, root: Path) -> bool:
    """Return True if root, path, or any component between them is a symlink/junction (before .resolve())."""
    if _is_symlink_or_junction(root):
        return True
    try:
        rel = path.relative_to(root)
    except ValueError:
        return True
    cur = root
    for part in rel.parts:
        cur = cur / part
        if _is_symlink_or_junction(cur):
            return True
    return False


def _safe_read_bounded_bytes(path: Path, max_bytes: int) -> bytes | None:
    """Read at most max_bytes from a regular non-symlink file; return None if oversized or unreadable."""
    if _is_symlink_or_junction(path):
        return None
    try:
        with path.open("rb") as fh:
            data = fh.read(max_bytes + 1)
    except OSError:
        return None
    if len(data) > max_bytes:
        return None
    return data


def _atomic_write_text_safe(target: Path, text: str, root: Path | None = None) -> bool:
    """Atomically write UTF-8 text via tempfile.mkstemp, rejecting symlinks/junctions & root escapes."""
    parent = target.parent
    if root is not None:
        if _has_symlink_between(target, root) or not target.is_relative_to(root):
            return False
    else:
        if _is_symlink_or_junction(parent) or _is_symlink_or_junction(target):
            return False

    try:
        if root is not None:
            rel_parent = parent.relative_to(root)
            cur = root
            for part in rel_parent.parts:
                cur = cur / part
                if _is_symlink_or_junction(cur):
                    return False
                if not cur.exists():
                    cur.mkdir()
                if _is_symlink_or_junction(cur) or not cur.is_dir():
                    return False
            root_resolved = root.resolve(strict=True)
            parent_resolved = parent.resolve(strict=True)
            if not parent_resolved.is_relative_to(root_resolved):
                return False
            if target.exists():
                if _is_symlink_or_junction(target):
                    return False
                if not target.resolve(strict=True).is_relative_to(root_resolved):
                    return False
        else:
            parent.mkdir(parents=True, exist_ok=True)
            if _is_symlink_or_junction(parent) or _is_symlink_or_junction(target):
                return False

        fd, tmp_name = tempfile.mkstemp(prefix=f".{target.stem}_", suffix=".tmp", dir=str(parent))
        tmp_path = Path(tmp_name)
        try:
            with os.fdopen(fd, "w", encoding="utf-8", newline="\n") as fh:
                fh.write(text)
                fh.flush()
                try:
                    os.fsync(fh.fileno())
                except OSError:
                    pass
            if _is_symlink_or_junction(target):
                tmp_path.unlink(missing_ok=True)
                return False
            os.replace(tmp_path, target)
            return True
        except OSError:
            try:
                tmp_path.unlink(missing_ok=True)
            except OSError:
                pass
            return False
    except OSError:
        return False


def _estimate_telemetry_steps(suite_script: Path | None) -> int:
    """Dynamically count build_telemetry_plan entries in apply_a7cii_suite.py without executing it."""
    if suite_script is not None and suite_script.is_file() and not _is_symlink_or_junction(suite_script):
        try:
            src = suite_script.read_text(encoding="utf-8", errors="ignore")
            tree = ast.parse(src)
            for node in tree.body:
                if isinstance(node, ast.FunctionDef) and node.name == "build_telemetry_plan":
                    for stmt in node.body:
                        if isinstance(stmt, ast.Assign):
                            for tgt in stmt.targets:
                                if isinstance(tgt, ast.Name) and tgt.id == "order":
                                    if isinstance(stmt.value, (ast.Tuple, ast.List)) and len(stmt.value.elts) > 0:
                                        return len(stmt.value.elts)
        except (OSError, SyntaxError, ValueError):
            pass
    return DEFAULT_TELEMETRY_STEPS


def _resolve_last_applied_suite_path(
    suite_script: Path | None,
    explicit: Path | None = None,
    env: Mapping[str, str] | None = None,
) -> Path | None:
    """Locate session-local windows/camera_private/last_applied_suite.json matching apply_a7cii_suite.py."""
    if explicit is not None:
        p = Path(explicit)
        if _is_symlink_or_junction(p) or _is_symlink_or_junction(p.parent):
            return None
        if p.parent.name == "camera_private" and _is_symlink_or_junction(p.parent.parent):
            return None
        return p if p.is_file() else None
    env_map = os.environ if env is None else env
    candidates: list[Path] = []
    raw_up = (env_map.get("A7CII_UPSTREAM_DIR") or "").strip()
    if raw_up:
        candidates.append(Path(raw_up).expanduser())
    if suite_script is not None:
        repo_root = suite_script.parent.parent
        candidates.extend([
            repo_root / "a7cii-open-gate-test",
            repo_root / "tools" / "a7cii-open-gate-test",
            repo_root.parent / "a7cii-open-gate-kit-v1",
            repo_root.parent / "a7cii-open-gate-test",
        ])
    raw_mod = (env_map.get("A7CII_MOD_ROOT") or "").strip()
    if raw_mod:
        mod_root = Path(raw_mod).expanduser()
        candidates.extend([
            mod_root / "a7cii-open-gate-kit-v1",
            mod_root / "a7cii-open-gate-test",
        ])
    seen: set[Path] = set()
    for base in candidates:
        if _is_symlink_or_junction(base):
            continue
        if base.parent.name == "tools" and _is_symlink_or_junction(base.parent):
            continue
        try:
            resolved_base = base.resolve(strict=True)
        except OSError:
            continue
        if resolved_base in seen:
            continue
        seen.add(resolved_base)
        cand = base / "windows" / "camera_private" / "last_applied_suite.json"
        if _has_symlink_between(cand, base) or not cand.is_file():
            continue
        try:
            if not cand.resolve(strict=True).is_relative_to(resolved_base):
                continue
        except OSError:
            continue
        return cand
    return None


def _load_last_applied_suite(path: Path | None, root: Path | None = None) -> dict[str, Any] | None:
    """Safely load and schema-validate last_applied_suite.json (rejects symlinks/junctions & duplicates)."""
    if path is None:
        return None
    p = Path(path)
    if root is not None:
        if _has_symlink_between(p, Path(root)):
            return None
    else:
        if _is_symlink_or_junction(p) or _is_symlink_or_junction(p.parent):
            return None
        if p.parent.name == "camera_private" and _is_symlink_or_junction(p.parent.parent):
            return None
    if not p.is_file():
        return None
    raw = _safe_read_bounded_bytes(p, MAX_LAST_APPLIED_BYTES)
    if raw is None:
        return None
    try:
        data = json.loads(raw.decode("utf-8"), parse_constant=_reject_json_constant)
    except (UnicodeDecodeError, json.JSONDecodeError, ValueError):
        return None
    return M.validate_last_applied_suite_data(data)


def format_startup_token_lines(token: str, pairing_uri: str, from_token_file: bool) -> tuple[str, str]:
    """Format startup Bearer Token & Pairing URI lines, redacting secrets loaded from a token file."""
    if from_token_file:
        return (
            "Bearer Token : <loaded from token file; hidden from logs>",
            "Pairing URI  : <loaded from token file; hidden from logs>",
        )
    return (
        f"Bearer Token : {token}",
        f"Pairing URI  : {pairing_uri}",
    )


def _sanitize_ascii_field(raw: Any, max_len: int, default: str = "") -> str:
    if not isinstance(raw, str):
        return default
    cleaned = "".join(ch for ch in raw.strip() if 0x20 <= ord(ch) <= 0x7E)
    cleaned = re.sub(r"[<>\"'`;$\\]+", "", cleaned).strip()
    return cleaned[:max_len] or default


def _sanitize_lut_name(raw: str) -> str:
    cleaned = re.sub(r"[^A-Za-z0-9_ .-]+", "_", raw.strip())[:63].strip()
    return cleaned or "CUSTOM_LUT"


def inspect_cube_text(cube_text: str, filename: str = "custom.cube") -> dict[str, Any]:
    """Validate an Adobe .cube 3D LUT (17^3 or 33^3) cleanly in pure Python."""
    if not isinstance(cube_text, str) or not cube_text.strip():
        return {"valid": False, "error": "Empty .cube payload."}
    raw_bytes = cube_text.encode("utf-8", errors="strict")
    if len(raw_bytes) > MAX_LUT_BODY_BYTES:
        return {"valid": False, "error": f".cube file exceeds {MAX_LUT_BODY_BYTES // (1024 * 1024)} MB limit."}
    if "\x00" in cube_text:
        return {"valid": False, "error": "Binary null byte detected in .cube payload."}

    grid_size: int | None = None
    title: str | None = None
    triplets = 0
    for raw_line in cube_text.splitlines():
        line = raw_line.strip()
        if not line or line.startswith("#"):
            continue
        upper = line.upper()
        if upper.startswith("TITLE"):
            m = re.match(r'^TITLE\s+"?([^"]*)"?$', line, re.IGNORECASE)
            if m:
                title = m.group(1).strip()
            continue
        if upper.startswith("LUT_3D_SIZE"):
            parts = line.split()
            if len(parts) != 2:
                return {"valid": False, "error": "Malformed LUT_3D_SIZE directive."}
            try:
                grid_size = int(parts[1])
            except ValueError:
                return {"valid": False, "error": "Invalid LUT_3D_SIZE integer."}
            if grid_size not in (17, 33):
                return {"valid": False, "error": f"Unsupported LUT_3D_SIZE {grid_size} (camera IPSX requires 17 or 33)."}
            continue
        if upper.startswith(("DOMAIN_MIN", "DOMAIN_MAX", "LUT_1D_SIZE", "LUT_3D_INPUT_RANGE")):
            continue
        parts = line.split()
        if len(parts) != 3:
            return {"valid": False, "error": "Malformed RGB triplet row in .cube file."}
        try:
            vals = (float(parts[0]), float(parts[1]), float(parts[2]))
        except ValueError:
            return {"valid": False, "error": "Non-numeric RGB triplet in .cube file."}
        if not all(math.isfinite(v) for v in vals):
            return {"valid": False, "error": "Non-finite float value in .cube file."}
        triplets += 1
        if grid_size is not None and triplets > (grid_size ** 3):
            return {"valid": False, "error": "Too many RGB entries for declared LUT_3D_SIZE."}

    if grid_size not in (17, 33):
        return {"valid": False, "error": "Missing LUT_3D_SIZE (expected 17 or 33)."}
    expected = grid_size ** 3
    if triplets != expected:
        return {
            "valid": False,
            "error": f"Incomplete 3D LUT table: found {triplets:,} entries, expected {expected:,}.",
        }

    safe_fn = Path(filename).name if filename else "custom.cube"
    stem = Path(safe_fn).stem or "CUSTOM_LUT"
    return {
        "valid": True,
        "filename": safe_fn,
        "title": title or stem,
        "suggested_name": _sanitize_lut_name(title or stem),
        "grid_size": grid_size,
        "entries": triplets,
        "bytes": len(raw_bytes),
    }


def render_standby_monitor_png(width: int = 640, height: int = 480) -> bytes:
    """Render a crisp 640x480 clean-room standby cinema viewfinder PNG using stdlib zlib."""
    buf = bytearray(width * height * 4)

    def fill_rect(x0: int, y0: int, w: int, h: int, r: int, g: int, b: int) -> None:
        x1 = min(width, x0 + w)
        y1 = min(height, y0 + h)
        for y in range(max(0, y0), y1):
            row = y * width * 4
            for x in range(max(0, x0), x1):
                o = row + x * 4
                buf[o], buf[o + 1], buf[o + 2], buf[o + 3] = r, g, b, 255

    for y in range(height):
        row = y * width * 4
        in_scope = 72 <= y < 408
        for x in range(width):
            o = row + x * 4
            if not in_scope:
                buf[o], buf[o + 1], buf[o + 2], buf[o + 3] = 9, 10, 14, 255
            else:
                fx = x / float(width)
                fy = (y - 72) / 336.0
                base = int(17 + 34 * (1.0 - abs(fx - 0.5)) * (1.0 - 0.4 * fy))
                buf[o] = min(255, base + int(20 * fx))
                buf[o + 1] = min(255, base + int(10 * (1.0 - fy)))
                buf[o + 2] = min(255, base + int(22 * (1.0 - fx)))
                buf[o + 3] = 255

    # 2.39:1 cinema frame hairlines
    fill_rect(24, 72, width - 48, 1, 217, 138, 60)
    fill_rect(24, 407, width - 48, 1, 217, 138, 60)
    # Rule of thirds subtle grid
    for gx in (width // 3, (2 * width) // 3):
        fill_rect(gx, 72, 1, 336, 40, 48, 62)
    for gy in (72 + 112, 72 + 224):
        fill_rect(24, gy, width - 48, 1, 40, 48, 62)
    # Center crosshair
    cx, cy = width // 2, height // 2
    fill_rect(cx - 14, cy, 29, 1, 238, 240, 244)
    fill_rect(cx, cy - 14, 1, 29, 238, 240, 244)
    # Subtle top & bottom camera telemetry bars
    fill_rect(20, 18, 128, 20, 22, 26, 36)
    fill_rect(20, 18, 4, 20, 217, 138, 60)
    fill_rect(492, 18, 128, 20, 22, 26, 36)
    fill_rect(492, 18, 4, 20, 52, 211, 153)
    # Simulated mini waveform box
    wx, wy, ww, wh = 446, 312, 174, 84
    fill_rect(wx, wy, ww, wh, 10, 12, 18)
    fill_rect(wx, wy, ww, 1, 56, 66, 84)
    fill_rect(wx, wy + wh - 1, ww, 1, 56, 66, 84)
    fill_rect(wx, wy, 1, wh, 56, 66, 84)
    fill_rect(wx + ww - 1, wy, 1, wh, 56, 66, 84)
    for i in range(4, ww - 4):
        wy_pos = int(wy + wh * 0.52 + math.sin(i * 0.09) * 18 + math.cos(i * 0.03) * 9)
        for dy in range(-3, 4):
            py = wy_pos + dy
            if 0 <= py < height:
                o = (py * width + (wx + i)) * 4
                buf[o], buf[o + 1], buf[o + 2], buf[o + 3] = 56, 189, 248, 255
        if 0 <= wy_pos < height:
            o = (wy_pos * width + (wx + i)) * 4
            buf[o], buf[o + 1], buf[o + 2], buf[o + 3] = 217, 138, 60, 255

    def chunk(tag: bytes, payload: bytes) -> bytes:
        c = tag + payload
        return struct.pack(">I", len(payload)) + c + struct.pack(">I", zlib.crc32(c) & 0xFFFFFFFF)

    raw_rows = bytearray()
    stride = width * 4
    for y in range(height):
        raw_rows.append(0)
        raw_rows.extend(buf[y * stride : (y + 1) * stride])
    ihdr = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    return (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", ihdr)
        + chunk(b"IDAT", zlib.compress(bytes(raw_rows), 6))
        + chunk(b"IEND", b"")
    )


def resolve_suite_script(
    start_dir: Path | None = None,
    env: Mapping[str, str] | None = None,
    cwd: Path | None = None,
    frozen_exe: Path | None = None,
) -> Path:
    """Resolve ONLY the guarded tools/apply_a7cii_suite.py via strictly anchored roots (never CWD/parent walk)."""
    _ = cwd  # Intentionally ignored: untrusted CWD must never hijack suite script resolution.
    return M.resolve_suite_script(
        start_dir=start_dir or HERE,
        env=env,
        cwd=None,
        frozen_exe=frozen_exe,
    )


def _script_supports_flag(script_path: Path | None, flag: str) -> bool:
    if script_path is None or _is_symlink_or_junction(script_path) or not script_path.is_file():
        return False
    try:
        text = script_path.read_text(encoding="utf-8", errors="ignore")
    except OSError:
        return False
    return f'"{flag}"' in text or f"'{flag}'" in text


def _resolve_tool_script(suite_script: Path | None, filename: str) -> Path | None:
    candidates: list[Path] = []
    if suite_script is not None and suite_script.parent.name == "tools":
        candidates.append(suite_script.parent / filename)
    candidates.extend([
        TOOLS_DIR / filename,
        HERE.parent.parent / "tools" / filename,
    ])
    for cand in candidates:
        if not _is_symlink_or_junction(cand) and cand.is_file():
            return cand
    return None


def _resolve_luts_dir(suite_script: Path | None, explicit: Path | None = None) -> Path | None:
    if explicit is not None:
        return explicit if explicit.is_dir() else None
    candidates: list[Path] = []
    if suite_script is not None:
        candidates.append(suite_script.parent.parent / "luts")
    candidates.append(HERE.parent.parent / "luts")
    for cand in candidates:
        if cand.is_dir():
            return cand
    return None


def _parse_and_build_v31_plan(payload: Mapping[str, Any]) -> tuple[dict[str, Any] | None, list[str]]:
    """Validate & build CLI args with strict allowlist across both v30.0 and v31.0 loader_model."""
    if not isinstance(payload, Mapping):
        return None, ["Request payload must be a JSON object."]

    plan_fields = getattr(M.SuitePlan, "__dataclass_fields__", {})
    v31_bool_keys = ("lab_6k30p_scope", "unlock_lang", "force_english")
    extra_bools: dict[str, bool] = {}
    base_payload: dict[str, Any] = dict(payload)

    for key in v31_bool_keys:
        if key not in plan_fields and key in base_payload:
            val = base_payload.pop(key)
            if not isinstance(val, bool):
                return None, [f"Field '{key}' must be a boolean."]
            extra_bools[key] = val
        else:
            extra_bools[key] = bool(payload.get(key, False)) if isinstance(payload.get(key, False), bool) else False

    extra_disabled: list[str] = []
    if "disabled_modules" in base_payload:
        raw_dis = base_payload["disabled_modules"]
        if not isinstance(raw_dis, list) or not all(isinstance(x, str) for x in raw_dis):
            return None, ["Field 'disabled_modules' must be a list of strings."]
        kept_dis: list[str] = []
        for mod_key in raw_dis:
            if mod_key in M.MODULES_BY_KEY:
                kept_dis.append(mod_key)
            elif mod_key in V31_EXTRA_MODULE_FLAGS:
                if mod_key not in extra_disabled:
                    extra_disabled.append(mod_key)
            else:
                kept_dis.append(mod_key)  # Let M.plan_from_dict report unknown module cleanly
        base_payload["disabled_modules"] = kept_dis

    plan, action, errors = M.plan_from_dict(base_payload)
    if errors or plan is None or action is None:
        return None, errors or ["Invalid plan."]

    # Wave 31 additional validation when loader_model.py has not yet natively adopted v31 fields
    v31_errors: list[str] = []
    family = plan.effective_family()
    use_6k30p = extra_bools["lab_6k30p_scope"] and ("lab_6k30p_scope" not in plan_fields)
    use_unlock_lang = extra_bools["unlock_lang"] and ("unlock_lang" not in plan_fields)
    use_force_english = extra_bools["force_english"] and ("force_english" not in plan_fields)

    if use_unlock_lang and use_force_english:
        v31_errors.append("Choose either --unlock-lang or --force-english, not both.")
    if (use_unlock_lang or use_force_english) and plan.mode == "shutter-only":
        v31_errors.append("--unlock-lang and --force-english are not valid with mode 'shutter-only'.")

    if use_6k30p:
        if plan.mode != "menus-only":
            v31_errors.append("--lab-6k30p-scope (12-bit 6K 5760x2400 @ 29.97p) requires mode 'menus-only'.")
        if family != "NTSC":
            v31_errors.append("--lab-6k30p-scope targets NTSC 29.97p; do not pass --pal.")
        other_lab = any((
            plan.highfps_scope,
            plan.lab_allfps,
            plan.lab_scope120p,
            plan.lab_og1080_hfr,
            plan.lab_og1080_120p,
            plan.lab_gate3_pal50,
            plan.lab_og30p_4k,
            plan.lab_scope30p_12b,
            plan.lab_pal50_ff,
            plan.lab_ff60p,
            plan.lab_ff60p_2f,
            plan.lab_ff60p_og32,
            plan.lab_ff60p_baseline,
        ))
        if other_lab:
            v31_errors.append("--lab-6k30p-scope is mutually exclusive with other --lab-* / --highfps-scope flags.")
        if plan.af_spot and plan.wake_heal and "xpan" not in plan.disabled_modules:
            v31_errors.append(
                "--af-spot is incompatible with Lab Wake-Heal; pass --no-wake-heal (wake_heal=False) to combine."
            )

    if v31_errors:
        return None, v31_errors

    try:
        cli_args = list(M.build_cli_args(plan, action=action))
    except ValueError as exc:
        return None, [str(exc)]

    # Insert any Wave 31 flags before trailing action flag (--selftest / --go)
    insert_at = len(cli_args)
    if cli_args and cli_args[-1] in ("--selftest", "--go"):
        insert_at -= 1

    v31_cli_additions: list[str] = []
    if use_6k30p:
        v31_cli_additions.append("--lab-6k30p-scope")
        if not plan.wake_heal and "xpan" not in plan.disabled_modules and "--no-wake-heal" not in cli_args:
            v31_cli_additions.append("--no-wake-heal")
    if plan.mode != "shutter-only":
        for mod_key in extra_disabled:
            flag = V31_EXTRA_MODULE_FLAGS[mod_key]
            if flag not in cli_args:
                v31_cli_additions.append(flag)
        if use_unlock_lang:
            v31_cli_additions.append("--unlock-lang")
        elif use_force_english:
            v31_cli_additions.append("--force-english")

    if v31_cli_additions:
        cli_args[insert_at:insert_at] = v31_cli_additions

    wake_active = M.wake_heal_family(plan) is not None
    total_steps = max(1, M.estimate_step_count(plan))
    warnings = list(M.plan_warnings(plan))

    if use_6k30p:
        # Mirrors hub_model.py / apply_a7cii_suite.py for menus-only + --lab-6k30p-scope
        # Replaces default 2 FF60 steps (when not --no-ff60p) with dmmwb4688 + cp + file + playback
        no_play_cinema = "play_cinema" in plan.disabled_modules
        proxy_step = 0 if "play57proxy" in plan.disabled_modules else 1
        delta = 3 + proxy_step + ((0 if "play2560" in plan.disabled_modules else (2 if no_play_cinema else 4)) - (0 if plan.no_ff60p else 2))
        if plan.wake_heal and "xpan" not in plan.disabled_modules and not plan.af_spot:
            wake_active = True
            delta += 1
        total_steps = max(1, total_steps + delta)
        warnings.append(
            "WARNING: Set Movie -> Proxy Recording = Off before recording Wave 31 6K (5760x2400) "
            "12-Bit 2.40:1 CinemaScope @ 29.97p (V60/V90 SD recommended)."
        )

    if use_force_english:
        total_steps += 1
        warnings.append(
            "INFO: --force-english unlocks all 34 languages & switches active UI to English strictly in volatile RAM (0 NAND/NVRAM)."
        )
    elif use_unlock_lang:
        total_steps += 1
        warnings.append(
            "INFO: --unlock-lang unlocks all 34 Ver. 2.01 UI languages in Setup -> Language strictly in volatile RAM (0 NAND/NVRAM)."
        )

    return {
        "valid": True,
        "mode": plan.mode,
        "family": family,
        "action": action,
        "wake_heal_active": wake_active,
        "cli_args": cli_args,
        "total_steps": total_steps,
        "warnings": warnings,
    }, []


# ---------------------------------------------------------------------------
# Job & Runtime State
# ---------------------------------------------------------------------------

class TooManySubscribersError(Exception):
    """Raised when a running job already has MAX_SSE_SUBSCRIBERS active SSE streams."""


class JobHandle:
    """Abstraction over a running subprocess or test runner so jobs can be cancelled cleanly."""

    def terminate(self) -> None:
        pass


RECOVERY_TOKEN_RESTORED = M.RECOVERY_TOKEN_RESTORED
RECOVERY_TOKEN_UNVERIFIED = M.RECOVERY_TOKEN_UNVERIFIED
RECOVERY_NONCE_RE = M.RECOVERY_NONCE_RE
RECOVERY_RESTORED_LINE_RE = M.RECOVERY_RESTORED_LINE_RE


def _is_recovery_restored_line(line: str, expected_nonce: str | None = None) -> bool:
    return M.is_recovery_restored_line(line, expected_nonce)


def _is_recovery_unverified_line(line: str) -> bool:
    return "recovery_status: unverified" in line.lower()


def has_verified_putback_proof(
    lines: Sequence[str],
    expected_nonce: str | None = None,
) -> bool:
    """Return True ONLY when live put-back emitted exact line-anchored nonce-bound
    `RECOVERY_VERIFIED: RESTORED [nonce=<expected_nonce>]` with ZERO `RECOVERY_STATUS: UNVERIFIED`
    substrings anywhere in the output.
    """
    return M.verify_putback_output_lines(lines, expected_nonce, exit_code=0, cancelled=False)


@dataclass
class JobState:
    job_id: str
    mode: str
    family: str
    action: str
    cli_args: list[str]
    status: str = "running"  # "running" | "succeeded" | "failed" | "cancelled"
    step: int = 0
    total_steps: int = 1
    current_label: str = "Starting..."
    exit_code: int | None = None
    error: str | None = None
    created_at: float = field(default_factory=time.time)
    finished_at: float | None = None
    lines: list[str] = field(default_factory=list)
    warnings: list[str] = field(default_factory=list)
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
    max_subscribers: int = MAX_SSE_SUBSCRIBERS

    def snapshot(self) -> dict[str, Any]:
        with self._lock:
            return {
                "job_id": self.job_id,
                "mode": self.mode,
                "family": self.family,
                "action": self.action,
                "cli_args": list(self.cli_args),
                "status": self.status,
                "step": self.step,
                "total_steps": self.total_steps,
                "current_label": self.current_label,
                "exit_code": self.exit_code,
                "error": self.error,
                "lines": list(self.lines),
                "warnings": list(self.warnings),
                "recovery_status": self.recovery_status,
                "recovery_label": self.recovery_label,
            }

    def has_verified_putback(self) -> bool:
        """Return True ONLY when sticky per-run nonce-bound recovery proof was observed with zero unverified tokens."""
        with self._lock:
            return bool(
                self.recovery_nonce
                and RECOVERY_NONCE_RE.fullmatch(self.recovery_nonce)
                and self._saw_recovery_restored
                and not self._saw_recovery_unverified
            )

    def saw_recovery_unverified(self) -> bool:
        with self._lock:
            return bool(self._saw_recovery_unverified)

    def set_recovery_outcome(
        self,
        recovery_status: str,
        recovery_label: str,
        *,
        error: str | None = None,
    ) -> None:
        with self._lock:
            self.recovery_status = recovery_status
            self.recovery_label = recovery_label
            if error is not None:
                self.error = error

    def subscribe(
        self,
    ) -> tuple[list[tuple[str, dict[str, Any]]], queue.Queue[tuple[str, dict[str, Any]] | None] | None]:
        with self._lock:
            backlog: list[tuple[str, dict[str, Any]]] = [
                ("log", {"line": ln}) for ln in self.lines
            ]
            backlog.append(
                (
                    "progress",
                    {
                        "action": self.action,
                        "step": self.step,
                        "total_steps": self.total_steps,
                        "label": self.current_label,
                        "status": self.status,
                        "recovery_status": self.recovery_status,
                        "recovery_label": self.recovery_label,
                    },
                )
            )
            if self.status != "running":
                backlog.append(
                    (
                        "done",
                        {
                            "action": self.action,
                            "status": self.status,
                            "exit_code": self.exit_code,
                            "error": self.error,
                            "recovery_status": self.recovery_status,
                            "recovery_label": self.recovery_label,
                        },
                    )
                )
                return backlog, None
            if len(self._subscribers) >= self.max_subscribers:
                raise TooManySubscribersError(
                    f"Subscriber limit ({self.max_subscribers}) reached for job {self.job_id}."
                )
            q: queue.Queue[tuple[str, dict[str, Any]] | None] = queue.Queue(maxsize=256)
            self._subscribers.append(q)
            return backlog, q

    def unsubscribe(self, q: queue.Queue[tuple[str, dict[str, Any]] | None]) -> None:
        with self._lock:
            if q in self._subscribers:
                self._subscribers.remove(q)

    def emit_line(self, line: str) -> None:
        upd = M.parse_progress_line(line)
        saw_unverified = _is_recovery_unverified_line(line)
        with self._lock:
            if saw_unverified:
                self._saw_recovery_unverified = True
            if self.recovery_nonce and _is_recovery_restored_line(line, self.recovery_nonce):
                self._saw_recovery_restored = True
            self.lines.append(line)
            if len(self.lines) > MAX_LOG_LINES:
                self.lines = self.lines[-MAX_LOG_LINES:]
            events: list[tuple[str, dict[str, Any]]] = [("log", {"line": line})]
            if upd is not None:
                if upd.total_steps:
                    self.total_steps = upd.total_steps
                if upd.step is not None:
                    self.step = upd.step
                if upd.label:
                    self.current_label = upd.label
                events.append(
                    (
                        "progress",
                        {
                            "action": self.action,
                            "step": self.step,
                            "total_steps": self.total_steps,
                            "label": self.current_label,
                            "status": self.status,
                            "recovery_status": self.recovery_status,
                            "recovery_label": self.recovery_label,
                        },
                    )
                )
            self._fanout_locked(events)

    def finish(self, exit_code: int, error: str | None = None) -> None:
        with self._lock:
            eff_error = error or self.error
            self.exit_code = exit_code
            self.finished_at = time.time()
            if self._cancelled:
                self.status = "cancelled"
                if self.action == "putback":
                    self.recovery_status = "unverified"
                    self.recovery_label = "Recovery unverified"
                    self.current_label = "Cancelled — Recovery unverified."
                else:
                    self.current_label = "Cancelled by client."
                self.error = None
            elif self.action == "putback":
                # Strictly reserve "succeeded" + "Restored" for verified per-run nonce-bound
                # stock readback, confirmed helper absence, and exact match to the applied session.
                if (
                    exit_code == 0
                    and not eff_error
                    and self.recovery_status == "restored"
                    and self.recovery_nonce
                    and RECOVERY_NONCE_RE.fullmatch(self.recovery_nonce)
                    and self._saw_recovery_restored
                    and not self._saw_recovery_unverified
                ):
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
                    self.error = eff_error or (
                        "Recovery unverified — pull camera battery for 10–15 seconds to restore stock."
                    )
                    self.current_label = "Recovery unverified"
            elif exit_code == 0 and not eff_error:
                self.status = "succeeded"
                self.step = self.total_steps
                self.current_label = "Completed cleanly."
                self.error = None
            else:
                self.status = "failed"
                self.error = eff_error or f"Launcher exited with code {exit_code}."
                self.current_label = self.error
            terminal_events: list[tuple[str, dict[str, Any]] | None] = [
                (
                    "progress",
                    {
                        "action": self.action,
                        "step": self.step,
                        "total_steps": self.total_steps,
                        "label": self.current_label,
                        "status": self.status,
                        "recovery_status": self.recovery_status,
                        "recovery_label": self.recovery_label,
                    },
                ),
                (
                    "done",
                    {
                        "action": self.action,
                        "status": self.status,
                        "exit_code": self.exit_code,
                        "error": self.error,
                        "recovery_status": self.recovery_status,
                        "recovery_label": self.recovery_label,
                    },
                ),
                None,
            ]
            for q in list(self._subscribers):
                for item in terminal_events:
                    self._force_put_locked(q, item)
            self._subscribers.clear()

    def request_cancel(self) -> bool:
        with self._lock:
            if self.status != "running":
                return False
            self._cancelled = True
            handle = self._handle
        if handle is not None:
            handle.terminate()
        return True

    def set_handle(self, handle: JobHandle | None) -> None:
        with self._lock:
            self._handle = handle
            should_kill = self._cancelled
        if should_kill and handle is not None:
            handle.terminate()

    @staticmethod
    def _force_put_locked(
        q: queue.Queue[tuple[str, dict[str, Any]] | None],
        item: tuple[str, dict[str, Any]] | None,
    ) -> None:
        """Guarantee delivery of terminal SSE events/sentinel by dropping oldest items if queue is full."""
        try:
            q.put_nowait(item)
            return
        except queue.Full:
            pass
        for _ in range(4):
            try:
                q.get_nowait()
            except queue.Empty:
                break
            try:
                q.put_nowait(item)
                return
            except queue.Full:
                continue

    def _fanout_locked(self, events: Sequence[tuple[str, dict[str, Any]]]) -> None:
        for q in list(self._subscribers):
            for ev in events:
                try:
                    q.put_nowait(ev)
                except queue.Full:
                    pass


class SubprocessJobHandle(JobHandle):
    def __init__(
        self,
        proc: subprocess.Popen[str],
        kill_timeout: float = CANCEL_KILL_TIMEOUT_SEC,
    ) -> None:
        self._proc = proc
        self._kill_timeout = kill_timeout
        self._lock = threading.Lock()
        self._terminating = False

    def terminate(self) -> None:
        with self._lock:
            if self._terminating:
                return
            self._terminating = True
        if self._proc.poll() is not None:
            return
        try:
            self._proc.terminate()
        except OSError:
            return
        try:
            self._proc.wait(timeout=self._kill_timeout)
        except subprocess.TimeoutExpired:
            if self._proc.poll() is None:
                try:
                    self._proc.kill()
                except OSError:
                    pass
        except OSError:
            pass


RunnerFn = Callable[[list[str], JobState], int]
UsbDetectorFn = Callable[[], tuple[list[M.DetectedCamera], str | None]]
LutRunnerFn = Callable[[list[str], str, JobState], int]
ScreenGrabRunnerFn = Callable[[bool, JobState], tuple[int, bytes | None, str | None]]


def _run_subprocess_streaming(
    cmd: list[str],
    cwd: Path,
    job: JobState,
    *,
    timeout_sec: float = DEFAULT_SUBPROCESS_TIMEOUT_SEC,
) -> int:
    env = dict(os.environ)
    env["PYTHONUNBUFFERED"] = "1"
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    if job.recovery_nonce:
        env["A7CII_RECOVERY_NONCE"] = job.recovery_nonce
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
    timed_out = threading.Event()
    eff_timeout = float(timeout_sec)

    def _on_timeout() -> None:
        timed_out.set()
        handle.terminate()

    timer: threading.Timer | None = None
    if eff_timeout > 0:
        timer = threading.Timer(eff_timeout, _on_timeout)
        timer.daemon = True
        timer.start()

    try:
        assert proc.stdout is not None
        try:
            for raw in proc.stdout:
                job.emit_line(raw.rstrip("\r\n"))
        finally:
            proc.stdout.close()
        try:
            wait_budget = CANCEL_KILL_TIMEOUT_SEC if timed_out.is_set() else max(1.0, eff_timeout)
            rc = proc.wait(timeout=wait_budget)
        except subprocess.TimeoutExpired:
            timed_out.set()
            handle.terminate()
            try:
                rc = proc.wait(timeout=CANCEL_KILL_TIMEOUT_SEC)
            except subprocess.TimeoutExpired:
                rc = 124
    finally:
        if timer is not None:
            timer.cancel()
        job.set_handle(None)

    if timed_out.is_set():
        job.emit_line(f"FAIL  Subprocess timed out after {eff_timeout:.1f}s and was terminated.")
        if job.action == "putback":
            job.emit_line(
                f"{RECOVERY_TOKEN_UNVERIFIED} (live put-back timed out after {eff_timeout:.1f}s)"
            )
        with job._lock:
            if not job._cancelled:
                job.error = f"Subprocess timed out after {eff_timeout:.1f}s."
        return 124
    return int(rc)


def make_subprocess_runner(
    suite_script: Path | None,
    *,
    timeout_sec: float = DEFAULT_SUBPROCESS_TIMEOUT_SEC,
) -> RunnerFn:
    """Default runner: launches tools/apply_a7cii_suite.py with shell=False and allowlisted argv."""

    def run(cli_args: list[str], job: JobState) -> int:
        if suite_script is None or _is_symlink_or_junction(suite_script) or not suite_script.is_file():
            job.emit_line("FAIL  Suite launcher script is not present on this bridge host.")
            return 1
        cmd = [sys.executable, "-B", str(suite_script), *cli_args]
        return _run_subprocess_streaming(
            cmd,
            cwd=suite_script.parent.parent,
            job=job,
            timeout_sec=timeout_sec,
        )

    return run


class BridgeRuntime:
    """Thread-safe controller holding session token, job registry, remote tools, and USB detector."""

    def __init__(
        self,
        token: str | None = None,
        suite_script: Path | None = None,
        runner: RunnerFn | None = None,
        usb_detector: UsbDetectorFn | None = None,
        lan_enabled: bool = False,
        max_job_history: int = MAX_JOB_HISTORY,
        max_sse_subscribers: int = MAX_SSE_SUBSCRIBERS,
        auth_fail_max: int = AUTH_FAIL_MAX_ATTEMPTS,
        auth_global_fail_max: int | None = None,
        auth_window_sec: float = AUTH_FAIL_WINDOW_SEC,
        auth_lockout_sec: float = AUTH_LOCKOUT_SEC,
        profile_path: Path | None = None,
        sd_root: Path | None = None,
        auto_restore_enabled: bool = False,
        auto_restore_cooldown: float = 60.0,
        auto_restore_usb_probe: Any | None = None,
        auto_restore_executor: Any | None = None,
        static_dir: Path | None = None,
        luts_dir: Path | None = None,
        vitals_dir: Path | None = None,
        lut_runner: LutRunnerFn | None = None,
        screen_grab_runner: ScreenGrabRunnerFn | None = None,
        last_applied_suite_path: Path | None = None,
        subprocess_timeout_sec: float = DEFAULT_SUBPROCESS_TIMEOUT_SEC,
    ) -> None:
        self.token = token or secrets.token_urlsafe(32)
        self.suite_script: Path | None = (
            suite_script if suite_script is not None else resolve_suite_script(HERE)
        )
        self.subprocess_timeout_sec = max(0.05, float(subprocess_timeout_sec))
        self._is_default_runner = runner is None
        self.runner = runner or make_subprocess_runner(
            self.suite_script,
            timeout_sec=self.subprocess_timeout_sec,
        )
        self.usb_detector = usb_detector or M.detect_usb_cameras
        self.lan_enabled = bool(lan_enabled)
        self.max_job_history = max(1, int(max_job_history))
        self.max_sse_subscribers = max(1, int(max_sse_subscribers))
        self.auth_fail_max = max(1, int(auth_fail_max))
        self.auth_global_fail_max = (
            max(1, int(auth_global_fail_max))
            if auth_global_fail_max is not None
            else max(AUTH_GLOBAL_FAIL_MAX, self.auth_fail_max * 10)
        )
        self.auth_window_sec = float(auth_window_sec)
        self.auth_lockout_sec = float(auth_lockout_sec)

        self.static_dir = Path(static_dir) if static_dir is not None else STATIC_DIR
        self.luts_dir = _resolve_luts_dir(self.suite_script, luts_dir)
        self.vitals_dir = Path(vitals_dir) if vitals_dir is not None else None
        self.last_applied_suite_path = Path(last_applied_suite_path) if last_applied_suite_path is not None else None
        self.mlut_pusher = _resolve_tool_script(self.suite_script, "push_mlut_cube.py")
        self.screen_grabber = _resolve_tool_script(self.suite_script, "grab_camera_screen.py")
        self.lut_runner = lut_runner
        self.screen_grab_runner = screen_grab_runner

        self._lock = threading.Lock()
        self._jobs: dict[str, JobState] = {}
        self._active_job_id: str | None = None
        self._auto_restore_usb_active: bool = False
        self._auto_restore_usb_owner_tid: int | None = None
        self._auto_restore_usb_depth: int = 0
        self._auth_failures: dict[str, list[float]] = {}
        self._auth_locked_until: dict[str, float] = {}
        self._global_auth_failures: list[float] = []
        self._global_auth_locked_until: float = 0.0

        self.profile_path = (
            Path(profile_path)
            if profile_path is not None
            else (S.default_host_profile_path() if S is not None else Path.home() / ".a7cii-cinema-lab" / "profile.json")
        )
        self.slate_path = self.profile_path.parent / "remote_slate.json"
        self.sd_root = Path(sd_root) if sd_root is not None else None

        self._latest_png: bytes = render_standby_monitor_png()
        self._latest_png_meta: dict[str, Any] = {
            "available": True,
            "source": "standby_preview",
            "width": 640,
            "height": 480,
            "captured_at": _utc_now_iso(),
            "note": "Standby 640x480 viewfinder preview (tap Grab Frame for live camera capture).",
        }
        self._slate: dict[str, Any] = self._load_initial_slate()

        self._auto_restore_stop = threading.Event()
        self._auto_restore_thread: threading.Thread | None = None
        self.watcher = None
        if S is not None:
            def _load_profile() -> dict[str, Any]:
                if self.sd_root is not None and not _is_symlink_or_junction(self.sd_root) and self.sd_root.is_dir():
                    try:
                        return S.sync_profiles(self.sd_root, self.profile_path)["profile"]
                    except S.ProfileError:
                        pass
                return S.load_profile_file(self.profile_path)

            raw_executor = auto_restore_executor or S.make_default_suite_executor(self.suite_script)

            def _synchronized_auto_restore_executor(cli_args: list[str]) -> tuple[int, str]:
                if not self.acquire_auto_restore_usb():
                    return 1, "Bridge USB session is busy with an active HTTP job."
                try:
                    return raw_executor(cli_args)
                finally:
                    self.release_auto_restore_usb()

            watcher_kwargs: dict[str, Any] = {
                "profile_loader": _load_profile,
                "suite_executor": _synchronized_auto_restore_executor,
                "usb_probe": auto_restore_usb_probe or S.detect_sony_usb_devices,
                "busy_check": self.has_active_job,
                "settle_sec": 1.5,
                "disconnect_debounce_sec": 2.0,
                "cooldown_sec": max(5.0, float(auto_restore_cooldown)),
                "enabled": bool(auto_restore_enabled),
            }
            watcher_params = inspect.signature(S.AutoRestoreWatcher.__init__).parameters
            if "session_acquire" in watcher_params and "session_release" in watcher_params:
                watcher_kwargs["session_acquire"] = self.acquire_auto_restore_usb
                watcher_kwargs["session_release"] = self.release_auto_restore_usb

            self.watcher = S.AutoRestoreWatcher(**watcher_kwargs)

    def _load_initial_slate(self) -> dict[str, Any]:
        default_slate = {
            "roll": "A001",
            "scene": "01",
            "take": "01",
            "lens": "35mm T1.5",
            "updated_utc": _utc_now_iso(),
        }
        if (
            not _is_symlink_or_junction(self.slate_path.parent)
            and not _is_symlink_or_junction(self.slate_path)
            and self.slate_path.is_file()
        ):
            try:
                raw_bytes = _safe_read_bounded_bytes(self.slate_path, MAX_BODY_BYTES)
                raw = json.loads(raw_bytes.decode("utf-8")) if raw_bytes is not None else None
                if isinstance(raw, dict):
                    return {
                        "roll": _sanitize_ascii_field(raw.get("roll"), 16, "A001"),
                        "scene": _sanitize_ascii_field(raw.get("scene"), 16, "01"),
                        "take": _sanitize_ascii_field(raw.get("take"), 16, "01"),
                        "lens": _sanitize_ascii_field(raw.get("lens"), 48, "35mm T1.5"),
                        "updated_utc": _sanitize_ascii_field(raw.get("updated_utc"), 32, _utc_now_iso()),
                    }
            except (OSError, UnicodeDecodeError, json.JSONDecodeError):
                pass
        return default_slate

    def acquire_auto_restore_usb(self) -> bool:
        """Atomically claim exclusive USB ownership for AutoRestoreWatcher (reentrant on same thread)."""
        tid = threading.get_ident()
        with self._lock:
            active_id = self._active_job_id
            active_job = self._jobs.get(active_id) if active_id else None
            if active_job is not None and active_job.status == "running":
                return False
            if self._auto_restore_usb_active:
                if self._auto_restore_usb_owner_tid == tid:
                    self._auto_restore_usb_depth += 1
                    return True
                return False
            self._auto_restore_usb_active = True
            self._auto_restore_usb_owner_tid = tid
            self._auto_restore_usb_depth = 1
            return True

    def release_auto_restore_usb(self) -> None:
        """Release exclusive USB ownership held by AutoRestoreWatcher."""
        tid = threading.get_ident()
        with self._lock:
            if not self._auto_restore_usb_active:
                return
            if self._auto_restore_usb_owner_tid not in (None, tid):
                return
            self._auto_restore_usb_depth -= 1
            if self._auto_restore_usb_depth <= 0:
                self._auto_restore_usb_active = False
                self._auto_restore_usb_owner_tid = None
                self._auto_restore_usb_depth = 0

    def has_active_job(self) -> bool:
        with self._lock:
            if self._auto_restore_usb_active:
                return True
            active_id = self._active_job_id
            active_job = self._jobs.get(active_id) if active_id else None
            return bool(active_job is not None and active_job.status == "running")

    def start_auto_restore_loop(self, poll_interval: float = 1.0) -> None:
        if self.watcher is None:
            return
        with self._lock:
            if self._auto_restore_thread is not None and self._auto_restore_thread.is_alive():
                return
            self._auto_restore_stop.clear()

            def _loop() -> None:
                while not self._auto_restore_stop.is_set():
                    try:
                        if self.watcher is not None and self.watcher.enabled:
                            self.watcher.poll_once()
                    except Exception:
                        pass
                    self._auto_restore_stop.wait(max(0.1, float(poll_interval)))

            thr = threading.Thread(target=_loop, name="a7cii-auto-restore", daemon=True)
            self._auto_restore_thread = thr
            thr.start()

    def stop_auto_restore_loop(self) -> None:
        self._auto_restore_stop.set()
        thr = self._auto_restore_thread
        if thr is not None and thr.is_alive():
            thr.join(timeout=2.0)

    def auto_restore_status(self) -> dict[str, Any]:
        if self.watcher is None:
            return {
                "available": False,
                "enabled": False,
                "watching": False,
                "state": "unavailable",
                "volatile_ram_only": True,
                "nand_writes": 0,
                "nvram_writes": 0,
            }
        snap = self.watcher.status_snapshot()
        snap["available"] = True
        snap["watching"] = bool(self.watcher.enabled)
        snap["profile_saved"] = self.profile_path.is_file()
        return snap

    def configure_auto_restore(self, body: dict[str, Any], start_loop: bool = False) -> tuple[int, dict[str, Any]]:
        if self.watcher is None:
            return HTTPStatus.SERVICE_UNAVAILABLE, {"error": "Auto-restore module is unavailable on this bridge."}
        allowed = {"enabled", "cooldown_sec"}
        extra = sorted(str(k) for k in body.keys() if k not in allowed)
        if extra:
            return HTTPStatus.BAD_REQUEST, {"error": f"Unexpected field(s): {', '.join(extra)}."}
        if "enabled" in body:
            if not isinstance(body["enabled"], bool):
                return HTTPStatus.BAD_REQUEST, {"error": "Field 'enabled' must be a boolean."}
            self.watcher.enabled = body["enabled"]
            if start_loop and body["enabled"]:
                self.start_auto_restore_loop(poll_interval=1.0)
        if "cooldown_sec" in body:
            cd = body["cooldown_sec"]
            if not isinstance(cd, (int, float)) or isinstance(cd, bool) or not math.isfinite(float(cd)) or cd < 5 or cd > 3600:
                return HTTPStatus.BAD_REQUEST, {"error": "Field 'cooldown_sec' must be a number in 5..3600."}
            self.watcher.cooldown_sec = float(cd)
        return HTTPStatus.OK, self.auto_restore_status()

    def get_profile_payload(self) -> tuple[int, dict[str, Any]]:
        if S is None:
            return HTTPStatus.SERVICE_UNAVAILABLE, {"error": "Profile sync module is unavailable on this bridge."}
        if not self.profile_path.is_file():
            return HTTPStatus.NOT_FOUND, {"error": "No saved Cinema Lab profile found yet."}
        try:
            prof = S.load_profile_file(self.profile_path)
        except S.ProfileError:
            return HTTPStatus.BAD_REQUEST, {"error": "Saved profile failed integrity or schema verification."}
        return HTTPStatus.OK, {"profile": prof, "volatile_ram_only": True, "nand_writes": 0, "nvram_writes": 0}

    def save_profile_payload(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        if S is None:
            return HTTPStatus.SERVICE_UNAVAILABLE, {"error": "Profile sync module is unavailable on this bridge."}
        allowed = {"profile_name", "preset", "suite_config", "cinema_lab_preferences"}
        extra = sorted(str(k) for k in body.keys() if k not in allowed)
        if extra:
            return HTTPStatus.BAD_REQUEST, {"error": f"Unexpected field(s): {', '.join(extra)}."}
        profile_name = body.get("profile_name", "default")
        preset = body.get("preset", "flagship")
        suite_cfg = body.get("suite_config")
        clab_prefs = body.get("cinema_lab_preferences")
        if suite_cfg is not None and not isinstance(suite_cfg, dict):
            return HTTPStatus.BAD_REQUEST, {"error": "Field 'suite_config' must be a JSON object."}
        if clab_prefs is not None and not isinstance(clab_prefs, dict):
            return HTTPStatus.BAD_REQUEST, {"error": "Field 'cinema_lab_preferences' must be a JSON object."}
        try:
            prof = S.build_profile(
                profile_name=profile_name,
                preset=preset,
                suite_overrides=suite_cfg,
                cinema_lab_preferences=clab_prefs,
            )
            S.save_profile_file(self.profile_path, prof)
            sd_synced = False
            if self.sd_root is not None and self.sd_root.is_dir():
                sd_p = S.resolve_sd_profile_path(self.sd_root)
                S.save_profile_file(sd_p, prof)
                sd_synced = True
        except S.ProfileError as exc:
            msg = str(exc)
            if "/" in msg or "\\" in msg:
                msg = "Invalid profile or SD root configuration."
            return HTTPStatus.BAD_REQUEST, {"error": msg}
        return HTTPStatus.OK, {
            "saved": True,
            "sd_synced": sd_synced,
            "profile": prof,
            "volatile_ram_only": True,
            "nand_writes": 0,
            "nvram_writes": 0,
        }

    def verify_bearer(self, auth_header: str | None) -> bool:
        if not auth_header or not auth_header.startswith("Bearer "):
            return False
        supplied = auth_header[len("Bearer "):].strip()
        if not supplied:
            return False
        return hmac.compare_digest(supplied, self.token)

    def verify_token_headers(self, auth_header: str | None, x_bridge_token: str | None) -> bool:
        """Accept either `Authorization: Bearer <token>` or `X-Bridge-Token: <token>`."""
        if self.verify_bearer(auth_header):
            return True
        if x_bridge_token:
            supplied = x_bridge_token.strip()
            if supplied and hmac.compare_digest(supplied, self.token):
                return True
        return False

    def _sweep_auth_state_locked(self, t: float) -> None:
        cutoff = t - self.auth_window_sec
        expired_locks = [ip for ip, until in self._auth_locked_until.items() if until <= t]
        for ip in expired_locks:
            self._auth_locked_until.pop(ip, None)
        stale_fail_ips: list[str] = []
        for ip, stamps in self._auth_failures.items():
            fresh = [ts for ts in stamps if ts >= cutoff]
            if fresh:
                self._auth_failures[ip] = fresh
            else:
                stale_fail_ips.append(ip)
        for ip in stale_fail_ips:
            self._auth_failures.pop(ip, None)
        if self._global_auth_locked_until <= t:
            self._global_auth_locked_until = 0.0
        self._global_auth_failures = [ts for ts in self._global_auth_failures if ts >= cutoff]

    def is_auth_throttled(self, client_ip: str, now: float | None = None) -> float:
        """Per-IP + global LAN failed-auth backoff for --lan / --bind 0.0.0.0 mode."""
        if not self.lan_enabled:
            return 0.0
        t = time.monotonic() if now is None else now
        with self._lock:
            self._sweep_auth_state_locked(t)
            per_ip_rem = max(0.0, self._auth_locked_until.get(client_ip, 0.0) - t)
            global_rem = max(0.0, self._global_auth_locked_until - t)
            return max(per_ip_rem, global_rem)

    def record_auth_failure(self, client_ip: str, now: float | None = None) -> None:
        if not self.lan_enabled:
            return
        t = time.monotonic() if now is None else now
        cutoff = t - self.auth_window_sec
        with self._lock:
            self._sweep_auth_state_locked(t)
            if client_ip not in self._auth_failures and len(self._auth_failures) >= AUTH_TRACKED_IPS_MAX:
                oldest_ip = next(iter(self._auth_failures))
                self._auth_failures.pop(oldest_ip, None)
            attempts = [ts for ts in self._auth_failures.get(client_ip, []) if ts >= cutoff]
            attempts.append(t)
            if len(attempts) >= self.auth_fail_max:
                if client_ip not in self._auth_locked_until and len(self._auth_locked_until) >= AUTH_TRACKED_IPS_MAX:
                    earliest_ip = min(self._auth_locked_until, key=lambda k: self._auth_locked_until[k])
                    self._auth_locked_until.pop(earliest_ip, None)
                self._auth_locked_until[client_ip] = t + self.auth_lockout_sec
                self._auth_failures.pop(client_ip, None)
            else:
                self._auth_failures[client_ip] = attempts

            self._global_auth_failures.append(t)
            if len(self._global_auth_failures) >= self.auth_global_fail_max:
                self._global_auth_locked_until = max(self._global_auth_locked_until, t + self.auth_lockout_sec)
                self._global_auth_failures.clear()

    def clear_auth_failures(self, client_ip: str) -> None:
        if not self.lan_enabled:
            return
        with self._lock:
            self._auth_failures.pop(client_ip, None)
            self._auth_locked_until.pop(client_ip, None)

    def _prune_jobs_locked(self) -> None:
        finished_ids = [
            jid for jid, j in self._jobs.items()
            if jid != self._active_job_id and j.status != "running"
        ]
        overflow = len(finished_ids) - self.max_job_history
        if overflow > 0:
            for jid in finished_ids[:overflow]:
                self._jobs.pop(jid, None)

    def _spawn_exclusive_job(
        self,
        *,
        mode: str,
        family: str,
        action: str,
        cli_args: list[str],
        total_steps: int,
        warnings: list[str],
        worker_fn: Callable[[JobState], int],
        recovery_nonce: str | None = None,
    ) -> tuple[int, dict[str, Any]]:
        with self._lock:
            if self._auto_restore_usb_active:
                return HTTPStatus.CONFLICT, {
                    "error": "Auto-restore USB session is currently running on this bridge.",
                    "active_job_id": None,
                }
            if self._active_job_id is not None:
                prev = self._jobs.get(self._active_job_id)
                if prev is not None and prev.status == "running":
                    return HTTPStatus.CONFLICT, {
                        "error": "Another job is already running on this bridge.",
                        "active_job_id": prev.job_id,
                    }

            job_id = secrets.token_hex(8)
            job = JobState(
                job_id=job_id,
                mode=mode,
                family=family,
                action=action,
                cli_args=list(cli_args),
                total_steps=max(1, total_steps),
                warnings=list(warnings),
                recovery_nonce=recovery_nonce,
                max_subscribers=self.max_sse_subscribers,
            )
            self._jobs[job_id] = job
            self._active_job_id = job_id
            self._prune_jobs_locked()

        def worker() -> None:
            try:
                code = worker_fn(job)
                job.finish(int(code))
            except Exception as exc:
                job.emit_line(f"FAIL  Bridge worker error ({type(exc).__name__}).")
                job.finish(1, error=f"Worker error: {type(exc).__name__}")
            finally:
                with self._lock:
                    if self._active_job_id == job_id:
                        self._active_job_id = None
                    self._prune_jobs_locked()

        initial_snap = job.snapshot()
        threading.Thread(target=worker, daemon=True).start()
        return HTTPStatus.ACCEPTED, initial_snap

    def status_payload(self) -> dict[str, Any]:
        cams, usb_err = self.usb_detector()
        with self._lock:
            active_id = self._active_job_id
            active_job = self._jobs.get(active_id) if active_id else None
        return {
            "bridge_version": BRIDGE_VERSION,
            "suite_version": SUITE_VERSION,
            "target_model": TARGET_MODEL,
            "target_firmware": TARGET_FIRMWARE,
            "platform": sys.platform,
            "lan_enabled": self.lan_enabled,
            "remote_ui_enabled": True,
            "suite_available": bool(self.suite_script and self.suite_script.is_file()),
            "mlut_available": bool(self.mlut_pusher and self.mlut_pusher.is_file()),
            "screen_grab_available": bool(self.screen_grabber and self.screen_grabber.is_file()),
            "cameras": [c.to_dict() for c in cams],
            "usb_error": usb_err,
            "active_job_id": active_id if (active_job and active_job.status == "running") else None,
            "active_job_action": active_job.action if (active_job and active_job.status == "running") else None,
            "auto_restore_enabled": bool(self.watcher.enabled) if self.watcher is not None else False,
            "volatile_ram_only": True,
            "nand_writes": 0,
            "nvram_writes": 0,
        }

    def plan_preview(self, payload: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        """Validate-only dry plan (no job, no subprocess). Supports v30.0 & v31.0 flags."""
        parsed, errors = _parse_and_build_v31_plan(payload)
        if errors or parsed is None:
            return HTTPStatus.BAD_REQUEST, {"valid": False, "error": "Invalid plan.", "details": errors, "warnings": []}
        return HTTPStatus.OK, parsed

    def start_job(self, payload: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        parsed, errors = _parse_and_build_v31_plan(payload)
        if errors or parsed is None:
            return HTTPStatus.BAD_REQUEST, {"error": "Invalid job request.", "details": errors}
        if parsed["action"] in ("putback", "putback-selftest"):
            return HTTPStatus.BAD_REQUEST, {
                "error": "Use POST /api/remote/putback for Safe Put-Back jobs.",
                "details": ["Put-Back jobs require /api/remote/putback nonce-bound verification."],
            }

        cli_args = list(parsed["cli_args"])
        return self._spawn_exclusive_job(
            mode=parsed["mode"],
            family=parsed["family"],
            action=parsed["action"],
            cli_args=cli_args,
            total_steps=parsed["total_steps"],
            warnings=parsed["warnings"],
            worker_fn=lambda job: self.runner(list(cli_args), job),
        )

    def get_job(self, job_id: str) -> JobState | None:
        if not JOB_ID_RE.fullmatch(job_id):
            return None
        with self._lock:
            return self._jobs.get(job_id)

    # ── Wave 31 Wireless Director's Remote Endpoints ───────────────────────

    def remote_presets_payload(self) -> dict[str, Any]:
        enriched: list[dict[str, Any]] = []
        for preset in REMOTE_PRESETS:
            plan_copy = dict(preset["plan"])
            plan_copy["action"] = "go"
            preview, _ = _parse_and_build_v31_plan(plan_copy)
            enriched.append({
                "id": preset["id"],
                "label": preset["label"],
                "badge": preset["badge"],
                "summary": preset["summary"],
                "plan": dict(preset["plan"]),
                "cli_preview": preview["cli_args"] if preview else list(preset["cli_preview"]),
                "total_steps": preview["total_steps"] if preview else 1,
                "wake_heal_active": preview["wake_heal_active"] if preview else False,
            })

        return {
            "bridge_version": BRIDGE_VERSION,
            "suite_version": SUITE_VERSION,
            "target_model": TARGET_MODEL,
            "target_firmware": TARGET_FIRMWARE,
            "volatile_ram_only": True,
            "nand_writes": 0,
            "nvram_writes": 0,
            "presets": enriched,
            "supported_flags": list(V31_SUPPORTED_FLAGS),
            "v31_modules": [dict(m) for m in V31_EXTRA_MODULES],
        }

    def remote_luts_payload(self) -> dict[str, Any]:
        def _serialize(items: Sequence[dict[str, str]]) -> list[dict[str, Any]]:
            out: list[dict[str, Any]] = []
            for item in items:
                fpath = (self.luts_dir / item["filename"]) if self.luts_dir is not None else None
                exists = bool(fpath is not None and fpath.is_file() and not fpath.is_symlink())
                out.append({
                    "id": item["id"],
                    "label": item["label"],
                    "category": item["category"],
                    "filename": item["filename"],
                    "input_space": item["input_space"],
                    "tone": item["tone"],
                    "available": exists,
                    "size_bytes": fpath.stat().st_size if exists and fpath is not None else 0,
                })
            return out

        return {
            "bridge_version": BRIDGE_VERSION,
            "suite_version": SUITE_VERSION,
            "spectral_count": len(SPECTRAL_CINEMA_LUTS),
            "slots": list(range(1, 17)),
            "max_upload_bytes": MAX_LUT_BODY_BYTES,
            "volatile_ram_only": True,
            "nand_writes": 0,
            "luts": _serialize(SPECTRAL_CINEMA_LUTS),
            "utility_luts": _serialize(UTILITY_EXPOSURE_LUTS),
        }

    def start_remote_lut_push(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        allowed = {"lut_id", "cube_text", "filename", "slot", "name", "go", "disp_lut", "usb_send"}
        extra = sorted(str(k) for k in body.keys() if k not in allowed)
        if extra:
            return HTTPStatus.BAD_REQUEST, {"error": f"Unexpected field(s): {', '.join(extra)}."}

        slot = body.get("slot", 1)
        if isinstance(slot, bool) or not isinstance(slot, int) or not (1 <= slot <= 16):
            return HTTPStatus.BAD_REQUEST, {"error": "Field 'slot' must be an integer between 1 and 16."}

        go_activate = body.get("go", True)
        disp_lut = body.get("disp_lut", True)
        usb_send = body.get("usb_send", False)
        for fname, fval in (("go", go_activate), ("disp_lut", disp_lut), ("usb_send", usb_send)):
            if not isinstance(fval, bool):
                return HTTPStatus.BAD_REQUEST, {"error": f"Field '{fname}' must be a boolean."}

        lut_id = body.get("lut_id")
        cube_text = body.get("cube_text")
        if bool(lut_id) == bool(cube_text):
            return HTTPStatus.BAD_REQUEST, {"error": "Provide exactly one of 'lut_id' or 'cube_text'."}

        raw_name = body.get("name")
        if raw_name is not None and not isinstance(raw_name, str):
            return HTTPStatus.BAD_REQUEST, {"error": "Field 'name' must be a string."}

        source_cube_text: str
        safe_filename: str
        display_name: str

        if lut_id is not None:
            if not isinstance(lut_id, str) or lut_id not in ALL_STOCK_LUTS_BY_ID:
                return HTTPStatus.BAD_REQUEST, {"error": "Unknown stock 'lut_id'."}
            spec = ALL_STOCK_LUTS_BY_ID[lut_id]
            safe_filename = spec["filename"]
            if self.luts_dir is None:
                return HTTPStatus.SERVICE_UNAVAILABLE, {"error": "Stock LUT directory is unavailable on this bridge."}
            luts_root = self.luts_dir.resolve()
            cand = self.luts_dir / safe_filename
            if cand.is_symlink() or not cand.is_file():
                return HTTPStatus.NOT_FOUND, {"error": f"Stock LUT '{lut_id}' is not present on this bridge."}
            resolved = cand.resolve(strict=True)
            if not resolved.is_relative_to(luts_root):
                return HTTPStatus.FORBIDDEN, {"error": "Invalid stock LUT path."}
            raw_bytes = resolved.read_bytes()
            if len(raw_bytes) > MAX_LUT_BODY_BYTES:
                return HTTPStatus.REQUEST_ENTITY_TOO_LARGE, {"error": "Stock LUT exceeds 2 MB limit."}
            source_cube_text = raw_bytes.decode("utf-8", errors="strict")
            display_name = _sanitize_lut_name(raw_name or spec["label"])
        else:
            if not isinstance(cube_text, str):
                return HTTPStatus.BAD_REQUEST, {"error": "Field 'cube_text' must be a UTF-8 string."}
            if len(cube_text.encode("utf-8", errors="replace")) > MAX_LUT_BODY_BYTES:
                return HTTPStatus.REQUEST_ENTITY_TOO_LARGE, {"error": "Uploaded .cube file exceeds 2 MB limit."}
            raw_fn = body.get("filename")
            if raw_fn is not None and not isinstance(raw_fn, str):
                return HTTPStatus.BAD_REQUEST, {"error": "Field 'filename' must be a string."}
            safe_filename = Path(raw_fn or "upload.cube").name
            if not safe_filename.lower().endswith(".cube"):
                safe_filename = f"{Path(safe_filename).stem or 'upload'}.cube"
            insp = inspect_cube_text(cube_text, filename=safe_filename)
            if not insp.get("valid"):
                return HTTPStatus.BAD_REQUEST, {"error": str(insp.get("error") or "Invalid .cube file.")}
            source_cube_text = cube_text
            display_name = _sanitize_lut_name(raw_name or str(insp["suggested_name"]))

        cli_preview = [
            "push_mlut_cube.py",
            "--cube",
            safe_filename,
            "--slot",
            str(slot),
            f"--name={display_name}",
        ]
        if go_activate:
            cli_preview.append("--go")
        if not disp_lut:
            cli_preview.append("--no-disp-lut")
        if usb_send:
            cli_preview.extend(["--usb-send", "--firmware-shown", TARGET_FIRMWARE])
        else:
            cli_preview.append("--dry-run")

        def worker(job: JobState) -> int:
            if self.lut_runner is not None:
                return self.lut_runner(list(cli_preview), source_cube_text, job)
            if self.mlut_pusher is None or not self.mlut_pusher.is_file():
                if usb_send:
                    job.emit_line("FAIL  push_mlut_cube.py is not present on this bridge host.")
                    return 1
                job.emit_line(f"Step 1 of 2: Validated '{display_name}' ({safe_filename}) -> RAM Slot {slot:02d}")
                job.emit_line("Step 2 of 2: Dry-run verified (0 USB, 0 /usr/data/lut flash writes).")
                job.emit_line("ALL 2 STEPS PASSED ONE-SESSION SELFTEST (no USB touched).")
                return 0
            with tempfile.TemporaryDirectory(prefix="a7cii_remote_lut_") as td:
                tmp_cube = Path(td) / "upload.cube"
                tmp_cube.write_text(source_cube_text, encoding="utf-8")
                cmd = [
                    sys.executable,
                    "-B",
                    str(self.mlut_pusher),
                    "--cube",
                    str(tmp_cube),
                    "--slot",
                    str(slot),
                    f"--name={display_name}",
                ]
                if go_activate:
                    cmd.append("--go")
                if not disp_lut:
                    cmd.append("--no-disp-lut")
                if usb_send:
                    cmd.extend(["--usb-send", "--firmware-shown", TARGET_FIRMWARE])
                else:
                    cmd.append("--dry-run")
                return _run_subprocess_streaming(
                    cmd,
                    cwd=self.mlut_pusher.parent,
                    job=job,
                    timeout_sec=self.subprocess_timeout_sec,
                )

        return self._spawn_exclusive_job(
            mode="mlut",
            family="RAM",
            action="lut-push" if usb_send else "lut-dry-run",
            cli_args=cli_preview,
            total_steps=2,
            warnings=[],
            worker_fn=worker,
        )

    def _effective_vitals_dir(self) -> tuple[Path, Path] | None:
        if self.vitals_dir is not None:
            if not _is_symlink_or_junction(self.vitals_dir) and self.vitals_dir.is_dir():
                return self.vitals_dir, self.vitals_dir
            return None
        if self.sd_root is not None:
            cand = self.sd_root / "PRIVATE" / "CINEMALAB"
            if (
                not _has_symlink_between(cand, self.sd_root)
                and cand.is_relative_to(self.sd_root)
                and cand.is_dir()
            ):
                try:
                    if cand.resolve(strict=True).is_relative_to(self.sd_root.resolve(strict=True)):
                        return cand, self.sd_root
                except OSError:
                    return None
        return None

    def remote_vitals_payload(self) -> dict[str, Any]:
        """Read latest sanitized VITALS_REPORT.JSON & THERMAL_LOG.CSV (0 PII, 0 host paths)."""
        resolved_pair = self._effective_vitals_dir()
        if resolved_pair is None:
            return {
                "status": "standby",
                "available": False,
                "camera": TARGET_MODEL,
                "firmware": TARGET_FIRMWARE,
                "privacy_redacted": True,
                "volatile_ram_only": True,
                "summary": None,
                "history": [],
                "note": "No VITALS_REPORT.JSON or THERMAL_LOG.CSV detected yet (mount SD with --sd-root or pass --vitals-dir).",
            }
        vdir, containment_root = resolved_pair

        summary: dict[str, Any] = {}
        history: list[dict[str, Any]] = []
        try:
            vroot = containment_root.resolve(strict=True)
        except OSError:
            vroot = vdir.resolve()

        report_path = vdir / "VITALS_REPORT.JSON"
        if (
            not _has_symlink_between(report_path, containment_root)
            and report_path.is_relative_to(containment_root)
            and report_path.is_file()
        ):
            try:
                resolved = report_path.resolve(strict=True)
                if resolved.is_relative_to(vroot):
                    raw_report = _safe_read_bounded_bytes(resolved, MAX_VITALS_FILE_BYTES)
                    parsed = json.loads(raw_report.decode("utf-8")) if raw_report is not None else None
                    if isinstance(parsed, dict):
                        int_keys = (
                            "samples", "duration_s", "shield_triggers",
                            "batt_start_mv", "batt_end_mv", "batt_drop_mv", "batt_pct",
                            "sd_free_mb", "bitrate_mbps", "est_rec_min",
                            "last_roll_deg10", "last_pitch_deg10",
                        )
                        float_keys = (
                            "peak_temp_c", "min_temp_c", "avg_temp_c",
                            "shield_engage_c", "shield_release_c",
                        )
                        for k in int_keys:
                            v = parsed.get(k)
                            if isinstance(v, int) and not isinstance(v, bool):
                                summary[k] = v
                        for k in float_keys:
                            v = parsed.get(k)
                            if isinstance(v, (int, float)) and not isinstance(v, bool) and math.isfinite(float(v)):
                                summary[k] = round(float(v), 1)
                        if isinstance(parsed.get("shield_active"), bool):
                            summary["shield_active"] = parsed["shield_active"]
                        if isinstance(parsed.get("schema"), str) and re.fullmatch(r"[A-Za-z0-9._-]{1,32}", parsed["schema"]):
                            summary["schema"] = parsed["schema"]
            except (OSError, UnicodeDecodeError, json.JSONDecodeError, ValueError):
                pass

        csv_path = vdir / "THERMAL_LOG.CSV"
        if (
            not _has_symlink_between(csv_path, containment_root)
            and csv_path.is_relative_to(containment_root)
            and csv_path.is_file()
        ):
            try:
                resolved = csv_path.resolve(strict=True)
                if resolved.is_relative_to(vroot):
                    raw_csv = _safe_read_bounded_bytes(resolved, MAX_VITALS_FILE_BYTES)
                    if raw_csv is not None:
                        text = raw_csv.decode("utf-8", errors="replace")
                        reader = csv.DictReader(io.StringIO(text))
                        rows: list[dict[str, Any]] = []
                        for row in reader:
                            if not isinstance(row, dict):
                                continue
                            try:
                                entry = {
                                    "elapsed_s": int(row["elapsed_s"]),
                                    "temp_c": round(float(row["temp_c"]), 1),
                                    "trend_dc_min": int(row["trend_dc_min"]),
                                    "batt_mv": int(row["batt_mv"]),
                                    "batt_pct": int(row["batt_pct"]),
                                    "sd_free_mb": int(row["sd_free_mb"]),
                                    "est_rec_min": int(row["est_rec_min"]),
                                    "roll_deg10": int(row["roll_deg10"]),
                                    "pitch_deg10": int(row["pitch_deg10"]),
                                    "shield_active": bool(int(row["shield_active"])),
                                }
                                if math.isfinite(entry["temp_c"]):
                                    rows.append(entry)
                            except (KeyError, ValueError, TypeError):
                                continue
                        history = rows[-20:]
                        if rows:
                            latest = rows[-1]
                            summary.setdefault("temp_c", latest["temp_c"])
                            summary["current_temp_c"] = latest["temp_c"]
                            summary["trend_dc_min"] = latest["trend_dc_min"]
                            summary.setdefault("batt_end_mv", latest["batt_mv"])
                            summary.setdefault("batt_pct", latest["batt_pct"])
                            summary.setdefault("sd_free_mb", latest["sd_free_mb"])
                            summary.setdefault("est_rec_min", latest["est_rec_min"])
                            summary.setdefault("shield_active", latest["shield_active"])
                            summary.setdefault("peak_temp_c", max(r["temp_c"] for r in rows))
                            summary.setdefault("min_temp_c", min(r["temp_c"] for r in rows))
            except (OSError, ValueError):
                pass

        if not summary and not history:
            return {
                "status": "standby",
                "available": False,
                "camera": TARGET_MODEL,
                "firmware": TARGET_FIRMWARE,
                "privacy_redacted": True,
                "volatile_ram_only": True,
                "summary": None,
                "history": [],
                "note": "No VITALS_REPORT.JSON or THERMAL_LOG.CSV entries found yet.",
            }

        # Derive convenient display values cleanly (V, GB)
        batt_mv = summary.get("batt_end_mv", summary.get("batt_start_mv"))
        if isinstance(batt_mv, int):
            summary["batt_v"] = round(batt_mv / 1000.0, 2)
        sd_mb = summary.get("sd_free_mb")
        if isinstance(sd_mb, int):
            summary["sd_free_gb"] = round(sd_mb / 1024.0, 1)
        if "current_temp_c" not in summary and "avg_temp_c" in summary:
            summary["current_temp_c"] = summary["avg_temp_c"]

        return {
            "status": "ok",
            "available": True,
            "camera": TARGET_MODEL,
            "firmware": TARGET_FIRMWARE,
            "privacy_redacted": True,
            "volatile_ram_only": True,
            "summary": summary,
            "history": history,
        }

    def get_slate_payload(self) -> dict[str, Any]:
        with self._lock:
            return dict(self._slate)

    def save_slate_payload(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        allowed = {"roll", "scene", "take", "lens"}
        extra = sorted(str(k) for k in body.keys() if k not in allowed)
        if extra:
            return HTTPStatus.BAD_REQUEST, {"error": f"Unexpected field(s): {', '.join(extra)}."}
        for key in body:
            if not isinstance(body[key], str):
                return HTTPStatus.BAD_REQUEST, {"error": f"Field '{key}' must be a string."}

        with self._lock:
            cur = dict(self._slate)
            updated = {
                "roll": _sanitize_ascii_field(body.get("roll", cur["roll"]), 16, cur["roll"]),
                "scene": _sanitize_ascii_field(body.get("scene", cur["scene"]), 16, cur["scene"]),
                "take": _sanitize_ascii_field(body.get("take", cur["take"]), 16, cur["take"]),
                "lens": _sanitize_ascii_field(body.get("lens", cur["lens"]), 48, cur["lens"]),
                "updated_utc": _utc_now_iso(),
            }
            self._slate = updated

        slate_text = json.dumps(updated, indent=2) + "\n"
        saved_disk = _atomic_write_text_safe(self.slate_path, slate_text)

        sd_synced = False
        if (
            self.sd_root is not None
            and not _is_symlink_or_junction(self.sd_root)
            and self.sd_root.is_dir()
        ):
            sd_file = self.sd_root / "PRIVATE" / "CINEMALAB" / "REMOTE_SLATE.JSON"
            if sd_file.is_relative_to(self.sd_root):
                sd_synced = _atomic_write_text_safe(sd_file, slate_text, root=self.sd_root)

        return HTTPStatus.OK, {
            "saved": True,
            "persisted": saved_disk,
            "sd_synced": sd_synced,
            "volatile_ram_only": True,
            "nand_writes": 0,
            "slate": updated,
        }

    def latest_screen_grab(self) -> tuple[bytes, dict[str, Any]]:
        with self._lock:
            return self._latest_png, dict(self._latest_png_meta)

    def start_remote_screen_grab(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        allowed = {"live"}
        extra = sorted(str(k) for k in body.keys() if k not in allowed)
        if extra:
            return HTTPStatus.BAD_REQUEST, {"error": f"Unexpected field(s): {', '.join(extra)}."}
        live = body.get("live", False)
        if not isinstance(live, bool):
            return HTTPStatus.BAD_REQUEST, {"error": "Field 'live' must be a boolean."}

        cli_preview = ["grab_camera_screen.py", "--go" if live else "--selftest"]

        def worker(job: JobState) -> int:
            if self.screen_grab_runner is not None:
                rc, png_bytes, src_label = self.screen_grab_runner(live, job)
                if rc == 0 and png_bytes:
                    with self._lock:
                        self._latest_png = png_bytes
                        self._latest_png_meta = {
                            "available": True,
                            "source": src_label or ("live_usb_grab" if live else "selftest_preview"),
                            "width": 640,
                            "height": 480,
                            "captured_at": _utc_now_iso(),
                            "note": f"Captured {len(png_bytes):,} B 640x480 frame.",
                        }
                return rc

            if not live:
                job.emit_line("Step 1 of 2: Running read-only 640x480 viewfinder preview (0 USB)...")
                png = render_standby_monitor_png()
                with self._lock:
                    self._latest_png = png
                    self._latest_png_meta = {
                        "available": True,
                        "source": "offline_preview",
                        "width": 640,
                        "height": 480,
                        "captured_at": _utc_now_iso(),
                        "note": "Offline 640x480 viewfinder preview (0 USB, 0 RAM writes).",
                    }
                job.emit_line("Step 2 of 2: Rendered 640x480 standby PNG cleanly.")
                job.emit_line("ALL 2 STEPS PASSED ONE-SESSION SELFTEST (no USB touched).")
                return 0

            if self.screen_grabber is None or not self.screen_grabber.is_file():
                job.emit_line("FAIL  grab_camera_screen.py is not present on this bridge host.")
                return 1

            job.emit_line("Step 1 of 2: Capturing live 640x480 camera OSD + LiveView (read-only)...")
            cmd = [sys.executable, "-B", str(self.screen_grabber), "--go"]
            rc = _run_subprocess_streaming(
                cmd,
                cwd=self.screen_grabber.parent,
                job=job,
                timeout_sec=self.subprocess_timeout_sec,
            )
            if rc != 0:
                return rc

            mod_root = self.screen_grabber.parent.parent
            search_roots = [
                mod_root / "wave18_screen_grab" / "captures",
                mod_root.parent / "wave18_screen_grab" / "captures",
            ]
            newest_png: Path | None = None
            newest_mtime = -1.0
            for root in search_roots:
                if _is_symlink_or_junction(root) or not root.is_dir():
                    continue
                try:
                    root_resolved = root.resolve(strict=True)
                except OSError:
                    continue
                for dirpath, dirnames, filenames in os.walk(root, followlinks=False):
                    dpath = Path(dirpath)
                    if _has_symlink_between(dpath, root):
                        dirnames[:] = []
                        continue
                    dirnames[:] = [d for d in dirnames if not _is_symlink_or_junction(dpath / d)]
                    for fname in ("camera_combined.png", "camera_osd.png"):
                        if fname not in filenames:
                            continue
                        cand = dpath / fname
                        if _has_symlink_between(cand, root) or not cand.is_relative_to(root):
                            continue
                        try:
                            resolved = cand.resolve(strict=True)
                            if not resolved.is_relative_to(root_resolved) or not resolved.is_file():
                                continue
                            st = resolved.stat()
                            if st.st_size <= 0 or st.st_size > MAX_SCREEN_GRAB_BYTES:
                                continue
                            mt = st.st_mtime
                        except OSError:
                            continue
                        if mt > newest_mtime:
                            newest_mtime = mt
                            newest_png = resolved
            if newest_png is not None:
                raw = _safe_read_bounded_bytes(newest_png, MAX_SCREEN_GRAB_BYTES)
                if raw is None:
                    job.emit_line(f"WARN  Skipped live PNG exceeding {MAX_SCREEN_GRAB_BYTES // (1024 * 1024)} MiB cap.")
                    return 1
                with self._lock:
                    self._latest_png = raw
                    self._latest_png_meta = {
                        "available": True,
                        "source": newest_png.name,
                        "width": 640,
                        "height": 480,
                        "captured_at": _utc_now_iso(),
                        "note": f"Live read-only camera frame ({len(raw):,} B).",
                    }
                job.emit_line(f"Step 2 of 2: Loaded live PNG ({len(raw):,} B) into wireless viewfinder.")
            return 0

        return self._spawn_exclusive_job(
            mode="viewfinder",
            family="RO",
            action="screen-grab" if live else "screen-grab-preview",
            cli_args=cli_preview,
            total_steps=2,
            warnings=[],
            worker_fn=worker,
        )

    def start_remote_telemetry(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        allowed = {"pal", "live"}
        extra = sorted(str(k) for k in body.keys() if k not in allowed)
        if extra:
            return HTTPStatus.BAD_REQUEST, {"error": f"Unexpected field(s): {', '.join(extra)}."}
        pal = body.get("pal", False)
        live = body.get("live", False)
        if not isinstance(pal, bool) or not isinstance(live, bool):
            return HTTPStatus.BAD_REQUEST, {"error": "Fields 'pal' and 'live' must be booleans."}
        cli_args = (["--pal"] if pal else []) + ["--telemetry", "all", "--go" if live else "--selftest"]
        return self._spawn_exclusive_job(
            mode="telemetry",
            family="PAL" if pal else "NTSC",
            action="telemetry" if live else "telemetry-selftest",
            cli_args=cli_args,
            total_steps=_estimate_telemetry_steps(self.suite_script),
            warnings=[],
            worker_fn=lambda job: self.runner(list(cli_args), job),
        )

    def start_remote_putback(self, body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        allowed = {"mode", "pal", "live", "plan", "preset_id"}
        extra = sorted(str(k) for k in body.keys() if k not in allowed)
        if extra:
            return HTTPStatus.BAD_REQUEST, {"error": f"Unexpected field(s): {', '.join(extra)}."}
        mode = body.get("mode", "multi")
        pal = body.get("pal", False)
        live = body.get("live", False)
        if not isinstance(mode, str) or mode not in M.MODES_BY_ID:
            return HTTPStatus.BAD_REQUEST, {"error": "Invalid 'mode' for Safe Put-Back."}
        if not isinstance(pal, bool) or not isinstance(live, bool):
            return HTTPStatus.BAD_REQUEST, {"error": "Fields 'pal' and 'live' must be booleans."}

        presets_by_id = {p["id"]: p for p in REMOTE_PRESETS}
        preset_id = body.get("preset_id")
        preset_spec: dict[str, Any] | None = None
        if preset_id is not None:
            if not isinstance(preset_id, str) or preset_id not in presets_by_id:
                return HTTPStatus.BAD_REQUEST, {"error": "Invalid 'preset_id' for Safe Put-Back."}
            preset_spec = presets_by_id[preset_id]
            if "mode" in body and body["mode"] != preset_spec["plan"]["mode"]:
                return HTTPStatus.BAD_REQUEST, {
                    "error": "Mismatched 'mode' for selected 'preset_id'.",
                    "recovery_status": "unverified",
                    "recovery_label": "Recovery unverified",
                }

        raw_plan = body.get("plan")
        parsed_fallback: dict[str, Any] | None = None
        if raw_plan is not None:
            if not isinstance(raw_plan, dict):
                return HTTPStatus.BAD_REQUEST, {"error": "Field 'plan' must be a JSON object."}
            if "action" in raw_plan:
                return HTTPStatus.BAD_REQUEST, {"error": "Field 'plan' must not include 'action'."}
            if "mode" in body and "mode" in raw_plan and body["mode"] != raw_plan["mode"]:
                return HTTPStatus.BAD_REQUEST, {
                    "error": "Mismatched 'mode' between request and 'plan'.",
                    "recovery_status": "unverified",
                    "recovery_label": "Recovery unverified",
                }
            if "pal" in body and "pal" in raw_plan and body["pal"] != raw_plan["pal"]:
                return HTTPStatus.BAD_REQUEST, {
                    "error": "Mismatched 'pal' between request and 'plan'.",
                    "recovery_status": "unverified",
                    "recovery_label": "Recovery unverified",
                }
            if preset_spec is not None and "mode" in raw_plan and raw_plan["mode"] != preset_spec["plan"]["mode"]:
                return HTTPStatus.BAD_REQUEST, {
                    "error": "Mismatched 'mode' between 'preset_id' and 'plan'.",
                    "recovery_status": "unverified",
                    "recovery_label": "Recovery unverified",
                }
            plan_payload = dict(raw_plan)
            plan_payload.setdefault("mode", mode)
            plan_payload.setdefault("pal", pal)
            plan_payload["action"] = "dry-run"
            parsed_fallback, plan_errors = _parse_and_build_v31_plan(plan_payload)
            if plan_errors or parsed_fallback is None:
                return HTTPStatus.BAD_REQUEST, {
                    "error": "Invalid Safe Put-Back 'plan'.",
                    "details": plan_errors,
                    "recovery_status": "unverified",
                    "recovery_label": "Recovery unverified",
                }
        elif preset_spec is not None:
            derived_plan = dict(preset_spec["plan"])
            if "pal" in body:
                derived_plan["pal"] = pal
                if pal and derived_plan.get("lab_ff60p_2f"):
                    derived_plan.pop("lab_ff60p_2f", None)
            derived_plan["action"] = "dry-run"
            parsed_fallback, plan_errors = _parse_and_build_v31_plan(derived_plan)
            if plan_errors or parsed_fallback is None:
                return HTTPStatus.BAD_REQUEST, {
                    "error": "Invalid Safe Put-Back preset configuration.",
                    "details": plan_errors,
                    "recovery_status": "unverified",
                    "recovery_label": "Recovery unverified",
                }

        saved_path = _resolve_last_applied_suite_path(self.suite_script, self.last_applied_suite_path)
        saved_session = _load_last_applied_suite(saved_path)
        use_putback_last = saved_session is not None
        if use_putback_last:
            assert saved_session is not None
            base_cli_args = ["--putback-last", "--go" if live else "--selftest"]
            total_steps = max(1, len(saved_session["steps"]))
            saved_mode = saved_session.get("mode")
            effective_mode = saved_mode if isinstance(saved_mode, str) and saved_mode in M.MODES_BY_ID else mode
            saved_family = saved_session.get("family")
            effective_family = saved_family if saved_family in ("NTSC", "PAL") else ("PAL" if pal else "NTSC")
        elif parsed_fallback is not None:
            base_cli_args = [*parsed_fallback["cli_args"], "--putback", "--go" if live else "--selftest"]
            total_steps = max(1, int(parsed_fallback["total_steps"]))
            effective_mode = str(parsed_fallback["mode"])
            effective_family = str(parsed_fallback["family"])
        elif live:
            return HTTPStatus.BAD_REQUEST, {
                "error": (
                    "Refused live fallback put-back: last_applied_suite.json was not found and no explicit "
                    "session 'plan' or 'preset_id' was supplied (bare mode/pal would silently strip "
                    "preset/session flags). Pull camera battery for 10–15 seconds to restore stock."
                ),
                "recovery_status": "unverified",
                "recovery_label": "Recovery unverified",
            }
        else:
            base_cli_args = ["--mode", mode] + (["--pal"] if pal else []) + ["--putback", "--selftest"]
            total_steps = max(1, M.estimate_step_count(M.SuitePlan(mode=mode, pal=pal)))
            effective_mode = mode
            effective_family = "PAL" if pal else "NTSC"

        recovery_nonce = secrets.token_hex(16) if live else None
        run_cli_args = (
            [*base_cli_args, "--recovery-nonce", recovery_nonce]
            if recovery_nonce is not None
            else list(base_cli_args)
        )

        def _run_putback(job: JobState) -> int:
            required_flag = "--putback-last" if use_putback_last else "--putback"
            if self._is_default_runner:
                if (
                    self.suite_script is None
                    or _is_symlink_or_junction(self.suite_script)
                    or not self.suite_script.is_file()
                ):
                    job.set_recovery_outcome(
                        "unverified",
                        "Recovery unverified",
                        error=(
                            "Recovery unverified: live --putback runner unavailable (no USB recovery ran). "
                            "Power camera OFF and pull the battery for 10–15 seconds to restore stock."
                        ),
                    )
                    job.emit_line(
                        "WARN  No live --putback runner is available on this bridge host — NO USB recovery was performed."
                    )
                    job.emit_line(
                        "INFO  Power camera OFF and pull the battery for 10–15 seconds to restore 100% stock (0 NAND writes)."
                    )
                    job.emit_line(
                        f"{RECOVERY_TOKEN_UNVERIFIED} (no --putback runner available; no USB recovery executed)"
                    )
                    return 2
                if not _script_supports_flag(self.suite_script, required_flag):
                    job.set_recovery_outcome(
                        "unverified",
                        "Recovery unverified",
                        error=(
                            f"Recovery unverified: suite runner does not support {required_flag} "
                            "(no USB recovery ran). Power camera OFF and pull the battery for 10–15 seconds to restore stock."
                        ),
                    )
                    job.emit_line(
                        f"WARN  Suite runner does not support {required_flag} — NO USB recovery was performed."
                    )
                    job.emit_line(
                        "INFO  Power camera OFF and pull the battery for 10–15 seconds to restore 100% stock (0 NAND writes)."
                    )
                    job.emit_line(
                        f"{RECOVERY_TOKEN_UNVERIFIED} (suite runner lacks {required_flag}; no USB recovery executed)"
                    )
                    return 2

            rc = int(self.runner(list(run_cli_args), job))
            if not live:
                return rc
            if rc == 0 and job.has_verified_putback():
                job.set_recovery_outcome("restored", "Restored")
                return 0
            existing_err = job.snapshot().get("error")
            job.set_recovery_outcome(
                "unverified",
                "Recovery unverified",
                error=(
                    f"Recovery unverified: {existing_err} Pull camera battery for 10–15 seconds to restore stock."
                    if existing_err
                    else (
                        "Recovery unverified: live put-back did not confirm nonce-bound fresh stock readback, "
                        "helper absence, and applied-session match. Pull camera battery for 10–15 seconds to restore stock."
                    )
                ),
            )
            if not job.saw_recovery_unverified():
                job.emit_line(
                    f"{RECOVERY_TOKEN_UNVERIFIED} (live put-back exited {rc} without nonce-bound verified two-pass stock readback, helper absence, and applied-session match)"
                )
            return rc if rc != 0 else 2

        return self._spawn_exclusive_job(
            mode=effective_mode,
            family=effective_family,
            action="putback" if live else "putback-selftest",
            cli_args=base_cli_args,
            total_steps=total_steps,
            warnings=["Pulling camera battery for 10-15s also restores 100% factory stock (0 NAND writes)."],
            worker_fn=_run_putback,
            recovery_nonce=recovery_nonce,
        )


# ---------------------------------------------------------------------------
# HTTP Handler & Server Factory
# ---------------------------------------------------------------------------

def _reject_json_constant(token: str) -> Any:
    raise ValueError(f"Non-standard JSON constant not permitted: {token}")


def is_valid_loopback_host_header(raw_host: str | None, expected_port: int | None = None) -> bool:
    """Strictly validate HTTP Host header for loopback requests (exact bound-port match when provided)."""
    if not raw_host or not isinstance(raw_host, str):
        return False
    m = LOOPBACK_HOST_HEADER_RE.fullmatch(raw_host.strip())
    if not m:
        return False
    port_str = m.group(2)
    if port_str is not None:
        port_num = int(port_str)
        if port_num < 1 or port_num > 65535:
            return False
        if expected_port is not None and port_num != int(expected_port):
            return False
    else:
        if expected_port is not None and int(expected_port) != 80:
            return False
    return True


def _host_without_port(raw_host: str | None) -> str:
    if not raw_host:
        return ""
    h = raw_host.strip().lower()
    if h.startswith("["):
        end = h.find("]")
        return h[: end + 1] if end > 0 else h
    return h.split(":", 1)[0]


def make_handler_class(runtime: BridgeRuntime) -> type[BaseHTTPRequestHandler]:
    class BridgeHandler(BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"
        timeout = HANDLER_SOCKET_TIMEOUT_SEC

        def version_string(self) -> str:
            return "A7CIIBridge"

        def log_message(self, format: str, *args: Any) -> None:
            # Suppress noisy stdout access logs & prevent accidental header leakage
            return

        def send_error(self, code: int, message: str | None = None, explain: str | None = None) -> None:
            try:
                status_int = int(code)
            except (TypeError, ValueError):
                status_int = 500
            try:
                phrase = HTTPStatus(status_int).phrase
            except ValueError:
                phrase = "Error"
            err_text = (message or phrase).strip() or phrase
            self._send_json(status_int, {"error": err_text})

        def _bound_port(self) -> int | None:
            addr = getattr(self.server, "server_address", None)
            if isinstance(addr, tuple) and len(addr) >= 2 and isinstance(addr[1], int):
                return int(addr[1])
            return None

        def _has_valid_single_loopback_host(self) -> bool:
            hosts = self.headers.get_all("Host") or []
            if len(hosts) != 1:
                return False
            return is_valid_loopback_host_header(hosts[0], expected_port=self._bound_port())

        def _is_loopback_request(self) -> bool:
            if runtime.lan_enabled:
                return False
            client_ip = (self.client_address[0] if self.client_address else "") or ""
            if client_ip not in ("127.0.0.1", "::1"):
                return False
            return self._has_valid_single_loopback_host()

        def _enforce_loopback_host_guard(self) -> bool:
            """Reject missing, duplicate, wrong-port, or non-loopback Host headers on loopback-bound bridges."""
            hosts = self.headers.get_all("Host") or []
            if not runtime.lan_enabled:
                if not self._has_valid_single_loopback_host():
                    self._send_json(
                        HTTPStatus.FORBIDDEN,
                        {"error": "Forbidden Host header on loopback bridge."},
                    )
                    return False
            elif len(hosts) > 1:
                self._send_json(
                    HTTPStatus.BAD_REQUEST,
                    {"error": "Duplicate Host header is not permitted."},
                )
                return False
            return True

        def _reject_transfer_encoding(self) -> bool:
            """Reject Transfer-Encoding on GET & POST (prevents CL/TE smuggling)."""
            if self.headers.get_all("Transfer-Encoding"):
                self._send_json(
                    HTTPStatus.NOT_IMPLEMENTED,
                    {"error": "Transfer-Encoding is not supported."},
                )
                return False
            return True

        def _consume_small_unread_body(self) -> bool:
            """Drain a small (<= MAX_BODY_BYTES) unread POST body before replying."""
            if self.command != "POST" or getattr(self, "_body_consumed", False):
                return True
            raw_len = self.headers.get("Content-Length")
            if raw_len is None:
                return False
            try:
                length = int(raw_len)
            except ValueError:
                return False
            if length == 0:
                self._body_consumed = True
                return True
            if 0 < length <= MAX_BODY_BYTES:
                try:
                    self.rfile.read(length)
                    self._body_consumed = True
                    return True
                except OSError:
                    return False
            return False

        def _send_security_headers(self) -> None:
            self.send_header("Cache-Control", "no-store")
            self.send_header("Connection", "close")
            self.send_header("X-Content-Type-Options", "nosniff")
            self.send_header("X-Frame-Options", "DENY")
            self.send_header("Referrer-Policy", "no-referrer")
            self.send_header("Content-Security-Policy", CSP_HEADER)

        def _send_raw(
            self,
            status: int,
            content_type: str,
            raw: bytes,
            extra_headers: dict[str, str] | None = None,
        ) -> None:
            status_int = int(status)
            if status_int in (400, 401, 403, 411, 413, 429, 501):
                fully_consumed = False
            else:
                fully_consumed = self._consume_small_unread_body()
            self.send_response(status_int)
            self.send_header("Content-Type", content_type)
            self.send_header("Content-Length", str(len(raw)))
            self._send_security_headers()
            if extra_headers:
                for hk, hv in extra_headers.items():
                    self.send_header(hk, hv)
            self.end_headers()
            self.close_connection = True
            try:
                self.wfile.write(raw)
                self.wfile.flush()
            except OSError:
                return
            if not fully_consumed:
                try:
                    self.connection.shutdown(socket.SHUT_WR)
                    self.connection.settimeout(0.05)
                    remaining = 256 * 1024
                    while remaining > 0:
                        chunk = self.connection.recv(min(8192, remaining))
                        if not chunk:
                            break
                        remaining -= len(chunk)
                except OSError:
                    pass

        def _send_json(
            self,
            status: int,
            body: dict[str, Any],
            extra_headers: dict[str, str] | None = None,
        ) -> None:
            raw = (json.dumps(body, separators=(",", ":"), allow_nan=False) + "\n").encode("utf-8")
            self._send_raw(status, "application/json; charset=utf-8", raw, extra_headers=extra_headers)

        def _require_auth(self) -> bool:
            client_ip = (self.client_address[0] if self.client_address else "") or "unknown"
            retry_after = runtime.is_auth_throttled(client_ip)
            if retry_after > 0.0:
                self._send_json(
                    HTTPStatus.TOO_MANY_REQUESTS,
                    {"error": "Too many failed authentication attempts. Retry later."},
                    extra_headers={"Retry-After": str(max(1, int(retry_after + 0.999)))},
                )
                return False
            if runtime.verify_token_headers(
                self.headers.get("Authorization"),
                self.headers.get("X-Bridge-Token"),
            ):
                runtime.clear_auth_failures(client_ip)
                return True
            runtime.record_auth_failure(client_ip)
            self._send_json(
                HTTPStatus.UNAUTHORIZED,
                {"error": "Unauthorized. Provide a valid Authorization: Bearer or X-Bridge-Token header."},
            )
            return False

        def _serve_remote_html(self) -> None:
            html_file = runtime.static_dir / "remote.html"
            if html_file.is_symlink() or not html_file.is_file():
                self._send_json(HTTPStatus.SERVICE_UNAVAILABLE, {"error": "Remote Web UI is unavailable."})
                return
            try:
                static_root = runtime.static_dir.resolve(strict=True)
                resolved = html_file.resolve(strict=True)
                if not resolved.is_relative_to(static_root):
                    self._send_json(HTTPStatus.FORBIDDEN, {"error": "Forbidden."})
                    return
                html = resolved.read_text(encoding="utf-8")
            except OSError:
                self._send_json(HTTPStatus.INTERNAL_SERVER_ERROR, {"error": "Failed to read Remote Web UI."})
                return

            if self._is_loopback_request():
                html = html.replace("__BRIDGE_SESSION_TOKEN__", runtime.token)
                html = html.replace("__BRIDGE_LAN_MODE__", "false")
            else:
                html = html.replace("__BRIDGE_SESSION_TOKEN__", "")
                html = html.replace("__BRIDGE_LAN_MODE__", "true")
            html = html.replace("__BRIDGE_VERSION__", BRIDGE_VERSION)
            html = html.replace("__SUITE_VERSION__", SUITE_VERSION)
            self._send_raw(HTTPStatus.OK, "text/html; charset=utf-8", html.encode("utf-8"))

        def _serve_static_asset(self, raw_path: str) -> None:
            raw_no_query = raw_path.split("?", 1)[0]
            lowered_raw = raw_no_query.lower()
            if (
                ".." in raw_no_query
                or "\\" in raw_no_query
                or "%2e" in lowered_raw
                or "%2f" in lowered_raw
                or "%5c" in lowered_raw
                or "%00" in lowered_raw
                or "\x00" in raw_no_query
            ):
                self._send_json(HTTPStatus.FORBIDDEN, {"error": "Forbidden static path."})
                return

            decoded = unquote(raw_no_query)
            if not decoded.startswith("/static/"):
                self._send_json(HTTPStatus.NOT_FOUND, {"error": "Not found."})
                return
            rel = decoded[len("/static/"):]
            if (
                not rel
                or "/" in rel
                or "\\" in rel
                or ".." in rel
                or "\x00" in rel
                or rel.startswith(".")
            ):
                self._send_json(HTTPStatus.FORBIDDEN, {"error": "Forbidden static path."})
                return

            ext = Path(rel).suffix.lower()
            ctype = STATIC_CONTENT_TYPES.get(ext)
            if ctype is None:
                self._send_json(HTTPStatus.FORBIDDEN, {"error": "Forbidden asset type."})
                return

            cand = runtime.static_dir / rel
            if cand.is_symlink():
                self._send_json(HTTPStatus.FORBIDDEN, {"error": "Symlinks are not permitted."})
                return
            if not cand.exists():
                self._send_json(HTTPStatus.NOT_FOUND, {"error": "Asset not found."})
                return
            try:
                static_root = runtime.static_dir.resolve(strict=True)
                resolved = cand.resolve(strict=True)
            except OSError:
                self._send_json(HTTPStatus.NOT_FOUND, {"error": "Asset not found."})
                return
            if (
                not resolved.is_relative_to(static_root)
                or resolved.parent != static_root
                or not resolved.is_file()
                or resolved.is_symlink()
            ):
                self._send_json(HTTPStatus.FORBIDDEN, {"error": "Forbidden static path."})
                return
            try:
                data = resolved.read_bytes()
            except OSError:
                self._send_json(HTTPStatus.INTERNAL_SERVER_ERROR, {"error": "Failed to read asset."})
                return
            self._send_raw(HTTPStatus.OK, ctype, data)

        def do_GET(self) -> None:
            if not self._enforce_loopback_host_guard():
                return
            if not self._reject_transfer_encoding():
                return
            raw_target = self.path
            path = urlparse(raw_target).path
            if path == "/health":
                self._send_json(
                    HTTPStatus.OK,
                    {"ok": True, "bridge_version": BRIDGE_VERSION, "suite_version": SUITE_VERSION},
                )
                return

            if path in ("/", "/remote", "/remote/"):
                self._serve_remote_html()
                return

            if path.startswith("/static/") or raw_target.split("?", 1)[0].lower().startswith("/static/"):
                self._serve_static_asset(raw_target)
                return

            if not path.startswith("/api/"):
                self._send_json(HTTPStatus.NOT_FOUND, {"error": "Not found."})
                return

            if not self._require_auth():
                return

            if path == "/api/status":
                self._send_json(HTTPStatus.OK, runtime.status_payload())
                return

            if path == "/api/modes":
                self._send_json(HTTPStatus.OK, M.catalog_as_dict())
                return

            if path == "/api/auto-restore":
                self._send_json(HTTPStatus.OK, runtime.auto_restore_status())
                return

            if path == "/api/profile":
                status, resp = runtime.get_profile_payload()
                self._send_json(status, resp)
                return

            if path == "/api/remote/presets":
                self._send_json(HTTPStatus.OK, runtime.remote_presets_payload())
                return

            if path == "/api/remote/luts":
                self._send_json(HTTPStatus.OK, runtime.remote_luts_payload())
                return

            if path == "/api/remote/vitals":
                self._send_json(HTTPStatus.OK, runtime.remote_vitals_payload())
                return

            if path == "/api/remote/watch":
                self._send_json(HTTPStatus.OK, runtime.auto_restore_status())
                return

            if path == "/api/remote/slate":
                self._send_json(HTTPStatus.OK, runtime.get_slate_payload())
                return

            if path == "/api/remote/screen-grab/latest":
                png, _ = runtime.latest_screen_grab()
                self._send_raw(HTTPStatus.OK, "image/png", png)
                return

            if path == "/api/remote/screen-grab/meta":
                _, meta = runtime.latest_screen_grab()
                self._send_json(HTTPStatus.OK, meta)
                return

            m_poll = re.fullmatch(r"/api/jobs/([0-9a-f]{16})", path)
            if m_poll:
                job = runtime.get_job(m_poll.group(1))
                if job is None:
                    self._send_json(HTTPStatus.NOT_FOUND, {"error": "Job not found."})
                    return
                self._send_json(HTTPStatus.OK, job.snapshot())
                return

            m_sse = re.fullmatch(r"/api/jobs/([0-9a-f]{16})/events", path)
            if m_sse:
                job = runtime.get_job(m_sse.group(1))
                if job is None:
                    self._send_json(HTTPStatus.NOT_FOUND, {"error": "Job not found."})
                    return
                self._stream_sse(job)
                return

            self._send_json(HTTPStatus.NOT_FOUND, {"error": "Not found."})

        def do_POST(self) -> None:
            self._body_consumed = False
            if not self._enforce_loopback_host_guard():
                return
            if not self._reject_transfer_encoding():
                return
            path = urlparse(self.path).path
            if not path.startswith("/api/"):
                self._send_json(HTTPStatus.NOT_FOUND, {"error": "Not found."})
                return

            if not self._require_auth():
                return

            if path == "/api/jobs":
                body, err_status, err_msg = self._read_json_body()
                if body is None:
                    self._send_json(err_status, {"error": err_msg})
                    return
                status, resp = runtime.start_job(body)
                self._send_json(status, resp)
                return

            if path == "/api/plan":
                body, err_status, err_msg = self._read_json_body()
                if body is None:
                    self._send_json(err_status, {"error": err_msg})
                    return
                status, resp = runtime.plan_preview(body)
                self._send_json(status, resp)
                return

            if path == "/api/auto-restore":
                body, err_status, err_msg = self._read_json_body()
                if body is None:
                    self._send_json(err_status, {"error": err_msg})
                    return
                status, resp = runtime.configure_auto_restore(body)
                self._send_json(status, resp)
                return

            if path == "/api/profile":
                body, err_status, err_msg = self._read_json_body()
                if body is None:
                    self._send_json(err_status, {"error": err_msg})
                    return
                status, resp = runtime.save_profile_payload(body)
                self._send_json(status, resp)
                return

            if path == "/api/remote/lut-push":
                body, err_status, err_msg = self._read_json_body(max_bytes=MAX_LUT_BODY_BYTES)
                if body is None:
                    self._send_json(err_status, {"error": err_msg})
                    return
                status, resp = runtime.start_remote_lut_push(body)
                self._send_json(status, resp)
                return

            if path == "/api/remote/watch":
                body, err_status, err_msg = self._read_json_body()
                if body is None:
                    self._send_json(err_status, {"error": err_msg})
                    return
                status, resp = runtime.configure_auto_restore(body, start_loop=True)
                self._send_json(status, resp)
                return

            if path == "/api/remote/slate":
                body, err_status, err_msg = self._read_json_body()
                if body is None:
                    self._send_json(err_status, {"error": err_msg})
                    return
                status, resp = runtime.save_slate_payload(body)
                self._send_json(status, resp)
                return

            if path == "/api/remote/screen-grab":
                body, err_status, err_msg = self._read_json_body()
                if body is None:
                    self._send_json(err_status, {"error": err_msg})
                    return
                status, resp = runtime.start_remote_screen_grab(body)
                self._send_json(status, resp)
                return

            if path == "/api/remote/telemetry":
                body, err_status, err_msg = self._read_json_body()
                if body is None:
                    self._send_json(err_status, {"error": err_msg})
                    return
                status, resp = runtime.start_remote_telemetry(body)
                self._send_json(status, resp)
                return

            if path == "/api/remote/putback":
                body, err_status, err_msg = self._read_json_body()
                if body is None:
                    self._send_json(err_status, {"error": err_msg})
                    return
                status, resp = runtime.start_remote_putback(body)
                self._send_json(status, resp)
                return

            m_cancel = re.fullmatch(r"/api/jobs/([0-9a-f]{16})/cancel", path)
            if m_cancel:
                cl_len, cl_status, cl_err = self._validate_content_length(required=False, max_bytes=MAX_BODY_BYTES)
                if cl_len is None:
                    self._send_json(cl_status, {"error": cl_err})
                    return
                if cl_len > 0:
                    self.rfile.read(cl_len)
                    self._body_consumed = True
                job = runtime.get_job(m_cancel.group(1))
                if job is None:
                    self._send_json(HTTPStatus.NOT_FOUND, {"error": "Job not found."})
                    return
                cancelled = job.request_cancel()
                self._send_json(
                    HTTPStatus.OK,
                    {"job_id": job.job_id, "cancel_requested": cancelled, "status": job.status},
                )
                return

            self._send_json(HTTPStatus.NOT_FOUND, {"error": "Not found."})

        def _validate_content_length(
            self,
            *,
            required: bool = True,
            max_bytes: int = MAX_BODY_BYTES,
        ) -> tuple[int | None, int, str]:
            cl_headers = self.headers.get_all("Content-Length") or []
            if len(cl_headers) > 1:
                return None, HTTPStatus.BAD_REQUEST, "Duplicate Content-Length header is not permitted."
            if not cl_headers:
                if required:
                    return None, HTTPStatus.LENGTH_REQUIRED, "Content-Length header is required."
                return 0, HTTPStatus.OK, ""
            raw_len = cl_headers[0].strip()
            if not re.fullmatch(r"\d+", raw_len):
                return None, HTTPStatus.BAD_REQUEST, "Invalid Content-Length header."
            length = int(raw_len)
            if length > max_bytes:
                return None, HTTPStatus.REQUEST_ENTITY_TOO_LARGE, f"Payload exceeds {max_bytes} bytes."
            return length, HTTPStatus.OK, ""

        def _read_json_body(self, max_bytes: int = MAX_BODY_BYTES) -> tuple[dict[str, Any] | None, int, str]:
            length, err_status, err_msg = self._validate_content_length(required=True, max_bytes=max_bytes)
            if length is None:
                return None, err_status, err_msg
            raw = self.rfile.read(length)
            self._body_consumed = True
            try:
                parsed = json.loads(raw.decode("utf-8"), parse_constant=_reject_json_constant)
            except (UnicodeDecodeError, json.JSONDecodeError, ValueError):
                return None, HTTPStatus.BAD_REQUEST, "Body must be valid UTF-8 JSON without NaN/Infinity."
            if not isinstance(parsed, dict):
                return None, HTTPStatus.BAD_REQUEST, "JSON body must be an object."
            return parsed, HTTPStatus.OK, ""

        def _stream_sse(self, job: JobState) -> None:
            try:
                backlog, q = job.subscribe()
            except TooManySubscribersError:
                self._send_json(
                    HTTPStatus.TOO_MANY_REQUESTS,
                    {"error": "Too many concurrent SSE event subscribers for this job."},
                )
                return
            self.send_response(HTTPStatus.OK)
            self.send_header("Content-Type", "text/event-stream; charset=utf-8")
            self._send_security_headers()
            self.end_headers()
            self.close_connection = True
            # Clear socket idle timeout ONLY after authentication & SSE subscription succeed.
            try:
                self.connection.settimeout(None)
            except OSError:
                pass

            def write_event(event_name: str, data_obj: dict[str, Any]) -> bool:
                chunk = f"event: {event_name}\ndata: {json.dumps(data_obj, separators=(',', ':'), allow_nan=False)}\n\n"
                try:
                    self.wfile.write(chunk.encode("utf-8"))
                    self.wfile.flush()
                    return True
                except OSError:
                    return False

            try:
                for ev_name, data_obj in backlog:
                    if not write_event(ev_name, data_obj):
                        return
                if q is None:
                    return
                while True:
                    try:
                        item = q.get(timeout=15.0)
                    except queue.Empty:
                        try:
                            self.wfile.write(b": keepalive\n\n")
                            self.wfile.flush()
                        except OSError:
                            return
                        continue
                    if item is None:
                        return
                    ev_name, data_obj = item
                    if not write_event(ev_name, data_obj):
                        return
            finally:
                if q is not None:
                    job.unsubscribe(q)

    return BridgeHandler


class BoundedThreadingHTTPServer(ThreadingHTTPServer):
    """ThreadingHTTPServer with bounded concurrent connections (prevents Slowloris/thread exhaustion)."""

    daemon_threads = True
    allow_reuse_address = (os.name != "nt")

    def __init__(
        self,
        server_address: tuple[str, int],
        RequestHandlerClass: type[BaseHTTPRequestHandler],
        max_connections: int = MAX_CONCURRENT_CONNECTIONS,
    ) -> None:
        self.max_connections = max(1, int(max_connections))
        self._conn_semaphore = threading.BoundedSemaphore(self.max_connections)
        super().__init__(server_address, RequestHandlerClass)

    def process_request(self, request: Any, client_address: Any) -> None:
        if not self._conn_semaphore.acquire(blocking=False):
            body = b'{"error":"Bridge connection limit reached."}\n'
            resp = (
                b"HTTP/1.1 503 Service Unavailable\r\n"
                b"Content-Type: application/json; charset=utf-8\r\n"
                b"Connection: close\r\n"
                + f"Content-Length: {len(body)}\r\n\r\n".encode("ascii")
                + body
            )
            try:
                request.settimeout(0.2)
                request.sendall(resp)
                request.shutdown(socket.SHUT_WR)
                # Briefly drain unread request headers so Windows Winsock sends FIN instead of RST
                request.settimeout(0.05)
                request.recv(4096)
            except OSError:
                pass
            self.shutdown_request(request)
            return
        try:
            super().process_request(request, client_address)
        except Exception:
            self._conn_semaphore.release()
            raise

    def process_request_thread(self, request: Any, client_address: Any) -> None:
        try:
            super().process_request_thread(request, client_address)
        finally:
            self._conn_semaphore.release()


def create_server(
    host: str = DEFAULT_HOST,
    port: int = DEFAULT_PORT,
    runtime: BridgeRuntime | None = None,
    max_connections: int = MAX_CONCURRENT_CONNECTIONS,
) -> tuple[BoundedThreadingHTTPServer, BridgeRuntime]:
    rt = runtime or BridgeRuntime(lan_enabled=(host not in LOOPBACK_HOSTS))
    server = BoundedThreadingHTTPServer(
        (host, port),
        make_handler_class(rt),
        max_connections=max_connections,
    )
    server.daemon_threads = True
    return server, rt


MIN_TOKEN_LENGTH = 32
TOKEN_ALLOWED_RE = re.compile(r"^[A-Za-z0-9._~+-]{32,256}$")


def load_token_file(token_path: Path) -> str:
    """Load a persisted random pairing token from a regular file (never symlinks, >= 32 chars)."""
    p = Path(token_path)
    if p.is_symlink():
        raise ValueError("Token file must be a regular file, not a symlink.")
    if not p.is_file():
        raise ValueError("Token file does not exist.")
    raw = p.read_bytes()
    if len(raw) > 1024:
        raise ValueError("Token file exceeds maximum allowed length.")
    tok = raw.decode("utf-8", errors="strict").strip()
    if len(tok) < MIN_TOKEN_LENGTH or not TOKEN_ALLOWED_RE.fullmatch(tok):
        raise ValueError(f"Token must be {MIN_TOKEN_LENGTH}..256 URL-safe ASCII characters.")
    return tok


def detect_lan_ip() -> str:
    try:
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
            s.connect(("192.0.2.1", 80))
            return str(s.getsockname()[0])
    except OSError:
        return "127.0.0.1"


def main(argv: Sequence[str] | None = None) -> int:
    ap = argparse.ArgumentParser(
        description="Sony a7C II Local Wi-Fi USB Bridge & Zero-Install Wireless Director's Remote"
    )
    ap.add_argument("--port", type=int, default=DEFAULT_PORT, help=f"TCP listen port (default: {DEFAULT_PORT})")
    ap.add_argument(
        "--bind",
        type=str,
        default=None,
        help="Explicit bind address (default: 127.0.0.1; pass --bind 0.0.0.0 or --lan for Wi-Fi remote access)",
    )
    ap.add_argument(
        "--lan",
        action="store_true",
        help="Shorthand for --bind 0.0.0.0 so an iPhone/iPad/Android browser on your hotspot/LAN can connect",
    )
    ap.add_argument(
        "--auto-restore",
        "--watch-auto-restore",
        dest="auto_restore",
        action="store_true",
        help="Enable background USB plug-in volatile RAM auto-restore watcher for 054C:0E8A (0 NAND writes)",
    )
    ap.add_argument(
        "--profile-path",
        type=Path,
        default=None,
        help="Host Cinema Lab PROFILE.JSON path (default: ~/.a7cii-cinema-lab/profile.json)",
    )
    ap.add_argument(
        "--sd-root",
        type=Path,
        default=None,
        help="Optional mounted SD card root for /PRIVATE/CINEMALAB/ profile, slate & vitals sync",
    )
    ap.add_argument(
        "--vitals-dir",
        type=Path,
        default=None,
        help="Optional directory containing VITALS_REPORT.JSON & THERMAL_LOG.CSV",
    )
    ap.add_argument(
        "--luts-dir",
        type=Path,
        default=None,
        help="Optional directory containing stock 33^3 Spectral Cinema .cube LUTs",
    )
    ap.add_argument(
        "--token-file",
        type=Path,
        default=None,
        help="Optional chmod 600 file containing a persisted >=32-char random pairing token (for headless Pi dongle)",
    )
    ap.add_argument(
        "--auto-restore-cooldown",
        type=float,
        default=60.0,
        help="Per-session cooldown seconds after USB auto-restore (anti-loop lock, default: 60)",
    )
    args = ap.parse_args(argv)

    if args.bind is not None:
        bind_host = args.bind.strip()
        lan_mode = bind_host not in LOOPBACK_HOSTS
    elif args.lan:
        bind_host = "0.0.0.0"
        lan_mode = True
    else:
        bind_host = DEFAULT_HOST
        lan_mode = False

    token_override: str | None = None
    env_token_file = (os.environ.get("A7CII_BRIDGE_TOKEN_FILE") or "").strip()
    effective_token_file = args.token_file or (Path(env_token_file) if env_token_file else None)
    if effective_token_file is not None:
        try:
            token_override = load_token_file(effective_token_file)
        except (OSError, ValueError) as exc:
            sys.stderr.write(f"ERROR: Invalid --token-file: {exc}\n")
            return 2

    rt = BridgeRuntime(
        token=token_override,
        lan_enabled=lan_mode,
        profile_path=args.profile_path,
        sd_root=args.sd_root,
        vitals_dir=args.vitals_dir,
        luts_dir=args.luts_dir,
        auto_restore_enabled=bool(args.auto_restore),
        auto_restore_cooldown=float(args.auto_restore_cooldown),
    )
    server, runtime = create_server(host=bind_host, port=args.port, runtime=rt)
    actual_port = server.server_address[1]
    display_host = detect_lan_ip() if lan_mode else bind_host
    remote_url = f"http://{display_host}:{actual_port}/remote"
    pairing_uri = f"a7cii-bridge://{display_host}:{actual_port}?token={runtime.token}"

    if args.auto_restore:
        runtime.start_auto_restore_loop(poll_interval=1.0)

    print("=" * 72)
    print(f"Sony a7C II Wireless Director's Remote Bridge v{BRIDGE_VERSION} (Suite v{SUITE_VERSION})")
    print(f"Listening on : http://{bind_host}:{actual_port}")
    print(f"Web Remote   : {remote_url}")
    if lan_mode:
        print("Network mode : LAN / Hotspot (--bind 0.0.0.0 / --lan). Use ONLY on a private hotspot or trusted Wi-Fi!")
    else:
        print("Network mode : Localhost only (127.0.0.1). Pass --bind 0.0.0.0 or --lan for mobile Wi-Fi remote.")
    print(
        f"Auto-Restore : {'ENABLED (0 NAND writes, volatile RAM only)' if args.auto_restore else 'standby (toggle in Remote UI or POST /api/remote/watch)'}"
    )
    tok_line, uri_line = format_startup_token_lines(
        runtime.token,
        pairing_uri,
        from_token_file=(effective_token_file is not None),
    )
    print(tok_line)
    print(uri_line)
    print("=" * 72)
    print("Press Ctrl+C to stop.")

    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\nShutting down bridge...")
    finally:
        runtime.stop_auto_restore_loop()
        server.server_close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
