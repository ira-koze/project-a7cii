#!/usr/bin/env python3
"""
cinema_post_bridge.py — Wave 31 Camera-to-Timeline Post-Production Bridge (v31.0)
                        (Pure Python 3.10+ standard library — zero external dependencies!)

Read-only scanner & NLE metadata bridge for Sony ILCE-7CM2 (a7C II) Cinema Lab workflows.
Scans camera SD cards (`/PRIVATE/CINEMALAB/*_SLATE.JSON` + `/PRIVATE/M4ROOT/CLIP/*M01.XML`
`NonRealTimeMeta`) or in-memory uploaded XML/JSON files and exports:
  1. DaVinci Resolve Clip Metadata `.csv` (RFC 4180 quoted, complete optics/thermal/PAR/MLUT fields)
  2. Avid / DaVinci Resolve `.ale` (Avid Log Exchange: Heading / Column / Data tab-delimited)
  3. CMX 3600 `.edl` timeline & Digital Slate clap sync marker sheet (23.976/24/25/29.97/50/59.94 fps)
  4. Apple Final Cut Pro `.fcpxml` v1.10 timeline with Open Gate/6K CinemaScope formats & SLATE markers
  5. Gyroflow Open Gate & Anamorphic Readiness Report (`.json` + human summary)

Security guarantees:
  - Strictly read-only on camera SD cards (never mutates M4ROOT, DATABASE.BIN, or CINEMALAB).
  - Strict path-traversal & symlink-escape rejection (`..` segments, NUL bytes, outside-root symlinks).
  - Safe XML parsing rejecting DOCTYPE/ENTITY declarations and oversized files (> 2 MiB).
  - Redacts Sony `serialNo` fields automatically so personal hardware serials never leak into exports.
"""
from __future__ import annotations

import argparse
import csv
from dataclasses import asdict, dataclass
import io
import json
import math
import os
from pathlib import Path
import re
import stat
import sys
from typing import Any, Mapping, Sequence
import xml.etree.ElementTree as ET

BRIDGE_VERSION = "v28.0"
MAX_FILE_BYTES = 2 * 1024 * 1024
MAX_SCAN_FILES = 5000
VALID_ANAMORPHIC_PARS: tuple[float, ...] = (1.0, 1.33, 1.5, 1.6, 1.8, 2.0)
VALID_CLIP_RATINGS: frozenset[str] = frozenset({"KEEP", "OK", "NG"})
SELECT_CLIP_RATINGS: frozenset[str] = frozenset({"KEEP", "OK"})

_SAFE_STEM_RE = re.compile(r"[^A-Za-z0-9_-]+")
_TC_RE = re.compile(r"^(\d{2}):(\d{2}):(\d{2})([:;])(\d{2})$")
_SONY_LTC_HEX_RE = re.compile(r"^[0-9A-Fa-f]{8}$")
_XML_UNSAFE_RE = re.compile(r"<!\s*(DOCTYPE|ENTITY)\b", re.IGNORECASE)

# Known Sony a7C II / Project a7C II Open Gate, CinemaScope & Standard Rasters
RASTER_PROFILES: dict[tuple[int, int], tuple[str, float, str]] = {
    (3840, 2560): ("4K 3:2 Open Gate",         1.500, "full_frame_3_2"),
    (5760, 3840): ("5.7K 3:2 Open Gate",       1.500, "full_frame_3_2"),
    (6144, 4096): ("6.1K 3:2 Open Gate (PAL)", 1.500, "full_frame_3_2"),
    (6528, 4288): ("6.5K 3:2 Open Gate (PAL)", 1.522, "full_frame_3_2"),
    (1920, 1280): ("1080p 3:2 Open Gate",      1.500, "full_frame_3_2"),
    (2160, 1440): ("1440p 3:2 Open Gate EIS",  1.500, "full_frame_3_2_eis"),
    (6912, 2880): ("6.9K 2.40:1 Anamorphic",   2.400, "full_frame_3_2_squeezed_1_6x"),
    (5760, 4224): ("5.7K 4:3 Anamorphic",      1.364, "full_frame_4_3_par_1_10"),
    (5760, 2400): ("6K 2.40:1 CinemaScope",    2.400, "cinemascope_2_40"),
    (3840, 1600): ("4K 2.40:1 CinemaScope",    2.400, "cinemascope_2_40"),
    (3504, 1460): ("3.5K 2.40:1 120p Scope",   2.400, "cinemascope_2_40"),
    (3840, 2160): ("4K 16:9 UHD",              1.778, "standard_16_9"),
    (1920, 1080): ("1080p 16:9 HD",            1.778, "standard_16_9"),
}

# Canonical FPS table: key -> (nominal_float, integer_timebase, supports_df, display_label)
FPS_SPECS: dict[str, tuple[float, int, bool, str]] = {
    "23.976": (23.976, 24, False, "23.976"),
    "23.98":  (23.976, 24, False, "23.976"),
    "24":     (24.0,   24, False, "24"),
    "25":     (25.0,   25, False, "25"),
    "29.97":  (29.97,  30, True,  "29.97"),
    "30":     (30.0,   30, False, "30"),
    "50":     (50.0,   50, False, "50"),
    "59.94":  (59.94,  60, True,  "59.94"),
    "60":     (60.0,   60, False, "60"),
}


# =========================================================================
# 1. Exact SMPTE ST 12-1 Timecode Engine (23.976 / 24 / 25 / 29.97 / 50 / 59.94)
# =========================================================================
def normalize_fps(raw_fps: str | float | int | None) -> tuple[float, int, bool, str]:
    """Parse Sony captureFps/formatFps strings ('23.98p', '29.97p', '59.94i', 24) to canonical spec."""
    if raw_fps is None:
        return FPS_SPECS["23.976"]
    s = str(raw_fps).strip().lower().rstrip("pi")
    if s in FPS_SPECS:
        return FPS_SPECS[s]
    try:
        val = float(s)
    except ValueError:
        return FPS_SPECS["23.976"]
    # Snap to nearest supported broadcast rate
    best = min(FPS_SPECS.values(), key=lambda sp: abs(sp[0] - val))
    return best


def _df_constants(tb: int) -> tuple[int, int, int, int, int]:
    """Return (drop_frames, frames_per_min_non10, frames_per_10min, frames_per_hour, frames_per_day)."""
    drop = 2 if tb == 30 else (4 if tb == 60 else 0)
    if drop == 0:
        f_min = tb * 60
        f_10m = f_min * 10
        f_hr = f_10m * 6
        return (0, f_min, f_10m, f_hr, f_hr * 24)
    f_min_non10 = tb * 60 - drop
    f_10m = tb * 60 * 10 - drop * 9
    f_hr = f_10m * 6
    f_day = f_hr * 24
    return (drop, f_min_non10, f_10m, f_hr, f_day)


def tc_to_frames(tc: str, fps: float | str = 23.976, drop_frame: bool | None = None) -> int:
    """Convert SMPTE TC ('HH:MM:SS:FF' or 'HH:MM:SS;FF') to exact integer frame count."""
    m = _TC_RE.match(tc.strip())
    if not m:
        raise ValueError(f"Invalid SMPTE timecode '{tc}'")
    hh, mm, ss, sep, ff = int(m.group(1)), int(m.group(2)), int(m.group(3)), m.group(4), int(m.group(5))
    _, tb, supports_df, _ = normalize_fps(fps)
    df = (sep == ";") if drop_frame is None else bool(drop_frame)
    if df and not supports_df:
        df = False
    if not (0 <= hh <= 23 and 0 <= mm <= 59 and 0 <= ss <= 59 and 0 <= ff < tb):
        raise ValueError(f"Timecode components out of range for {tb} fps: '{tc}'")
    drop, _, _, _, _ = _df_constants(tb)
    if df and ss == 0 and (mm % 10) != 0 and ff < drop:
        raise ValueError(f"Invalid drop-frame timecode '{tc}' (frames 00..{drop - 1:02d} are dropped)")
    raw = ((hh * 3600 + mm * 60 + ss) * tb) + ff
    if df:
        total_min = hh * 60 + mm
        raw -= drop * (total_min - (total_min // 10))
    return raw


def frames_to_tc(frames: int, fps: float | str = 23.976, drop_frame: bool = False) -> str:
    """Convert exact integer frame count to SMPTE TC string (wraps cleanly at 24 hours)."""
    _, tb, supports_df, _ = normalize_fps(fps)
    df = bool(drop_frame) and supports_df
    drop, f_min_non10, f_10m, _, f_day = _df_constants(tb)
    total = int(frames) % f_day
    if df and drop > 0:
        d = total // f_10m
        m = total % f_10m
        if m >= drop:
            adj = total + drop * 9 * d + drop * ((m - drop) // f_min_non10)
        else:
            adj = total + drop * 9 * d
    else:
        adj = total
    ff = adj % tb
    ss = (adj // tb) % 60
    mm = (adj // (tb * 60)) % 60
    hh = (adj // (tb * 3600)) % 24
    sep = ";" if df else ":"
    return f"{hh:02d}:{mm:02d}:{ss:02d}{sep}{ff:02d}"


def add_frames_to_tc(tc: str, delta_frames: int, fps: float | str = 23.976, drop_frame: bool | None = None) -> str:
    """Add (or subtract) integer frames to a SMPTE TC string cleanly."""
    _, _, supports_df, _ = normalize_fps(fps)
    inferred_df = (";" in tc) if drop_frame is None else bool(drop_frame)
    df = inferred_df and supports_df
    base = tc_to_frames(tc, fps=fps, drop_frame=df)
    return frames_to_tc(base + int(delta_frames), fps=fps, drop_frame=df)


def decode_sony_ltc_value(raw_val: str, tb: int = 24) -> tuple[str, bool]:
    """Decode Sony NonRealTimeMeta LtcChange/@value (reversed BCD FFSSMMHH) or standard TC string."""
    s = raw_val.strip()
    if _TC_RE.match(s):
        return s, (";" in s)
    if _SONY_LTC_HEX_RE.match(s):
        # Sony XAVC stores little-endian BCD bytes: [FF][SS][MM][HH]
        # High bit 0x40 on FF byte flags SMPTE Drop-Frame in Sony NonRealTimeMeta.
        b_ff = int(s[0:2], 16)
        b_ss = int(s[2:4], 16)
        b_mm = int(s[4:6], 16)
        b_hh = int(s[6:8], 16)
        drop = bool(b_ff & 0x40)
        ff_bcd = b_ff & 0x3F
        ss_bcd = b_ss & 0x7F
        mm_bcd = b_mm & 0x7F
        hh_bcd = b_hh & 0x3F

        def _bcd(v: int) -> int:
            hi, lo = (v >> 4) & 0xF, v & 0xF
            if hi <= 9 and lo <= 9:
                return hi * 10 + lo
            return v

        ff = min(max(0, _bcd(ff_bcd)), max(0, tb - 1))
        ss = min(max(0, _bcd(ss_bcd)), 59)
        mm = min(max(0, _bcd(mm_bcd)), 59)
        hh = min(max(0, _bcd(hh_bcd)), 23)
        sep = ";" if (drop and tb in (30, 60)) else ":"
        return f"{hh:02d}:{mm:02d}:{ss:02d}{sep}{ff:02d}", (sep == ";")
    return "00:00:00:00", False


# =========================================================================
# 2. Data Model & Sanitization
# =========================================================================
def _sanitize_stem(raw: str, fallback: str = "CLIP") -> str:
    stem = _SAFE_STEM_RE.sub("_", str(raw).strip()).strip("_")
    return stem[:48] if stem else fallback


def _sanitize_flat_text(val: Any) -> str:
    return " ".join(str(val or "").replace("\t", " ").replace("\r", " ").replace("\n", " ").split())


@dataclass
class ClipMetadata:
    clip_stem: str
    file_name: str
    reel: str = "A001"
    scene: str = ""
    shot: str = ""
    take: str = ""
    camera_id: str = "A"
    camera_model: str = "ILCE-7CM2"
    firmware: str = "2.01"
    start_tc: str = "00:00:00:00"
    end_tc: str = "00:00:00:00"
    duration_frames: int = 0
    duration_tc: str = "00:00:00:00"
    fps: float = 23.976
    fps_label: str = "23.976"
    drop_frame: bool = False
    width: int = 3840
    height: int = 2160
    video_codec: str = ""
    audio_channels: int = 2
    aspect_mode: str = "4K 16:9 UHD"
    open_gate: bool = False
    anamorphic_par: float = 1.0
    desqueezed_aspect: float = 1.778
    lens_model: str = ""
    focal_mm: int = 0
    aperture: str = ""
    shutter: str = ""
    iso: int = 0
    wb_k: int = 0
    focus_distance: str = ""
    crop_mode: str = "FF"
    sensor_temp_c: int | None = None
    board_temp_c: int | None = None
    film_roll_mlut: str = ""
    color_space: str = ""
    picture_profile: int | None = None
    log_shooting: bool = False
    beep_sync: bool = False
    clap_offset_frames: int = 0
    slate_seq: int = 0
    has_slate: bool = False
    has_xml: bool = False
    has_mp4: bool = False
    gyro_present: bool | None = None
    eis_mode: str = ""
    gyroflow_status: str = "CHECK_MP4_RTMD"
    gyroflow_crop_factor: float = 1.0
    gyroflow_notes: str = ""
    rating: str = ""
    creation_date: str = ""
    comments: str = ""

    def to_dict(self) -> dict[str, Any]:
        return asdict(self)


# =========================================================================
# 3. Secure Path Validation & Parsers (DIGITAL_SLATE JSON + Sony M01.XML)
# =========================================================================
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


def _check_no_symlink_ancestors(p: Path, label: str = "path") -> None:
    cur = p
    while True:
        skip_sys = sys.platform == "darwin" and str(cur) in _DARWIN_SYSTEM_LINKS
        if not skip_sys and _is_symlink_or_junction(cur):
            raise ValueError(f"Symlink or junction rejected in {label}: {cur.name or label}")
        parent = cur.parent
        if parent == cur:
            break
        cur = parent


def validate_sd_root(sd_root: str | Path) -> Path:
    """Strictly validate an SD card root directory, blocking UNC/device paths, NUL/control chars, '..' and symlinks/junctions."""
    raw = str(sd_root)
    if not raw.strip() or "\x00" in raw or any(ord(ch) < 0x20 for ch in raw):
        raise ValueError("Invalid SD card path: empty or contains NUL/control byte.")
    stripped = raw.strip()
    if stripped.startswith(("\\\\", "//", "\\/", "/\\")):
        raise ValueError("Invalid SD card path: UNC or Windows device path rejected.")
    # Reject explicit '..' traversal segments in user-supplied string
    parts = re.split(r"[\\/]+", stripped)
    if ".." in parts:
        raise ValueError("Path traversal ('..') is forbidden in SD card scan paths.")
    p = Path(stripped)
    _check_no_symlink_ancestors(p, "SD card path")
    if not p.exists():
        raise FileNotFoundError(f"SD card path does not exist: {p.name}")
    resolved = p.resolve(strict=True)
    if not resolved.is_dir():
        raise ValueError("SD card path must be a directory.")
    return resolved


def _assert_inside_root(candidate: Path, root: Path) -> Path:
    if _is_symlink_or_junction(candidate):
        raise ValueError(f"Symlink escape rejected outside SD root: {candidate.name}")
    resolved = candidate.resolve(strict=True)
    if not resolved.is_relative_to(root):
        raise ValueError(f"Symlink escape rejected outside SD root: {candidate.name}")
    if not resolved.is_file():
        raise ValueError(f"Not a regular file: {candidate.name}")
    if resolved.stat().st_size > MAX_FILE_BYTES:
        raise ValueError(f"File exceeds {MAX_FILE_BYTES:,} byte safety limit: {candidate.name}")
    return resolved


def normalize_clip_rating(raw: Any) -> str:
    """Normalize Sony A1 II style clip flag ratings to KEEP, OK, NG, or empty string."""
    tok = _sanitize_flat_text(raw).upper()
    return tok if tok in VALID_CLIP_RATINGS else ""


def filter_selects_clips(clips: Sequence[ClipMetadata], selects_only: bool = False) -> list[ClipMetadata]:
    """Filter clips for Selects-Only NLE import (keeps KEEP + OK, skips NG and unflagged)."""
    if not selects_only:
        return list(clips)
    return [c for c in clips if normalize_clip_rating(c.rating) in SELECT_CLIP_RATINGS]


def parse_clip_flags_csv_text(text: str, filename: str = "CLIP_FLAGS.CSV") -> dict[str, dict[str, str]]:
    """Parse `/PRIVATE/CINEMALAB/CLIP_FLAGS.CSV` (`clip_name,rating,smpte_tc,scene,take,utc_epoch`).

    Returns a mapping `{CLIP_STEM_UPPER: {...}}`. Chronologically later rows win on re-flag.
    """
    if len(text.encode("utf-8", errors="ignore")) > MAX_FILE_BYTES:
        raise ValueError(f"Clip flags CSV exceeds size limit: {filename}")
    cleaned = text.lstrip("\ufeff")
    lines = [ln for ln in cleaned.splitlines() if ln.strip() and not ln.lstrip().startswith("#")]
    if not lines:
        return {}
    rows = list(csv.reader(lines))
    if not rows:
        return {}

    first_lower = [c.strip().lower() for c in rows[0]]
    has_header = any(h in ("clip_name", "clip", "rating", "flag") for h in first_lower)
    if has_header:
        header = first_lower
        data_rows = rows[1:]
    else:
        header = ["clip_name", "rating", "smpte_tc", "scene", "take", "utc_epoch"]
        data_rows = rows

    flags: dict[str, dict[str, str]] = {}
    for raw_row in data_rows:
        if not raw_row:
            continue
        rec = {header[i]: raw_row[i].strip() for i in range(min(len(header), len(raw_row)))}
        raw_clip = rec.get("clip_name") or rec.get("clip") or ""
        rating = normalize_clip_rating(rec.get("rating") or rec.get("flag") or "")
        if not raw_clip or not rating:
            continue
        base_name = Path(raw_clip.replace("\\", "/")).name
        stem_no_ext = Path(base_name).stem if "." in base_name else base_name
        stem_no_ext = re.sub(r"(?:_SLATE|M\d{2})$", "", stem_no_ext, flags=re.IGNORECASE)
        stem_key = _sanitize_stem(stem_no_ext, fallback="").upper()
        if not stem_key:
            continue
        flags[stem_key] = {
            "clip_name": _sanitize_flat_text(base_name),
            "rating": rating,
            "smpte_tc": _sanitize_flat_text(rec.get("smpte_tc", "")),
            "scene": _sanitize_flat_text(rec.get("scene", "")),
            "take": _sanitize_flat_text(rec.get("take", "")),
            "utc_epoch": _sanitize_flat_text(rec.get("utc_epoch", "")),
        }
    return flags


def parse_slate_json_text(text: str, filename: str = "C0001_SLATE.JSON") -> dict[str, Any]:
    """Parse an on-camera `a7cii.slate.v1` JSON sidecar (matches digital_slate_core.h)."""
    if len(text.encode("utf-8", errors="ignore")) > MAX_FILE_BYTES:
        raise ValueError(f"Slate JSON exceeds size limit: {filename}")
    data = json.loads(text)
    if not isinstance(data, dict):
        raise ValueError(f"Slate JSON root must be an object: {filename}")
    stem_from_file = re.sub(r"_SLATE\.JSON$", "", Path(filename).name, flags=re.IGNORECASE)
    stem = _sanitize_stem(str(data.get("clip") or stem_from_file), fallback="SLATE")
    out = dict(data)
    out["_stem"] = stem
    out["_source_file"] = Path(filename).name
    return out


def _local_tag(tag: str) -> str:
    if "}" in tag:
        return tag.rsplit("}", 1)[1]
    return tag


def parse_sony_m01_xml_text(text: str, filename: str = "C0001M01.XML") -> dict[str, Any]:
    """Parse Sony XAVC `NonRealTimeMeta` XML safely (0 external deps, XXE/DOCTYPE blocked)."""
    if len(text.encode("utf-8", errors="ignore")) > MAX_FILE_BYTES:
        raise ValueError(f"Sony XML exceeds size limit: {filename}")
    if _XML_UNSAFE_RE.search(text):
        raise ValueError(f"Unsafe XML declaration (DOCTYPE/ENTITY) rejected in {filename}")
    try:
        root = ET.fromstring(text)
    except ET.ParseError as exc:
        raise ValueError(f"Malformed Sony XML '{filename}': {exc}") from exc

    stem = _sanitize_stem(
        re.sub(r"M\d{2}\.XML$", "", Path(filename).name, flags=re.IGNORECASE),
        fallback=_sanitize_stem(Path(filename).stem, fallback="CLIP"),
    )

    info: dict[str, Any] = {
        "_stem": stem,
        "_source_file": Path(filename).name,
        "duration_frames": 0,
        "creation_date": "",
        "start_tc": "",
        "drop_frame": False,
        "fps_raw": "",
        "video_codec": "",
        "width": 0,
        "height": 0,
        "aspect_attr": "",
        "audio_channels": 2,
        "manufacturer": "",
        "model_name": "",
        "gamma": "",
        "primaries": "",
        "lens_model": "",
        "focal_mm": 0,
        "aperture": "",
        "focus_distance": "",
        "iso": 0,
        "wb_k": 0,
        "eis_mode": "",
        "gyro_present": None,
        "gyro_signals": [],
        "acq_items": {},
    }

    tc_fps_hint = 24
    for elem in root.iter():
        tag = _local_tag(elem.tag)
        attrib = elem.attrib
        if tag == "Duration" and "value" in attrib:
            try:
                info["duration_frames"] = max(0, int(attrib["value"]))
            except ValueError:
                pass
        elif tag == "CreationDate" and "value" in attrib:
            info["creation_date"] = _sanitize_flat_text(attrib["value"])
        elif tag == "LtcChangeTable":
            if "tcFps" in attrib:
                try:
                    tc_fps_hint = max(1, int(round(float(attrib["tcFps"]))))
                except ValueError:
                    pass
        elif tag == "LtcChange" and not info["start_tc"]:
            if attrib.get("frameCount", "0") == "0" and "value" in attrib:
                tc_str, is_df = decode_sony_ltc_value(attrib["value"], tb=tc_fps_hint)
                info["start_tc"] = tc_str
                info["drop_frame"] = is_df
        elif tag == "VideoFrame":
            info["video_codec"] = _sanitize_flat_text(attrib.get("videoCodec", ""))
            info["fps_raw"] = _sanitize_flat_text(
                attrib.get("captureFps") or attrib.get("formatFps") or info["fps_raw"]
            )
        elif tag == "VideoLayout":
            try:
                info["width"] = int(attrib.get("pixel", "0"))
                info["height"] = int(attrib.get("numOfVerticalLine", "0"))
            except ValueError:
                pass
            info["aspect_attr"] = _sanitize_flat_text(attrib.get("aspectRatio", ""))
        elif tag == "AudioFormat":
            try:
                info["audio_channels"] = int(attrib.get("numOfChannel", "2"))
            except ValueError:
                pass
        elif tag == "Device":
            # Explicitly ignore serialNo so private camera serials never propagate!
            info["manufacturer"] = _sanitize_flat_text(attrib.get("manufacturer", ""))
            info["model_name"] = _sanitize_flat_text(attrib.get("modelName", ""))
        elif tag == "Group":
            gname = str(attrib.get("name", ""))
            if any(tok in gname.lower() for tok in ("gyro", "stabiliz", "rtmd", "imu")):
                info["gyro_signals"].append(f"Group:{gname}")
        elif tag == "ChangeTable":
            cname = str(attrib.get("name", ""))
            if any(tok in cname.lower() for tok in ("gyro", "imager", "stabiliz", "angular")):
                info["gyro_signals"].append(f"ChangeTable:{cname}")
        elif tag == "Item":
            iname = str(attrib.get("name", "")).strip()
            ival = _sanitize_flat_text(attrib.get("value", ""))
            if not iname:
                continue
            info["acq_items"][iname] = ival
            low = iname.lower()
            if low == "capturegammaequation":
                info["gamma"] = ival
            elif low == "capturecolorprimaries":
                info["primaries"] = ival
            elif low in ("lensmodelname", "lensattributes", "lensname"):
                if not info["lens_model"]:
                    info["lens_model"] = ival
            elif low in ("focallength", "focallength35mm"):
                m_f = re.search(r"(\d+(?:\.\d+)?)", ival)
                if m_f and not info["focal_mm"]:
                    info["focal_mm"] = int(round(float(m_f.group(1))))
            elif low in ("irisfnumber", "fnumber", "aperture"):
                if ival and not info["aperture"]:
                    info["aperture"] = ival if ival.lower().startswith("f") else f"f/{ival}"
            elif low in ("focusposition", "focusdistance"):
                if ival:
                    info["focus_distance"] = ival
            elif low in ("exposureindexofphotometer", "iso", "isosensitivity"):
                m_iso = re.search(r"(\d+)", ival)
                if m_iso:
                    info["iso"] = int(m_iso.group(1))
            elif low in ("whitebalance", "colortemperature"):
                m_wb = re.search(r"(\d{4,5})", ival)
                if m_wb:
                    info["wb_k"] = int(m_wb.group(1))
            elif "stabiliz" in low or "steadyshot" in low:
                info["eis_mode"] = ival
                if ival.lower() in ("true", "on", "standard", "active", "dynamic", "1"):
                    info["gyro_signals"].append(f"{iname}={ival}")
                elif ival.lower() in ("false", "off", "0"):
                    # Note: Sony still records RTMD gyro metadata when IBIS is OFF (ideal for Gyroflow!),
                    # unless GyroDataPresent is explicitly false!
                    info["gyro_signals"].append(f"{iname}={ival}")
            elif "gyro" in low or "angularvelocity" in low or "rtmd" in low:
                info["gyro_signals"].append(f"{iname}={ival}")
                if ival.lower() in ("true", "yes", "1", "present", "available"):
                    info["gyro_present"] = True
                elif ival.lower() in ("false", "no", "0", "none", "absent"):
                    info["gyro_present"] = False

    if info["gyro_present"] is None and any(
        tok in " ".join(info["gyro_signals"]).lower()
        for tok in ("gyro", "angularvelocity", "rtmd", "imu")
    ):
        info["gyro_present"] = True

    return info


def _probe_mp4_rtmd_signature(mp4_path: Path) -> bool:
    """Read-only probe of MP4 head/tail boxes (max 2 MiB) for Sony `rtmd` gyro metadata track."""
    try:
        size = mp4_path.stat().st_size
        with mp4_path.open("rb") as fh:
            head = fh.read(min(size, 512 * 1024))
            if b"rtmd" in head:
                return True
            if size > 512 * 1024:
                seek_pos = max(0, size - 1536 * 1024)
                fh.seek(seek_pos)
                tail = fh.read(1536 * 1024)
                if b"rtmd" in tail:
                    return True
    except OSError:
        return False
    return False


def _classify_raster_and_gyroflow(
    width: int,
    height: int,
    crop_mode: str,
    user_par: float,
    eis_mode: str,
    gyro_present: bool | None,
    has_xml: bool,
    has_mp4: bool,
    mp4_rtmd: bool,
) -> tuple[str, bool, float, float, str, float, str]:
    """Compute Open Gate mode, effective PAR, de-squeezed aspect, Gyroflow status & crop factor."""
    prof = RASTER_PROFILES.get((width, height))
    if prof is not None:
        mode_name, raw_aspect, _ = prof
        is_og = "Open Gate" in mode_name or "Anamorphic" in mode_name or "CinemaScope" in mode_name
    elif width > 0 and height > 0:
        raw_aspect = width / float(height)
        is_og = abs(raw_aspect - 1.5) < 0.08 or abs(raw_aspect - 2.4) < 0.08 or abs(raw_aspect - 1.333) < 0.08
        mode_name = f"{width}x{height} ({raw_aspect:.2f}:1)"
    else:
        raw_aspect = 1.778
        is_og = False
        mode_name = "Unknown"

    # Effective PAR: respect user-selected anamorphic de-squeeze (or native 1.10 for 5.7K 4:3)
    eff_par = float(user_par) if user_par > 0.0 else 1.0
    if abs(eff_par - 1.0) < 1e-4 and (width, height) == (5760, 4224):
        eff_par = 1.10
    desqueezed = round((width * eff_par) / float(height), 3) if (width > 0 and height > 0) else round(raw_aspect * eff_par, 3)

    # Sensor crop factor: 1.00 Full-Frame vs 1.50 APS-C/S35, plus 1.10x for Active/Dynamic EIS
    crop_factor = 1.50 if str(crop_mode).upper() in ("APSC", "APS-C", "S35") else 1.00
    eis_low = eis_mode.lower()
    if any(k in eis_low for k in ("active", "dynamic")):
        crop_factor = round(crop_factor * 1.10, 3)

    # Gyroflow readiness classification
    notes: list[str] = []
    if mp4_rtmd or gyro_present is True:
        status = "READY"
        notes.append("Sony RTMD/Gyro telemetry stream confirmed.")
    elif gyro_present is False:
        status = "MISSING_GYRO"
        notes.append("XML indicates gyro stream absent/disabled; Gyroflow auto-sync unavailable.")
    elif not has_xml:
        status = "MISSING_GYRO"
        notes.append("No Sony M01.XML NonRealTimeMeta found (slate-only entry).")
    elif has_mp4:
        status = "MISSING_GYRO"
        notes.append("Companion MP4 scanned without `rtmd` metadata box.")
    else:
        status = "CHECK_MP4_RTMD"
        notes.append("M01.XML parsed; supply companion .MP4 in Gyroflow to verify embedded `rtmd` track.")

    if is_og:
        notes.append(f"Open Gate / Cinema raster ({width}x{height}) — select matching 3:2 / CinemaScope lens profile in Gyroflow.")
    if abs(eff_par - 1.0) > 0.01:
        notes.append(f"Apply {eff_par:.2f}x horizontal anamorphic de-squeeze ({desqueezed:.2f}:1 delivery aspect).")
    if any(k in eis_low for k in ("active", "dynamic")):
        notes.append("Active/Dynamic EIS was ON (1.10x crop); Gyroflow performs best with IBIS=Off or Standard.")

    return mode_name, is_og, eff_par, desqueezed, status, crop_factor, " ".join(notes)


def merge_clip_records(
    slates: Sequence[Mapping[str, Any]],
    xmls: Sequence[Mapping[str, Any]],
    *,
    mp4_rtmd_by_stem: Mapping[str, bool] | None = None,
    clip_flags_by_stem: Mapping[str, Any] | None = None,
    selects_only: bool = False,
    anamorphic_par: float = 1.0,
    default_fps: float | str = 23.976,
    camera_id: str = "A",
    default_clap_offset_frames: int = 0,
) -> list[ClipMetadata]:
    """Join matched *_SLATE.JSON, *M01.XML, and CLIP_FLAGS.CSV records into unified timeline ClipMetadata entries."""
    mp4_map = mp4_rtmd_by_stem or {}
    flags_map: dict[str, Mapping[str, Any] | str] = {}
    for raw_k, raw_v in (clip_flags_by_stem or {}).items():
        raw_s = str(raw_k).strip()
        if not raw_s:
            continue
        bn = Path(raw_s.replace("\\", "/")).name
        st = Path(bn).stem if "." in bn else bn
        st = re.sub(r"(?:_SLATE|M\d{2})$", "", st, flags=re.IGNORECASE)
        nk = _sanitize_stem(st, fallback="").upper()
        if nk:
            flags_map[nk] = raw_v
    xml_by_stem = {str(x["_stem"]).upper(): x for x in xmls}
    slate_by_stem = {str(s["_stem"]).upper(): s for s in slates}

    all_stems = sorted(set(xml_by_stem.keys()) | set(slate_by_stem.keys()))
    clips: list[ClipMetadata] = []

    for key in all_stems:
        x = xml_by_stem.get(key)
        s = slate_by_stem.get(key)
        stem = str((x or s)["_stem"])  # type: ignore[index]

        # FPS & Drop-Frame determination
        fps_raw = (x.get("fps_raw") if x else "") or (s.get("fps") if s else "") or default_fps
        fps_val, tb, supports_df, fps_label = normalize_fps(fps_raw)
        xml_tc = str(x.get("start_tc") or "") if x else ""
        slate_tc = str(s.get("tc") or "") if s else ""
        start_tc = xml_tc or slate_tc or "00:00:00:00"
        drop_frame = bool((x and x.get("drop_frame")) or (";" in start_tc)) and supports_df
        # Re-normalize start_tc separator cleanly
        try:
            start_tc = frames_to_tc(tc_to_frames(start_tc, fps=fps_val, drop_frame=drop_frame), fps=fps_val, drop_frame=drop_frame)
        except ValueError:
            start_tc = frames_to_tc(0, fps=fps_val, drop_frame=drop_frame)

        # Duration in frames
        dur_frames = int(x.get("duration_frames") or 0) if x else 0
        if dur_frames <= 0 and s and s.get("rec_time_s"):
            dur_frames = int(round(int(s["rec_time_s"]) * tb))
        if dur_frames <= 0:
            dur_frames = tb * 5  # safe 5-second default for slate-only marker entries
        end_tc = add_frames_to_tc(start_tc, dur_frames, fps=fps_val, drop_frame=drop_frame)
        duration_tc = frames_to_tc(dur_frames, fps=fps_val, drop_frame=False)

        # Resolution & optics
        width = int((x.get("width") if x else 0) or (s.get("width") if s else 0) or 3840)
        height = int((x.get("height") if x else 0) or (s.get("height") if s else 0) or 2160)
        crop_mode = str((s.get("crop") if s else "") or "FF").upper()

        slate_par = float(s.get("anamorphic_par") or s.get("de_squeeze") or 0.0) if s else 0.0
        par_in = slate_par if slate_par > 0.0 else float(anamorphic_par)

        has_mp4 = key in mp4_map
        mp4_rtmd = bool(mp4_map.get(key, False))
        eis_mode = str(x.get("eis_mode") or "") if x else ""
        gyro_present = x.get("gyro_present") if x else None

        aspect_mode, is_og, eff_par, desq_aspect, gf_status, gf_crop, gf_notes = _classify_raster_and_gyroflow(
            width=width,
            height=height,
            crop_mode=crop_mode,
            user_par=par_in,
            eis_mode=eis_mode,
            gyro_present=gyro_present,
            has_xml=(x is not None),
            has_mp4=has_mp4,
            mp4_rtmd=mp4_rtmd,
        )

        # Roll / Scene / Take / Camera ID (safely coerce numeric & alphanumeric values like '14A', 'A001')
        cam_letter = _sanitize_flat_text((s.get("camera_id") if s else "") or camera_id)[:4].upper() or "A"
        raw_roll = s.get("roll") if s else None
        if raw_roll is None or str(raw_roll).strip() == "":
            reel_name = f"{cam_letter}001"
        elif isinstance(raw_roll, int) and not isinstance(raw_roll, bool):
            reel_name = f"{cam_letter}{raw_roll:03d}"
        else:
            roll_txt = _sanitize_flat_text(raw_roll)
            if roll_txt.isdigit():
                reel_name = f"{cam_letter}{int(roll_txt):03d}"
            else:
                san_roll = _sanitize_stem(roll_txt, fallback="001")[:8].upper()
                reel_name = san_roll if san_roll[:1].isalpha() else f"{cam_letter}{san_roll}"[:8]

        def _fmt_alnum_counter(val: Any) -> str:
            if val is None:
                return ""
            if isinstance(val, int) and not isinstance(val, bool):
                return f"{val:02d}"
            txt = _sanitize_flat_text(val)
            if not txt:
                return ""
            if txt.isdigit():
                return f"{int(txt):02d}"
            return txt[:16]

        flag_entry = flags_map.get(key)
        if isinstance(flag_entry, Mapping):
            flag_rating = normalize_clip_rating(flag_entry.get("rating") or flag_entry.get("flag"))
            flag_scene = flag_entry.get("scene")
            flag_take = flag_entry.get("take")
        elif isinstance(flag_entry, str):
            flag_rating = normalize_clip_rating(flag_entry)
            flag_scene = None
            flag_take = None
        else:
            flag_rating = ""
            flag_scene = None
            flag_take = None
        slate_rating = normalize_clip_rating((s.get("rating") or s.get("flag")) if s else "")
        clip_rating = flag_rating or slate_rating

        scene_str = _fmt_alnum_counter(s.get("scene")) if (s and s.get("scene") is not None) else _fmt_alnum_counter(flag_scene)
        take_str = _fmt_alnum_counter(s.get("take")) if (s and s.get("take") is not None) else _fmt_alnum_counter(flag_take)
        shot_str = _sanitize_flat_text(s.get("shot", "")) if s else ""

        # Optics & exposure
        focal_mm = int((s.get("focal_mm") if s else 0) or (x.get("focal_mm") if x else 0) or 0)
        aperture = ""
        if s and s.get("aperture_x10"):
            ax10 = int(s["aperture_x10"])
            aperture = f"f/{ax10 // 10}.{ax10 % 10}"
        elif x and x.get("aperture"):
            aperture = str(x["aperture"])
        shutter = str(s.get("shutter") or "") if s else ""
        iso = int((s.get("iso") if s else 0) or (x.get("iso") if x else 0) or 0)
        wb_k = int((s.get("wb_k") if s else 0) or (x.get("wb_k") if x else 0) or 0)
        lens_model = _sanitize_flat_text((s.get("lens_model") if s else "") or (x.get("lens_model") if x else ""))
        focus_dist = _sanitize_flat_text((s.get("focus_distance") if s else "") or (x.get("focus_distance") if x else ""))

        # Color / Film Roll / MLUT / Thermal
        log_shoot = bool(s.get("log_shooting")) if s else ("log" in str((x or {}).get("gamma", "")).lower())
        pp_val = int(s["picture_profile"]) if (s and s.get("picture_profile") is not None) else None
        color_parts = []
        if x and x.get("gamma"):
            color_parts.append(str(x["gamma"]))
        elif log_shoot:
            color_parts.append("S-Log3")
        if x and x.get("primaries"):
            color_parts.append(str(x["primaries"]))
        elif log_shoot:
            color_parts.append("S-Gamut3.Cine")
        color_space = " / ".join(color_parts)

        film_roll_mlut = _sanitize_flat_text(
            (s.get("film_roll") if s else "")
            or (s.get("mlut") if s else "")
            or (f"PP{pp_val}" if pp_val is not None else "")
        )
        cmos_c = int(s["cmos_c"]) if (s and s.get("cmos_c") is not None) else None
        board_c = int(s["board_c"]) if (s and s.get("board_c") is not None) else None
        beep_sync = bool(s.get("beep_sync")) if s else False
        clap_off = int(s.get("clap_offset_frames") if (s and s.get("clap_offset_frames") is not None) else default_clap_offset_frames)
        slate_seq = int(s.get("slate_seq") or 0) if s else 0

        comment_bits = []
        if s and s.get("comments"):
            comment_bits.append(_sanitize_flat_text(s["comments"]))
        if beep_sync:
            comment_bits.append(f"SLATE BEEP SYNC (+{clap_off}f)")
        if s and s.get("pitch_x10") is not None:
            comment_bits.append(f"Pitch {int(s['pitch_x10']) / 10.0:+.1f}deg")
        if cmos_c is not None:
            comment_bits.append(f"CMOS {cmos_c}C")
        comments = " | ".join(comment_bits)

        clips.append(
            ClipMetadata(
                clip_stem=stem,
                file_name=f"{stem}.MP4",
                reel=reel_name,
                scene=scene_str,
                shot=shot_str,
                take=take_str,
                camera_id=cam_letter,
                camera_model=_sanitize_flat_text((x.get("model_name") if x else "") or (s.get("camera") if s else "") or "ILCE-7CM2"),
                firmware=_sanitize_flat_text((s.get("firmware") if s else "") or "2.01"),
                start_tc=start_tc,
                end_tc=end_tc,
                duration_frames=dur_frames,
                duration_tc=duration_tc,
                fps=fps_val,
                fps_label=fps_label,
                drop_frame=drop_frame,
                width=width,
                height=height,
                video_codec=str(x.get("video_codec") or "") if x else "",
                audio_channels=int(x.get("audio_channels") or 2) if x else 2,
                aspect_mode=aspect_mode,
                open_gate=is_og,
                anamorphic_par=eff_par,
                desqueezed_aspect=desq_aspect,
                lens_model=lens_model,
                focal_mm=focal_mm,
                aperture=aperture,
                shutter=shutter,
                iso=iso,
                wb_k=wb_k,
                focus_distance=focus_dist,
                crop_mode=crop_mode,
                sensor_temp_c=cmos_c,
                board_temp_c=board_c,
                film_roll_mlut=film_roll_mlut,
                color_space=color_space,
                picture_profile=pp_val,
                log_shooting=log_shoot,
                beep_sync=beep_sync,
                clap_offset_frames=clap_off,
                slate_seq=slate_seq,
                has_slate=(s is not None),
                has_xml=(x is not None),
                has_mp4=has_mp4,
                gyro_present=True if mp4_rtmd else gyro_present,
                eis_mode=eis_mode,
                gyroflow_status=gf_status,
                gyroflow_crop_factor=gf_crop,
                gyroflow_notes=gf_notes,
                rating=clip_rating,
                creation_date=str(x.get("creation_date") or "") if x else "",
                comments=comments,
            )
        )

    return filter_selects_clips(clips, selects_only=selects_only)


def scan_sd_card(
    sd_root: str | Path,
    *,
    anamorphic_par: float = 1.0,
    default_fps: float | str = 23.976,
    camera_id: str = "A",
    clap_offset_frames: int = 0,
    selects_only: bool = False,
) -> tuple[list[ClipMetadata], list[str]]:
    """Read-only scan of camera SD root for `/PRIVATE/CINEMALAB/*_SLATE.JSON`, `CLIP_FLAGS.CSV`, and `/PRIVATE/M4ROOT/CLIP/*M01.XML`."""
    root = validate_sd_root(sd_root)
    warnings: list[str] = []
    slates: list[dict[str, Any]] = []
    xmls: list[dict[str, Any]] = []
    mp4_rtmd: dict[str, bool] = {}
    clip_flags: dict[str, dict[str, str]] = {}

    def _find_subdir(parts: tuple[str, ...]) -> Path | None:
        cur = root
        for part in parts:
            direct = cur / part
            if not _is_symlink_or_junction(direct) and direct.is_dir():
                if direct.resolve().is_relative_to(root):
                    cur = direct
                    continue
            found = None
            try:
                for child in cur.iterdir():
                    if not _is_symlink_or_junction(child) and child.is_dir() and child.name.lower() == part.lower():
                        if child.resolve().is_relative_to(root):
                            found = child
                            break
            except OSError:
                return None
            if found is None:
                return None
            cur = found
        return cur

    # 1. Scan /PRIVATE/CINEMALAB/*_SLATE.JSON and CLIP_FLAGS.CSV
    slate_dir = _find_subdir(("PRIVATE", "CINEMALAB"))
    scanned_count = 0
    if slate_dir is not None:
        for entry in sorted(slate_dir.iterdir()):
            if scanned_count >= MAX_SCAN_FILES:
                warnings.append(f"Reached max scan file cap ({MAX_SCAN_FILES}).")
                break
            upper_name = entry.name.upper()
            if upper_name == "CLIP_FLAGS.CSV":
                scanned_count += 1
                try:
                    safe_p = _assert_inside_root(entry, root)
                    clip_flags.update(parse_clip_flags_csv_text(safe_p.read_text(encoding="utf-8", errors="replace"), filename=safe_p.name))
                except Exception as exc:
                    warnings.append(f"Skipped clip flags '{entry.name}': {exc}")
                continue
            if not upper_name.endswith("_SLATE.JSON"):
                continue
            scanned_count += 1
            try:
                safe_p = _assert_inside_root(entry, root)
                slates.append(parse_slate_json_text(safe_p.read_text(encoding="utf-8"), filename=safe_p.name))
            except Exception as exc:
                warnings.append(f"Skipped slate '{entry.name}': {exc}")

    # 2. Scan /PRIVATE/M4ROOT/CLIP/*M01.XML (and probe companion .MP4 for RTMD gyro track)
    clip_dir = _find_subdir(("PRIVATE", "M4ROOT", "CLIP"))
    if clip_dir is not None:
        for entry in sorted(clip_dir.iterdir()):
            if scanned_count >= MAX_SCAN_FILES:
                warnings.append(f"Reached max scan file cap ({MAX_SCAN_FILES}).")
                break
            upper = entry.name.upper()
            if upper.endswith(".XML") and re.search(r"M\d{2}\.XML$", upper):
                scanned_count += 1
                try:
                    safe_p = _assert_inside_root(entry, root)
                    parsed = parse_sony_m01_xml_text(safe_p.read_text(encoding="utf-8", errors="replace"), filename=safe_p.name)
                    xmls.append(parsed)
                except Exception as exc:
                    warnings.append(f"Skipped XML '{entry.name}': {exc}")
            elif upper.endswith(".MP4"):
                stem_key = _sanitize_stem(entry.stem).upper()
                try:
                    resolved = entry.resolve(strict=True)
                    if resolved.is_relative_to(root) and resolved.is_file():
                        mp4_rtmd[stem_key] = _probe_mp4_rtmd_signature(resolved)
                except OSError:
                    pass

    clips = merge_clip_records(
        slates,
        xmls,
        mp4_rtmd_by_stem=mp4_rtmd,
        clip_flags_by_stem=clip_flags,
        selects_only=selects_only,
        anamorphic_par=anamorphic_par,
        default_fps=default_fps,
        camera_id=camera_id,
        default_clap_offset_frames=clap_offset_frames,
    )
    return clips, warnings


def scan_uploaded_files(
    files: Sequence[Mapping[str, Any]],
    *,
    anamorphic_par: float = 1.0,
    default_fps: float | str = 23.976,
    camera_id: str = "A",
    clap_offset_frames: int = 0,
    selects_only: bool = False,
) -> tuple[list[ClipMetadata], list[str]]:
    """Parse in-memory uploaded *_SLATE.JSON, *M01.XML, and CLIP_FLAGS.CSV files (Studio Hub dropzone)."""
    slates: list[dict[str, Any]] = []
    xmls: list[dict[str, Any]] = []
    clip_flags: dict[str, dict[str, str]] = {}
    warnings: list[str] = []
    for idx, item in enumerate(files):
        name = Path(str(item.get("name") or f"file_{idx}")).name
        content = item.get("content")
        if not isinstance(content, str):
            warnings.append(f"Skipped '{name}': non-text content.")
            continue
        upper = name.upper()
        try:
            if upper.endswith(".JSON"):
                slates.append(parse_slate_json_text(content, filename=name))
            elif upper.endswith(".XML"):
                xmls.append(parse_sony_m01_xml_text(content, filename=name))
            elif upper.endswith(".CSV"):
                clip_flags.update(parse_clip_flags_csv_text(content, filename=name))
            else:
                warnings.append(f"Ignored unsupported file type '{name}' (expected *_SLATE.JSON, *M01.XML, or CLIP_FLAGS.CSV).")
        except Exception as exc:
            warnings.append(f"Skipped '{name}': {exc}")
    clips = merge_clip_records(
        slates,
        xmls,
        clip_flags_by_stem=clip_flags,
        selects_only=selects_only,
        anamorphic_par=anamorphic_par,
        default_fps=default_fps,
        camera_id=camera_id,
        default_clap_offset_frames=clap_offset_frames,
    )
    return clips, warnings


# =========================================================================
# 4. Exporters: DaVinci Resolve CSV, Avid/Resolve ALE, CMX 3600 EDL, Gyroflow Report
# =========================================================================
RESOLVE_CSV_COLUMNS: tuple[str, ...] = (
    "File Name",
    "Clip Name",
    "Reel Name",
    "Scene",
    "Shot",
    "Take",
    "Camera #",
    "Start TC",
    "End TC",
    "Duration",
    "FPS",
    "Resolution",
    "Aspect / Open Gate Mode",
    "Anamorphic PAR",
    "Lens Model",
    "Focal Length",
    "Aperture",
    "Shutter",
    "ISO",
    "WB (K)",
    "Focus Distance",
    "Sensor Temp (C)",
    "Film Roll / MLUT",
    "Color Space",
    "Gyroflow Status",
    "Rating",
    "Comments",
)


def _csv_safe_cell(val: Any) -> str:
    """Neutralize spreadsheet formula-injection prefixes (=, +, -, @, TAB, CR) in exported CSV cells."""
    s = "" if val is None else str(val)
    if s and s[0] in ("=", "+", "-", "@", "\t", "\r"):
        return "'" + s
    return s


def export_resolve_csv(clips: Sequence[ClipMetadata], *, selects_only: bool = False) -> str:
    """Export RFC 4180 DaVinci Resolve Clip Metadata CSV (formula-injection hardened)."""
    active = filter_selects_clips(clips, selects_only=selects_only)
    buf = io.StringIO()
    writer = csv.writer(buf, lineterminator="\n", quoting=csv.QUOTE_MINIMAL)
    writer.writerow(RESOLVE_CSV_COLUMNS)
    for c in active:
        raw_row = [
            c.file_name,
            c.clip_stem,
            c.reel,
            c.scene,
            c.shot,
            c.take,
            c.camera_id,
            c.start_tc,
            c.end_tc,
            c.duration_tc,
            c.fps_label,
            f"{c.width}x{c.height}",
            c.aspect_mode,
            f"{c.anamorphic_par:.2f}x",
            c.lens_model,
            f"{c.focal_mm}mm" if c.focal_mm > 0 else "",
            c.aperture,
            c.shutter,
            str(c.iso) if c.iso > 0 else "",
            f"{c.wb_k}K" if c.wb_k > 0 else "",
            c.focus_distance,
            f"{c.sensor_temp_c}" if c.sensor_temp_c is not None else "",
            c.film_roll_mlut,
            c.color_space,
            c.gyroflow_status,
            c.rating,
            c.comments,
        ]
        writer.writerow([_csv_safe_cell(cell) for cell in raw_row])
    return buf.getvalue()


ALE_COLUMNS: tuple[str, ...] = (
    "Name",
    "Tracks",
    "Start",
    "End",
    "Duration",
    "Tape",
    "Reel",
    "Scene",
    "Shot",
    "Take",
    "Camera",
    "FPS",
    "Resolution",
    "Aspect_Mode",
    "Anamorphic_PAR",
    "Lens",
    "Focal_Length",
    "Aperture",
    "Focus_Distance",
    "ISO",
    "Sensor_Temp_C",
    "Film_Roll_MLUT",
    "Gyroflow_Status",
    "Rating",
    "Comments",
)


def export_avid_ale(
    clips: Sequence[ClipMetadata],
    default_fps: float | str = 23.976,
    *,
    selects_only: bool = False,
) -> str:
    """Export Avid / DaVinci Resolve ALE (Avid Log Exchange) tab-delimited text."""
    active = filter_selects_clips(clips, selects_only=selects_only)
    first = active[0] if active else None
    fps_label = first.fps_label if first else normalize_fps(default_fps)[3]
    tape = first.reel if first else "A001"
    vfmt = "2160" if (first and first.height >= 2160) else "1080"

    lines = [
        "Heading",
        "FIELD_DELIM\tTABS",
        f"VIDEO_FORMAT\t{vfmt}",
        f"TAPE\t{_sanitize_flat_text(tape)}",
        f"FPS\t{fps_label}",
        "",
        "Column",
        "\t".join(ALE_COLUMNS),
        "",
        "Data",
    ]
    for c in active:
        tracks = "V" + "".join(f"A{i}" for i in range(1, max(1, min(8, c.audio_channels)) + 1))
        row = [
            c.file_name,
            tracks,
            c.start_tc,
            c.end_tc,
            c.duration_tc,
            c.reel,
            c.reel,
            c.scene,
            c.shot,
            c.take,
            c.camera_id,
            c.fps_label,
            f"{c.width}x{c.height}",
            c.aspect_mode,
            f"{c.anamorphic_par:.2f}x",
            c.lens_model,
            f"{c.focal_mm}mm" if c.focal_mm > 0 else "",
            c.aperture,
            c.focus_distance,
            str(c.iso) if c.iso > 0 else "",
            f"{c.sensor_temp_c}" if c.sensor_temp_c is not None else "",
            c.film_roll_mlut,
            c.gyroflow_status,
            c.rating,
            c.comments,
        ]
        lines.append("\t".join(_sanitize_flat_text(v) for v in row))
    return "\n".join(lines) + "\n"


def export_cmx3600_edl(
    clips: Sequence[ClipMetadata],
    title: str = "A7CII_CINEMA_POST_BRIDGE",
    record_start_tc: str = "01:00:00:00",
    *,
    selects_only: bool = False,
) -> str:
    """Export CMX 3600 EDL timeline assembly + Digital Slate clap sync offset markers."""
    active = filter_selects_clips(clips, selects_only=selects_only)
    first = active[0] if active else None
    tl_fps = first.fps if first else 23.976
    tl_df = first.drop_frame if first else False
    safe_title = re.sub(r"[^A-Za-z0-9_ -]+", "_", title)[:64].strip() or "A7CII_POST_BRIDGE"
    fcm = "DROP FRAME" if tl_df else "NON-DROP FRAME"

    lines = [
        f"TITLE: {safe_title}",
        f"FCM: {fcm}",
        "",
    ]
    eff_rec_start = (
        ";".join(record_start_tc.rsplit(":", 1))
        if (tl_df and ":" in record_start_tc and ";" not in record_start_tc)
        else record_start_tc
    )
    rec_cursor = tc_to_frames(eff_rec_start, fps=tl_fps, drop_frame=tl_df)

    for idx, c in enumerate(active, start=1):
        event_num = f"{idx:03d}"
        reel8 = _sanitize_stem(c.reel, fallback="A001")[:8].ljust(8)
        src_in = c.start_tc
        src_out = c.end_tc
        rec_in = frames_to_tc(rec_cursor, fps=tl_fps, drop_frame=tl_df)
        rec_out = frames_to_tc(rec_cursor + c.duration_frames, fps=tl_fps, drop_frame=tl_df)

        lines.append(f"{event_num}  {reel8} V     C        {src_in} {src_out} {rec_in} {rec_out}")
        lines.append(f"* FROM CLIP NAME: {c.file_name}")

        meta_bits = []
        if c.scene or c.take:
            meta_bits.append(f"SC {c.scene or '-'} TK {c.take or '-'}")
        if c.focal_mm > 0:
            meta_bits.append(f"{c.focal_mm}MM")
        if c.aperture:
            meta_bits.append(c.aperture.upper())
        if c.iso > 0:
            meta_bits.append(f"ISO{c.iso}")
        meta_bits.append(f"{c.width}x{c.height} {c.aspect_mode}")
        if abs(c.anamorphic_par - 1.0) > 0.01:
            meta_bits.append(f"PAR {c.anamorphic_par:.2f}x")
        if c.film_roll_mlut:
            meta_bits.append(f"LOOK {c.film_roll_mlut}")
        if c.rating:
            meta_bits.append(f"RATING {c.rating}")
        lines.append(f"* COMMENT: {' | '.join(meta_bits)}")

        # Digital Slate clap sync marker with exact source & record TC offset!
        if c.has_slate or c.beep_sync or c.clap_offset_frames != 0:
            clap_off = max(0, min(c.clap_offset_frames, max(0, c.duration_frames - 1)))
            clap_rec_tc = frames_to_tc(rec_cursor + clap_off, fps=tl_fps, drop_frame=tl_df)
            clap_src_tc = add_frames_to_tc(src_in, clap_off, fps=c.fps, drop_frame=c.drop_frame)
            color = "CYAN" if c.beep_sync else "YELLOW"
            sync_tag = "SLATE CLAP+BEEP SYNC" if c.beep_sync else "SLATE LOG MARKER"
            lines.append(
                f"* LOC: {clap_rec_tc} {color:6s} {sync_tag} (+{clap_off}F SRC {clap_src_tc}) "
                f"{c.reel}_S{c.scene or '00'}_T{c.take or '00'}"
            )
        lines.append("")
        rec_cursor += c.duration_frames

    return "\n".join(lines)


_FCPXML_FRAME_DURATIONS: dict[str, tuple[int, int]] = {
    "23.976": (1001, 24000),
    "23.98":  (1001, 24000),
    "24":     (1,    24),
    "25":     (1,    25),
    "29.97":  (1001, 30000),
    "30":     (1,    30),
    "50":     (1,    50),
    "59.94":  (1001, 60000),
    "60":     (1,    60),
}


def _fcpxml_frame_duration(fps: float | str) -> tuple[int, int]:
    """Return exact FCPXML rational frameDuration (num, den) for a clip FPS."""
    _, _, _, lbl = normalize_fps(fps)
    return _FCPXML_FRAME_DURATIONS.get(lbl, (1001, 24000))


def _fcpxml_rational_time(frames: int, fd_num: int, fd_den: int) -> str:
    """Format an exact frame-aligned FCPXML rational time string (e.g. '1001/24000s', '0s')."""
    f = max(0, int(frames))
    if f == 0:
        return "0s"
    num = f * fd_num
    if num % fd_den == 0:
        return f"{num // fd_den}s"
    return f"{num}/{fd_den}s"


def export_fcpxml(
    clips: Sequence[ClipMetadata],
    project_name: str = "Project_a7CII_Reel",
    *,
    selects_only: bool = False,
) -> str:
    """Export valid Final Cut Pro XML v1.10 (`<fcpxml version="1.10">`) timeline.

    Includes:
      - `<resources>` `<format>` specs for Open Gate (3840x2560, 5760x3840), 6K CinemaScope
        (5760x2400), Anamorphic PAR, and exact rational frameDuration (`1001/24000s`, `1001/30000s`, `1/25s`).
      - `<asset>` entries with source start TC, duration, audio specs & card-relative media-rep (0 host paths / 0 PII).
      - `<spine>` `<asset-clip>` timeline assembly + `<marker>` annotations from SLATE.JSON (`scene`/`take`/`lens`/`lut`).
    """
    safe_proj = re.sub(r"[^A-Za-z0-9_ .-]+", "_", str(project_name or "").strip()).strip()[:64] or "Project_a7CII_Reel"
    root = ET.Element("fcpxml", {"version": "1.10"})
    resources = ET.SubElement(root, "resources")

    active = filter_selects_clips(clips, selects_only=selects_only)
    first = active[0] if active else None
    seq_fps = first.fps if first else 23.976
    seq_fd_num, seq_fd_den = _fcpxml_frame_duration(seq_fps)
    seq_tc_format = "DF" if (first and first.drop_frame) else "NDF"
    seq_tb = normalize_fps(seq_fps)[1]
    # Standard 01:00:00:00 timeline start
    seq_tc_start_frames = 3600 * seq_tb
    seq_tc_start = _fcpxml_rational_time(seq_tc_start_frames, seq_fd_num, seq_fd_den)

    format_ids: dict[tuple[int, int, str, str], str] = {}
    res_counter = 1

    def _ensure_format(width: int, height: int, fps_val: float | str, par: float) -> str:
        nonlocal res_counter
        _, _, _, fps_lbl = normalize_fps(fps_val)
        par_key = f"{par:.2f}"
        key = (int(width), int(height), fps_lbl, par_key)
        if key in format_ids:
            return format_ids[key]
        fid = f"r{res_counter}"
        res_counter += 1
        fd_n, fd_d = _fcpxml_frame_duration(fps_lbl)
        par_suffix = f"_PAR{par_key}x" if abs(par - 1.0) > 0.01 else ""
        attrs = {
            "id": fid,
            "name": f"FFVideoFormat{int(width)}x{int(height)}p{fps_lbl}{par_suffix}",
            "frameDuration": f"{fd_n}/{fd_d}s",
            "width": str(int(width)),
            "height": str(int(height)),
            "colorSpace": "1-1-1 (Rec. 709)",
        }
        if abs(par - 1.0) > 0.01:
            attrs["pixelAspectRatio"] = par_key
        ET.SubElement(resources, "format", attrs)
        format_ids[key] = fid
        return fid

    if first:
        seq_fmt_id = _ensure_format(first.width, first.height, first.fps_label, first.anamorphic_par)
    else:
        seq_fmt_id = _ensure_format(3840, 2560, "23.976", 1.0)

    asset_entries: list[tuple[ClipMetadata, str, str, int, int, int, int]] = []
    for c in active:
        fmt_id = _ensure_format(c.width, c.height, c.fps_label, c.anamorphic_par)
        aid = f"r{res_counter}"
        res_counter += 1
        fd_n, fd_d = _fcpxml_frame_duration(c.fps_label)
        try:
            start_frames = tc_to_frames(c.start_tc, fps=c.fps_label, drop_frame=c.drop_frame)
        except ValueError:
            start_frames = 0
        dur_frames = max(1, int(c.duration_frames))
        src_start = _fcpxml_rational_time(start_frames, fd_n, fd_d)
        dur_str = _fcpxml_rational_time(dur_frames, fd_n, fd_d)
        safe_fname = Path(c.file_name).name or f"{_sanitize_stem(c.clip_stem)}.MP4"
        asset_el = ET.SubElement(
            resources,
            "asset",
            {
                "id": aid,
                "name": _sanitize_flat_text(safe_fname),
                "uid": f"A7CII_{_sanitize_stem(c.reel, 'A001')}_{_sanitize_stem(c.clip_stem, 'CLIP')}",
                "start": src_start,
                "duration": dur_str,
                "hasVideo": "1",
                "format": fmt_id,
                "hasAudio": "1",
                "audioSources": "1",
                "audioChannels": str(max(1, min(8, int(c.audio_channels or 2)))),
                "audioRate": "48000",
            },
        )
        ET.SubElement(
            asset_el,
            "media-rep",
            {
                "kind": "original-media",
                "src": f"file:///PRIVATE/M4ROOT/CLIP/{safe_fname}",
            },
        )
        asset_entries.append((c, aid, fmt_id, start_frames, dur_frames, fd_n, fd_d))

    total_seq_frames = sum(max(1, int(c.duration_frames)) for c in active)
    total_dur_str = _fcpxml_rational_time(total_seq_frames, seq_fd_num, seq_fd_den)

    lib_el = ET.SubElement(root, "library")
    event_el = ET.SubElement(lib_el, "event", {"name": f"{safe_proj}_Event"})
    proj_el = ET.SubElement(event_el, "project", {"name": safe_proj})
    seq_el = ET.SubElement(
        proj_el,
        "sequence",
        {
            "format": seq_fmt_id,
            "duration": total_dur_str,
            "tcStart": seq_tc_start,
            "tcFormat": seq_tc_format,
            "audioLayout": "stereo",
            "audioRate": "48k",
        },
    )
    spine_el = ET.SubElement(seq_el, "spine")

    offset_frames = seq_tc_start_frames
    for c, aid, fmt_id, start_frames, dur_frames, fd_n, fd_d in asset_entries:
        offset_str = _fcpxml_rational_time(offset_frames, seq_fd_num, seq_fd_den)
        src_start = _fcpxml_rational_time(start_frames, fd_n, fd_d)
        dur_str = _fcpxml_rational_time(dur_frames, fd_n, fd_d)
        clip_el = ET.SubElement(
            spine_el,
            "asset-clip",
            {
                "ref": aid,
                "offset": offset_str,
                "name": _sanitize_flat_text(c.clip_stem),
                "start": src_start,
                "duration": dur_str,
                "format": fmt_id,
                "tcFormat": "DF" if c.drop_frame else "NDF",
            },
        )

        # Build rich SLATE.JSON marker annotation (scene / take / lens / lut)
        lens_txt = c.lens_model or (f"{c.focal_mm}mm" if c.focal_mm > 0 else "Unknown")
        if c.lens_model and c.focal_mm > 0 and f"{c.focal_mm}mm" not in c.lens_model:
            lens_txt = f"{c.lens_model} ({c.focal_mm}mm)"
        lut_txt = c.film_roll_mlut or "Stock"
        scene_txt = c.scene or "-"
        take_txt = c.take or "-"
        clap_off = max(0, min(int(c.clap_offset_frames or 0), max(0, dur_frames - 1)))
        marker_start = _fcpxml_rational_time(start_frames + clap_off, fd_n, fd_d)
        marker_dur = f"{fd_n}/{fd_d}s"
        marker_val = f"Scene {scene_txt} Take {take_txt} | Lens: {lens_txt} | LUT: {lut_txt}"

        note_parts = [
            f"{c.width}x{c.height} {c.aspect_mode}",
            f"PAR {c.anamorphic_par:.2f}x",
        ]
        if c.aperture:
            note_parts.append(c.aperture)
        if c.shutter:
            note_parts.append(c.shutter)
        if c.iso > 0:
            note_parts.append(f"ISO {c.iso}")
        if c.wb_k > 0:
            note_parts.append(f"{c.wb_k}K")
        if c.rating:
            note_parts.append(f"Rating: {c.rating}")
        if c.beep_sync:
            note_parts.append(f"1kHz Beep Sync (+{clap_off}f)")
        if c.comments:
            note_parts.append(_sanitize_flat_text(c.comments))

        ET.SubElement(
            clip_el,
            "marker",
            {
                "start": marker_start,
                "duration": marker_dur,
                "value": _sanitize_flat_text(marker_val),
                "note": _sanitize_flat_text(" | ".join(note_parts)),
            },
        )

        meta_el = ET.SubElement(clip_el, "metadata")
        md_pairs = [
            ("com.apple.proapps.studio.reel", _sanitize_flat_text(c.reel)),
            ("com.apple.proapps.studio.scene", _sanitize_flat_text(scene_txt)),
            ("com.apple.proapps.studio.take", _sanitize_flat_text(take_txt)),
            ("com.apple.proapps.studio.cameraName", _sanitize_flat_text(c.camera_model)),
            ("com.apple.proapps.studio.cameraAngle", _sanitize_flat_text(c.camera_id)),
            ("com.projecta7cii.aspectMode", _sanitize_flat_text(c.aspect_mode)),
            ("com.projecta7cii.anamorphicPAR", f"{c.anamorphic_par:.2f}"),
            ("com.projecta7cii.lens", _sanitize_flat_text(lens_txt)),
            ("com.projecta7cii.lut", _sanitize_flat_text(lut_txt)),
            ("com.projecta7cii.rating", _sanitize_flat_text(c.rating)),
        ]
        for mk, mv in md_pairs:
            ET.SubElement(meta_el, "md", {"key": mk, "value": mv})

        offset_frames += dur_frames

    ET.indent(root, space="  ")
    return ET.tostring(root, encoding="unicode", xml_declaration=True) + "\n"


def build_gyroflow_report(clips: Sequence[ClipMetadata], *, selects_only: bool = False) -> dict[str, Any]:
    """Build structured Gyroflow Open Gate & Anamorphic Readiness Report."""
    active = filter_selects_clips(clips, selects_only=selects_only)
    counts = {"READY": 0, "CHECK_MP4_RTMD": 0, "MISSING_GYRO": 0}
    rating_counts = {"KEEP": 0, "OK": 0, "NG": 0, "UNRATED": 0}
    open_gate_count = 0
    anamorphic_count = 0
    clip_rows = []

    for c in active:
        rk = normalize_clip_rating(c.rating) or "UNRATED"
        rating_counts[rk] = rating_counts.get(rk, 0) + 1
        counts[c.gyroflow_status] = counts.get(c.gyroflow_status, 0) + 1
        if c.open_gate:
            open_gate_count += 1
        if abs(c.anamorphic_par - 1.0) > 0.01:
            anamorphic_count += 1
        clip_rows.append({
            "clip": c.clip_stem,
            "file_name": c.file_name,
            "camera_model": c.camera_model,
            "resolution": f"{c.width}x{c.height}",
            "fps": c.fps_label,
            "aspect_mode": c.aspect_mode,
            "open_gate": c.open_gate,
            "crop_mode": c.crop_mode,
            "eis_mode": c.eis_mode or "unknown",
            "gyro_present": c.gyro_present,
            "gyroflow_status": c.gyroflow_status,
            "recommended_par": round(c.anamorphic_par, 3),
            "desqueezed_aspect": c.desqueezed_aspect,
            "recommended_crop_factor": c.gyroflow_crop_factor,
            "lens_model": c.lens_model,
            "focal_mm": c.focal_mm,
            "rating": c.rating,
            "notes": c.gyroflow_notes,
        })

    return {
        "schema": "a7cii.gyroflow_readiness.v1",
        "version": BRIDGE_VERSION,
        "summary": {
            "total_clips": len(active),
            "ready": counts["READY"],
            "check_mp4_rtmd": counts["CHECK_MP4_RTMD"],
            "missing_gyro": counts["MISSING_GYRO"],
            "open_gate_clips": open_gate_count,
            "anamorphic_clips": anamorphic_count,
            "selects_only": bool(selects_only),
            "rating_counts": rating_counts,
        },
        "clips": clip_rows,
    }


def format_gyroflow_summary(report: Mapping[str, Any]) -> str:
    """Format crisp human-readable Gyroflow Open Gate & Anamorphic Readiness summary."""
    s = report["summary"]
    lines = [
        f"Project a7C II — Gyroflow Open Gate & Anamorphic Readiness Report ({report.get('version', BRIDGE_VERSION)})",
        "=" * 84,
        (
            f"Total Clips: {s['total_clips']} | READY: {s['ready']} | "
            f"CHECK_MP4_RTMD: {s['check_mp4_rtmd']} | MISSING_GYRO: {s['missing_gyro']} | "
            f"Open Gate: {s['open_gate_clips']} | Anamorphic: {s['anamorphic_clips']}"
        ),
        "-" * 84,
    ]
    for row in report["clips"]:
        lines.append(
            f"{row['clip']:12s} | {row['resolution']:10s} @ {row['fps']:6s} | "
            f"{row['aspect_mode']:22s} | PAR {row['recommended_par']:.2f}x ({row['desqueezed_aspect']:.2f}:1) | "
            f"Crop {row['recommended_crop_factor']:.2f}x | {row['gyroflow_status']}"
        )
        if row.get("notes"):
            lines.append(f"               -> {row['notes']}")
    return "\n".join(lines) + "\n"


# =========================================================================
# 5. CLI Entry Point
# =========================================================================
def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(
        description="Project a7C II Wave 28 Camera-to-Timeline Post-Production Bridge (Resolve CSV / ALE / CMX 3600 EDL / Gyroflow)"
    )
    ap.add_argument("--sd-root", type=Path, required=True, help="Camera SD card root directory (read-only)")
    ap.add_argument("--out-dir", type=Path, required=True, help="Directory to write exported CSV/ALE/EDL/Gyroflow files")
    ap.add_argument("--title", default="A7CII_SHOOT", help="Project/shoot title prefix")
    ap.add_argument("--par", type=float, default=1.0, help="Anamorphic de-squeeze PAR (1.0, 1.33, 1.5, 1.6, 1.8, 2.0)")
    ap.add_argument("--fps", default="23.976", help="Fallback nominal FPS if XML omits captureFps")
    ap.add_argument("--camera-id", default="A", help="Camera letter prefix (A..Z)")
    ap.add_argument("--clap-offset", type=int, default=0, help="Default Digital Slate clap offset in frames")
    ap.add_argument("--selects-only", action="store_true", help="Keep only KEEP and OK flagged clips (skip NG/unflagged)")
    args = ap.parse_args(argv)

    clips, warnings = scan_sd_card(
        args.sd_root,
        anamorphic_par=args.par,
        default_fps=args.fps,
        camera_id=args.camera_id,
        clap_offset_frames=args.clap_offset,
        selects_only=args.selects_only,
    )
    args.out_dir.mkdir(parents=True, exist_ok=True)
    stem = _sanitize_stem(args.title, fallback="A7CII_SHOOT")

    (args.out_dir / f"{stem}_resolve.csv").write_text(export_resolve_csv(clips), encoding="utf-8", newline="\n")
    (args.out_dir / f"{stem}.ale").write_text(export_avid_ale(clips, default_fps=args.fps), encoding="utf-8", newline="\n")
    (args.out_dir / f"{stem}.edl").write_text(export_cmx3600_edl(clips, title=stem), encoding="utf-8", newline="\n")
    (args.out_dir / f"{stem}.fcpxml").write_text(export_fcpxml(clips, project_name=stem), encoding="utf-8", newline="\n")
    gf = build_gyroflow_report(clips)
    (args.out_dir / f"{stem}_gyroflow.json").write_text(json.dumps(gf, indent=2) + "\n", encoding="utf-8", newline="\n")
    (args.out_dir / f"{stem}_gyroflow.txt").write_text(format_gyroflow_summary(gf), encoding="utf-8", newline="\n")

    print(f"Exported {len(clips)} clip(s) to {args.out_dir} (CSV, ALE, EDL, FCPXML, Gyroflow JSON + TXT).")
    for w in warnings:
        print(f"  WARN: {w}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
