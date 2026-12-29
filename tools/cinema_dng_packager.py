#!/usr/bin/env python3
"""
cinema_dng_packager.py — Companion Open-Source Host CinemaDNG 1.4 Packager & Validator (v29.0)
                         (Pure Python 3.10+ standard library — zero external dependencies!)

Built for Sony ILCE-7CM2 (a7C II, IMX710 14-bit Linear Bayer) clean-room CinemaDNG workflows:
  1. `package`  — Converts a folder of Sony ILCE-7CM2 14-bit uncompressed `.ARW` continuous bursts
                  (e.g. 10 fps Hi+ bursts) into a DaVinci Resolve / Premiere / Assimilate-ready
                  CinemaDNG 1.4 sequence (`C0001_000001.DNG..`) with:
                    - All 31 strictly ascending TIFF 6.0 / DNG 1.4 / CinemaDNG IFD0 tags
                    - Exact SMPTE ST 12-1 BCD `TimeCodes` (`0xC763`) incrementing frame-by-frame
                    - Exact `FrameRate` (`0xC764`), `ReelName` (`0xC789`), `BaselineExposure` (`0xC62A`)
                    - Calibrated Sony ILCE-7CM2 IMX710 dual-illuminant `ColorMatrix1/2` (StdA / D65)
                    - Optional `SLATE.JSON` metadata merge (with automatic `serialNo` redaction)
                    - Detached `C0001_CDNG.JSON` sidecar (matching in-camera `raw_stack_c2_v1` v2),
                      CMX 3600 `.edl`, and DaVinci Resolve clip metadata `.csv` import manifest!
  2. `validate` — Strictly validates any in-camera `/DCIM/104CDNG/Cxxxx/` sequence from
                  `raw_stack_c2_v1` v2 or host-packaged CinemaDNG 1.4 directory for full TIFF 6.0 /
                  DNG 1.4 / CinemaDNG compliance (ascending tag IDs, SMPTE ST 12-1 BCD continuity,
                  16-byte aligned strip layout, 14-bit pixel ceiling, sidecar consistency).

Security & Privacy Guarantees:
  - Strictly read-only on input `.ARW` / camera SD card folders.
  - Strict path-traversal (`..`), NUL-byte, and symlink-escape rejection on all paths.
  - Rejects compressed Sony ARW (`Compression != 1`, e.g. 32767 lossy / 7 lossless) cleanly.
  - Strips/redacts personal hardware serial fields (`serialNo`, `BodySerialNumber`, etc.) automatically.
"""
from __future__ import annotations

import argparse
import array
import csv
from dataclasses import asdict, dataclass
import json
import math
import os
from pathlib import Path
import re
import stat
import struct
import sys
import tempfile
from typing import Any, Sequence

sys.dont_write_bytecode = True

PACKAGER_VERSION = "v29.0"

# Safety limits
MAX_ARW_BYTES = 160 * 1024 * 1024        # 160 MiB max per uncompressed ARW/DNG frame
MAX_JSON_BYTES = 2 * 1024 * 1024         # 2 MiB max for sidecar / slate JSON
MAX_SEQUENCE_FRAMES = 100_000
MIN_IMAGE_DIM = 16
MAX_IMAGE_WIDTH = 7040
MAX_IMAGE_HEIGHT = 4704
DEFAULT_BLACK_LEVEL = 512
DEFAULT_WHITE_LEVEL = 16383
RAW14_MAX = 16383

# Sony ILCE-7CM2 (IMX710) Dual-Illuminant Color Matrices (StdA=17, D65=21), matching raw_stack_neon.c
IMX710_COLOR_MATRIX_1: tuple[tuple[int, int], ...] = (
    (8049, 10000), (-2381, 10000), (-764, 10000),
    (-4612, 10000), (12556, 10000), (2295, 10000),
    (-759, 10000), (1791, 10000), (6190, 10000),
)
IMX710_COLOR_MATRIX_2: tuple[tuple[int, int], ...] = (
    (7281, 10000), (-2108, 10000), (-733, 10000),
    (-4451, 10000), (12369, 10000), (2324, 10000),
    (-716, 10000), (1682, 10000), (6214, 10000),
)
IMX710_DEFAULT_NEUTRAL: tuple[tuple[int, int], ...] = (
    (4300, 10000), (10000, 10000), (6200, 10000),
)

# TIFF 6.0 / DNG 1.4 / CinemaDNG tag tables
TIFF_TYPES: dict[int, tuple[str, int]] = {
    1: ("BYTE", 1),
    2: ("ASCII", 1),
    3: ("SHORT", 2),
    4: ("LONG", 4),
    5: ("RATIONAL", 8),
    6: ("SBYTE", 1),
    7: ("UNDEFINED", 1),
    8: ("SSHORT", 2),
    9: ("SLONG", 4),
    10: ("SRATIONAL", 8),
    11: ("FLOAT", 4),
    12: ("DOUBLE", 8),
}

CDNG_TAG_NAMES: dict[int, str] = {
    254: "NewSubfileType",
    256: "ImageWidth",
    257: "ImageLength",
    258: "BitsPerSample",
    259: "Compression",
    262: "PhotometricInterpretation",
    271: "Make",
    272: "Model",
    273: "StripOffsets",
    274: "Orientation",
    277: "SamplesPerPixel",
    278: "RowsPerStrip",
    279: "StripByteCounts",
    284: "PlanarConfiguration",
    33421: "CFARepeatPatternDim",
    33422: "CFAPattern",
    50706: "DNGVersion",
    50707: "DNGBackwardVersion",
    50708: "UniqueCameraModel",
    50714: "BlackLevel",
    50717: "WhiteLevel",
    50721: "ColorMatrix1",
    50722: "ColorMatrix2",
    50728: "AsShotNeutral",
    50730: "BaselineExposure",
    50778: "CalibrationIlluminant1",
    50779: "CalibrationIlluminant2",
    50829: "ActiveArea",
    51043: "TimeCodes",
    51044: "FrameRate",
    51081: "ReelName",
}

REQUIRED_CDNG_TAG_IDS: tuple[int, ...] = tuple(sorted(CDNG_TAG_NAMES.keys()))

# Supported CinemaDNG frame rates: key -> (fps_num, fps_den, timebase, supports_drop_frame, label)
FPS_TABLE: dict[str, tuple[int, int, int, bool, str]] = {
    "23.976": (24000, 1001, 24, False, "23.976"),
    "23.98":  (24000, 1001, 24, False, "23.976"),
    "24":     (24,    1,    24, False, "24"),
    "25":     (25,    1,    25, False, "25"),
    "29.97":  (30000, 1001, 30, True,  "29.97"),
    "30":     (30,    1,    30, False, "30"),
    "50":     (50,    1,    50, False, "50"),
    "59.94":  (60000, 1001, 60, True,  "59.94"),
    "60":     (60,    1,    60, False, "60"),
}

_TC_RE = re.compile(r"^(\d{2}):(\d{2}):(\d{2})([:;])(\d{2})$")
_SAFE_ID_RE = re.compile(r"[^A-Za-z0-9_-]+")
_NATURAL_NUM_RE = re.compile(r"(\d+)")
_SERIAL_KEY_RE = re.compile(r"(serial|body_?id|device_?id|mac_?addr)", re.IGNORECASE)


# =============================================================================
# 1. Security-Hardened Path Validation & PII Sanitization
# =============================================================================
_DARWIN_SYSTEM_LINKS = frozenset({"/var", "/tmp", "/etc"})


def _is_symlink_or_junction(path: Path) -> bool:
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


def _check_no_symlink_ancestors(p: Path, label: str) -> None:
    cur = p
    while True:
        skip_sys = sys.platform == "darwin" and str(cur) in _DARWIN_SYSTEM_LINKS
        if not skip_sys and _is_symlink_or_junction(cur):
            raise ValueError(f"Symlink or junction ancestor rejected for {label}: {cur.name or label}")
        parent = cur.parent
        if parent == cur:
            break
        cur = parent


def _reject_unsafe_raw_path(raw: str | Path, label: str) -> None:
    s = str(raw)
    if not s.strip() or "\x00" in s or any(ord(ch) < 0x20 for ch in s):
        raise ValueError(f"Invalid {label}: empty or contains NUL/control byte.")
    stripped = s.strip()
    if stripped.startswith(("\\\\", "//", "\\/", "/\\")):
        raise ValueError(f"Invalid {label}: UNC or Windows device path rejected.")
    parts = re.split(r"[\\/]+", stripped)
    if ".." in parts:
        raise ValueError(f"Path traversal ('..') is forbidden in {label}.")


def _atomic_write_bytes_safe(target: Path, payload: bytes, *, root: Path | None = None) -> None:
    """Atomically write bytes via mkstemp + fsync + os.replace, refusing symlink/junction targets."""
    if _is_symlink_or_junction(target.parent) or _is_symlink_or_junction(target):
        raise ValueError(f"Symlink destination rejected: {target.name}")
    if root is not None:
        if not target.parent.resolve(strict=True).is_relative_to(root):
            raise ValueError(f"Destination escapes output root: {target.name}")
    fd, tmp_name = tempfile.mkstemp(prefix=f".{target.name}.", suffix=".tmp", dir=str(target.parent))
    tmp_path = Path(tmp_name)
    try:
        with os.fdopen(fd, "wb") as fh:
            fh.write(payload)
            fh.flush()
            try:
                os.fsync(fh.fileno())
            except OSError:
                pass
        if _is_symlink_or_junction(target):
            raise ValueError(f"Symlink destination rejected: {target.name}")
        os.replace(tmp_path, target)
    except BaseException:
        try:
            tmp_path.unlink(missing_ok=True)
        except OSError:
            pass
        raise


def validate_existing_dir(path: str | Path, label: str = "directory") -> Path:
    _reject_unsafe_raw_path(path, label)
    p = Path(str(path).strip())
    _check_no_symlink_ancestors(p, label)
    if not p.exists():
        raise FileNotFoundError(f"{label} does not exist: {p.name}")
    resolved = p.resolve(strict=True)
    if not resolved.is_dir():
        raise ValueError(f"{label} must be a directory: {p.name}")
    return resolved


def validate_output_dir(path: str | Path, label: str = "output directory", *, create: bool = True) -> Path:
    _reject_unsafe_raw_path(path, label)
    p = Path(str(path).strip())
    _check_no_symlink_ancestors(p, label)
    if p.exists():
        resolved = p.resolve(strict=True)
        if not resolved.is_dir():
            raise ValueError(f"{label} exists and is not a directory: {p.name}")
        return resolved
    if not create:
        return p
    p.mkdir(parents=True, exist_ok=True)
    _check_no_symlink_ancestors(p, label)
    return p.resolve(strict=True)


def validate_file_inside_root(candidate: Path, root: Path, max_bytes: int = MAX_ARW_BYTES) -> Path:
    if _is_symlink_or_junction(candidate):
        raise ValueError(f"Symlink escape rejected outside root: {candidate.name}")
    resolved = candidate.resolve(strict=True)
    if not resolved.is_relative_to(root):
        raise ValueError(f"Path escape rejected outside root: {candidate.name}")
    if not resolved.is_file():
        raise ValueError(f"Not a regular file: {candidate.name}")
    sz = resolved.stat().st_size
    if sz <= 0:
        raise ValueError(f"Empty file rejected: {candidate.name}")
    if sz > max_bytes:
        raise ValueError(f"File exceeds {max_bytes:,} byte safety limit: {candidate.name}")
    return resolved


def validate_standalone_input_file(path: str | Path, label: str, max_bytes: int = MAX_JSON_BYTES) -> Path:
    _reject_unsafe_raw_path(path, label)
    p = Path(str(path).strip())
    _check_no_symlink_ancestors(p, label)
    if not p.exists():
        raise FileNotFoundError(f"{label} does not exist: {p.name}")
    resolved = p.resolve(strict=True)
    if not resolved.is_file():
        raise ValueError(f"{label} must be a regular file: {p.name}")
    if resolved.stat().st_size > max_bytes:
        raise ValueError(f"{label} exceeds {max_bytes:,} byte safety limit: {p.name}")
    return resolved


def sanitize_identifier(raw: str, fallback: str, max_len: int = 24) -> str:
    cleaned = _SAFE_ID_RE.sub("_", str(raw or "").strip()).strip("_")
    return (cleaned[:max_len] or fallback)


def sanitize_flat_text(val: Any, max_len: int = 160) -> str:
    txt = " ".join(str(val or "").replace("\t", " ").replace("\r", " ").replace("\n", " ").split())
    return txt[:max_len]


def strip_serial_fields(obj: Any) -> Any:
    """Recursively strip any hardware serial/device ID fields from parsed JSON metadata."""
    if isinstance(obj, dict):
        clean: dict[str, Any] = {}
        for k, v in obj.items():
            if _SERIAL_KEY_RE.search(str(k)):
                continue
            clean[str(k)] = strip_serial_fields(v)
        return clean
    if isinstance(obj, list):
        return [strip_serial_fields(item) for item in obj]
    return obj


def _natural_sort_key(path: Path) -> tuple[Any, ...]:
    parts = _NATURAL_NUM_RE.split(path.name.lower())
    return tuple(int(p) if p.isdigit() else p for p in parts)


# =============================================================================
# 2. SMPTE ST 12-1 Timecode Engine (Matching raw_stack_neon.c & cinema_post_bridge.py)
# =============================================================================
def parse_fps_spec(raw_fps: str | float | int | None) -> tuple[int, int, int, bool, str]:
    """Return (fps_num, fps_den, timebase, supports_drop_frame, display_label)."""
    if raw_fps is None:
        return FPS_TABLE["23.976"]
    s = str(raw_fps).strip().lower().rstrip("pi")
    if "/" in s:
        parts = s.split("/", 1)
        try:
            num, den = int(parts[0]), int(parts[1])
            if num > 0 and den > 0:
                val = num / den
                for spec in FPS_TABLE.values():
                    if spec[0] == num and spec[1] == den:
                        return spec
                tb = max(1, int(round(val)))
                return (num, den, tb, False, f"{val:.3f}".rstrip("0").rstrip("."))
        except ValueError:
            pass
    if s in FPS_TABLE:
        return FPS_TABLE[s]
    try:
        val = float(s)
    except ValueError as exc:
        raise ValueError(f"Unsupported frame rate '{raw_fps}'") from exc
    if val <= 0.0:
        raise ValueError(f"Frame rate must be positive, got '{raw_fps}'")
    best = min(FPS_TABLE.values(), key=lambda sp: abs((sp[0] / sp[1]) - val))
    if abs((best[0] / best[1]) - val) <= 0.05:
        return best
    num = int(round(val * 1000))
    g = math.gcd(num, 1000)
    return (num // g, 1000 // g, max(1, int(round(val))), False, f"{val:.3f}".rstrip("0").rstrip("."))


def _df_constants(tb: int) -> tuple[int, int, int, int, int]:
    drop = 2 if tb == 30 else (4 if tb == 60 else 0)
    if drop == 0:
        f_min = tb * 60
        f_10m = f_min * 10
        f_hr = f_10m * 6
        return (0, f_min, f_10m, f_hr, f_hr * 24)
    f_min_non10 = tb * 60 - drop
    f_10m = tb * 60 * 10 - drop * 9
    f_hr = f_10m * 6
    return (drop, f_min_non10, f_10m, f_hr, f_hr * 24)


def tc_to_frames(tc: str, timebase: int = 24, drop_frame: bool | None = None) -> int:
    m = _TC_RE.match(tc.strip())
    if not m:
        raise ValueError(f"Invalid SMPTE timecode '{tc}' (expected HH:MM:SS:FF or HH:MM:SS;FF)")
    hh, mm, ss, sep, ff = int(m.group(1)), int(m.group(2)), int(m.group(3)), m.group(4), int(m.group(5))
    supports_df = timebase in (30, 60)
    df = (sep == ";") if drop_frame is None else bool(drop_frame)
    if df and not supports_df:
        df = False
    if not (0 <= hh <= 23 and 0 <= mm <= 59 and 0 <= ss <= 59 and 0 <= ff < timebase):
        raise ValueError(f"Timecode components out of range for timebase {timebase}: '{tc}'")
    drop, _, _, _, _ = _df_constants(timebase)
    if df and ss == 0 and (mm % 10) != 0 and ff < drop:
        raise ValueError(f"Invalid drop-frame timecode '{tc}' (frames 00..{drop - 1:02d} are dropped)")
    raw = ((hh * 3600 + mm * 60 + ss) * timebase) + ff
    if df:
        total_min = hh * 60 + mm
        raw -= drop * (total_min - (total_min // 10))
    return raw


def frames_to_smpte_parts(total_frames: int, timebase: int = 24, drop_frame: bool = False) -> tuple[int, int, int, int, bool]:
    supports_df = timebase in (30, 60)
    df = bool(drop_frame) and supports_df
    drop, f_min_non10, f_10m, _, f_day = _df_constants(timebase)
    total = int(total_frames) % f_day
    if df and drop > 0:
        d = total // f_10m
        m = total % f_10m
        if m >= drop:
            adj = total + drop * 9 * d + drop * ((m - drop) // f_min_non10)
        else:
            adj = total + drop * 9 * d
    else:
        adj = total
    ff = adj % timebase
    ss = (adj // timebase) % 60
    mm = (adj // (timebase * 60)) % 60
    hh = (adj // (timebase * 3600)) % 24
    return (hh, mm, ss, ff, df)


def frames_to_tc(total_frames: int, timebase: int = 24, drop_frame: bool = False) -> str:
    hh, mm, ss, ff, df = frames_to_smpte_parts(total_frames, timebase=timebase, drop_frame=drop_frame)
    sep = ";" if df else ":"
    return f"{hh:02d}:{mm:02d}:{ss:02d}{sep}{ff:02d}"


def frames_to_smpte_bcd(total_frames: int, timebase: int = 24, drop_frame: bool = False) -> bytes:
    """Encode frame count into 8-byte SMPTE ST 12-1 BCD (DNG Tag 51043 / 0xC763 TimeCodes)."""
    hh, mm, ss, ff, df = frames_to_smpte_parts(total_frames, timebase=timebase, drop_frame=drop_frame)
    b0 = (((ff // 10) << 4) | (ff % 10)) | (0x40 if df else 0x00)
    b1 = ((ss // 10) << 4) | (ss % 10)
    b2 = ((mm // 10) << 4) | (mm % 10)
    b3 = ((hh // 10) << 4) | (hh % 10)
    return bytes((b0, b1, b2, b3, 0, 0, 0, 0))


def decode_smpte_bcd(bcd: Sequence[int], timebase: int | None = None) -> tuple[str, bool, tuple[int, int, int, int]]:
    """Decode & validate 8-byte SMPTE ST 12-1 BCD TimeCodes payload."""
    if len(bcd) != 8:
        raise ValueError(f"SMPTE TimeCodes must be exactly 8 bytes, got {len(bcd)}")
    b0, b1, b2, b3 = int(bcd[0]), int(bcd[1]), int(bcd[2]), int(bcd[3])
    drop = bool(b0 & 0x40)
    ff_hi, ff_lo = (b0 >> 4) & 0x03, b0 & 0x0F
    ss_hi, ss_lo = (b1 >> 4) & 0x07, b1 & 0x0F
    mm_hi, mm_lo = (b2 >> 4) & 0x07, b2 & 0x0F
    hh_hi, hh_lo = (b3 >> 4) & 0x03, b3 & 0x0F
    for nibble_name, val in (
        ("ff_lo", ff_lo), ("ss_lo", ss_lo), ("mm_lo", mm_lo), ("hh_lo", hh_lo),
        ("ss_hi", ss_hi), ("mm_hi", mm_hi),
    ):
        if val > 9:
            raise ValueError(f"Invalid BCD nibble {nibble_name}={val} in SMPTE TimeCodes")
    ff = ff_hi * 10 + ff_lo
    ss = ss_hi * 10 + ss_lo
    mm = mm_hi * 10 + mm_lo
    hh = hh_hi * 10 + hh_lo
    if not (0 <= hh <= 23 and 0 <= mm <= 59 and 0 <= ss <= 59):
        raise ValueError(f"Out-of-range SMPTE timecode {hh:02d}:{mm:02d}:{ss:02d}:{ff:02d}")
    if timebase is not None and not (0 <= ff < timebase):
        raise ValueError(f"Frame {ff} out of range for timebase {timebase}")
    sep = ";" if drop else ":"
    return (f"{hh:02d}:{mm:02d}:{ss:02d}{sep}{ff:02d}", drop, (hh, mm, ss, ff))


# =============================================================================
# 3. Sony ILCE-7CM2 Uncompressed 14-Bit `.ARW` TIFF/SubIFD Parser
# =============================================================================
@dataclass
class ArwInfo:
    width: int
    height: int
    bits_per_sample: int
    compression: int
    photometric: int
    samples_per_pixel: int
    rows_per_strip: int
    strip_offsets: tuple[int, ...]
    strip_byte_counts: tuple[int, ...]
    cfa_pattern: tuple[int, int, int, int]
    black_level: int
    white_level: int
    as_shot_neutral: tuple[tuple[int, int], tuple[int, int], tuple[int, int]]
    make: str = "Sony"
    model: str = "ILCE-7CM2"
    iso: int = 0
    focal_mm: int = 0
    aperture: str = ""
    shutter: str = ""
    lens_model: str = ""
    datetime_original: str = ""


def _read_tiff_ifd_entries(data: bytes, ifd_off: int) -> tuple[dict[int, tuple[int, int, Any]], int]:
    if ifd_off < 8 or ifd_off + 2 > len(data):
        raise ValueError(f"TIFF IFD offset 0x{ifd_off:x} out of bounds")
    nent, = struct.unpack_from("<H", data, ifd_off)
    if nent > 512 or ifd_off + 2 + nent * 12 + 4 > len(data):
        raise ValueError(f"TIFF IFD entry count {nent} exceeds file bounds")
    entries: dict[int, tuple[int, int, Any]] = {}
    for i in range(nent):
        eoff = ifd_off + 2 + i * 12
        tag, typ, cnt, voff = struct.unpack_from("<HHII", data, eoff)
        if typ not in TIFF_TYPES:
            continue
        _, esz = TIFF_TYPES[typ]
        tot = cnt * esz
        if tot == 0 or tot > 1024 * 1024:
            continue
        if tot <= 4:
            raw = data[eoff + 8 : eoff + 8 + tot]
        else:
            if voff + tot > len(data):
                raise ValueError(f"TIFF tag {tag} payload out of bounds (off=0x{voff:x}, len={tot})")
            raw = data[voff : voff + tot]

        val: Any
        if typ in (1, 7):
            val = list(raw)
        elif typ == 2:
            val = raw.split(b"\x00", 1)[0].decode("ascii", errors="replace").strip()
        elif typ == 3:
            val = list(struct.unpack(f"<{cnt}H", raw))
        elif typ == 4:
            val = list(struct.unpack(f"<{cnt}I", raw))
        elif typ == 5:
            nums = struct.unpack(f"<{2 * cnt}I", raw)
            val = [(nums[2 * k], nums[2 * k + 1]) for k in range(cnt)]
        elif typ == 8:
            val = list(struct.unpack(f"<{cnt}h", raw))
        elif typ == 9:
            val = list(struct.unpack(f"<{cnt}i", raw))
        elif typ == 10:
            nums = struct.unpack(f"<{2 * cnt}i", raw)
            val = [(nums[2 * k], nums[2 * k + 1]) for k in range(cnt)]
        else:
            val = raw
        entries[tag] = (typ, cnt, val)
    next_ifd, = struct.unpack_from("<I", data, ifd_off + 2 + nent * 12)
    return entries, next_ifd


def _first_int(entries: dict[int, tuple[int, int, Any]], tag: int, default: int = 0) -> int:
    item = entries.get(tag)
    if not item:
        return default
    val = item[2]
    if isinstance(val, list) and val:
        if isinstance(val[0], tuple):
            n, d = val[0]
            return int(round(n / d)) if d else default
        return int(val[0])
    return int(val) if isinstance(val, int) else default


def _int_list(entries: dict[int, tuple[int, int, Any]], tag: int) -> list[int]:
    item = entries.get(tag)
    if not item:
        return []
    val = item[2]
    if isinstance(val, list):
        return [int(x) for x in val if isinstance(x, int)]
    return [int(val)] if isinstance(val, int) else []


def _parse_exif_subset(data: bytes, ifd0: dict[int, tuple[int, int, Any]]) -> dict[str, Any]:
    out: dict[str, Any] = {
        "iso": 0,
        "focal_mm": 0,
        "aperture": "",
        "shutter": "",
        "lens_model": "",
        "datetime_original": "",
    }
    exif_off = _first_int(ifd0, 34665, 0)
    if not exif_off or exif_off + 2 > len(data):
        return out
    try:
        exif, _ = _read_tiff_ifd_entries(data, exif_off)
    except ValueError:
        return out
    # Explicitly ignore BodySerialNumber (0xA431=42033) & LensSerialNumber (0xA435=42037)
    out["iso"] = _first_int(exif, 34855, 0)
    if 37386 in exif and exif[37386][2]:
        num, den = exif[37386][2][0]
        if den > 0:
            out["focal_mm"] = int(round(num / den))
    if 33437 in exif and exif[33437][2]:
        num, den = exif[33437][2][0]
        if den > 0 and num > 0:
            out["aperture"] = f"f/{num / den:.1f}".rstrip("0").rstrip(".")
    if 33434 in exif and exif[33434][2]:
        num, den = exif[33434][2][0]
        if den > 0 and num > 0:
            if num < den:
                out["shutter"] = f"1/{int(round(den / num))}"
            else:
                out["shutter"] = f"{num / den:.2f}s"
    if 42036 in exif and isinstance(exif[42036][2], str):
        out["lens_model"] = sanitize_flat_text(exif[42036][2], max_len=96)
    if 36867 in exif and isinstance(exif[36867][2], str):
        out["datetime_original"] = sanitize_flat_text(exif[36867][2], max_len=32)
    return out


def parse_arw_bytes(data: bytes, filename: str = "input.ARW") -> ArwInfo:
    """Parse a Sony ILCE-7CM2 uncompressed 14-bit `.ARW` (IFD0 or SubIFD CFA) from memory."""
    if len(data) < 16:
        raise ValueError(f"{filename}: file too small ({len(data)} bytes)")
    if data[0:2] != b"II":
        raise ValueError(f"{filename}: unsupported TIFF byte order {data[0:2]!r} (expected little-endian 'II')")
    magic, ifd0_off = struct.unpack_from("<HI", data, 2)
    if magic != 42:
        raise ValueError(f"{filename}: invalid TIFF magic {magic} (expected 42)")

    ifd0, next_ifd = _read_tiff_ifd_entries(data, ifd0_off)
    candidates: list[dict[int, tuple[int, int, Any]]] = []
    # Check SubIFDs (tag 330 / 0x014A) first — standard Sony ARW2 CFA layout
    for sub_off in _int_list(ifd0, 330):
        if 8 <= sub_off < len(data):
            try:
                sub_entries, _ = _read_tiff_ifd_entries(data, sub_off)
                candidates.append(sub_entries)
            except ValueError:
                pass
    candidates.append(ifd0)
    # Also walk up to 3 chained IFDs
    cur_next = next_ifd
    for _ in range(3):
        if not cur_next or cur_next >= len(data):
            break
        try:
            nxt_entries, cur_next = _read_tiff_ifd_entries(data, cur_next)
            candidates.append(nxt_entries)
        except ValueError:
            break

    cfa_ifd: dict[int, tuple[int, int, Any]] | None = None
    for cand in candidates:
        phot = _first_int(cand, 262, 0)
        if phot == 32803:
            cfa_ifd = cand
            break
    if cfa_ifd is None:
        raise ValueError(f"{filename}: no Bayer CFA IFD (PhotometricInterpretation=32803) found")

    comp = _first_int(cfa_ifd, 259, 0)
    if comp != 1:
        hint = ""
        if comp == 32767:
            hint = " (Sony Lossy Compressed ARW2)"
        elif comp == 7:
            hint = " (Sony Lossless Compressed JPEG)"
        raise ValueError(
            f"{filename}: unsupported compressed ARW (Compression={comp}{hint}). "
            "Use Uncompressed 14-bit RAW on Sony ILCE-7CM2."
        )

    width = _first_int(cfa_ifd, 256, 0)
    height = _first_int(cfa_ifd, 257, 0)
    bps = _first_int(cfa_ifd, 258, 0)
    spp = _first_int(cfa_ifd, 277, 1)
    rows_per_strip = _first_int(cfa_ifd, 278, height)

    if spp != 1 or bps not in (14, 16):
        raise ValueError(f"{filename}: unsupported sample format (BitsPerSample={bps}, SamplesPerPixel={spp})")
    if (
        width < MIN_IMAGE_DIM or height < MIN_IMAGE_DIM
        or width > MAX_IMAGE_WIDTH or height > MAX_IMAGE_HEIGHT
        or (width & 1) != 0 or (height & 1) != 0
    ):
        raise ValueError(f"{filename}: invalid Bayer dimensions {width}x{height} (must be even, <= 7040x4704)")

    strip_offs = _int_list(cfa_ifd, 273)
    strip_cnts = _int_list(cfa_ifd, 279)
    if not strip_offs or len(strip_offs) != len(strip_cnts):
        raise ValueError(f"{filename}: missing or mismatched StripOffsets/StripByteCounts")

    expected_bytes = width * height * 2
    total_bytes = 0
    for s_off, s_cnt in zip(strip_offs, strip_cnts):
        if s_cnt <= 0 or (s_cnt & 1) != 0 or s_off + s_cnt > len(data):
            raise ValueError(f"{filename}: truncated or unaligned strip (off=0x{s_off:x}, len={s_cnt})")
        total_bytes += s_cnt
    if total_bytes != expected_bytes:
        raise ValueError(
            f"{filename}: strip byte sum {total_bytes} != expected uncompressed 16-bit Bayer size {expected_bytes}"
        )

    # CFA pattern (default RGGB [0, 1, 1, 2])
    cfa_raw = _int_list(cfa_ifd, 33422)
    cfa_pat = tuple(cfa_raw[:4]) if len(cfa_raw) >= 4 else (0, 1, 1, 2)

    # BlackLevel / WhiteLevel (support DNG tags 50714/50717 or Sony private BlackLevel 0x7310)
    black_vals = _int_list(cfa_ifd, 50714) or _int_list(ifd0, 50714) or _int_list(cfa_ifd, 0x7310)
    black_level = int(round(sum(black_vals) / len(black_vals))) if black_vals else DEFAULT_BLACK_LEVEL
    if not (0 <= black_level < RAW14_MAX):
        black_level = DEFAULT_BLACK_LEVEL

    white_vals = _int_list(cfa_ifd, 50717) or _int_list(ifd0, 50717)
    white_level = white_vals[0] if (white_vals and black_level < white_vals[0] <= RAW14_MAX) else DEFAULT_WHITE_LEVEL

    # AsShotNeutral
    neutral = IMX710_DEFAULT_NEUTRAL
    neut_entry = cfa_ifd.get(50728) or ifd0.get(50728)
    if neut_entry and isinstance(neut_entry[2], list) and len(neut_entry[2]) >= 3:
        cand_n = neut_entry[2][:3]
        if all(isinstance(p, tuple) and p[0] > 0 and p[1] > 0 for p in cand_n):
            neutral = ((int(cand_n[0][0]), int(cand_n[0][1])),
                       (int(cand_n[1][0]), int(cand_n[1][1])),
                       (int(cand_n[2][0]), int(cand_n[2][1])))

    make = str(ifd0[271][2]) if (271 in ifd0 and isinstance(ifd0[271][2], str) and ifd0[271][2]) else "Sony"
    model = str(ifd0[272][2]) if (272 in ifd0 and isinstance(ifd0[272][2], str) and ifd0[272][2]) else "ILCE-7CM2"
    exif_sub = _parse_exif_subset(data, ifd0)

    return ArwInfo(
        width=width,
        height=height,
        bits_per_sample=bps,
        compression=comp,
        photometric=32803,
        samples_per_pixel=spp,
        rows_per_strip=rows_per_strip,
        strip_offsets=tuple(strip_offs),
        strip_byte_counts=tuple(strip_cnts),
        cfa_pattern=(cfa_pat[0], cfa_pat[1], cfa_pat[2], cfa_pat[3]),
        black_level=black_level,
        white_level=white_level,
        as_shot_neutral=neutral,
        make=sanitize_flat_text(make, 32),
        model=sanitize_flat_text(model, 32),
        iso=exif_sub["iso"],
        focal_mm=exif_sub["focal_mm"],
        aperture=exif_sub["aperture"],
        shutter=exif_sub["shutter"],
        lens_model=exif_sub["lens_model"],
        datetime_original=exif_sub["datetime_original"],
    )


def extract_arw_pixels_bytes(data: bytes, info: ArwInfo, clamp14: bool = True) -> bytes:
    """Assemble contiguous 16-bit LE Bayer pixel buffer from single-strip or multi-strip ARW."""
    if len(info.strip_offsets) == 1:
        off = info.strip_offsets[0]
        cnt = info.strip_byte_counts[0]
        raw_bytes = data[off : off + cnt]
    else:
        chunks = [data[off : off + cnt] for off, cnt in zip(info.strip_offsets, info.strip_byte_counts)]
        raw_bytes = b"".join(chunks)

    if not clamp14:
        return raw_bytes

    px = array.array("H")
    px.frombytes(raw_bytes)
    if sys.byteorder != "little":
        px.byteswap()
    if max(px, default=0) > RAW14_MAX:
        for i in range(len(px)):
            if px[i] > RAW14_MAX:
                px[i] = RAW14_MAX
        if sys.byteorder != "little":
            px.byteswap()
        return px.tobytes()
    return raw_bytes


# =============================================================================
# 4. Spec-Compliant CinemaDNG 1.4 Header Emitter (31 Ascending Tags, 16B Aligned)
# =============================================================================
def build_cinemadng_header(
    *,
    width: int,
    height: int,
    black_level: int = DEFAULT_BLACK_LEVEL,
    white_level: int = DEFAULT_WHITE_LEVEL,
    cfa_pattern: Sequence[int] = (0, 1, 1, 2),
    as_shot_neutral: Sequence[tuple[int, int]] = IMX710_DEFAULT_NEUTRAL,
    baseline_exposure: tuple[int, int] = (0, 100),
    timecode_bcd: bytes = b"\x00" * 8,
    fps_num: int = 24000,
    fps_den: int = 1001,
    reel_name: str = "A001_C0001",
    make: str = "Sony",
    model: str = "ILCE-7CM2",
) -> tuple[bytes, int]:
    """
    Build a strictly ascending 31-tag CinemaDNG 1.4 TIFF-LE header with 16-byte aligned
    StripOffsets. Matches `raw_stack_neon.c` (`rs_cdng_build_header`) byte-for-byte!
    """
    if len(timecode_bcd) != 8:
        raise ValueError("timecode_bcd must be exactly 8 bytes")
    if len(cfa_pattern) != 4:
        raise ValueError("cfa_pattern must have 4 elements")
    if len(as_shot_neutral) != 3:
        raise ValueError("as_shot_neutral must have 3 (num, den) pairs")

    make_b = (make.encode("ascii", errors="ignore")[:30] or b"Sony") + b"\x00"
    model_b = (model.encode("ascii", errors="ignore")[:30] or b"ILCE-7CM2") + b"\x00"
    uniq_b = f"{make} {model}".encode("ascii", errors="ignore")[:46] + b"\x00"
    reel_clean = sanitize_identifier(reel_name, fallback="A001_C0001", max_len=30)
    reel_b = reel_clean.encode("ascii") + b"\x00"

    strip_bytes = width * height * 2

    # Prepare tag specs as (tag_id, tiff_type, count, inline_or_bytes)
    cm1_b = b"".join(struct.pack("<ii", n, d) for n, d in IMX710_COLOR_MATRIX_1)
    cm2_b = b"".join(struct.pack("<ii", n, d) for n, d in IMX710_COLOR_MATRIX_2)
    neut_b = b"".join(struct.pack("<II", int(n), int(d)) for n, d in as_shot_neutral)
    base_exp_b = struct.pack("<ii", int(baseline_exposure[0]), int(baseline_exposure[1]))
    active_area_b = struct.pack("<IIII", 0, 0, int(height), int(width))
    fps_b = struct.pack("<ii", int(fps_num), int(fps_den))

    # Build ordered 31-tag table; StripOffsets (273) value patched once header size is finalized.
    raw_entries: list[tuple[int, int, int, bytes | int]] = [
        (254,   4, 1, 0),                                                       # NewSubfileType
        (256,   4, 1, width),                                                   # ImageWidth
        (257,   4, 1, height),                                                  # ImageLength
        (258,   3, 1, 16),                                                      # BitsPerSample
        (259,   3, 1, 1),                                                       # Compression (Uncompressed)
        (262,   3, 1, 32803),                                                   # PhotometricInterpretation (CFA)
        (271,   2, len(make_b), make_b),                                        # Make
        (272,   2, len(model_b), model_b),                                      # Model
        (273,   4, 1, 0),                                                       # StripOffsets (patched below)
        (274,   3, 1, 1),                                                       # Orientation
        (277,   3, 1, 1),                                                       # SamplesPerPixel
        (278,   4, 1, height),                                                  # RowsPerStrip
        (279,   4, 1, strip_bytes),                                             # StripByteCounts
        (284,   3, 1, 1),                                                       # PlanarConfiguration
        (33421, 3, 2, struct.pack("<HH", 2, 2)),                                # CFARepeatPatternDim
        (33422, 1, 4, bytes(int(c) & 0xFF for c in cfa_pattern)),               # CFAPattern
        (50706, 1, 4, bytes((1, 4, 0, 0))),                                     # DNGVersion 1.4.0.0
        (50707, 1, 4, bytes((1, 4, 0, 0))),                                     # DNGBackwardVersion 1.4.0.0
        (50708, 2, len(uniq_b), uniq_b),                                        # UniqueCameraModel
        (50714, 4, 1, black_level),                                             # BlackLevel
        (50717, 4, 1, white_level),                                             # WhiteLevel
        (50721, 10, 9, cm1_b),                                                  # ColorMatrix1 (StdA)
        (50722, 10, 9, cm2_b),                                                  # ColorMatrix2 (D65)
        (50728, 5, 3, neut_b),                                                  # AsShotNeutral
        (50730, 10, 1, base_exp_b),                                             # BaselineExposure
        (50778, 3, 1, 17),                                                      # CalibrationIlluminant1 (StdA)
        (50779, 3, 1, 21),                                                      # CalibrationIlluminant2 (D65)
        (50829, 4, 4, active_area_b),                                           # ActiveArea
        (51043, 1, 8, bytes(timecode_bcd)),                                     # TimeCodes (SMPTE ST 12-1 BCD)
        (51044, 10, 1, fps_b),                                                  # FrameRate (SRATIONAL)
        (51081, 2, len(reel_b), reel_b),                                        # ReelName (ASCII)
    ]

    # Assert strictly ascending tag IDs per TIFF 6.0 / DNG 1.4
    for a, b in zip(raw_entries, raw_entries[1:]):
        assert a[0] < b[0], f"Internal error: unsorted tags {a[0]} >= {b[0]}"

    n_tags = len(raw_entries)
    ifd0_off = 8
    data_start = ifd0_off + 2 + n_tags * 12 + 4

    extra_buf = bytearray()
    packed_entries = bytearray()
    strip_off_patch_pos = -1

    for tag, typ, cnt, val in raw_entries:
        if isinstance(val, int):
            if tag == 273:
                strip_off_patch_pos = len(packed_entries) + 8
            packed_entries.extend(struct.pack("<HHII", tag, typ, cnt, val & 0xFFFFFFFF))
        else:
            if len(val) <= 4:
                inline = val.ljust(4, b"\x00")
                packed_entries.extend(struct.pack("<HHI", tag, typ, cnt))
                packed_entries.extend(inline)
            else:
                # 4-byte align out-of-line payloads for clean reader alignment
                while (data_start + len(extra_buf)) & 3:
                    extra_buf.append(0)
                val_off = data_start + len(extra_buf)
                extra_buf.extend(val)
                packed_entries.extend(struct.pack("<HHII", tag, typ, cnt, val_off))

    # Align final pixel offset to 16-byte boundary
    while (data_start + len(extra_buf)) & 15:
        extra_buf.append(0)
    pixel_off = data_start + len(extra_buf)

    # Patch StripOffsets (tag 273)
    assert strip_off_patch_pos >= 0
    struct.pack_into("<I", packed_entries, strip_off_patch_pos, pixel_off)

    hdr = bytearray()
    hdr.extend(b"II")
    hdr.extend(struct.pack("<HI", 42, ifd0_off))
    hdr.extend(struct.pack("<H", n_tags))
    hdr.extend(packed_entries)
    hdr.extend(struct.pack("<I", 0))  # next_ifd = 0
    hdr.extend(extra_buf)
    assert len(hdr) == pixel_off
    return bytes(hdr), pixel_off


# =============================================================================
# 5. Slate Merge, EDL & DaVinci Resolve Import Manifest Writers
# =============================================================================
def load_slate_json(slate_path: Path) -> dict[str, Any]:
    validated = validate_standalone_input_file(slate_path, "SLATE.JSON", max_bytes=MAX_JSON_BYTES)
    data = json.loads(validated.read_text(encoding="utf-8"))
    if not isinstance(data, dict):
        raise ValueError(f"SLATE.JSON root must be a JSON object: {validated.name}")
    return strip_serial_fields(data)


def build_cmx3600_edl(
    *,
    clip_id: str,
    reel_name: str,
    start_tc: str,
    end_tc_exclusive: str,
    duration_frames: int,
    timebase: int,
    drop_frame: bool,
    fps_label: str,
    slate_meta: dict[str, Any] | None = None,
) -> str:
    fcm = "DROP FRAME" if drop_frame else "NON-DROP FRAME"
    edl_reel = sanitize_identifier(reel_name, fallback="A001", max_len=8)
    rec_in = frames_to_tc(tc_to_frames("01:00:00:00", timebase=timebase, drop_frame=drop_frame),
                          timebase=timebase, drop_frame=drop_frame)
    rec_out = frames_to_tc(
        tc_to_frames("01:00:00:00", timebase=timebase, drop_frame=drop_frame) + duration_frames,
        timebase=timebase,
        drop_frame=drop_frame,
    )
    lines = [
        f"TITLE: {clip_id}_CINEMADNG",
        f"FCM: {fcm}",
        "",
        f"001  {edl_reel:<8s} V     C        {start_tc} {end_tc_exclusive} {rec_in} {rec_out}",
        f"* FROM CLIP NAME: {clip_id}_[000001-{duration_frames:06d}].DNG",
        f"* COMMENT: CINEMADNG 1.4 14-BIT LINEAR BAYER | FPS={fps_label} | REEL={reel_name}",
    ]
    if slate_meta:
        parts = []
        for key, label in (("scene", "SCENE"), ("shot", "SHOT"), ("take", "TAKE"), ("lens", "LENS"), ("lens_model", "LENS")):
            if slate_meta.get(key):
                parts.append(f"{label}={sanitize_flat_text(slate_meta[key], 48)}")
        if parts:
            lines.append("* SLATE: " + " | ".join(parts))
    lines.append("")
    return "\n".join(lines)


def build_resolve_manifest_csv(row: dict[str, Any]) -> str:
    columns = [
        "File Name",
        "Clip Directory",
        "Reel Name",
        "Start TC",
        "End TC",
        "Duration Frames",
        "Frame Rate",
        "Resolution",
        "Bit Depth",
        "Color Science",
        "Scene",
        "Shot",
        "Take",
        "Camera #",
        "Lens",
        "ISO",
        "White Balance",
        "Comments",
    ]
    lines: list[str] = []
    import io
    buf = io.StringIO(newline="")
    def _csv_safe(v: Any) -> str:
        s = "" if v is None else str(v)
        return ("'" + s) if (s and s[0] in ("=", "+", "-", "@", "\t", "\r")) else s

    writer = csv.DictWriter(buf, fieldnames=columns, lineterminator="\n")
    writer.writeheader()
    writer.writerow({col: _csv_safe(row.get(col, "")) for col in columns})
    lines.append(buf.getvalue())
    return "".join(lines)


# =============================================================================
# 6. Subcommand 1: Package Uncompressed `.ARW` Burst -> CinemaDNG 1.4 Sequence
# =============================================================================
def package_arw_burst(
    *,
    input_dir: str | Path,
    output_dir: str | Path,
    clip_id: str = "C0001",
    reel_name: str | None = None,
    fps: str | float | int | None = None,
    start_tc: str | None = None,
    drop_frame: bool = False,
    baseline_exposure: tuple[int, int] = (0, 100),
    slate_path: str | Path | None = None,
    clamp14: bool = True,
) -> dict[str, Any]:
    """Convert a folder of uncompressed 14-bit Sony `.ARW` files into a Resolve-ready CinemaDNG 1.4 clip."""
    # Validate output_dir path syntax/symlinks WITHOUT mkdir() until input_dir & .ARW burst pass!
    validate_output_dir(output_dir, "output directory", create=False)
    in_root = validate_existing_dir(input_dir, "input ARW directory")

    slate_meta: dict[str, Any] = {}
    if slate_path is not None:
        slate_meta = load_slate_json(Path(slate_path))

    # Resolve clip_id, reel_name, fps, start_tc (explicit CLI overrides SLATE.JSON)
    eff_clip = sanitize_identifier(clip_id or str(slate_meta.get("clip") or "C0001"), fallback="C0001", max_len=24)
    if reel_name:
        eff_reel = sanitize_identifier(reel_name, fallback=f"A001_{eff_clip}", max_len=30)
    elif slate_meta.get("reel"):
        base_reel = sanitize_identifier(str(slate_meta["reel"]), fallback="A001", max_len=16)
        eff_reel = sanitize_identifier(f"{base_reel}_{eff_clip}" if eff_clip not in base_reel else base_reel,
                                       fallback=f"A001_{eff_clip}", max_len=30)
    else:
        eff_reel = sanitize_identifier(f"A001_{eff_clip}", fallback="A001_C0001", max_len=30)

    raw_fps = fps if fps is not None else slate_meta.get("fps", "23.976")
    fps_num, fps_den, timebase, supports_df, fps_label = parse_fps_spec(raw_fps)
    eff_df = bool(drop_frame) and supports_df

    eff_start_tc = start_tc if start_tc is not None else str(slate_meta.get("start_tc") or "00:00:00:00")
    if ";" in eff_start_tc and supports_df:
        eff_df = True
    start_frame_idx = tc_to_frames(eff_start_tc, timebase=timebase, drop_frame=eff_df)

    # Discover .ARW files (non-recursive inside in_root, strictly rejecting symlink escapes)
    candidates = [
        p for p in in_root.iterdir()
        if p.name.lower().endswith(".arw") and not p.name.startswith("._")
    ]
    candidates.sort(key=_natural_sort_key)
    if not candidates:
        raise ValueError(f"No .ARW files found in input directory: {in_root.name}")
    if len(candidates) > MAX_SEQUENCE_FRAMES:
        raise ValueError(f"Sequence exceeds max supported frame count ({MAX_SEQUENCE_FRAMES})")

    validated_arws = [validate_file_inside_root(p, in_root, max_bytes=MAX_ARW_BYTES) for p in candidates]

    # Inputs & .ARW presence verified — now create output_dir and clip_dir safely
    out_root = validate_output_dir(output_dir, "output directory", create=True)
    clip_dir = out_root / eff_clip
    if _is_symlink_or_junction(clip_dir):
        raise ValueError(f"Symlink clip output directory rejected: {clip_dir.name}")
    clip_dir.mkdir(parents=True, exist_ok=True)
    if _is_symlink_or_junction(clip_dir):
        raise ValueError(f"Symlink clip output directory rejected: {clip_dir.name}")
    clip_dir_resolved = clip_dir.resolve(strict=True)
    if not clip_dir_resolved.is_relative_to(out_root):
        raise ValueError("Clip output directory escaped output root")

    first_info: ArwInfo | None = None
    frame_records: list[dict[str, Any]] = []
    total_dng_bytes = 0

    for idx, arw_path in enumerate(validated_arws):
        raw_arw = arw_path.read_bytes()
        info = parse_arw_bytes(raw_arw, filename=arw_path.name)
        if first_info is None:
            first_info = info
        else:
            if info.width != first_info.width or info.height != first_info.height:
                raise ValueError(
                    f"Dimension mismatch on {arw_path.name}: {info.width}x{info.height} "
                    f"!= frame 1 {first_info.width}x{first_info.height}"
                )

        tc_frame = start_frame_idx + idx
        tc_bcd = frames_to_smpte_bcd(tc_frame, timebase=timebase, drop_frame=eff_df)
        tc_str = frames_to_tc(tc_frame, timebase=timebase, drop_frame=eff_df)

        hdr, pix_off = build_cinemadng_header(
            width=info.width,
            height=info.height,
            black_level=info.black_level,
            white_level=info.white_level,
            cfa_pattern=info.cfa_pattern,
            as_shot_neutral=info.as_shot_neutral,
            baseline_exposure=baseline_exposure,
            timecode_bcd=tc_bcd,
            fps_num=fps_num,
            fps_den=fps_den,
            reel_name=eff_reel,
            make=info.make,
            model=info.model,
        )
        pixels_bytes = extract_arw_pixels_bytes(raw_arw, info, clamp14=clamp14)

        out_name = f"{eff_clip}_{idx + 1:06d}.DNG"
        out_path = clip_dir_resolved / out_name
        _atomic_write_bytes_safe(out_path, hdr + pixels_bytes, root=out_root)

        fbytes = len(hdr) + len(pixels_bytes)
        total_dng_bytes += fbytes
        frame_records.append({
            "frame": idx + 1,
            "source_arw": arw_path.name,
            "file": out_name,
            "file_bytes": fbytes,
            "pixel_offset": pix_off,
            "timecode": tc_str,
            "timecode_bcd_hex": tc_bcd.hex(),
        })

    assert first_info is not None
    n_frames = len(frame_records)
    start_tc_final = frame_records[0]["timecode"]
    end_tc_inclusive = frame_records[-1]["timecode"]
    end_tc_exclusive = frames_to_tc(start_frame_idx + n_frames, timebase=timebase, drop_frame=eff_df)

    # Write CinemaDNG sidecar JSON (100% schema-compatible with in-camera raw_stack_c2_v1 C0001_CDNG.JSON!)
    sidecar: dict[str, Any] = {
        "format": "CinemaDNG 1.4",
        "packager": f"cinema_dng_packager.py {PACKAGER_VERSION}",
        "clip_id": eff_clip,
        "reel_name": eff_reel,
        "camera": f"{first_info.make} {first_info.model}",
        "sensor": "IMX710 14-bit Linear Bayer RGGB",
        "width": first_info.width,
        "height": first_info.height,
        "frame_count": n_frames,
        "fps_num": fps_num,
        "fps_den": fps_den,
        "fps_label": fps_label,
        "drop_frame": eff_df,
        "start_tc": start_tc_final,
        "end_tc": end_tc_inclusive,
        "end_tc_exclusive": end_tc_exclusive,
        "black_level": first_info.black_level,
        "white_level": first_info.white_level,
        "dng_tags": 31,
        "total_bytes": total_dng_bytes,
    }
    if slate_meta:
        sidecar["slate"] = {
            k: slate_meta[k]
            for k in (
                "scene", "shot", "take", "camera_id", "reel",
                "lens_model", "lens", "focal_mm", "aperture", "shutter",
                "iso", "wb_k", "anamorphic_par", "comments",
            )
            if k in slate_meta
        }

    sidecar_name = f"{eff_clip}_CDNG.JSON"
    _atomic_write_bytes_safe(
        clip_dir_resolved / sidecar_name,
        (json.dumps(sidecar, indent=2) + "\n").encode("utf-8"),
        root=out_root,
    )

    # Write CMX 3600 EDL
    edl_name = f"{eff_clip}.edl"
    edl_text = build_cmx3600_edl(
        clip_id=eff_clip,
        reel_name=eff_reel,
        start_tc=start_tc_final,
        end_tc_exclusive=end_tc_exclusive,
        duration_frames=n_frames,
        timebase=timebase,
        drop_frame=eff_df,
        fps_label=fps_label,
        slate_meta=slate_meta or None,
    )
    _atomic_write_bytes_safe(clip_dir_resolved / edl_name, edl_text.encode("utf-8"), root=out_root)

    # Write DaVinci Resolve Import Manifest CSV
    csv_name = f"{eff_clip}_resolve_manifest.csv"
    lens_str = sanitize_flat_text(slate_meta.get("lens_model") or slate_meta.get("lens") or first_info.lens_model, 96)
    iso_val = slate_meta.get("iso") or (first_info.iso if first_info.iso > 0 else "")
    wb_val = f"{slate_meta['wb_k']}K" if slate_meta.get("wb_k") else ""
    csv_text = build_resolve_manifest_csv({
        "File Name": f"{eff_clip}_[000001-{n_frames:06d}].DNG",
        "Clip Directory": eff_clip,
        "Reel Name": eff_reel,
        "Start TC": start_tc_final,
        "End TC": end_tc_exclusive,
        "Duration Frames": n_frames,
        "Frame Rate": fps_label,
        "Resolution": f"{first_info.width}x{first_info.height}",
        "Bit Depth": "14-bit Linear Bayer (16-bit container)",
        "Color Science": "CinemaDNG 1.4 / Sony ILCE-7CM2 IMX710 Dual-Illuminant",
        "Scene": sanitize_flat_text(slate_meta.get("scene", ""), 32),
        "Shot": sanitize_flat_text(slate_meta.get("shot", ""), 32),
        "Take": sanitize_flat_text(slate_meta.get("take", ""), 32),
        "Camera #": sanitize_flat_text(slate_meta.get("camera_id", "A"), 16),
        "Lens": lens_str,
        "ISO": iso_val,
        "White Balance": wb_val,
        "Comments": sanitize_flat_text(slate_meta.get("comments", ""), 160),
    })
    _atomic_write_bytes_safe(clip_dir_resolved / csv_name, csv_text.encode("utf-8"), root=out_root)

    return {
        "ok": True,
        "action": "package",
        "packager": f"cinema_dng_packager.py {PACKAGER_VERSION}",
        "clip_id": eff_clip,
        "reel_name": eff_reel,
        "width": first_info.width,
        "height": first_info.height,
        "frame_count": n_frames,
        "fps_num": fps_num,
        "fps_den": fps_den,
        "fps_label": fps_label,
        "drop_frame": eff_df,
        "start_tc": start_tc_final,
        "end_tc": end_tc_inclusive,
        "end_tc_exclusive": end_tc_exclusive,
        "total_dng_bytes": total_dng_bytes,
        "outputs": {
            "clip_dir_name": eff_clip,
            "sidecar_json": sidecar_name,
            "edl": edl_name,
            "resolve_manifest_csv": csv_name,
        },
        "frames": frame_records,
    }


# =============================================================================
# 7. Subcommand 2: Strict TIFF 6.0 / DNG 1.4 / CinemaDNG 1.4 Sequence Validator
# =============================================================================
def parse_and_validate_cdng_frame(
    path: Path,
    *,
    check_pixels: bool = True,
) -> tuple[dict[int, dict[str, Any]], list[str]]:
    errors: list[str] = []
    tags: dict[int, dict[str, Any]] = {}
    data = path.read_bytes()

    if len(data) < 16:
        return tags, [f"{path.name}: file too small ({len(data)} bytes)"]
    if data[0:2] != b"II":
        return tags, [f"{path.name}: not little-endian TIFF ({data[0:2]!r})"]
    magic, ifd0_off = struct.unpack_from("<HI", data, 2)
    if magic != 42:
        return tags, [f"{path.name}: invalid TIFF magic {magic}"]
    if ifd0_off < 8 or ifd0_off + 2 > len(data):
        return tags, [f"{path.name}: IFD0 offset 0x{ifd0_off:x} out of range"]

    nent, = struct.unpack_from("<H", data, ifd0_off)
    end_ifd = ifd0_off + 2 + nent * 12 + 4
    if end_ifd > len(data):
        return tags, [f"{path.name}: IFD0 ({nent} entries) truncated"]

    prev_tag = -1
    for i in range(nent):
        eoff = ifd0_off + 2 + i * 12
        tag, typ, cnt, voff = struct.unpack_from("<HHII", data, eoff)
        if tag <= prev_tag:
            errors.append(f"{path.name}: IFD0 tags NOT strictly ascending ({prev_tag} -> {tag})")
        prev_tag = tag
        if typ not in TIFF_TYPES:
            errors.append(f"{path.name}: unknown TIFF type {typ} on tag {tag}")
            continue
        tname, esz = TIFF_TYPES[typ]
        tot = cnt * esz
        if tot <= 4:
            raw = data[eoff + 8 : eoff + 8 + tot]
        else:
            if voff + tot > len(data):
                errors.append(f"{path.name}: tag {tag} out of bounds (off={voff}, len={tot})")
                continue
            raw = data[voff : voff + tot]

        val: Any
        if typ in (1, 7):
            val = list(raw)
        elif typ == 2:
            if not raw.endswith(b"\x00"):
                errors.append(f"{path.name}: ASCII tag {tag} missing NUL terminator")
                val = raw.decode("ascii", errors="replace")
            else:
                val = raw[:-1].decode("ascii", errors="replace")
        elif typ == 3:
            vals = list(struct.unpack(f"<{cnt}H", raw))
            val = vals[0] if cnt == 1 else vals
        elif typ == 4:
            vals = list(struct.unpack(f"<{cnt}I", raw))
            val = vals[0] if cnt == 1 else vals
        elif typ == 5:
            nums = struct.unpack(f"<{2 * cnt}I", raw)
            val = [[nums[2 * k], nums[2 * k + 1]] for k in range(cnt)]
        elif typ == 10:
            nums = struct.unpack(f"<{2 * cnt}i", raw)
            val = [[nums[2 * k], nums[2 * k + 1]] for k in range(cnt)]
        else:
            val = raw.hex()

        tags[tag] = {
            "name": CDNG_TAG_NAMES.get(tag, f"Tag_{tag}"),
            "type": tname,
            "count": cnt,
            "value": val,
        }

    next_ifd, = struct.unpack_from("<I", data, ifd0_off + 2 + nent * 12)
    if next_ifd != 0:
        errors.append(f"{path.name}: expected next_ifd == 0, got {next_ifd}")

    missing = [tid for tid in REQUIRED_CDNG_TAG_IDS if tid not in tags]
    if missing:
        errors.append(f"{path.name}: missing required CinemaDNG 1.4 tags: {missing}")
        return tags, errors

    def _scalar_int_tag(tid: int, allowed_types: tuple[str, ...] = ("SHORT", "LONG")) -> int | None:
        entry = tags[tid]
        if entry["type"] not in allowed_types or entry["count"] != 1 or not isinstance(entry["value"], int):
            errors.append(f"{path.name}: tag {tid} ({entry['name']}) invalid type/count ({entry['type']} x{entry['count']})")
            return None
        return int(entry["value"])

    def _is_rational_pairs(val: Any, expected_len: int) -> bool:
        return (
            isinstance(val, list)
            and len(val) == expected_len
            and all(
                isinstance(pair, list)
                and len(pair) == 2
                and isinstance(pair[0], int)
                and isinstance(pair[1], int)
                for pair in val
            )
        )

    w = _scalar_int_tag(256)
    h = _scalar_int_tag(257)
    if w is None or h is None:
        return tags, errors
    if w < MIN_IMAGE_DIM or h < MIN_IMAGE_DIM or (w & 1) or (h & 1):
        errors.append(f"{path.name}: invalid dimensions {w}x{h}")
    if tags[254]["value"] != 0:
        errors.append(f"{path.name}: NewSubfileType != 0 ({tags[254]['value']})")
    if tags[258]["value"] != 16:
        errors.append(f"{path.name}: BitsPerSample != 16 ({tags[258]['value']})")
    if tags[259]["value"] != 1:
        errors.append(f"{path.name}: Compression != 1 ({tags[259]['value']})")
    if tags[262]["value"] != 32803:
        errors.append(f"{path.name}: PhotometricInterpretation != 32803 ({tags[262]['value']})")
    if tags[277]["value"] != 1:
        errors.append(f"{path.name}: SamplesPerPixel != 1 ({tags[277]['value']})")
    if tags[278]["value"] != h:
        errors.append(f"{path.name}: RowsPerStrip ({tags[278]['value']}) != ImageLength ({h})")
    if tags[284]["value"] != 1:
        errors.append(f"{path.name}: PlanarConfiguration != 1")
    if tags[33421]["value"] != [2, 2]:
        errors.append(f"{path.name}: CFARepeatPatternDim != [2, 2]")
    if tags[33422]["value"] != [0, 1, 1, 2]:
        errors.append(f"{path.name}: CFAPattern != [0, 1, 1, 2] (RGGB)")
    if tags[50706]["type"] != "BYTE" or tags[50706]["count"] != 4 or tags[50706]["value"] < [1, 4, 0, 0]:
        errors.append(f"{path.name}: DNGVersion {tags[50706]['value']} < 1.4.0.0")
    if tags[50707]["type"] != "BYTE" or tags[50707]["count"] != 4 or tags[50707]["value"] < [1, 4, 0, 0]:
        errors.append(f"{path.name}: DNGBackwardVersion {tags[50707]['value']} < 1.4.0.0")
    if tags[50829]["value"] != [0, 0, h, w]:
        errors.append(f"{path.name}: ActiveArea {tags[50829]['value']} != [0, 0, {h}, {w}]")

    # Validate non-singular ColorMatrix1/2 and positive AsShotNeutral
    for cm_tag in (50721, 50722):
        rats = tags[cm_tag]["value"]
        if tags[cm_tag]["type"] != "SRATIONAL" or not _is_rational_pairs(rats, 9) or any(d == 0 for _, d in rats):
            errors.append(f"{path.name}: invalid ColorMatrix tag {cm_tag}")
        else:
            m = [n / d for n, d in rats]
            det = (
                m[0] * (m[4] * m[8] - m[5] * m[7])
                - m[1] * (m[3] * m[8] - m[5] * m[6])
                + m[2] * (m[3] * m[7] - m[4] * m[6])
            )
            if abs(det) <= 0.05:
                errors.append(f"{path.name}: ColorMatrix tag {cm_tag} near-singular (det={det:.4f})")

    neut = tags[50728]["value"]
    if tags[50728]["type"] != "RATIONAL" or not _is_rational_pairs(neut, 3) or not all(n > 0 and d > 0 for n, d in neut):
        errors.append(f"{path.name}: invalid AsShotNeutral {neut}")

    # Validate FrameRate & ReelName & TimeCodes structure
    fps_val = tags[51044]["value"]
    if tags[51044]["type"] != "SRATIONAL" or not _is_rational_pairs(fps_val, 1) or fps_val[0][0] <= 0 or fps_val[0][1] <= 0:
        errors.append(f"{path.name}: invalid FrameRate (51044): {fps_val}")
    if tags[51043]["type"] != "BYTE" or tags[51043]["count"] != 8:
        errors.append(f"{path.name}: TimeCodes (51043) must be 8 BYTEs")
    if tags[51081]["type"] != "ASCII" or not str(tags[51081]["value"]).strip():
        errors.append(f"{path.name}: ReelName (51081) must be non-empty ASCII")

    pix_off = _scalar_int_tag(273)
    strip_bytes = _scalar_int_tag(279)
    if pix_off is not None and strip_bytes is not None:
        expected_strip = w * h * 2
        if pix_off % 16 != 0:
            errors.append(f"{path.name}: StripOffsets {pix_off} is not 16-byte aligned")
        if strip_bytes != expected_strip:
            errors.append(f"{path.name}: StripByteCounts {strip_bytes} != W*H*2 ({expected_strip})")
        if len(data) != pix_off + strip_bytes:
            errors.append(f"{path.name}: file size {len(data)} != StripOffsets+StripByteCounts ({pix_off + strip_bytes})")
        elif check_pixels:
            wl = _scalar_int_tag(50717)
            if wl is not None:
                px = array.array("H")
                px.frombytes(data[pix_off : pix_off + strip_bytes])
                if sys.byteorder != "little":
                    px.byteswap()
                mx = max(px, default=0)
                if mx > wl or mx > RAW14_MAX:
                    errors.append(f"{path.name}: pixel value {mx} exceeds 14-bit ceiling (WhiteLevel={wl})")

    return tags, errors


def validate_cinemadng_sequence(
    seq_dir: str | Path,
    *,
    expected_frames: int | None = None,
    check_pixels: bool = True,
) -> dict[str, Any]:
    """Validate an in-camera `/DCIM/104CDNG/Cxxxx/` or host-packaged CinemaDNG 1.4 sequence."""
    root = validate_existing_dir(seq_dir, "CinemaDNG sequence directory")
    dng_candidates = [
        p for p in root.iterdir()
        if p.name.lower().endswith(".dng") and not p.name.startswith("._")
    ]
    dng_candidates.sort(key=_natural_sort_key)

    errors: list[str] = []
    warnings: list[str] = []

    if not dng_candidates:
        return {
            "ok": False,
            "action": "validate",
            "frame_count": 0,
            "errors": [f"No .DNG files found in {root.name}"],
            "warnings": [],
        }

    validated_dngs: list[Path] = []
    for cand in dng_candidates:
        try:
            validated_dngs.append(validate_file_inside_root(cand, root, max_bytes=MAX_ARW_BYTES))
        except ValueError as exc:
            errors.append(str(exc))

    if expected_frames is not None and len(validated_dngs) != expected_frames:
        errors.append(f"Expected {expected_frames} frames, found {len(validated_dngs)}")

    ref_w = ref_h = 0
    ref_fps: tuple[int, int] | None = None
    ref_reel = ""
    ref_tb = 24
    ref_df = False
    prev_frame_num: int | None = None
    frames_out: list[dict[str, Any]] = []

    for idx, dng_p in enumerate(validated_dngs):
        tags, f_errs = parse_and_validate_cdng_frame(dng_p, check_pixels=check_pixels)
        errors.extend(f_errs)
        if not tags or any(tid not in tags for tid in (256, 257, 51043, 51044, 51081)):
            continue

        w_raw = tags[256]["value"]
        h_raw = tags[257]["value"]
        fps_raw = tags[51044]["value"]
        tc_bcd = tags[51043]["value"]
        if (
            not isinstance(w_raw, int)
            or not isinstance(h_raw, int)
            or not (isinstance(fps_raw, list) and len(fps_raw) == 1 and isinstance(fps_raw[0], list) and len(fps_raw[0]) == 2)
            or not (isinstance(tc_bcd, list) and len(tc_bcd) == 8 and all(isinstance(x, int) for x in tc_bcd))
        ):
            continue
        w = int(w_raw)
        h = int(h_raw)
        fps_num, fps_den = int(fps_raw[0][0]), int(fps_raw[0][1])
        tb = max(1, int(round(fps_num / fps_den))) if fps_den > 0 else 24
        reel = str(tags[51081]["value"])

        tc_str = ""
        is_df = False
        cur_frame_num: int | None = None
        try:
            tc_str, is_df, _ = decode_smpte_bcd(tc_bcd, timebase=tb)
            cur_frame_num = tc_to_frames(tc_str, timebase=tb, drop_frame=is_df)
        except ValueError as exc:
            errors.append(f"{dng_p.name}: {exc}")

        if idx == 0:
            ref_w, ref_h = w, h
            ref_fps = (fps_num, fps_den)
            ref_reel = reel
            ref_tb = tb
            ref_df = is_df
            prev_frame_num = cur_frame_num
        else:
            if (w, h) != (ref_w, ref_h):
                errors.append(f"{dng_p.name}: dimension mismatch {w}x{h} != {ref_w}x{ref_h}")
            if (fps_num, fps_den) != ref_fps:
                errors.append(f"{dng_p.name}: FrameRate mismatch {fps_num}/{fps_den} != {ref_fps}")
            if reel != ref_reel:
                errors.append(f"{dng_p.name}: ReelName mismatch '{reel}' != '{ref_reel}'")
            if is_df != ref_df:
                errors.append(f"{dng_p.name}: drop-frame flag changed mid-sequence")
            if prev_frame_num is not None and cur_frame_num is not None:
                _, _, _, _, f_day = _df_constants(ref_tb)
                expected_num = (prev_frame_num + 1) % f_day
                if cur_frame_num != expected_num:
                    exp_tc = frames_to_tc(expected_num, timebase=ref_tb, drop_frame=ref_df)
                    errors.append(
                        f"{dng_p.name}: SMPTE TimeCodes discontinuity (got {tc_str}, expected {exp_tc})"
                    )
                prev_frame_num = cur_frame_num

        frames_out.append({
            "frame": idx + 1,
            "file": dng_p.name,
            "tags_count": len(tags),
            "timecode": tc_str,
            "timecode_bcd_hex": bytes(int(x) & 0xFF for x in tc_bcd).hex(),
        })

    # Optional sidecar *_CDNG.JSON verification
    sidecar_checked = False
    sidecars = sorted(p for p in root.iterdir() if p.name.upper().endswith("_CDNG.JSON"))
    if sidecars:
        sc_path = validate_file_inside_root(sidecars[0], root, max_bytes=MAX_JSON_BYTES)
        sidecar_checked = True
        try:
            sc = json.loads(sc_path.read_text(encoding="utf-8"))
            if not isinstance(sc, dict):
                errors.append(f"{sc_path.name}: sidecar JSON root must be an object")
                sc = None
            if sc is not None and sc.get("format") != "CinemaDNG 1.4":
                errors.append(f"{sc_path.name}: format != 'CinemaDNG 1.4'")
            if sc is not None:
                if sc.get("frame_count") != len(validated_dngs):
                    errors.append(f"{sc_path.name}: frame_count ({sc.get('frame_count')}) != {len(validated_dngs)}")
                if ref_w and (sc.get("width") != ref_w or sc.get("height") != ref_h):
                    errors.append(f"{sc_path.name}: dims {sc.get('width')}x{sc.get('height')} != {ref_w}x{ref_h}")
                if ref_reel and sc.get("reel_name") != ref_reel:
                    errors.append(f"{sc_path.name}: reel_name '{sc.get('reel_name')}' != '{ref_reel}'")
                if ref_fps and (sc.get("fps_num") != ref_fps[0] or sc.get("fps_den") != ref_fps[1]):
                    errors.append(f"{sc_path.name}: fps {sc.get('fps_num')}/{sc.get('fps_den')} != {ref_fps[0]}/{ref_fps[1]}")
                if frames_out:
                    if sc.get("start_tc") != frames_out[0]["timecode"]:
                        errors.append(f"{sc_path.name}: start_tc '{sc.get('start_tc')}' != '{frames_out[0]['timecode']}'")
                    if sc.get("end_tc") != frames_out[-1]["timecode"]:
                        errors.append(f"{sc_path.name}: end_tc '{sc.get('end_tc')}' != '{frames_out[-1]['timecode']}'")
        except (json.JSONDecodeError, ValueError) as exc:
            errors.append(f"{sc_path.name}: malformed sidecar JSON: {exc}")
    else:
        warnings.append("No *_CDNG.JSON sidecar found in sequence directory")

    return {
        "ok": len(errors) == 0,
        "action": "validate",
        "packager": f"cinema_dng_packager.py {PACKAGER_VERSION}",
        "frame_count": len(validated_dngs),
        "width": ref_w,
        "height": ref_h,
        "reel_name": ref_reel,
        "fps_num": ref_fps[0] if ref_fps else 0,
        "fps_den": ref_fps[1] if ref_fps else 0,
        "drop_frame": ref_df,
        "start_tc": frames_out[0]["timecode"] if frames_out else "",
        "end_tc": frames_out[-1]["timecode"] if frames_out else "",
        "sidecar_checked": sidecar_checked,
        "errors": errors,
        "warnings": warnings,
        "frames": frames_out,
    }


# =============================================================================
# 8. CLI Entrypoint
# =============================================================================
def _write_json_report(report_path: str | Path, payload: dict[str, Any]) -> None:
    _reject_unsafe_raw_path(report_path, "json report path")
    p = Path(str(report_path).strip())
    _check_no_symlink_ancestors(p, "json report path")
    p.parent.mkdir(parents=True, exist_ok=True)
    _atomic_write_bytes_safe(p, (json.dumps(payload, indent=2) + "\n").encode("utf-8"))


def main(argv: Sequence[str] | None = None) -> int:
    ap = argparse.ArgumentParser(
        prog="cinema_dng_packager.py",
        description="Sony ILCE-7CM2 Uncompressed 14-Bit ARW -> CinemaDNG 1.4 Packager & Validator (v29.0)",
    )
    sub = ap.add_subparsers(dest="cmd", required=True)

    p_pkg = sub.add_parser("package", help="Convert a folder of uncompressed 14-bit .ARW bursts into CinemaDNG 1.4")
    p_pkg.add_argument("--input-dir", required=True, help="Directory containing Sony uncompressed 14-bit .ARW files")
    p_pkg.add_argument("--output-dir", required=True, help="Destination root directory for CinemaDNG clip folder")
    p_pkg.add_argument("--clip-id", default="C0001", help="Clip identifier (default: C0001)")
    p_pkg.add_argument("--reel", default=None, help="CinemaDNG ReelName tag (default: A001_<clip_id>)")
    p_pkg.add_argument("--fps", default=None, help="Frame rate: 23.976, 24, 25, 29.97, 30, 50, 59.94, 60")
    p_pkg.add_argument("--start-tc", default=None, help="Starting SMPTE timecode (e.g. 01:00:00:00)")
    p_pkg.add_argument("--drop-frame", action="store_true", help="Use SMPTE Drop-Frame TC (29.97/59.94 only)")
    p_pkg.add_argument("--slate", default=None, help="Optional Cinema Lab *_SLATE.JSON metadata sidecar to merge")
    p_pkg.add_argument("--no-clamp14", action="store_true", help="Do not clamp pixels > 16383")
    p_pkg.add_argument("--json-report", default=None, help="Optional JSON summary report output path")

    p_val = sub.add_parser("validate", help="Validate an in-camera or host-packaged CinemaDNG 1.4 sequence")
    p_val.add_argument("--seq-dir", required=True, help="CinemaDNG clip directory (e.g. /DCIM/104CDNG/C0001)")
    p_val.add_argument("--expected-frames", type=int, default=None, help="Assert exact frame count")
    p_val.add_argument("--skip-pixel-check", action="store_true", help="Validate TIFF/CinemaDNG metadata only")
    p_val.add_argument("--json-report", default=None, help="Optional JSON validation report output path")

    args = ap.parse_args(argv)

    try:
        if args.cmd == "package":
            res = package_arw_burst(
                input_dir=args.input_dir,
                output_dir=args.output_dir,
                clip_id=args.clip_id,
                reel_name=args.reel,
                fps=args.fps,
                start_tc=args.start_tc,
                drop_frame=args.drop_frame,
                slate_path=args.slate,
                clamp14=not args.no_clamp14,
            )
            if args.json_report:
                _write_json_report(args.json_report, res)
            print(
                f"[PACKAGED PASS] {res['clip_id']} | {res['frame_count']} frames "
                f"({res['width']}x{res['height']} 14-bit) | TC {res['start_tc']} -> {res['end_tc']} "
                f"@ {res['fps_num']}/{res['fps_den']} | Reel {res['reel_name']} | "
                f"{res['total_dng_bytes']:,} B"
            )
            return 0

        if args.cmd == "validate":
            res = validate_cinemadng_sequence(
                args.seq_dir,
                expected_frames=args.expected_frames,
                check_pixels=not args.skip_pixel_check,
            )
            if args.json_report:
                _write_json_report(args.json_report, res)
            if res["ok"]:
                print(
                    f"[VALIDATE PASS] {res['frame_count']} frames ({res['width']}x{res['height']}) | "
                    f"TC {res['start_tc']} -> {res['end_tc']} @ {res['fps_num']}/{res['fps_den']} | "
                    f"Reel {res['reel_name']} | sidecar={res['sidecar_checked']}"
                )
                return 0
            print(f"[VALIDATE FAIL] {len(res['errors'])} error(s):")
            for err in res["errors"][:20]:
                print(f"  - {err}")
            return 1
    except (ValueError, FileNotFoundError, OSError) as exc:
        print(f"[ERROR] {exc}", file=sys.stderr)
        return 2
    return 1


if __name__ == "__main__":
    sys.exit(main())
