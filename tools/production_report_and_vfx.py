#!/usr/bin/env python3
"""
production_report_and_vfx.py — Wave 32 1-Click Production Camera Report & VFX Camera-Track Exporter
                               (Pure Python 3.10+ standard library — zero external dependencies!)

Read-only shoot-folder & in-memory bundle parser for Sony ILCE-7CM2 (a7C II) Cinema Lab workflows.
Ingests ANY combination of:
  1. Sony `M4ROOT/CLIP/*.XML` (or `PRIVATE/M4ROOT/CLIP/*M01.XML`) `NonRealTimeMeta`
  2. Project a7C II `PRIVATE/CINEMALAB/*_SLATE.JSON` (`a7cii.slate.v1`)
  3. Project a7C II `PRIVATE/CINEMALAB/VITALS_REPORT.JSON` (`a7cii.vitals.v1`) & `THERMAL_LOG.CSV`
  4. Optional VFX per-frame lens/focus/IMU JSON (`*_VFX.JSON`, `a7cii.vfx.v1` or generic float schema)

Exports (STRICTLY 0 PII, 0 serial numbers, 0 host paths, 0 external CDNs):
  1. Avid / DaVinci Resolve `.ALE` (Avid Log Exchange: Tape, Start, End, FPS, Scene, Take, Lens,
     Focal_mm, Anamorphic_PAR, OpenGate_Mode, Peak_Temp_C, ...)
  2. Editor Shot-Log `.CSV` (RFC 4180)
  3. Self-Contained Zero-CDN Print-Ready Dark-Light HTML/PDF Camera Report (editorial monochrome,
     inline SVG thermal timeline, lens breakdown chart, complete shot table, `@media print` pagination)
  4. Nuke / Houdini `.chan` Camera Track + 1-Click Blender 4.x Python Camera Importer (`.py`)
     pre-configured with exact Sony IMX710 sensor gates (`35.6 x 23.8 mm` Open Gate 3:2, `2.40:1`,
     `16:9`, APS-C, anamorphic de-squeeze) and animated focal length, DoF focus distance, f-stop,
     and pitch/roll/yaw keyframes!
"""
from __future__ import annotations

import argparse
import csv
from dataclasses import asdict, dataclass, field
import html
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

EXPORTER_VERSION = "v32.0"
MAX_FILE_BYTES = 4 * 1024 * 1024
MAX_SCAN_FILES = 5000

# Exact Sony a7C II (ILCE-7CM2) IMX710 Full-Frame Sensor Gate (mm)
IMX710_FULL_WIDTH_MM = 35.6
IMX710_FULL_HEIGHT_MM = 23.8
IMX710_APSC_SCALE = 1.0 / 1.5

_SAFE_STEM_RE = re.compile(r"[^A-Za-z0-9_-]+")
_TC_RE = re.compile(r"^(\d{2}):(\d{2}):(\d{2})([:;])(\d{2})$")
_SONY_LTC_HEX_RE = re.compile(r"^[0-9A-Fa-f]{8}$")
_XML_UNSAFE_RE = re.compile(r"<!\s*(DOCTYPE|ENTITY)\b", re.IGNORECASE)
_HOST_PATH_RE = re.compile(
    r"(?:[A-Za-z]:\\[^\s\"'<>|]+|[A-Za-z]:/[^\s\"'<>|]+|/(?:Users|home|mnt|Volumes|private|var)/[^\s\"'<>|]+)"
)
_PII_KEY_TOKENS = ("serial", "owner", "author", "artist", "gps", "latitude", "longitude", "mac_addr", "imei")

RASTER_PROFILES: dict[tuple[int, int], tuple[str, float, str]] = {
    (3840, 2560): ("4K 3:2 Open Gate",         1.500, "full_frame_3_2"),
    (5760, 3840): ("5.7K 3:2 Open Gate",       1.500, "full_frame_3_2"),
    (6144, 4096): ("6.1K 3:2 Open Gate (PAL)", 1.500, "full_frame_3_2"),
    (6528, 4288): ("6.5K 3:2 Open Gate (PAL)", 1.522, "full_frame_3_2"),
    (1920, 1280): ("1080p 3:2 Open Gate",      1.500, "full_frame_3_2"),
    (2160, 1440): ("1440p 3:2 Open Gate EIS",  1.500, "full_frame_3_2"),
    (6912, 2880): ("6.9K 2.40:1 Anamorphic",   2.400, "full_frame_3_2"),
    (5760, 4224): ("5.7K 4:3 Anamorphic",      1.364, "full_frame_4_3"),
    (5760, 2400): ("6K 2.40:1 CinemaScope",    2.400, "cinemascope_2_40"),
    (3840, 1600): ("4K 2.40:1 CinemaScope",    2.400, "cinemascope_2_40"),
    (3504, 1460): ("3.5K 2.40:1 120p Scope",   2.400, "cinemascope_2_40"),
    (3840, 2160): ("4K 16:9 UHD",              1.778, "standard_16_9"),
    (1920, 1080): ("1080p 16:9 HD",            1.778, "standard_16_9"),
}

# Canonical FPS specs: key -> (nominal_float, integer_timebase, supports_df, display_label, blender_fps, blender_base)
FPS_SPECS: dict[str, tuple[float, int, bool, str, int, float]] = {
    "23.976": (23.976, 24, False, "23.976", 24, 1.001),
    "23.98":  (23.976, 24, False, "23.976", 24, 1.001),
    "24":     (24.0,   24, False, "24",     24, 1.0),
    "25":     (25.0,   25, False, "25",     25, 1.0),
    "29.97":  (29.97,  30, True,  "29.97",  30, 1.001),
    "30":     (30.0,   30, False, "30",     30, 1.0),
    "50":     (50.0,   50, False, "50",     50, 1.0),
    "59.94":  (59.94,  60, True,  "59.94",  60, 1.001),
    "60":     (60.0,   60, False, "60",     60, 1.0),
}


# =========================================================================
# 1. Sanitization & SMPTE ST 12-1 Timecode Engine
# =========================================================================
def _sanitize_stem(raw: str, fallback: str = "CLIP") -> str:
    stem = _SAFE_STEM_RE.sub("_", str(raw or "").strip()).strip("_")
    return stem[:48] if stem else fallback


def _sanitize_text_no_pii(val: Any, max_len: int = 240) -> str:
    s = " ".join(str(val or "").replace("\t", " ").replace("\r", " ").replace("\n", " ").split())
    s = _HOST_PATH_RE.sub("<path-redacted>", s)
    return s[:max_len]


def _normalize_fps(raw_fps: str | float | int | None) -> tuple[float, int, bool, str, int, float]:
    if raw_fps is None:
        return FPS_SPECS["23.976"]
    s = str(raw_fps).strip().lower().rstrip("pi")
    if s in FPS_SPECS:
        return FPS_SPECS[s]
    try:
        val = float(s)
        if val > 1000.0:
            val /= 1000.0  # handle fps_x1000 like 23976
    except ValueError:
        return FPS_SPECS["23.976"]
    return min(FPS_SPECS.values(), key=lambda sp: abs(sp[0] - val))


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


def tc_to_frames(tc: str, fps: float | str = 23.976, drop_frame: bool | None = None) -> int:
    m = _TC_RE.match(str(tc or "").strip())
    if not m:
        raise ValueError(f"Invalid SMPTE timecode '{tc}'")
    hh, mm, ss, sep, ff = int(m.group(1)), int(m.group(2)), int(m.group(3)), m.group(4), int(m.group(5))
    _, tb, supports_df, _, _, _ = _normalize_fps(fps)
    df = ((sep == ";") if drop_frame is None else bool(drop_frame)) and supports_df
    if not (0 <= hh <= 23 and 0 <= mm <= 59 and 0 <= ss <= 59 and 0 <= ff < tb):
        raise ValueError(f"SMPTE timecode out of range for {tb} fps: '{tc}'")
    drop, _, _, _, _ = _df_constants(tb)
    if df and ss == 0 and (mm % 10) != 0 and ff < drop:
        raise ValueError(f"Invalid drop-frame timecode '{tc}'")
    raw = ((hh * 3600 + mm * 60 + ss) * tb) + ff
    if df:
        total_min = hh * 60 + mm
        raw -= drop * (total_min - (total_min // 10))
    return raw


def frames_to_tc(frames: int, fps: float | str = 23.976, drop_frame: bool = False) -> str:
    _, tb, supports_df, _, _, _ = _normalize_fps(fps)
    df = bool(drop_frame) and supports_df
    drop, f_min_non10, f_10m, _, f_day = _df_constants(tb)
    total = int(frames) % f_day
    if df and drop > 0:
        d = total // f_10m
        m = total % f_10m
        adj = total + drop * 9 * d + (drop * ((m - drop) // f_min_non10) if m >= drop else 0)
    else:
        adj = total
    ff = adj % tb
    ss = (adj // tb) % 60
    mm = (adj // (tb * 60)) % 60
    hh = (adj // (tb * 3600)) % 24
    return f"{hh:02d}:{mm:02d}:{ss:02d}{';' if df else ':'}{ff:02d}"


def add_frames_to_tc(tc: str, delta_frames: int, fps: float | str = 23.976, drop_frame: bool | None = None) -> str:
    _, _, supports_df, _, _, _ = _normalize_fps(fps)
    df = ((";" in tc) if drop_frame is None else bool(drop_frame)) and supports_df
    return frames_to_tc(tc_to_frames(tc, fps=fps, drop_frame=df) + int(delta_frames), fps=fps, drop_frame=df)


def decode_sony_ltc_value(raw_val: str, tb: int = 24) -> tuple[str, bool]:
    s = str(raw_val or "").strip()
    if _TC_RE.match(s):
        return s, (";" in s)
    if _SONY_LTC_HEX_RE.match(s):
        b_ff = int(s[0:2], 16)
        b_ss = int(s[2:4], 16)
        b_mm = int(s[4:6], 16)
        b_hh = int(s[6:8], 16)
        drop = bool(b_ff & 0x40)

        def _bcd(v: int) -> int:
            hi, lo = (v >> 4) & 0xF, v & 0xF
            return (hi * 10 + lo) if (hi <= 9 and lo <= 9) else v

        ff = min(max(0, _bcd(b_ff & 0x3F)), max(0, tb - 1))
        ss = min(max(0, _bcd(b_ss & 0x7F)), 59)
        mm = min(max(0, _bcd(b_mm & 0x7F)), 59)
        hh = min(max(0, _bcd(b_hh & 0x3F)), 23)
        sep = ";" if (drop and tb in (30, 60)) else ":"
        return f"{hh:02d}:{mm:02d}:{ss:02d}{sep}{ff:02d}", (sep == ";")
    return "00:00:00:00", False


# =========================================================================
# 2. Data Models (Clips, Thermal Telemetry, VFX Camera Track, Shoot Bundle)
# =========================================================================
@dataclass
class ThermalSample:
    elapsed_s: float
    temp_c: float
    trend_dc_min: float = 0.0
    batt_mv: int = 0
    batt_pct: int = 0
    sd_free_mb: int = 0
    est_rec_min: int = 0
    roll_deg: float = 0.0
    pitch_deg: float = 0.0
    shield_active: bool = False


@dataclass
class ThermalShieldEvent:
    event_index: int
    start_s: float
    end_s: float
    duration_s: float
    peak_temp_c: float


@dataclass
class VitalsSummary:
    camera: str = "ILCE-7CM2"
    firmware: str = "2.01"
    samples_count: int = 0
    duration_s: float = 0.0
    peak_temp_c: float | None = None
    min_temp_c: float | None = None
    avg_temp_c: float | None = None
    shield_engage_c: float = 48.0
    shield_release_c: float = 45.0
    shield_triggers: int = 0
    shield_active: bool = False
    batt_start_mv: int = 0
    batt_end_mv: int = 0
    batt_drop_mv: int = 0
    batt_pct: int = 0
    sd_free_mb: int = 0
    bitrate_mbps: int = 0
    est_rec_min: int = 0
    samples: list[ThermalSample] = field(default_factory=list)
    shield_events: list[ThermalShieldEvent] = field(default_factory=list)

    def to_dict(self) -> dict[str, Any]:
        return asdict(self)


@dataclass
class VfxFrameSample:
    frame: int
    focal_mm: float
    focus_m: float
    fstop: float
    pitch_deg: float
    roll_deg: float
    yaw_deg: float = 0.0
    tx: float = 0.0
    ty: float = 0.0
    tz: float = 0.0
    smpte_tc: str = ""
    shutter_deg: float = 180.0


@dataclass
class VfxCameraTrack:
    clip_stem: str
    source: str  # "per_frame_vfx_json" | "static_from_clip_meta"
    fps: float
    fps_label: str
    width: int
    height: int
    crop_mode: str
    open_gate_mode: str
    anamorphic_par: float
    sensor_width_mm: float
    sensor_height_mm: float
    frames: list[VfxFrameSample] = field(default_factory=list)

    def to_dict(self) -> dict[str, Any]:
        return asdict(self)


@dataclass
class ProductionClip:
    clip_stem: str
    file_name: str
    tape: str = "A001"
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
    open_gate_mode: str = "4K 16:9 UHD"
    is_open_gate: bool = False
    anamorphic_par: float = 1.0
    effective_aspect: float = 1.778
    crop_mode: str = "FF"
    lens: str = ""
    focal_mm: float = 0.0
    aperture: str = ""
    fstop: float = 2.8
    shutter: str = ""
    iso: int = 0
    wb_k: int = 0
    focus_m: float = 2.0
    gamma: str = ""
    primaries: str = ""
    color_space: str = ""
    mlut: str = ""
    sensor_temp_c: float | None = None
    peak_temp_c: float | None = None
    thermal_shield_events: int = 0
    pitch_deg: float = 0.0
    roll_deg: float = 0.0
    creation_date: str = ""
    notes: str = ""
    has_xml: bool = False
    has_slate: bool = False
    has_vfx_track: bool = False
    vfx_frame_count: int = 0

    def to_dict(self) -> dict[str, Any]:
        return asdict(self)


@dataclass
class ShootReportBundle:
    title: str
    version: str
    clips: list[ProductionClip]
    vitals: VitalsSummary
    vfx_tracks: dict[str, VfxCameraTrack]
    warnings: list[str]

    def to_dict(self) -> dict[str, Any]:
        return {
            "title": self.title,
            "version": self.version,
            "privacy_redacted": True,
            "clips": [c.to_dict() for c in self.clips],
            "vitals": self.vitals.to_dict(),
            "vfx_tracks": {k: v.to_dict() for k, v in self.vfx_tracks.items()},
            "warnings": list(self.warnings),
        }


# =========================================================================
# 3. IMX710 Sensor Gate Geometry Helper
# =========================================================================
def resolve_imx710_sensor_gate(
    width: int,
    height: int,
    crop_mode: str = "FF",
    open_gate_mode: str = "",
    explicit_w_mm: float | None = None,
    explicit_h_mm: float | None = None,
) -> tuple[float, float]:
    """Compute exact Sony a7C II IMX710 active sensor gate (width_mm, height_mm)."""
    if (
        explicit_w_mm is not None
        and explicit_h_mm is not None
        and math.isfinite(explicit_w_mm)
        and math.isfinite(explicit_h_mm)
        and 5.0 <= explicit_w_mm <= 60.0
        and 3.0 <= explicit_h_mm <= 45.0
    ):
        return (round(float(explicit_w_mm), 3), round(float(explicit_h_mm), 3))

    scale = IMX710_APSC_SCALE if str(crop_mode or "").upper() in ("APSC", "APS-C", "S35") else 1.0
    base_w = IMX710_FULL_WIDTH_MM * scale
    base_h = IMX710_FULL_HEIGHT_MM * scale

    prof = RASTER_PROFILES.get((width, height))
    gate_tag = prof[2] if prof else ""
    og_low = str(open_gate_mode or "").lower()

    if gate_tag == "full_frame_3_2" or ("open gate" in og_low and "3:2" in og_low) or "3:2" in og_low:
        return (round(base_w, 3), round(base_h, 3))
    if gate_tag == "cinemascope_2_40" or "2.40" in og_low or "scope" in og_low:
        return (round(base_w, 3), round(base_w / 2.40, 3))
    if gate_tag == "full_frame_4_3" or "4:3" in og_low:
        return (round(base_h * (4.0 / 3.0), 3), round(base_h, 3))
    if width > 0 and height > 0:
        ar = width / float(height)
        if ar >= (base_w / base_h):
            return (round(base_w, 3), round(base_w / ar, 3))
        return (round(base_h * ar, 3), round(base_h, 3))
    return (round(base_w, 3), round(base_w / (16.0 / 9.0), 3))


# =========================================================================
# 4. Secure Parsers (XML, Slate JSON, Vitals JSON, Thermal CSV, VFX JSON)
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


def _check_no_symlink_ancestors(p: Path, label: str = "shoot path") -> None:
    cur = p
    while True:
        skip_sys = sys.platform == "darwin" and str(cur) in _DARWIN_SYSTEM_LINKS
        if not skip_sys and _is_symlink_or_junction(cur):
            raise ValueError(f"Symlink or junction rejected in {label}: {cur.name or label}")
        parent = cur.parent
        if parent == cur:
            break
        cur = parent


def validate_shoot_root(root_dir: str | Path) -> Path:
    raw = str(root_dir)
    if not raw.strip() or "\x00" in raw or any(ord(ch) < 0x20 for ch in raw):
        raise ValueError("Invalid shoot path: empty or contains NUL/control byte.")
    stripped = raw.strip()
    if stripped.startswith(("\\\\", "//", "\\/", "/\\")):
        raise ValueError("Invalid shoot path: UNC or Windows device path rejected.")
    if ".." in re.split(r"[\\/]+", stripped):
        raise ValueError("Path traversal ('..') is forbidden in shoot paths.")
    p = Path(stripped)
    _check_no_symlink_ancestors(p, "shoot path")
    if not p.exists():
        raise FileNotFoundError(f"Shoot folder does not exist: {p.name}")
    resolved = p.resolve(strict=True)
    if not resolved.is_dir():
        raise ValueError("Shoot path must be a directory.")
    return resolved


def _assert_safe_file(candidate: Path, root: Path) -> Path:
    if _is_symlink_or_junction(candidate):
        raise ValueError(f"Symlink escape rejected outside shoot root: {candidate.name}")
    resolved = candidate.resolve(strict=True)
    if not resolved.is_relative_to(root):
        raise ValueError(f"Symlink escape rejected outside shoot root: {candidate.name}")
    if not resolved.is_file():
        raise ValueError(f"Not a regular file: {candidate.name}")
    if resolved.stat().st_size > MAX_FILE_BYTES:
        raise ValueError(f"File exceeds {MAX_FILE_BYTES:,} B safety limit: {candidate.name}")
    return resolved


def _local_tag(tag: str) -> str:
    return tag.rsplit("}", 1)[1] if "}" in tag else tag


def _parse_float_first(val: Any, default: float = 0.0) -> float:
    if isinstance(val, (int, float)) and not isinstance(val, bool):
        return float(val) if math.isfinite(float(val)) else default
    m = re.search(r"-?\d+(?:\.\d+)?", str(val or ""))
    if m:
        try:
            f = float(m.group(0))
            return f if math.isfinite(f) else default
        except ValueError:
            return default
    return default


def parse_sony_nrt_xml(text: str, filename: str = "C0001M01.XML") -> dict[str, Any]:
    """Safely parse Sony `NonRealTimeMeta` XML (0 XXE/DOCTYPE, automatic serialNo redaction)."""
    if len(text.encode("utf-8", errors="ignore")) > MAX_FILE_BYTES:
        raise ValueError(f"Sony XML exceeds {MAX_FILE_BYTES:,} B safety cap: {filename}")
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
        "model_name": "",
        "gamma": "",
        "primaries": "",
        "lens": "",
        "focal_mm": 0.0,
        "aperture": "",
        "fstop": 0.0,
        "shutter": "",
        "iso": 0,
        "wb_k": 0,
        "focus_m": 0.0,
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
            info["creation_date"] = _sanitize_text_no_pii(attrib["value"], max_len=40)
        elif tag == "LtcChangeTable" and "tcFps" in attrib:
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
            info["video_codec"] = _sanitize_text_no_pii(attrib.get("videoCodec", ""), max_len=64)
            info["fps_raw"] = _sanitize_text_no_pii(
                attrib.get("captureFps") or attrib.get("formatFps") or info["fps_raw"],
                max_len=24,
            )
        elif tag == "VideoLayout":
            try:
                info["width"] = int(attrib.get("pixel", "0"))
                info["height"] = int(attrib.get("numOfVerticalLine", "0"))
            except ValueError:
                pass
            info["aspect_attr"] = _sanitize_text_no_pii(attrib.get("aspectRatio", ""), max_len=24)
        elif tag == "AudioFormat":
            try:
                info["audio_channels"] = max(1, min(8, int(attrib.get("numOfChannel", "2"))))
            except ValueError:
                pass
        elif tag == "Device":
            # Deliberately drop serialNo and all device PII attributes!
            info["model_name"] = _sanitize_text_no_pii(attrib.get("modelName", ""), max_len=32)
        elif tag == "Item":
            iname = str(attrib.get("name", "")).strip()
            low = iname.lower()
            if not iname or any(tok in low for tok in _PII_KEY_TOKENS):
                continue
            ival = _sanitize_text_no_pii(attrib.get("value", ""), max_len=120)
            if low == "capturegammaequation":
                info["gamma"] = ival
            elif low == "capturecolorprimaries":
                info["primaries"] = ival
            elif low in ("lensmodelname", "lensattributes", "lensname") and not info["lens"]:
                info["lens"] = ival
            elif low in ("focallength", "focallength35mm") and info["focal_mm"] <= 0.0:
                f_mm = _parse_float_first(ival, 0.0)
                if f_mm > 0.0:
                    info["focal_mm"] = round(f_mm, 2)
            elif low in ("irisfnumber", "fnumber", "aperture") and not info["aperture"]:
                fnum = _parse_float_first(ival, 0.0)
                if fnum > 0.0:
                    info["fstop"] = round(fnum, 2)
                    info["aperture"] = ival if ival.lower().startswith(("f/", "t/")) else f"f/{fnum:g}"
            elif low in ("shutterspeed", "shutterspeedtime", "exposuretime", "shutterspeedangle") and not info["shutter"]:
                info["shutter"] = ival
            elif low in ("exposureindexofphotometer", "iso", "isosensitivity"):
                m_iso = re.search(r"(\d+)", ival)
                if m_iso:
                    info["iso"] = int(m_iso.group(1))
            elif low in ("whitebalance", "colortemperature"):
                m_wb = re.search(r"(\d{4,5})", ival)
                if m_wb:
                    info["wb_k"] = int(m_wb.group(1))
            elif low in ("focusdistance", "focusposition") and info["focus_m"] <= 0.0:
                fm = _parse_float_first(ival, 0.0)
                if fm > 0.0:
                    info["focus_m"] = round(fm / 1000.0 if "mm" in ival.lower() else fm, 3)

    return info


def parse_slate_json(text: str, filename: str = "C0001_SLATE.JSON") -> dict[str, Any]:
    """Parse Project a7C II `*_SLATE.JSON` sidecar while stripping any serial/PII keys."""
    if len(text.encode("utf-8", errors="ignore")) > MAX_FILE_BYTES:
        raise ValueError(f"Slate JSON exceeds size limit: {filename}")
    data = json.loads(text)
    if not isinstance(data, dict):
        raise ValueError(f"Slate JSON must be an object: {filename}")
    clean = {k: v for k, v in data.items() if not any(tok in str(k).lower() for tok in _PII_KEY_TOKENS)}
    stem_from_file = re.sub(r"_SLATE\.JSON$", "", Path(filename).name, flags=re.IGNORECASE)
    clean["_stem"] = _sanitize_stem(str(clean.get("clip") or stem_from_file), fallback="SLATE")
    clean["_source_file"] = Path(filename).name
    return clean


def parse_vitals_and_thermal(
    vitals_json_text: str | None = None,
    thermal_csv_text: str | None = None,
) -> VitalsSummary:
    """Parse `VITALS_REPORT.JSON` (`a7cii.vitals.v1`) and `THERMAL_LOG.CSV` into unified VitalsSummary."""
    vs = VitalsSummary()

    if vitals_json_text is not None and vitals_json_text.strip():
        raw = json.loads(vitals_json_text)
        if not isinstance(raw, dict):
            raise ValueError("VITALS_REPORT.JSON root must be a JSON object.")
        vs.camera = _sanitize_text_no_pii(raw.get("camera") or "ILCE-7CM2", max_len=32)
        vs.firmware = _sanitize_text_no_pii(raw.get("firmware") or "2.01", max_len=16)
        vs.samples_count = int(raw.get("samples") or 0)
        vs.duration_s = float(raw.get("duration_s") or 0.0)
        if raw.get("peak_temp_c") is not None:
            vs.peak_temp_c = round(float(raw["peak_temp_c"]), 2)
        if raw.get("min_temp_c") is not None:
            vs.min_temp_c = round(float(raw["min_temp_c"]), 2)
        if raw.get("avg_temp_c") is not None:
            vs.avg_temp_c = round(float(raw["avg_temp_c"]), 2)
        if raw.get("shield_engage_c") is not None:
            vs.shield_engage_c = float(raw["shield_engage_c"])
        if raw.get("shield_release_c") is not None:
            vs.shield_release_c = float(raw["shield_release_c"])
        vs.shield_triggers = int(raw.get("shield_triggers") or 0)
        vs.shield_active = bool(raw.get("shield_active", False))
        vs.batt_start_mv = int(raw.get("batt_start_mv") or 0)
        vs.batt_end_mv = int(raw.get("batt_end_mv") or 0)
        vs.batt_drop_mv = int(raw.get("batt_drop_mv") or 0)
        vs.batt_pct = int(raw.get("batt_pct") or 0)
        vs.sd_free_mb = int(raw.get("sd_free_mb") or 0)
        vs.bitrate_mbps = int(raw.get("bitrate_mbps") or 0)
        vs.est_rec_min = int(raw.get("est_rec_min") or 0)

    if thermal_csv_text is not None and thermal_csv_text.strip():
        reader = csv.DictReader(io.StringIO(thermal_csv_text))
        samples: list[ThermalSample] = []
        for row in reader:
            if not row:
                continue
            try:
                el = float(row.get("elapsed_s") or 0.0)
                tc = float(row.get("temp_c") or 0.0)
                if not (math.isfinite(el) and math.isfinite(tc)):
                    continue
                samples.append(
                    ThermalSample(
                        elapsed_s=el,
                        temp_c=tc,
                        trend_dc_min=float(row.get("trend_dc_min") or 0.0),
                        batt_mv=int(float(row.get("batt_mv") or 0)),
                        batt_pct=int(float(row.get("batt_pct") or 0)),
                        sd_free_mb=int(float(row.get("sd_free_mb") or 0)),
                        est_rec_min=int(float(row.get("est_rec_min") or 0)),
                        roll_deg=float(row.get("roll_deg10") or 0.0) / 10.0,
                        pitch_deg=float(row.get("pitch_deg10") or 0.0) / 10.0,
                        shield_active=str(row.get("shield_active") or "0").strip().lower() in ("1", "true", "yes"),
                    )
                )
            except (ValueError, TypeError):
                continue

        vs.samples = samples
        if samples:
            temps = [s.temp_c for s in samples]
            csv_peak = round(max(temps), 2)
            csv_min = round(min(temps), 2)
            csv_avg = round(sum(temps) / len(temps), 2)
            vs.peak_temp_c = max(vs.peak_temp_c, csv_peak) if vs.peak_temp_c is not None else csv_peak
            vs.min_temp_c = min(vs.min_temp_c, csv_min) if vs.min_temp_c is not None else csv_min
            if vs.avg_temp_c is None:
                vs.avg_temp_c = csv_avg
            if vs.samples_count <= 0:
                vs.samples_count = len(samples)
            if vs.duration_s <= 0.0:
                vs.duration_s = max(0.0, samples[-1].elapsed_s - samples[0].elapsed_s)
            if vs.batt_pct == 0:
                vs.batt_pct = samples[-1].batt_pct
            if vs.sd_free_mb == 0:
                vs.sd_free_mb = samples[-1].sd_free_mb
            if vs.est_rec_min == 0:
                vs.est_rec_min = samples[-1].est_rec_min

            # Extract contiguous thermal-shield active event windows
            events: list[ThermalShieldEvent] = []
            in_evt = False
            start_s = 0.0
            end_s = 0.0
            evt_peak = -999.0
            for s in samples:
                if s.shield_active and not in_evt:
                    in_evt = True
                    start_s = s.elapsed_s
                    end_s = s.elapsed_s
                    evt_peak = s.temp_c
                elif s.shield_active and in_evt:
                    end_s = s.elapsed_s
                    evt_peak = max(evt_peak, s.temp_c)
                elif not s.shield_active and in_evt:
                    events.append(
                        ThermalShieldEvent(
                            event_index=len(events) + 1,
                            start_s=start_s,
                            end_s=s.elapsed_s,
                            duration_s=round(max(0.0, s.elapsed_s - start_s), 2),
                            peak_temp_c=round(evt_peak, 2),
                        )
                    )
                    in_evt = False
            if in_evt:
                events.append(
                    ThermalShieldEvent(
                        event_index=len(events) + 1,
                        start_s=start_s,
                        end_s=end_s,
                        duration_s=round(max(0.0, end_s - start_s), 2),
                        peak_temp_c=round(evt_peak, 2),
                    )
                )
            vs.shield_events = events
            vs.shield_triggers = max(vs.shield_triggers, len(events))

    return vs


def parse_vfx_json(text: str, filename: str = "C0001_VFX.JSON") -> dict[str, Any]:
    """Parse per-frame VFX lens/focus/IMU JSON (`a7cii.vfx.v1` or generic float schema)."""
    if len(text.encode("utf-8", errors="ignore")) > MAX_FILE_BYTES:
        raise ValueError(f"VFX JSON exceeds size limit: {filename}")
    raw = json.loads(text)
    if isinstance(raw, list):
        meta: dict[str, Any] = {}
        raw_frames = raw
    elif isinstance(raw, dict):
        meta = raw
        raw_frames = raw.get("frames") if isinstance(raw.get("frames"), list) else []
    else:
        raise ValueError(f"VFX JSON must be an object or array of frame objects: {filename}")

    stem_from_file = re.sub(r"_?VFX(?:_TRACK)?\.JSON$", "", Path(filename).name, flags=re.IGNORECASE)
    stem = _sanitize_stem(str(meta.get("clip") or stem_from_file), fallback="CLIP")

    fps_raw = meta.get("fps")
    if fps_raw is None and meta.get("fps_x1000"):
        fps_raw = float(meta["fps_x1000"]) / 1000.0

    par = float(meta.get("anamorphic_par") or 0.0)
    if par <= 0.0 and meta.get("dsq_ratio_x100"):
        par = float(meta["dsq_ratio_x100"]) / 100.0

    parsed_frames: list[VfxFrameSample] = []
    for idx, item in enumerate(raw_frames, start=1):
        if not isinstance(item, Mapping):
            continue
        if "frame" in item and item["frame"] is not None:
            fr_num = int(item["frame"])
        elif "frame_idx" in item and item["frame_idx"] is not None:
            fr_num = int(item["frame_idx"]) + 1
        else:
            fr_num = idx

        # Focal length (mm): float `focal_mm` or fixed-point `focal_mm_x10`
        if item.get("focal_mm") is not None:
            focal_mm = float(item["focal_mm"])
        elif item.get("focal_mm_x10") is not None:
            focal_mm = float(item["focal_mm_x10"]) / 10.0
        else:
            focal_mm = 35.0
        focal_mm = max(8.0, min(1200.0, focal_mm if math.isfinite(focal_mm) else 35.0))

        # Focus distance (m): float `focus_m` or integer `focus_mm`
        if item.get("focus_m") is not None:
            focus_m = float(item["focus_m"])
        elif item.get("focus_mm") is not None:
            focus_m = float(item["focus_mm"]) / 1000.0
        else:
            focus_m = 2.0
        focus_m = max(0.05, min(1000.0, focus_m if math.isfinite(focus_m) else 2.0))

        # Aperture f-stop: float `fstop` or fixed-point `fstop_x10`
        if item.get("fstop") is not None:
            fstop = float(item["fstop"])
        elif item.get("fstop_x10") is not None:
            fstop = float(item["fstop_x10"]) / 10.0
        else:
            fstop = 2.8
        fstop = max(0.7, min(64.0, fstop if math.isfinite(fstop) else 2.8))

        # Pitch / Roll / Yaw (deg): float or fixed-point `*_deg_x10`
        if item.get("pitch_deg") is not None:
            pitch = float(item["pitch_deg"])
        elif item.get("pitch_deg_x10") is not None:
            pitch = float(item["pitch_deg_x10"]) / 10.0
        else:
            pitch = 0.0

        if item.get("roll_deg") is not None:
            roll = float(item["roll_deg"])
        elif item.get("roll_deg_x10") is not None:
            roll = float(item["roll_deg_x10"]) / 10.0
        else:
            roll = 0.0

        if item.get("yaw_deg") is not None:
            yaw = float(item["yaw_deg"])
        elif item.get("yaw_deg_x10") is not None:
            yaw = float(item["yaw_deg_x10"]) / 10.0
        else:
            yaw = 0.0

        if item.get("shutter_deg") is not None:
            shutter_deg = float(item["shutter_deg"])
        elif item.get("shutter_deg_x10") is not None:
            shutter_deg = float(item["shutter_deg_x10"]) / 10.0
        else:
            shutter_deg = 180.0

        tx = float(item.get("tx") or 0.0)
        ty = float(item.get("ty") or 0.0)
        tz = float(item.get("tz") or 0.0)

        parsed_frames.append(
            VfxFrameSample(
                frame=fr_num,
                focal_mm=round(focal_mm, 3),
                focus_m=round(focus_m, 4),
                fstop=round(fstop, 2),
                pitch_deg=round(pitch if math.isfinite(pitch) else 0.0, 3),
                roll_deg=round(roll if math.isfinite(roll) else 0.0, 3),
                yaw_deg=round(yaw if math.isfinite(yaw) else 0.0, 3),
                tx=round(tx if math.isfinite(tx) else 0.0, 5),
                ty=round(ty if math.isfinite(ty) else 0.0, 5),
                tz=round(tz if math.isfinite(tz) else 0.0, 5),
                smpte_tc=_sanitize_text_no_pii(item.get("smpte_tc") or "", max_len=16),
                shutter_deg=round(shutter_deg if math.isfinite(shutter_deg) else 180.0, 2),
            )
        )

    return {
        "_stem": stem,
        "_source_file": Path(filename).name,
        "fps_raw": fps_raw,
        "width": int(meta.get("width") or 0),
        "height": int(meta.get("height") or 0),
        "sensor_w_mm": float(meta["sensor_w_mm"]) if meta.get("sensor_w_mm") is not None else None,
        "sensor_h_mm": float(meta["sensor_h_mm"]) if meta.get("sensor_h_mm") is not None else None,
        "og_mode": _sanitize_text_no_pii(meta.get("og_mode") or "", max_len=48),
        "anamorphic_par": par if par > 0.0 else None,
        "frames": parsed_frames,
    }


# =========================================================================
# 5. Shoot Scanner & Bundle Assembly (Folder or In-Memory Uploads)
# =========================================================================
def _classify_open_gate(width: int, height: int, explicit_og: str = "") -> tuple[str, bool]:
    if explicit_og.strip():
        low = explicit_og.lower()
        is_og = any(tok in low for tok in ("open", "3:2", "2.40", "scope", "anamorphic", "4:3"))
        return explicit_og.strip(), is_og
    prof = RASTER_PROFILES.get((width, height))
    if prof is not None:
        name = prof[0]
        is_og = any(tok in name for tok in ("Open Gate", "Anamorphic", "CinemaScope"))
        return name, is_og
    if width > 0 and height > 0:
        ar = width / float(height)
        is_og = abs(ar - 1.5) < 0.08 or abs(ar - 2.4) < 0.08 or abs(ar - 1.333) < 0.08
        return f"{width}x{height} ({ar:.2f}:1)", is_og
    return "4K 16:9 UHD", False


def assemble_shoot_bundle(
    *,
    title: str = "A7CII_PRODUCTION_REPORT",
    xmls: Sequence[Mapping[str, Any]] = (),
    slates: Sequence[Mapping[str, Any]] = (),
    vitals_json_text: str | None = None,
    thermal_csv_text: str | None = None,
    vfx_records: Sequence[Mapping[str, Any]] = (),
    default_fps: float | str = 23.976,
    default_par: float = 1.0,
    camera_id: str = "A",
    warnings: Sequence[str] = (),
) -> ShootReportBundle:
    """Merge XML, Slate JSON, Thermal/Vitals, and VFX frame tracks into a unified ShootReportBundle."""
    vitals = parse_vitals_and_thermal(vitals_json_text, thermal_csv_text)

    xml_map = {str(x["_stem"]).upper(): x for x in xmls}
    slate_map = {str(s["_stem"]).upper(): s for s in slates}
    vfx_map = {str(v["_stem"]).upper(): v for v in vfx_records}

    all_keys = sorted(set(xml_map) | set(slate_map) | set(vfx_map))
    clips: list[ProductionClip] = []
    tracks: dict[str, VfxCameraTrack] = {}

    for key in all_keys:
        x = xml_map.get(key)
        s = slate_map.get(key)
        v = vfx_map.get(key)
        stem = str((x or s or v)["_stem"])  # type: ignore[index]

        fps_raw = (x.get("fps_raw") if x else "") or (s.get("fps") if s else "") or (v.get("fps_raw") if v else "") or default_fps
        fps_val, tb, supports_df, fps_label, _, _ = _normalize_fps(fps_raw)

        start_tc = (str(x.get("start_tc") or "") if x else "") or (str(s.get("tc") or "") if s else "")
        if not start_tc and v and v.get("frames"):
            start_tc = v["frames"][0].smpte_tc
        start_tc = start_tc or "00:00:00:00"
        drop_frame = bool((x and x.get("drop_frame")) or (";" in start_tc)) and supports_df
        try:
            start_tc = frames_to_tc(tc_to_frames(start_tc, fps=fps_val, drop_frame=drop_frame), fps=fps_val, drop_frame=drop_frame)
        except ValueError:
            start_tc = frames_to_tc(0, fps=fps_val, drop_frame=drop_frame)

        dur_frames = int(x.get("duration_frames") or 0) if x else 0
        if dur_frames <= 0 and s and s.get("rec_time_s"):
            dur_frames = int(round(float(s["rec_time_s"]) * tb))
        if dur_frames <= 0 and v and v.get("frames"):
            dur_frames = len(v["frames"])
        if dur_frames <= 0:
            dur_frames = tb * 5
        end_tc = add_frames_to_tc(start_tc, dur_frames, fps=fps_val, drop_frame=drop_frame)
        dur_tc = frames_to_tc(dur_frames, fps=fps_val, drop_frame=False)

        width = int((x.get("width") if x else 0) or (s.get("width") if s else 0) or (v.get("width") if v else 0) or 3840)
        height = int((x.get("height") if x else 0) or (s.get("height") if s else 0) or (v.get("height") if v else 0) or 2160)
        crop_mode = str((s.get("crop") if s else "") or "FF").upper()

        explicit_og = str((s.get("open_gate_mode") or s.get("aspect_mode") or "") if s else "") or str((v.get("og_mode") or "") if v else "")
        og_mode, is_og = _classify_open_gate(width, height, explicit_og=explicit_og)

        par_candidates = [
            float(s.get("anamorphic_par") or s.get("de_squeeze") or 0.0) if s else 0.0,
            float(v.get("anamorphic_par") or 0.0) if v else 0.0,
            float(default_par),
        ]
        eff_par = next((p for p in par_candidates if p > 0.0), 1.0)
        if abs(eff_par - 1.0) < 1e-4 and (width, height) == (5760, 4224):
            eff_par = 1.10
        eff_aspect = round((width * eff_par) / float(max(1, height)), 3)

        cam_letter = _sanitize_text_no_pii((s.get("camera_id") if s else "") or camera_id, max_len=4).upper() or "A"
        roll_num = int(s.get("roll") or 1) if s else 1
        tape = f"{cam_letter}{roll_num:03d}"
        scene_str = f"{int(s['scene']):02d}" if (s and s.get("scene") is not None) else ""
        take_str = f"{int(s['take']):02d}" if (s and s.get("take") is not None) else ""
        shot_str = _sanitize_text_no_pii(s.get("shot", ""), max_len=24) if s else ""

        # Optics
        lens = _sanitize_text_no_pii((s.get("lens_model") or s.get("lens") if s else "") or (x.get("lens") if x else ""), max_len=80)
        focal_mm = float((s.get("focal_mm") if s else 0.0) or (x.get("focal_mm") if x else 0.0) or 0.0)
        if focal_mm <= 0.0 and v and v.get("frames"):
            focal_mm = v["frames"][0].focal_mm
        if focal_mm <= 0.0:
            focal_mm = 35.0

        fstop = 0.0
        aperture = ""
        if s and s.get("aperture_x10"):
            fstop = int(s["aperture_x10"]) / 10.0
            aperture = f"f/{fstop:g}"
        elif s and s.get("aperture"):
            aperture = _sanitize_text_no_pii(s["aperture"], max_len=16)
            fstop = _parse_float_first(aperture, 2.8)
        elif x and x.get("aperture"):
            aperture = str(x["aperture"])
            fstop = float(x.get("fstop") or _parse_float_first(aperture, 2.8))
        elif v and v.get("frames"):
            fstop = v["frames"][0].fstop
            aperture = f"f/{fstop:g}"
        else:
            fstop = 2.8

        shutter = _sanitize_text_no_pii((s.get("shutter") if s else "") or (x.get("shutter") if x else ""), max_len=24)
        iso = int((s.get("iso") if s else 0) or (x.get("iso") if x else 0) or 0)
        wb_k = int((s.get("wb_k") if s else 0) or (x.get("wb_k") if x else 0) or 0)
        focus_m = float(x.get("focus_m") or 0.0) if x else 0.0
        if focus_m <= 0.0 and s and s.get("focus_distance"):
            focus_m = _parse_float_first(s["focus_distance"], 0.0)
        if focus_m <= 0.0 and v and v.get("frames"):
            focus_m = v["frames"][0].focus_m
        if focus_m <= 0.0:
            focus_m = 2.0

        gamma = _sanitize_text_no_pii(
            (x.get("gamma") if x else "") or ("S-Log3" if (s and s.get("log_shooting")) else ""),
            max_len=40,
        )
        primaries = _sanitize_text_no_pii(
            (x.get("primaries") if x else "") or ("S-Gamut3.Cine" if (s and s.get("log_shooting")) else ""),
            max_len=40,
        )
        color_space = " / ".join(p for p in (gamma, primaries) if p)
        mlut = _sanitize_text_no_pii((s.get("mlut") or s.get("film_roll") if s else "") or "", max_len=48)

        clip_temp = float(s["cmos_c"]) if (s and s.get("cmos_c") is not None) else None
        peak_temp = vitals.peak_temp_c
        if clip_temp is not None and (peak_temp is None or clip_temp > peak_temp):
            peak_temp = clip_temp

        pitch_deg = (float(s["pitch_x10"]) / 10.0) if (s and s.get("pitch_x10") is not None) else 0.0
        roll_deg = (float(s["roll_x10"]) / 10.0) if (s and s.get("roll_x10") is not None) else 0.0
        if v and v.get("frames"):
            pitch_deg = v["frames"][0].pitch_deg
            roll_deg = v["frames"][0].roll_deg

        note_txt = _sanitize_text_no_pii(
            (s.get("note") or s.get("comments") if s else "") or "",
            max_len=200,
        )

        # Build VFX Camera Track (real per-frame JSON if present, else static track from clip metadata)
        sw_mm, sh_mm = resolve_imx710_sensor_gate(
            width,
            height,
            crop_mode=crop_mode,
            open_gate_mode=og_mode,
            explicit_w_mm=v.get("sensor_w_mm") if v else None,
            explicit_h_mm=v.get("sensor_h_mm") if v else None,
        )
        if v and v.get("frames"):
            vfx_frames = list(v["frames"])
            vfx_source = "per_frame_vfx_json"
        else:
            vfx_frames = [
                VfxFrameSample(
                    frame=1,
                    focal_mm=round(focal_mm, 3),
                    focus_m=round(focus_m, 4),
                    fstop=round(fstop, 2),
                    pitch_deg=round(pitch_deg, 3),
                    roll_deg=round(roll_deg, 3),
                    smpte_tc=start_tc,
                ),
                VfxFrameSample(
                    frame=max(2, dur_frames),
                    focal_mm=round(focal_mm, 3),
                    focus_m=round(focus_m, 4),
                    fstop=round(fstop, 2),
                    pitch_deg=round(pitch_deg, 3),
                    roll_deg=round(roll_deg, 3),
                    smpte_tc=end_tc,
                ),
            ]
            vfx_source = "static_from_clip_meta"

        tracks[stem] = VfxCameraTrack(
            clip_stem=stem,
            source=vfx_source,
            fps=fps_val,
            fps_label=fps_label,
            width=width,
            height=height,
            crop_mode=crop_mode,
            open_gate_mode=og_mode,
            anamorphic_par=eff_par,
            sensor_width_mm=sw_mm,
            sensor_height_mm=sh_mm,
            frames=vfx_frames,
        )

        clips.append(
            ProductionClip(
                clip_stem=stem,
                file_name=f"{stem}.MP4",
                tape=tape,
                scene=scene_str,
                shot=shot_str,
                take=take_str,
                camera_id=cam_letter,
                camera_model=_sanitize_text_no_pii((x.get("model_name") if x else "") or (s.get("camera") if s else "") or vitals.camera, max_len=32),
                firmware=_sanitize_text_no_pii((s.get("firmware") if s else "") or vitals.firmware, max_len=16),
                start_tc=start_tc,
                end_tc=end_tc,
                duration_frames=dur_frames,
                duration_tc=dur_tc,
                fps=fps_val,
                fps_label=fps_label,
                drop_frame=drop_frame,
                width=width,
                height=height,
                video_codec=str(x.get("video_codec") or "") if x else "",
                audio_channels=int(x.get("audio_channels") or 2) if x else 2,
                open_gate_mode=og_mode,
                is_open_gate=is_og,
                anamorphic_par=eff_par,
                effective_aspect=eff_aspect,
                crop_mode=crop_mode,
                lens=lens,
                focal_mm=round(focal_mm, 2),
                aperture=aperture,
                fstop=round(fstop, 2),
                shutter=shutter,
                iso=iso,
                wb_k=wb_k,
                focus_m=round(focus_m, 3),
                gamma=gamma,
                primaries=primaries,
                color_space=color_space,
                mlut=mlut,
                sensor_temp_c=clip_temp,
                peak_temp_c=round(peak_temp, 2) if peak_temp is not None else None,
                thermal_shield_events=vitals.shield_triggers,
                pitch_deg=round(pitch_deg, 2),
                roll_deg=round(roll_deg, 2),
                creation_date=str(x.get("creation_date") or "") if x else "",
                notes=note_txt,
                has_xml=(x is not None),
                has_slate=(s is not None),
                has_vfx_track=(vfx_source == "per_frame_vfx_json"),
                vfx_frame_count=len(vfx_frames),
            )
        )

    return ShootReportBundle(
        title=_sanitize_stem(title, fallback="A7CII_PRODUCTION_REPORT"),
        version=EXPORTER_VERSION,
        clips=clips,
        vitals=vitals,
        vfx_tracks=tracks,
        warnings=list(warnings),
    )


def scan_shoot_folder(
    shoot_root: str | Path,
    *,
    title: str = "A7CII_PRODUCTION_REPORT",
    default_fps: float | str = 23.976,
    default_par: float = 1.0,
    camera_id: str = "A",
) -> ShootReportBundle:
    """Read-only scan of a shoot folder containing Sony XML, Slate JSON, Vitals/Thermal, and VFX JSON."""
    root = validate_shoot_root(shoot_root)
    xmls: list[dict[str, Any]] = []
    slates: list[dict[str, Any]] = []
    vfx_recs: list[dict[str, Any]] = []
    vitals_text: str | None = None
    thermal_text: str | None = None
    warnings: list[str] = []

    def _find_subdir(parts: tuple[str, ...]) -> Path | None:
        cur = root
        for part in parts:
            direct = cur / part
            if direct.is_dir():
                cur = direct
                continue
            found = None
            try:
                for child in cur.iterdir():
                    if child.is_dir() and child.name.lower() == part.lower():
                        found = child
                        break
            except OSError:
                return None
            if found is None:
                return None
            cur = found
        return cur

    # Candidate directories in deterministic priority order (never escapes shoot root)
    xml_dirs = [d for d in (_find_subdir(("PRIVATE", "M4ROOT", "CLIP")), _find_subdir(("M4ROOT", "CLIP")), root) if d is not None]
    lab_dirs = [d for d in (_find_subdir(("PRIVATE", "CINEMALAB")), _find_subdir(("CINEMALAB",)), root) if d is not None]

    seen_files: set[Path] = set()
    scanned = 0

    for xdir in xml_dirs:
        for entry in sorted(xdir.iterdir()):
            if scanned >= MAX_SCAN_FILES:
                warnings.append(f"Reached max scan file cap ({MAX_SCAN_FILES}).")
                break
            if not entry.name.upper().endswith(".XML"):
                continue
            try:
                safe_p = _assert_safe_file(entry, root)
                if safe_p in seen_files:
                    continue
                seen_files.add(safe_p)
                scanned += 1
                xmls.append(parse_sony_nrt_xml(safe_p.read_text(encoding="utf-8", errors="replace"), filename=safe_p.name))
            except Exception as exc:
                warnings.append(f"Skipped XML '{entry.name}': {_sanitize_text_no_pii(exc)}")

    for ldir in lab_dirs:
        for entry in sorted(ldir.iterdir()):
            if scanned >= MAX_SCAN_FILES:
                warnings.append(f"Reached max scan file cap ({MAX_SCAN_FILES}).")
                break
            upper = entry.name.upper()
            try:
                if upper.endswith("_SLATE.JSON"):
                    safe_p = _assert_safe_file(entry, root)
                    if safe_p in seen_files:
                        continue
                    seen_files.add(safe_p)
                    scanned += 1
                    slates.append(parse_slate_json(safe_p.read_text(encoding="utf-8"), filename=safe_p.name))
                elif upper == "VITALS_REPORT.JSON" and vitals_text is None:
                    safe_p = _assert_safe_file(entry, root)
                    seen_files.add(safe_p)
                    scanned += 1
                    vitals_text = safe_p.read_text(encoding="utf-8")
                elif upper == "THERMAL_LOG.CSV" and thermal_text is None:
                    safe_p = _assert_safe_file(entry, root)
                    seen_files.add(safe_p)
                    scanned += 1
                    thermal_text = safe_p.read_text(encoding="utf-8")
                elif upper.endswith(".JSON") and ("VFX" in upper):
                    safe_p = _assert_safe_file(entry, root)
                    if safe_p in seen_files:
                        continue
                    seen_files.add(safe_p)
                    scanned += 1
                    vfx_recs.append(parse_vfx_json(safe_p.read_text(encoding="utf-8"), filename=safe_p.name))
            except Exception as exc:
                warnings.append(f"Skipped '{entry.name}': {_sanitize_text_no_pii(exc)}")

    return assemble_shoot_bundle(
        title=title,
        xmls=xmls,
        slates=slates,
        vitals_json_text=vitals_text,
        thermal_csv_text=thermal_text,
        vfx_records=vfx_recs,
        default_fps=default_fps,
        default_par=default_par,
        camera_id=camera_id,
        warnings=warnings,
    )


def scan_uploaded_shoot_files(
    files: Sequence[Mapping[str, Any]],
    *,
    title: str = "A7CII_PRODUCTION_REPORT",
    default_fps: float | str = 23.976,
    default_par: float = 1.0,
    camera_id: str = "A",
) -> ShootReportBundle:
    """Parse in-memory uploaded shoot files (XML, SLATE JSON, VITALS JSON, THERMAL CSV, VFX JSON)."""
    xmls: list[dict[str, Any]] = []
    slates: list[dict[str, Any]] = []
    vfx_recs: list[dict[str, Any]] = []
    vitals_text: str | None = None
    thermal_text: str | None = None
    warnings: list[str] = []

    for idx, item in enumerate(files):
        name = Path(str(item.get("name") or f"file_{idx}")).name
        content = item.get("content")
        if not isinstance(content, str):
            warnings.append(f"Skipped '{name}': non-text content.")
            continue
        upper = name.upper()
        try:
            if upper.endswith(".XML"):
                xmls.append(parse_sony_nrt_xml(content, filename=name))
            elif upper.endswith("_SLATE.JSON"):
                slates.append(parse_slate_json(content, filename=name))
            elif upper == "VITALS_REPORT.JSON":
                vitals_text = content
            elif upper == "THERMAL_LOG.CSV":
                thermal_text = content
            elif upper.endswith(".JSON") and "VFX" in upper:
                vfx_recs.append(parse_vfx_json(content, filename=name))
            else:
                warnings.append(f"Ignored unsupported file '{name}'.")
        except Exception as exc:
            warnings.append(f"Skipped '{name}': {_sanitize_text_no_pii(exc)}")

    return assemble_shoot_bundle(
        title=title,
        xmls=xmls,
        slates=slates,
        vitals_json_text=vitals_text,
        thermal_csv_text=thermal_text,
        vfx_records=vfx_recs,
        default_fps=default_fps,
        default_par=default_par,
        camera_id=camera_id,
        warnings=warnings,
    )


# =========================================================================
# 6. Exporters: Avid/Resolve .ALE & Editor Shot-Log .CSV
# =========================================================================
PRODUCTION_ALE_COLUMNS: tuple[str, ...] = (
    "Name",
    "Tracks",
    "Tape",
    "Start",
    "End",
    "Duration",
    "FPS",
    "Scene",
    "Take",
    "Lens",
    "Focal_mm",
    "Aperture",
    "ISO",
    "Shutter",
    "Gamma",
    "Resolution",
    "Anamorphic_PAR",
    "OpenGate_Mode",
    "Peak_Temp_C",
    "Thermal_Shield_Events",
    "MLUT",
    "Comments",
)


def export_production_ale(bundle: ShootReportBundle, default_fps: float | str = 23.976) -> str:
    """Export Avid / DaVinci Resolve `.ALE` (Avid Log Exchange) with zero PII."""
    first = bundle.clips[0] if bundle.clips else None
    fps_label = first.fps_label if first else _normalize_fps(default_fps)[3]
    tape = first.tape if first else "A001"
    vfmt = "2160" if (first and first.height >= 2160) else "1080"

    lines = [
        "Heading",
        "FIELD_DELIM\tTABS",
        f"VIDEO_FORMAT\t{vfmt}",
        f"TAPE\t{_sanitize_text_no_pii(tape, 16)}",
        f"FPS\t{fps_label}",
        "",
        "Column",
        "\t".join(PRODUCTION_ALE_COLUMNS),
        "",
        "Data",
    ]

    for c in bundle.clips:
        tracks = "V" + "".join(f"A{i}" for i in range(1, max(1, min(8, c.audio_channels)) + 1))
        row = [
            c.file_name,
            tracks,
            c.tape,
            c.start_tc,
            c.end_tc,
            c.duration_tc,
            c.fps_label,
            c.scene,
            c.take,
            c.lens,
            f"{c.focal_mm:g}" if c.focal_mm > 0 else "",
            c.aperture,
            str(c.iso) if c.iso > 0 else "",
            c.shutter,
            c.gamma,
            f"{c.width}x{c.height}",
            f"{c.anamorphic_par:.2f}x",
            c.open_gate_mode,
            f"{c.peak_temp_c:.1f}" if c.peak_temp_c is not None else "",
            str(c.thermal_shield_events),
            c.mlut,
            c.notes,
        ]
        lines.append("\t".join(_sanitize_text_no_pii(v) for v in row))

    return "\n".join(lines) + "\n"


SHOT_LOG_CSV_COLUMNS: tuple[str, ...] = (
    "Clip",
    "File Name",
    "Tape",
    "Scene",
    "Shot",
    "Take",
    "Start TC",
    "End TC",
    "Duration",
    "FPS",
    "Resolution",
    "OpenGate_Mode",
    "Anamorphic_PAR",
    "Effective_Aspect",
    "Lens",
    "Focal_mm",
    "Aperture",
    "Shutter",
    "ISO",
    "WB_K",
    "Gamma",
    "Color_Space",
    "MLUT",
    "Clip_Temp_C",
    "Peak_Temp_C",
    "Thermal_Shield_Events",
    "VFX_Frames",
    "Notes",
)


def export_shot_log_csv(bundle: ShootReportBundle) -> str:
    """Export RFC 4180 Editor Shot-Log CSV (zero serials, zero host paths)."""
    buf = io.StringIO()
    writer = csv.writer(buf, lineterminator="\n", quoting=csv.QUOTE_MINIMAL)
    writer.writerow(SHOT_LOG_CSV_COLUMNS)
    for c in bundle.clips:
        writer.writerow([
            c.clip_stem,
            c.file_name,
            c.tape,
            c.scene,
            c.shot,
            c.take,
            c.start_tc,
            c.end_tc,
            c.duration_tc,
            c.fps_label,
            f"{c.width}x{c.height}",
            c.open_gate_mode,
            f"{c.anamorphic_par:.2f}x",
            f"{c.effective_aspect:.2f}:1",
            c.lens,
            f"{c.focal_mm:g}" if c.focal_mm > 0 else "",
            c.aperture,
            c.shutter,
            str(c.iso) if c.iso > 0 else "",
            f"{c.wb_k}K" if c.wb_k > 0 else "",
            c.gamma,
            c.color_space,
            c.mlut,
            f"{c.sensor_temp_c:.1f}" if c.sensor_temp_c is not None else "",
            f"{c.peak_temp_c:.1f}" if c.peak_temp_c is not None else "",
            str(c.thermal_shield_events),
            str(c.vfx_frame_count),
            c.notes,
        ])
    return buf.getvalue()


# =========================================================================
# 7. Self-Contained Zero-CDN Print-Ready Dark-Light HTML Camera Report
# =========================================================================
def _build_thermal_timeline_svg(vitals: VitalsSummary) -> str:
    w, h = 860, 210
    pad_l, pad_r, pad_t, pad_b = 54, 24, 22, 34
    plot_w = w - pad_l - pad_r
    plot_h = h - pad_t - pad_b

    if not vitals.samples:
        return (
            f'<svg viewBox="0 0 {w} {h}" role="img" aria-label="Thermal timeline unavailable" class="chart-svg">'
            f'<rect x="0" y="0" width="{w}" height="{h}" rx="6" class="svg-bg"/>'
            f'<text x="{w // 2}" y="{h // 2}" text-anchor="middle" class="svg-muted">'
            'No THERMAL_LOG.CSV samples recorded in shoot folder</text></svg>'
        )

    samples = vitals.samples
    t_min = samples[0].elapsed_s
    t_max = max(t_min + 1.0, samples[-1].elapsed_s)
    temps = [s.temp_c for s in samples]
    y_lo = math.floor(min(min(temps), vitals.shield_release_c) / 5.0) * 5.0 - 2.0
    y_hi = math.ceil(max(max(temps), vitals.shield_engage_c) / 5.0) * 5.0 + 2.0
    if y_hi <= y_lo + 4.0:
        y_hi = y_lo + 10.0

    def _sx(t: float) -> float:
        return pad_l + ((t - t_min) / (t_max - t_min)) * plot_w

    def _sy(temp: float) -> float:
        return pad_t + (1.0 - (temp - y_lo) / (y_hi - y_lo)) * plot_h

    parts: list[str] = [
        f'<svg viewBox="0 0 {w} {h}" role="img" aria-label="Sensor thermal timeline" class="chart-svg">',
        f'<rect x="0" y="0" width="{w}" height="{h}" rx="6" class="svg-bg"/>',
    ]

    # Shaded thermal shield active windows
    for ev in vitals.shield_events:
        x0 = _sx(ev.start_s)
        x1 = max(x0 + 4.0, _sx(ev.end_s))
        parts.append(
            f'<rect x="{x0:.1f}" y="{pad_t}" width="{(x1 - x0):.1f}" height="{plot_h}" class="svg-shield-band"/>'
        )
        parts.append(
            f'<text x="{(x0 + x1) * 0.5:.1f}" y="{pad_t + 13}" text-anchor="middle" class="svg-shield-lbl">'
            f'SHIELD {ev.duration_s:.0f}s</text>'
        )

    # Horizontal gridlines & Y-axis labels
    steps = 4
    for i in range(steps + 1):
        tv = y_lo + (y_hi - y_lo) * (i / float(steps))
        yy = _sy(tv)
        parts.append(f'<line x1="{pad_l}" y1="{yy:.1f}" x2="{w - pad_r}" y2="{yy:.1f}" class="svg-grid"/>')
        parts.append(f'<text x="{pad_l - 8}" y="{yy + 4:.1f}" text-anchor="end" class="svg-axis">{tv:.0f}C</text>')

    # Shield engage & release threshold lines
    y_eng = _sy(vitals.shield_engage_c)
    y_rel = _sy(vitals.shield_release_c)
    parts.append(
        f'<line x1="{pad_l}" y1="{y_eng:.1f}" x2="{w - pad_r}" y2="{y_eng:.1f}" class="svg-thresh-hi"/>'
        f'<text x="{w - pad_r - 4}" y="{y_eng - 4:.1f}" text-anchor="end" class="svg-axis">Shield Engage {vitals.shield_engage_c:.0f}C</text>'
    )
    parts.append(
        f'<line x1="{pad_l}" y1="{y_rel:.1f}" x2="{w - pad_r}" y2="{y_rel:.1f}" class="svg-thresh-lo"/>'
    )

    # Temperature polyline
    pts = " ".join(f"{_sx(s.elapsed_s):.1f},{_sy(s.temp_c):.1f}" for s in samples)
    parts.append(f'<polyline fill="none" points="{pts}" class="svg-temp-line"/>')

    # Peak temperature callout dot
    peak_s = max(samples, key=lambda s: s.temp_c)
    px, py = _sx(peak_s.elapsed_s), _sy(peak_s.temp_c)
    parts.append(
        f'<circle cx="{px:.1f}" cy="{py:.1f}" r="4.5" class="svg-peak-dot"/>'
        f'<text x="{min(w - pad_r - 4, px + 8):.1f}" y="{max(pad_t + 12, py - 6):.1f}" class="svg-peak-lbl">'
        f'Peak {peak_s.temp_c:.1f}C @ {peak_s.elapsed_s:.0f}s</text>'
    )

    # X-axis ticks
    for i in range(5):
        tt = t_min + (t_max - t_min) * (i / 4.0)
        xx = _sx(tt)
        parts.append(f'<text x="{xx:.1f}" y="{h - 10}" text-anchor="middle" class="svg-axis">{tt:.0f}s</text>')

    parts.append("</svg>")
    return "".join(parts)


def _build_lens_breakdown_svg(lens_stats: Sequence[tuple[str, int, int]]) -> str:
    if not lens_stats:
        return ""
    w = 860
    row_h = 28
    h = max(64, 24 + len(lens_stats) * row_h)
    max_cnt = max(cnt for (_, cnt, _) in lens_stats)
    parts = [
        f'<svg viewBox="0 0 {w} {h}" role="img" aria-label="Lens usage breakdown" class="chart-svg">',
        f'<rect x="0" y="0" width="{w}" height="{h}" rx="6" class="svg-bg"/>',
    ]
    for idx, (label, cnt, frames) in enumerate(lens_stats):
        y = 14 + idx * row_h
        bar_w = max(8.0, (cnt / float(max(1, max_cnt))) * 430.0)
        safe_lbl = html.escape(label[:42], quote=True)
        parts.append(f'<text x="14" y="{y + 15}" class="svg-axis">{safe_lbl}</text>')
        parts.append(f'<rect x="300" y="{y + 3}" width="{bar_w:.1f}" height="16" rx="3" class="svg-bar"/>')
        parts.append(
            f'<text x="{308 + bar_w:.1f}" y="{y + 15}" class="svg-axis">{cnt} clip(s) · {frames} f</text>'
        )
    parts.append("</svg>")
    return "".join(parts)


def export_html_camera_report(bundle: ShootReportBundle) -> str:
    """Export 100% self-contained, zero-CDN, print-ready dark-light editorial HTML Camera Report."""
    title_esc = html.escape(bundle.title, quote=True)
    vitals = bundle.vitals
    clips = bundle.clips

    total_frames = sum(c.duration_frames for c in clips)
    og_count = sum(1 for c in clips if c.is_open_gate)
    ana_count = sum(1 for c in clips if abs(c.anamorphic_par - 1.0) > 0.01)
    vfx_live_count = sum(1 for c in clips if c.has_vfx_track)
    peak_str = f"{vitals.peak_temp_c:.1f} C" if vitals.peak_temp_c is not None else (
        f"{max((c.peak_temp_c for c in clips if c.peak_temp_c is not None), default=0.0):.1f} C"
        if any(c.peak_temp_c is not None for c in clips) else "N/A"
    )

    # Lens breakdown aggregation
    lens_agg: dict[str, list[int]] = {}
    for c in clips:
        lbl = c.lens or (f"{c.focal_mm:g}mm" if c.focal_mm > 0 else "Unspecified Lens")
        if c.lens and c.focal_mm > 0 and f"{c.focal_mm:g}mm" not in c.lens:
            lbl = f"{c.lens} ({c.focal_mm:g}mm)"
        entry = lens_agg.setdefault(lbl, [0, 0])
        entry[0] += 1
        entry[1] += c.duration_frames
    lens_rows = sorted(((k, v[0], v[1]) for k, v in lens_agg.items()), key=lambda x: (-x[1], x[0]))

    thermal_svg = _build_thermal_timeline_svg(vitals)
    lens_svg = _build_lens_breakdown_svg(lens_rows)

    shot_tr_parts: list[str] = []
    for c in clips:
        sc_tk = f"S{c.scene or '--'} / T{c.take or '--'}"
        optics = " · ".join(p for p in (c.lens or f"{c.focal_mm:g}mm", c.aperture, f"{c.focal_mm:g}mm" if c.lens else "") if p)
        exp_txt = " · ".join(p for p in (f"ISO {c.iso}" if c.iso else "", c.shutter, f"{c.wb_k}K" if c.wb_k else "") if p)
        temp_txt = f"{c.sensor_temp_c:.1f}C" if c.sensor_temp_c is not None else (f"{c.peak_temp_c:.1f}C" if c.peak_temp_c is not None else "-")
        shot_tr_parts.append(
            "<tr>"
            f"<td class=\"mono\"><strong>{html.escape(c.clip_stem)}</strong><br><span class=\"sub\">{html.escape(c.tape)}</span></td>"
            f"<td class=\"mono\">{html.escape(sc_tk)}</td>"
            f"<td class=\"mono\">{html.escape(c.start_tc)}<br><span class=\"sub\">{html.escape(c.end_tc)} ({html.escape(c.duration_tc)})</span></td>"
            f"<td class=\"mono\">{html.escape(c.fps_label)}</td>"
            f"<td>{html.escape(c.open_gate_mode)}<br><span class=\"sub mono\">{c.width}x{c.height} · PAR {c.anamorphic_par:.2f}x ({c.effective_aspect:.2f}:1)</span></td>"
            f"<td>{html.escape(optics)}</td>"
            f"<td class=\"mono\">{html.escape(exp_txt or '-')}</td>"
            f"<td>{html.escape(c.gamma or '-')}<br><span class=\"sub\">{html.escape(c.mlut or 'No MLUT')}</span></td>"
            f"<td class=\"mono\">{html.escape(temp_txt)}</td>"
            f"<td>{html.escape(c.notes or '-')}</td>"
            "</tr>"
        )
    shots_html = "".join(shot_tr_parts) or '<tr><td colspan="10" class="muted">No clips parsed.</td></tr>'

    vfx_tr_parts: list[str] = []
    for stem, trk in sorted(bundle.vfx_tracks.items()):
        f_vals = [fr.focal_mm for fr in trk.frames] or [35.0]
        d_vals = [fr.focus_m for fr in trk.frames] or [2.0]
        vfx_tr_parts.append(
            "<tr>"
            f"<td class=\"mono\"><strong>{html.escape(stem)}</strong></td>"
            f"<td>{html.escape(trk.source)}</td>"
            f"<td class=\"mono\">{trk.sensor_width_mm:.2f} x {trk.sensor_height_mm:.2f} mm</td>"
            f"<td class=\"mono\">{trk.width}x{trk.height} · PAR {trk.anamorphic_par:.2f}x</td>"
            f"<td class=\"mono\">{len(trk.frames)}</td>"
            f"<td class=\"mono\">{min(f_vals):.1f}..{max(f_vals):.1f} mm</td>"
            f"<td class=\"mono\">{min(d_vals):.2f}..{max(d_vals):.2f} m</td>"
            "</tr>"
        )
    vfx_html = "".join(vfx_tr_parts) or '<tr><td colspan="7" class="muted">No VFX tracks generated.</td></tr>'

    return f"""<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>{title_esc} — Production Camera Report</title>
<style>
  :root {{
    --bg: #f6f6f5; --surface: #ffffff; --ink: #111111; --muted: #5a5a5a;
    --line: #d4d4d0; --accent: #18181b; --band: rgba(24,24,27,0.10);
    --warn: #9f1239; --bar: #27272a;
  }}
  [data-theme="dark"] {{
    --bg: #0c0c0d; --surface: #141416; --ink: #f4f4f5; --muted: #a1a1aa;
    --line: #27272a; --accent: #fafafa; --band: rgba(250,250,250,0.10);
    --warn: #fb7185; --bar: #d4d4d8;
  }}
  @media (prefers-color-scheme: dark) {{
    :root:not([data-theme="light"]) {{
      --bg: #0c0c0d; --surface: #141416; --ink: #f4f4f5; --muted: #a1a1aa;
      --line: #27272a; --accent: #fafafa; --band: rgba(250,250,250,0.10);
      --warn: #fb7185; --bar: #d4d4d8;
    }}
  }}
  * {{ box-sizing: border-box; }}
  body {{
    margin: 0; padding: 28px; background: var(--bg); color: var(--ink);
    font: 13px/1.45 -apple-system, BlinkMacSystemFont, "Segoe UI", Helvetica, Arial, sans-serif;
  }}
  .wrap {{ max-width: 1180px; margin: 0 auto; }}
  header {{
    display: flex; justify-content: space-between; align-items: flex-end;
    border-bottom: 2px solid var(--ink); padding-bottom: 14px; margin-bottom: 20px; gap: 16px;
  }}
  .kicker {{ font-size: 10px; letter-spacing: 0.16em; text-transform: uppercase; color: var(--muted); }}
  h1 {{ margin: 4px 0 0; font-size: 24px; letter-spacing: -0.02em; }}
  h2 {{ margin: 24px 0 10px; font-size: 13px; letter-spacing: 0.12em; text-transform: uppercase; border-bottom: 1px solid var(--line); padding-bottom: 6px; }}
  .controls {{ display: flex; gap: 8px; }}
  button {{
    border: 1px solid var(--line); background: var(--surface); color: var(--ink);
    padding: 6px 12px; border-radius: 4px; cursor: pointer; font: inherit; font-size: 12px;
  }}
  .kpi-grid {{
    display: grid; grid-template-columns: repeat(6, minmax(0, 1fr)); gap: 10px; margin-bottom: 18px;
  }}
  .kpi {{
    background: var(--surface); border: 1px solid var(--line); border-radius: 6px; padding: 12px;
    break-inside: avoid;
  }}
  .kpi-label {{ font-size: 10px; text-transform: uppercase; letter-spacing: 0.10em; color: var(--muted); }}
  .kpi-val {{ font-size: 18px; font-weight: 700; margin-top: 4px; font-variant-numeric: tabular-nums; }}
  .panel {{
    background: var(--surface); border: 1px solid var(--line); border-radius: 6px; padding: 14px;
    margin-bottom: 16px; break-inside: avoid;
  }}
  .chart-svg {{ width: 100%; height: auto; display: block; }}
  .svg-bg {{ fill: var(--surface); stroke: var(--line); stroke-width: 1; }}
  .svg-grid {{ stroke: var(--line); stroke-width: 0.75; stroke-dasharray: 2 3; }}
  .svg-axis {{ fill: var(--muted); font-size: 10px; font-family: ui-monospace, SFMono-Regular, Consolas, monospace; }}
  .svg-muted {{ fill: var(--muted); font-size: 12px; }}
  .svg-temp-line {{ stroke: var(--ink); stroke-width: 2.2; stroke-linejoin: round; stroke-linecap: round; }}
  .svg-shield-band {{ fill: var(--band); }}
  .svg-shield-lbl {{ fill: var(--warn); font-size: 9px; font-weight: 700; letter-spacing: 0.08em; }}
  .svg-thresh-hi {{ stroke: var(--warn); stroke-width: 1; stroke-dasharray: 4 3; }}
  .svg-thresh-lo {{ stroke: var(--muted); stroke-width: 1; stroke-dasharray: 3 4; }}
  .svg-peak-dot {{ fill: var(--warn); stroke: var(--surface); stroke-width: 1.5; }}
  .svg-peak-lbl {{ fill: var(--ink); font-size: 10px; font-weight: 700; font-family: ui-monospace, Consolas, monospace; }}
  .svg-bar {{ fill: var(--bar); }}
  table {{ width: 100%; border-collapse: collapse; background: var(--surface); border: 1px solid var(--line); }}
  thead {{ display: table-header-group; }}
  th, td {{ padding: 8px 9px; border-bottom: 1px solid var(--line); text-align: left; vertical-align: top; }}
  th {{ font-size: 10px; letter-spacing: 0.08em; text-transform: uppercase; color: var(--muted); background: var(--bg); }}
  tr {{ break-inside: avoid; }}
  .mono {{ font-family: ui-monospace, SFMono-Regular, Consolas, monospace; font-variant-numeric: tabular-nums; }}
  .sub {{ font-size: 11px; color: var(--muted); }}
  .muted {{ color: var(--muted); text-align: center; padding: 16px; }}
  footer {{ margin-top: 22px; padding-top: 10px; border-top: 1px solid var(--line); font-size: 11px; color: var(--muted); display: flex; justify-content: space-between; }}
  @page {{ size: A4 landscape; margin: 12mm; }}
  @media print {{
    :root, [data-theme="dark"] {{
      --bg: #ffffff !important; --surface: #ffffff !important; --ink: #000000 !important;
      --muted: #444444 !important; --line: #cccccc !important; --accent: #000000 !important;
      --band: rgba(0,0,0,0.08) !important; --warn: #000000 !important; --bar: #222222 !important;
    }}
    body {{ padding: 0; font-size: 10px; }}
    .controls {{ display: none !important; }}
    .kpi-grid {{ grid-template-columns: repeat(6, 1fr); }}
    table {{ page-break-inside: auto; }}
  }}
</style>
</head>
<body>
<div class="wrap">
  <header>
    <div>
      <div class="kicker">Project a7C II · Cinema Lab Wave 32 · Privacy Redacted (0 PII / 0 Serials)</div>
      <h1>{title_esc} — Camera &amp; VFX Production Report</h1>
    </div>
    <div class="controls">
      <button type="button" onclick="toggleTheme()">Toggle Light / Dark</button>
      <button type="button" onclick="window.print()">Print / Save PDF</button>
    </div>
  </header>

  <section class="kpi-grid">
    <div class="kpi"><div class="kpi-label">Camera / FW</div><div class="kpi-val">{html.escape(vitals.camera)}</div><div class="sub">Ver. {html.escape(vitals.firmware)}</div></div>
    <div class="kpi"><div class="kpi-label">Total Clips</div><div class="kpi-val">{len(clips)}</div><div class="sub">{total_frames:,} total frames</div></div>
    <div class="kpi"><div class="kpi-label">Open Gate / Ana</div><div class="kpi-val">{og_count} / {ana_count}</div><div class="sub">IMX710 35.6x23.8mm</div></div>
    <div class="kpi"><div class="kpi-label">Peak Sensor Temp</div><div class="kpi-val">{html.escape(peak_str)}</div><div class="sub">{vitals.shield_triggers} shield event(s)</div></div>
    <div class="kpi"><div class="kpi-label">Battery / Media</div><div class="kpi-val">{vitals.batt_pct}%</div><div class="sub">{vitals.sd_free_mb:,} MB free ({vitals.est_rec_min}m)</div></div>
    <div class="kpi"><div class="kpi-label">VFX Tracks</div><div class="kpi-val">{len(bundle.vfx_tracks)}</div><div class="sub">{vfx_live_count} per-frame live</div></div>
  </section>

  <h2>Sensor Thermal Timeline &amp; Thermal Shield Events</h2>
  <section class="panel">{thermal_svg}</section>

  <h2>Lens &amp; Focal Breakdown</h2>
  <section class="panel">{lens_svg or '<div class="muted">No lens metadata present.</div>'}</section>

  <h2>Production Shot Log</h2>
  <table>
    <thead>
      <tr>
        <th>Clip / Tape</th><th>Sc / Tk</th><th>Timecode (In / Out / Dur)</th><th>FPS</th>
        <th>Raster / Open Gate / PAR</th><th>Lens &amp; Optics</th><th>Exposure</th>
        <th>Gamma / MLUT</th><th>Temp</th><th>Notes</th>
      </tr>
    </thead>
    <tbody>{shots_html}</tbody>
  </table>

  <h2>VFX Camera Gate &amp; Tracking Summary (IMX710)</h2>
  <table>
    <thead>
      <tr>
        <th>Clip</th><th>Track Source</th><th>IMX710 Sensor Gate</th><th>Raster &amp; PAR</th>
        <th>Frames</th><th>Focal Range</th><th>Focus Distance</th>
      </tr>
    </thead>
    <tbody>{vfx_html}</tbody>
  </table>

  <footer>
    <span>Generated by Project a7C II Production Report &amp; VFX Exporter ({EXPORTER_VERSION}) · Zero-CDN Self-Contained HTML</span>
    <span>0 Serials · 0 Host Paths · Ready for Avid / DaVinci Resolve / Nuke / Blender 4.x</span>
  </footer>
</div>
<script>
function toggleTheme() {{
  var root = document.documentElement;
  var cur = root.getAttribute("data-theme");
  root.setAttribute("data-theme", cur === "dark" ? "light" : "dark");
}}
</script>
</body>
</html>
"""


# =========================================================================
# 8. VFX Exporters: Nuke/Houdini `.chan` & 1-Click Blender 4.x Python `.py`
# =========================================================================
def compute_vertical_fov_deg(sensor_height_mm: float, focal_mm: float) -> float:
    """Exact pinhole vertical field of view in degrees for Nuke/Houdini `.chan` column 8."""
    f = max(1.0, float(focal_mm))
    h = max(1.0, float(sensor_height_mm))
    return 2.0 * math.degrees(math.atan(h / (2.0 * f)))


def export_nuke_chan(track: VfxCameraTrack, *, extended: bool = True) -> str:
    """Export Nuke / Houdini `.chan` camera track (pure tab-delimited finite numeric columns).

    Columns:
      - Standard 8-col (`extended=False`): frame  tx  ty  tz  rx(pitch)  ry(yaw)  rz(roll)  vfov_deg
      - Extended 11-col (`extended=True`): adds  focal_mm  focus_m  fstop  (ignored by Nuke 8-col, read by Houdini/custom)
    """
    lines: list[str] = []
    for fr in track.frames:
        vfov = compute_vertical_fov_deg(track.sensor_height_mm, fr.focal_mm)
        cols = [
            f"{int(fr.frame)}",
            f"{fr.tx:.6f}",
            f"{fr.ty:.6f}",
            f"{fr.tz:.6f}",
            f"{fr.pitch_deg:.4f}",
            f"{fr.yaw_deg:.4f}",
            f"{fr.roll_deg:.4f}",
            f"{vfov:.6f}",
        ]
        if extended:
            cols.extend([
                f"{fr.focal_mm:.3f}",
                f"{fr.focus_m:.4f}",
                f"{fr.fstop:.2f}",
            ])
        lines.append("\t".join(cols))
    return "\n".join(lines) + ("\n" if lines else "")


def export_blender_camera_script(track: VfxCameraTrack) -> str:
    """Export 1-Click Blender 4.x Python camera importer (`.py`) with IMX710 gate & animated DoF/IMU.

    All embedded labels are strictly sanitized and serialized via `json.dumps()` so untrusted clip
    names can never inject arbitrary Python syntax or host paths.
    """
    _, _, _, _, b_fps, b_fps_base = _normalize_fps(track.fps_label)
    safe_clip = _sanitize_stem(track.clip_stem, fallback="A7CII_CLIP")
    cam_name = f"A7CII_IMX710_{safe_clip}"
    og_label = _sanitize_text_no_pii(track.open_gate_mode, max_len=64)
    og_comment = re.sub(r"[^A-Za-z0-9_.:/\- ]+", " ", og_label).strip() or "OpenGate"

    frame_rows = [
        [
            int(fr.frame),
            round(float(fr.focal_mm), 3),
            round(float(fr.focus_m), 4),
            round(float(fr.fstop), 2),
            round(float(fr.pitch_deg), 3),
            round(float(fr.roll_deg), 3),
            round(float(fr.yaw_deg), 3),
            round(float(fr.tx), 5),
            round(float(fr.ty), 5),
            round(float(fr.tz), 5),
        ]
        for fr in track.frames
    ]

    f_start = min((r[0] for r in frame_rows), default=1)
    f_end = max((r[0] for r in frame_rows), default=1)

    return f'''#!/usr/bin/env python3
# 1-Click Blender 4.x VFX Camera Importer — Sony ILCE-7CM2 (IMX710)
# Generated by Project a7C II Wave 32 Production Report & VFX Exporter ({EXPORTER_VERSION})
# Clip: {safe_clip} | Gate: {track.sensor_width_mm:.3f} x {track.sensor_height_mm:.3f} mm | Mode: {og_comment}
# Zero host paths, zero serials, zero third-party dependencies (standard Blender 4.x bpy only).
import math
import bpy  # type: ignore[import-not-found]

CAMERA_NAME = {json.dumps(cam_name)}
OPEN_GATE_MODE = {json.dumps(og_label)}
SENSOR_WIDTH_MM = {track.sensor_width_mm:.4f}
SENSOR_HEIGHT_MM = {track.sensor_height_mm:.4f}
RES_X = {int(track.width)}
RES_Y = {int(track.height)}
ANAMORPHIC_PAR = {track.anamorphic_par:.4f}
FPS = {int(b_fps)}
FPS_BASE = {b_fps_base:.6f}
FRAME_START = {int(f_start)}
FRAME_END = {int(f_end)}

# Per-frame VFX camera data:
# [frame, focal_mm, focus_m, fstop, pitch_deg, roll_deg, yaw_deg, tx, ty, tz]
VFX_FRAMES = {json.dumps(frame_rows, indent=2)}


def import_a7cii_vfx_camera():
    scene = bpy.context.scene
    scene.render.resolution_x = RES_X
    scene.render.resolution_y = RES_Y
    scene.render.pixel_aspect_x = ANAMORPHIC_PAR
    scene.render.pixel_aspect_y = 1.0
    scene.render.fps = FPS
    scene.render.fps_base = FPS_BASE
    scene.frame_start = FRAME_START
    scene.frame_end = FRAME_END

    cam_data = bpy.data.cameras.new(name=CAMERA_NAME)
    cam_data.sensor_fit = "HORIZONTAL"
    cam_data.sensor_width = SENSOR_WIDTH_MM
    cam_data.sensor_height = SENSOR_HEIGHT_MM
    cam_data.clip_start = 0.05
    cam_data.clip_end = 1000.0
    cam_data.dof.use_dof = True

    cam_obj = bpy.data.objects.new(name=CAMERA_NAME, object_data=cam_data)
    bpy.context.collection.objects.link(cam_obj)
    cam_obj.rotation_mode = "XYZ"
    scene.camera = cam_obj

    for row in VFX_FRAMES:
        frame, focal_mm, focus_m, fstop, pitch_deg, roll_deg, yaw_deg, tx, ty, tz = row
        cam_data.lens = float(focal_mm)
        cam_data.keyframe_insert(data_path="lens", frame=frame)

        cam_data.dof.focus_distance = float(focus_m)
        cam_data.dof.keyframe_insert(data_path="focus_distance", frame=frame)

        cam_data.dof.aperture_fstop = float(fstop)
        cam_data.dof.keyframe_insert(data_path="aperture_fstop", frame=frame)

        cam_obj.location = (float(tx), float(ty), float(tz))
        cam_obj.keyframe_insert(data_path="location", frame=frame)

        # Blender camera looks along -Z locally; +90 deg X places horizon level along +Y
        cam_obj.rotation_euler = (
            math.radians(90.0 + float(pitch_deg)),
            math.radians(float(roll_deg)),
            math.radians(float(yaw_deg)),
        )
        cam_obj.keyframe_insert(data_path="rotation_euler", frame=frame)

    return cam_obj


if __name__ == "__main__":
    import_a7cii_vfx_camera()
'''


# =========================================================================
# 9. CLI Entry Point
# =========================================================================
def export_shoot_bundle_to_dir(
    bundle: ShootReportBundle,
    out_dir: str | Path,
) -> dict[str, Any]:
    """Write `.ale`, `.csv`, `.html`, and per-clip `.chan` + Blender `.py` scripts cleanly."""
    dest = Path(out_dir)
    dest.mkdir(parents=True, exist_ok=True)
    stem = _sanitize_stem(bundle.title, fallback="A7CII_PRODUCTION_REPORT")

    ale_path = dest / f"{stem}.ale"
    csv_path = dest / f"{stem}_shot_log.csv"
    html_path = dest / f"{stem}_camera_report.html"

    ale_path.write_text(export_production_ale(bundle), encoding="utf-8", newline="\n")
    csv_path.write_text(export_shot_log_csv(bundle), encoding="utf-8", newline="\n")
    html_path.write_text(export_html_camera_report(bundle), encoding="utf-8", newline="\n")

    vfx_outputs: dict[str, dict[str, str]] = {}
    for clip_stem, track in sorted(bundle.vfx_tracks.items()):
        c_safe = _sanitize_stem(clip_stem, fallback="CLIP")
        chan_p = dest / f"{c_safe}_camera.chan"
        py_p = dest / f"{c_safe}_blender_cam.py"
        chan_p.write_text(export_nuke_chan(track), encoding="utf-8", newline="\n")
        py_p.write_text(export_blender_camera_script(track), encoding="utf-8", newline="\n")
        vfx_outputs[c_safe] = {
            "chan": chan_p.name,
            "blender_py": py_p.name,
        }

    return {
        "valid": True,
        "title": stem,
        "clip_count": len(bundle.clips),
        "ale": ale_path.name,
        "csv": csv_path.name,
        "html": html_path.name,
        "vfx_tracks": vfx_outputs,
        "peak_temp_c": bundle.vitals.peak_temp_c,
        "thermal_shield_events": bundle.vitals.shield_triggers,
        "warnings": list(bundle.warnings),
    }


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(
        description="Project a7C II Wave 32 1-Click Production Camera Report (.ALE/.CSV/HTML) & VFX Exporter (.chan/.py)"
    )
    ap.add_argument("--shoot-dir", type=Path, required=True, help="Read-only shoot folder (M4ROOT/CLIP + PRIVATE/CINEMALAB)")
    ap.add_argument("--out-dir", type=Path, required=True, help="Output directory for ALE, CSV, HTML, .chan, and Blender .py")
    ap.add_argument("--title", default="A7CII_PRODUCTION_REPORT", help="Report title / filename prefix")
    ap.add_argument("--fps", default="23.976", help="Fallback nominal FPS if XML omits captureFps")
    ap.add_argument("--par", type=float, default=1.0, help="Fallback Anamorphic PAR (1.0, 1.33, 1.5, 1.6, 1.8, 2.0)")
    ap.add_argument("--camera-id", default="A", help="Camera letter (A..Z)")
    args = ap.parse_args(argv)

    bundle = scan_shoot_folder(
        args.shoot_dir,
        title=args.title,
        default_fps=args.fps,
        default_par=args.par,
        camera_id=args.camera_id,
    )
    summary = export_shoot_bundle_to_dir(bundle, args.out_dir)
    print(json.dumps(summary, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
