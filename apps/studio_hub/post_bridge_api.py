"""Studio Hub Wave 31 Camera-to-Timeline Post-Production Bridge & CinemaDNG 1.4 REST API Helper (`apps/studio_hub/post_bridge_api.py`).

Clean-room module for `apps/studio_hub/server.py` adding:
  - GET  /api/post-bridge/demo          -> synthetic Open Gate + Anamorphic shoot preview bundle (offline demo)
  - POST /api/post-bridge/scan          -> read-only scan of uploaded XML/JSON files OR validated local SD card root
  - POST /api/post-bridge/export        -> generate DaVinci Resolve CSV, Avid ALE, CMX 3600 EDL, Apple FCPXML v1.10, or Gyroflow Report
  - POST /api/post-bridge/cdng-validate -> validate any /DCIM/104CDNG/C0001 CinemaDNG 1.4 sequence (0 PII)
  - POST /api/post-bridge/cdng-package  -> package 14-bit uncompressed .ARW bursts + optional SLATE.JSON into CinemaDNG 1.4 + EDL + CSV

Zero external dependencies (Python 3.10+ stdlib only), strictly read-only on SD/ARW inputs,
strict path-traversal & symlink-escape enforcement, zero host path or serial leaks.
"""
from __future__ import annotations

from http import HTTPStatus
import json
import math
from pathlib import Path
import re
import sys
from typing import Any

HERE = Path(__file__).resolve().parent
if str(HERE) not in sys.path:
    sys.path.insert(0, str(HERE))
_FROZEN_ROOT = Path(getattr(sys, "_MEIPASS", HERE))
for _cand in (
    HERE.parent / "tools",
    _FROZEN_ROOT / "tools",
    _FROZEN_ROOT,
    HERE.parent.parent / "tools",
):
    if (_cand / "cinema_post_bridge.py").is_file():
        _cstr = str(_cand)
        if _cstr in sys.path:
            sys.path.remove(_cstr)
        sys.path.insert(0, _cstr)
        break

import cinema_post_bridge as PB  # noqa: E402
import hub_model as M  # noqa: E402

try:
    import cinema_dng_packager as CDNG  # noqa: E402
except Exception:
    CDNG = None  # type: ignore[assignment]

try:
    import production_report_and_vfx as PRV  # noqa: E402
except Exception:
    PRV = None  # type: ignore[assignment]

MAX_UPLOAD_FILES = 128
MAX_TOTAL_UPLOAD_BYTES = 4 * 1024 * 1024
MAX_CDNG_RESPONSE_FRAMES = 200

def _strip_quotes(raw: str) -> str:
    s = raw.strip()
    if len(s) >= 2 and s[0] == s[-1] and s[0] in ('"', "'"):
        s = s[1:-1].strip()
    return s


def _sanitize_error_no_pii(exc: Exception) -> str:
    msg = str(exc) or type(exc).__name__
    return M.redact_error_paths(msg)


def _validate_safe_local_dir(raw: Any, *, must_exist: bool, field_name: str) -> Path:
    """Validate a local directory path BEFORE any filesystem syscall (rejects UNC/device/symlinks/junctions)."""
    cleaned = M.reject_unsafe_local_path(raw, field_name=field_name)
    p = Path(cleaned).expanduser()
    if M.is_symlink_or_junction(p):
        raise ValueError(f"Symlink or junction rejected in '{field_name}': {p.name or 'folder'}")
    if must_exist:
        M.reject_symlink_or_junction_ancestors(p, context_label=field_name)
        if not p.exists():
            raise FileNotFoundError(f"Directory not found for '{field_name}': {p.name or 'folder'}")
        if not p.is_dir():
            raise ValueError(f"Field '{field_name}' must point to an existing directory.")
        return p.resolve(strict=True)
    pending_parts: list[str] = []
    cur = p
    while not cur.exists() and not M.is_symlink_or_junction(cur):
        if cur.parent == cur:
            break
        pending_parts.append(cur.name)
        cur = cur.parent
    if M.is_symlink_or_junction(cur):
        raise ValueError(f"Symlink or junction rejected in '{field_name}': {cur.name or 'folder'}")
    if not cur.exists():
        raise FileNotFoundError(f"Parent location not found for '{field_name}'.")
    M.reject_symlink_or_junction_ancestors(cur, context_label=field_name)
    if p.exists() and not p.is_dir():
        raise ValueError(f"Field '{field_name}' points to an existing file, not a directory.")
    base_resolved = cur.resolve(strict=True)
    return base_resolved.joinpath(*reversed(pending_parts)) if pending_parts else base_resolved


def _validate_safe_local_file(raw: Any, *, field_name: str) -> Path:
    """Validate an existing local regular file path BEFORE any filesystem syscall."""
    cleaned = M.reject_unsafe_local_path(raw, field_name=field_name)
    p = Path(cleaned).expanduser()
    if M.is_symlink_or_junction(p):
        raise ValueError(f"Symlink or junction rejected in '{field_name}': {p.name or 'file'}")
    M.reject_symlink_or_junction_ancestors(p, context_label=field_name)
    if not p.exists():
        raise FileNotFoundError(f"File not found for '{field_name}': {p.name or 'file'}")
    if not p.is_file():
        raise ValueError(f"Field '{field_name}' must point to a regular file.")
    return p.resolve(strict=True)


def _format_fps_ratio(fps_num: int, fps_den: int) -> str:
    if fps_den <= 0 or fps_num <= 0:
        return ""
    known = {
        (24000, 1001): "23.976",
        (24, 1): "24",
        (25, 1): "25",
        (30000, 1001): "29.97",
        (30, 1): "30",
        (50, 1): "50",
        (60000, 1001): "59.94",
        (60, 1): "60",
    }
    if (fps_num, fps_den) in known:
        return known[(fps_num, fps_den)]
    return f"{fps_num / fps_den:.3f}".rstrip("0").rstrip(".")

_DEMO_FILES: tuple[dict[str, str], ...] = (
    {
        "name": "C0001_SLATE.JSON",
        "content": json.dumps({
            "schema": "a7cii.slate.v1",
            "camera": "ILCE-7CM2",
            "firmware": "2.01",
            "clip": "C0001",
            "roll": 1,
            "scene": 1,
            "take": 1,
            "tc": "01:00:12:08",
            "rec_time_s": 18,
            "focal_mm": 35,
            "aperture_x10": 20,
            "shutter": "1/48",
            "iso": 800,
            "wb_k": 5600,
            "picture_profile": 8,
            "log_shooting": True,
            "crop": "FF",
            "cmos_c": 37,
            "board_c": 40,
            "hours_m": 42,
            "pitch_x10": -6,
            "roll_x10": 2,
            "beep_sync": True,
            "auto_log": False,
            "slate_seq": 1,
            "clap_offset_frames": 24,
            "mlut": "Open_Filmic_Rolloff",
            "comments": "Opening master, 4K 3:2 Open Gate",
        }),
    },
    {
        "name": "C0001M01.XML",
        "content": (
            '<?xml version="1.0" encoding="UTF-8"?>'
            '<NonRealTimeMeta xmlns="urn:schemas-professionalDisc:nonRealTimeMeta:ver.2.00">'
            '<Duration value="432"/>'
            '<CreationDate value="2026-04-12T18:10:00+00:00"/>'
            '<LtcChangeTable tcFps="24" halfStep="false"><LtcChange frameCount="0" value="08120001" status="increment"/></LtcChangeTable>'
            '<VideoFormat><VideoFrame videoCodec="AVC_3840_2560_HP@L52" captureFps="23.98p" formatFps="23.98p"/>'
            '<VideoLayout pixel="3840" numOfVerticalLine="2560" aspectRatio="3:2"/></VideoFormat>'
            '<AudioFormat numOfChannel="2"/><Device manufacturer="Sony" modelName="ILCE-7CM2"/>'
            '<AcquisitionRecord>'
            '<Group name="CameraUnitMetadataSet"><Item name="CaptureGammaEquation" value="s-log3-cine"/>'
            '<Item name="CaptureColorPrimaries" value="s-gamut3-cine"/></Group>'
            '<Group name="LensUnitMetadataSet"><Item name="LensModelName" value="FE 35mm F1.4 GM"/>'
            '<Item name="FocusDistance" value="2.10m"/></Group>'
            '<Group name="StabilizerMetadataSet"><Item name="ImageStabilizerEnabled" value="Off"/>'
            '<Item name="GyroDataPresent" value="true"/></Group>'
            '</AcquisitionRecord></NonRealTimeMeta>'
        ),
    },
    {
        "name": "C0002_SLATE.JSON",
        "content": json.dumps({
            "schema": "a7cii.slate.v1",
            "camera": "ILCE-7CM2",
            "firmware": "2.01",
            "clip": "C0002",
            "roll": 1,
            "scene": 1,
            "take": 2,
            "tc": "01:01:05:12",
            "rec_time_s": 12,
            "focal_mm": 50,
            "aperture_x10": 28,
            "shutter": "1/48",
            "iso": 3200,
            "wb_k": 3200,
            "picture_profile": 8,
            "log_shooting": True,
            "crop": "FF",
            "cmos_c": 41,
            "board_c": 44,
            "hours_m": 42,
            "pitch_x10": 10,
            "roll_x10": 0,
            "beep_sync": True,
            "auto_log": True,
            "slate_seq": 2,
            "clap_offset_frames": 18,
            "mlut": "Kodak_2383_Neutral",
            "comments": "Night exterior anamorphic walk-and-talk",
        }),
    },
    {
        "name": "C0002M01.XML",
        "content": (
            '<?xml version="1.0" encoding="UTF-8"?>'
            '<NonRealTimeMeta xmlns="urn:schemas-professionalDisc:nonRealTimeMeta:ver.2.00">'
            '<Duration value="288"/>'
            '<CreationDate value="2026-04-12T18:14:20+00:00"/>'
            '<LtcChangeTable tcFps="24" halfStep="false"><LtcChange frameCount="0" value="12050101" status="increment"/></LtcChangeTable>'
            '<VideoFormat><VideoFrame videoCodec="AVC_5760_3840_HP@L52" captureFps="23.98p" formatFps="23.98p"/>'
            '<VideoLayout pixel="5760" numOfVerticalLine="3840" aspectRatio="3:2"/></VideoFormat>'
            '<AudioFormat numOfChannel="2"/><Device manufacturer="Sony" modelName="ILCE-7CM2"/>'
            '<AcquisitionRecord>'
            '<Group name="CameraUnitMetadataSet"><Item name="CaptureGammaEquation" value="s-log3-cine"/>'
            '<Item name="CaptureColorPrimaries" value="s-gamut3-cine"/></Group>'
            '<Group name="LensUnitMetadataSet"><Item name="LensModelName" value="50mm T2.0 1.5x Anamorphic"/>'
            '<Item name="FocusDistance" value="1.40m"/></Group>'
            '<Group name="StabilizerMetadataSet"><Item name="ImageStabilizerEnabled" value="Standard"/>'
            '<Item name="GyroDataPresent" value="true"/></Group>'
            '</AcquisitionRecord></NonRealTimeMeta>'
        ),
    },
)


_DEMO_CLIP_FLAGS_FILE: dict[str, str] = {
    "name": "CLIP_FLAGS.CSV",
    "content": (
        "clip_name,rating,smpte_tc,scene,take,utc_epoch\n"
        "C0001.MP4,KEEP,01:00:12:08,01,01,1776017400\n"
        "C0002.MP4,OK,01:01:05:12,01,02,1776017660\n"
        "C0003.MP4,NG,01:02:18:04,01,03,1776017890\n"
    ),
}

_DEMO_NG_CLIP_FILES: tuple[dict[str, str], ...] = (
    {
        "name": "C0003_SLATE.JSON",
        "content": json.dumps({
            "schema": "a7cii.slate.v1",
            "camera": "ILCE-7CM2",
            "firmware": "2.01",
            "clip": "C0003",
            "roll": 1,
            "scene": 1,
            "take": 3,
            "tc": "01:02:18:04",
            "rec_time_s": 9,
            "focal_mm": 50,
            "aperture_x10": 28,
            "shutter": "1/48",
            "iso": 3200,
            "wb_k": 3200,
            "picture_profile": 8,
            "log_shooting": True,
            "crop": "FF",
            "cmos_c": 42,
            "board_c": 45,
            "beep_sync": False,
            "slate_seq": 3,
            "mlut": "Kodak_2383_Neutral",
            "comments": "Boom shadow in frame (NG)",
        }),
    },
    {
        "name": "C0003M01.XML",
        "content": (
            '<?xml version="1.0" encoding="UTF-8"?>'
            '<NonRealTimeMeta xmlns="urn:schemas-professionalDisc:nonRealTimeMeta:ver.2.00">'
            '<Duration value="216"/>'
            '<CreationDate value="2026-04-12T18:18:10+00:00"/>'
            '<LtcChangeTable tcFps="24" halfStep="false"><LtcChange frameCount="0" value="04180201" status="increment"/></LtcChangeTable>'
            '<VideoFormat><VideoFrame videoCodec="AVC_3840_2560_HP@L52" captureFps="23.98p" formatFps="23.98p"/>'
            '<VideoLayout pixel="3840" numOfVerticalLine="2560" aspectRatio="3:2"/></VideoFormat>'
            '<AudioFormat numOfChannel="2"/><Device manufacturer="Sony" modelName="ILCE-7CM2"/>'
            '<AcquisitionRecord>'
            '<Group name="LensUnitMetadataSet"><Item name="LensModelName" value="50mm T2.0 1.5x Anamorphic"/></Group>'
            '<Group name="StabilizerMetadataSet"><Item name="ImageStabilizerEnabled" value="Off"/><Item name="GyroDataPresent" value="true"/></Group>'
            '</AcquisitionRecord></NonRealTimeMeta>'
        ),
    },
)


def _parse_selects_only(body: dict[str, Any]) -> bool:
    raw = body.get("selects_only", False)
    if not isinstance(raw, bool):
        raise ValueError("Field 'selects_only' must be a boolean.")
    return raw


def _parse_common_options(body: dict[str, Any]) -> tuple[float, str, str, int, str]:
    raw_par = body.get("anamorphic_par", 1.0)
    if isinstance(raw_par, bool):
        raise ValueError("Field 'anamorphic_par' must be a number.")
    par = float(raw_par)
    if not math.isfinite(par) or par < 0.5 or par > 3.0:
        raise ValueError("Field 'anamorphic_par' must be between 0.50 and 3.00.")

    default_fps = str(body.get("default_fps") or "23.976").strip()[:12]
    cam_id = re.sub(r"[^A-Za-z0-9]+", "", str(body.get("camera_id") or "A").upper())[:4] or "A"

    raw_off = body.get("clap_offset_frames", 0)
    if isinstance(raw_off, bool) or (isinstance(raw_off, float) and not math.isfinite(raw_off)):
        raise ValueError("Field 'clap_offset_frames' must be an integer.")
    clap_off = max(0, min(6000, int(raw_off)))

    title = re.sub(r"[^A-Za-z0-9_-]+", "_", str(body.get("title") or "A7CII_SHOOT").strip()).strip("_")[:48] or "A7CII_SHOOT"
    return par, default_fps, cam_id, clap_off, title


def _resolve_clips(
    body: dict[str, Any],
    *,
    selects_only: bool = False,
) -> tuple[list[PB.ClipMetadata], list[str], tuple[float, str, str, int, str]]:
    opts = _parse_common_options(body)
    par, default_fps, cam_id, clap_off, _ = opts

    raw_files = body.get("files")
    sd_path = body.get("sd_path")

    if raw_files is not None:
        if not isinstance(raw_files, list) or len(raw_files) > MAX_UPLOAD_FILES:
            raise ValueError(f"Field 'files' must be a list of at most {MAX_UPLOAD_FILES} entries.")
        total_bytes = 0
        for idx, item in enumerate(raw_files):
            if not isinstance(item, dict):
                raise ValueError(f"files[{idx}] must be an object.")
            content = item.get("content")
            if not isinstance(content, str):
                raise ValueError(f"files[{idx}].content must be a string.")
            total_bytes += len(content.encode("utf-8", errors="ignore"))
            if total_bytes > MAX_TOTAL_UPLOAD_BYTES:
                raise ValueError(f"Uploaded files exceed {MAX_TOTAL_UPLOAD_BYTES:,} byte limit.")
        clips, warnings = PB.scan_uploaded_files(
            raw_files,
            anamorphic_par=par,
            default_fps=default_fps,
            camera_id=cam_id,
            clap_offset_frames=clap_off,
            selects_only=selects_only,
        )
        return clips, warnings, opts

    if sd_path is not None and (not isinstance(sd_path, str) or sd_path.strip()):
        safe_sd = _validate_safe_local_dir(sd_path, must_exist=True, field_name="sd_path")
        clips, warnings = PB.scan_sd_card(
            str(safe_sd),
            anamorphic_par=par,
            default_fps=default_fps,
            camera_id=cam_id,
            clap_offset_frames=clap_off,
            selects_only=selects_only,
        )
        return clips, warnings, opts

    raise ValueError("Provide either 'files' (uploaded *_SLATE.JSON / *M01.XML) or 'sd_path'.")


def demo_payload(fmt: str | None = None, *, selects_only: bool = False) -> tuple[int, dict[str, Any]]:
    """Return an offline synthetic Open Gate shoot scan (or direct export when `fmt` is set)."""
    base = {
        "files": [*_DEMO_FILES, *_DEMO_NG_CLIP_FILES, _DEMO_CLIP_FLAGS_FILE],
        "anamorphic_par": 1.5,
        "camera_id": "A",
        "title": "A7CII_DEMO_OPENGATE",
        "selects_only": bool(selects_only),
    }
    if fmt:
        return export_payload({**base, "format": fmt})
    return scan_payload(base)


def scan_payload(body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
    if not isinstance(body, dict):
        return int(HTTPStatus.BAD_REQUEST), {"valid": False, "error": "JSON object expected."}
    try:
        selects_only = _parse_selects_only(body)
        clips, warnings, (par, default_fps, cam_id, clap_off, title) = _resolve_clips(body, selects_only=selects_only)
    except (FileNotFoundError, ValueError, TypeError, OverflowError, OSError) as exc:
        return int(HTTPStatus.BAD_REQUEST), {"valid": False, "error": _sanitize_error_no_pii(exc)}

    gf = PB.build_gyroflow_report(clips, selects_only=selects_only)
    peak_c = max((c.sensor_temp_c for c in clips if c.sensor_temp_c is not None), default=None)
    rc = gf["summary"].get("rating_counts", {})
    return int(HTTPStatus.OK), {
        "valid": True,
        "version": PB.BRIDGE_VERSION,
        "selects_only": selects_only,
        "options": {
            "anamorphic_par": par,
            "default_fps": default_fps,
            "camera_id": cam_id,
            "clap_offset_frames": clap_off,
            "title": title,
            "selects_only": selects_only,
        },
        "summary": {
            **gf["summary"],
            "slates_matched": sum(1 for c in clips if c.has_slate),
            "xmls_matched": sum(1 for c in clips if c.has_xml),
            "selects_count": int(rc.get("KEEP", 0)) + int(rc.get("OK", 0)),
            "ng_count": int(rc.get("NG", 0)),
            "peak_sensor_temp_c": peak_c,
        },
        "clips": [c.to_dict() for c in clips],
        "gyroflow": gf,
        "warnings": warnings,
    }


def export_payload(body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
    if not isinstance(body, dict):
        return int(HTTPStatus.BAD_REQUEST), {"valid": False, "error": "JSON object expected."}
    fmt = str(body.get("format") or "csv").strip().lower()
    allowed = {"csv", "ale", "edl", "fcpxml", "gyroflow_json", "gyroflow_txt", "all"}
    if fmt not in allowed:
        return int(HTTPStatus.BAD_REQUEST), {
            "valid": False,
            "error": f"Unsupported export format '{fmt}'. Expected one of: {', '.join(sorted(allowed))}.",
        }
    try:
        selects_only = _parse_selects_only(body)
        clips, warnings, (_, default_fps, _, _, title) = _resolve_clips(body, selects_only=selects_only)
    except (FileNotFoundError, ValueError, TypeError, OverflowError, OSError) as exc:
        return int(HTTPStatus.BAD_REQUEST), {"valid": False, "error": _sanitize_error_no_pii(exc)}

    gf = PB.build_gyroflow_report(clips, selects_only=selects_only)
    if fmt == "csv":
        return int(HTTPStatus.OK), {
            "valid": True,
            "format": "csv",
            "selects_only": selects_only,
            "filename": f"{title}_resolve.csv",
            "mime": "text/csv;charset=utf-8",
            "content": PB.export_resolve_csv(clips, selects_only=selects_only),
            "clip_count": len(clips),
            "warnings": warnings,
        }
    if fmt == "ale":
        return int(HTTPStatus.OK), {
            "valid": True,
            "format": "ale",
            "selects_only": selects_only,
            "filename": f"{title}.ale",
            "mime": "text/plain;charset=utf-8",
            "content": PB.export_avid_ale(clips, default_fps=default_fps, selects_only=selects_only),
            "clip_count": len(clips),
            "warnings": warnings,
        }
    if fmt == "edl":
        return int(HTTPStatus.OK), {
            "valid": True,
            "format": "edl",
            "selects_only": selects_only,
            "filename": f"{title}.edl",
            "mime": "text/plain;charset=utf-8",
            "content": PB.export_cmx3600_edl(clips, title=title, selects_only=selects_only),
            "clip_count": len(clips),
            "warnings": warnings,
        }
    if fmt == "fcpxml":
        return int(HTTPStatus.OK), {
            "valid": True,
            "format": "fcpxml",
            "selects_only": selects_only,
            "filename": f"{title}.fcpxml",
            "mime": "application/xml;charset=utf-8",
            "content": PB.export_fcpxml(clips, project_name=title, selects_only=selects_only),
            "clip_count": len(clips),
            "warnings": warnings,
        }
    if fmt == "gyroflow_json":
        return int(HTTPStatus.OK), {
            "valid": True,
            "format": "gyroflow_json",
            "selects_only": selects_only,
            "filename": f"{title}_gyroflow.json",
            "mime": "application/json;charset=utf-8",
            "content": json.dumps(gf, indent=2) + "\n",
            "clip_count": len(clips),
            "warnings": warnings,
        }
    if fmt == "gyroflow_txt":
        return int(HTTPStatus.OK), {
            "valid": True,
            "format": "gyroflow_txt",
            "selects_only": selects_only,
            "filename": f"{title}_gyroflow.txt",
            "mime": "text/plain;charset=utf-8",
            "content": PB.format_gyroflow_summary(gf),
            "clip_count": len(clips),
            "warnings": warnings,
        }

    # fmt == "all"
    return int(HTTPStatus.OK), {
        "valid": True,
        "format": "all",
        "selects_only": selects_only,
        "clip_count": len(clips),
        "warnings": warnings,
        "exports": {
            "csv": {"filename": f"{title}_resolve.csv", "content": PB.export_resolve_csv(clips, selects_only=selects_only)},
            "ale": {"filename": f"{title}.ale", "content": PB.export_avid_ale(clips, default_fps=default_fps, selects_only=selects_only)},
            "edl": {"filename": f"{title}.edl", "content": PB.export_cmx3600_edl(clips, title=title, selects_only=selects_only)},
            "fcpxml": {"filename": f"{title}.fcpxml", "content": PB.export_fcpxml(clips, project_name=title, selects_only=selects_only)},
            "gyroflow_json": {"filename": f"{title}_gyroflow.json", "content": json.dumps(gf, indent=2) + "\n"},
            "gyroflow_txt": {"filename": f"{title}_gyroflow.txt", "content": PB.format_gyroflow_summary(gf)},
        },
    }


def cdng_validate_payload(body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
    """Validate an in-camera /DCIM/104CDNG/Cxxxx or host-packaged CinemaDNG 1.4 sequence (0 PII)."""
    if CDNG is None:
        return int(HTTPStatus.SERVICE_UNAVAILABLE), {
            "valid": False,
            "ok": False,
            "error": "CinemaDNG 1.4 packager module not installed.",
        }
    if not isinstance(body, dict):
        return int(HTTPStatus.BAD_REQUEST), {"valid": False, "ok": False, "error": "JSON object expected."}

    raw_dir = body.get("seq_dir") if body.get("seq_dir") is not None else body.get("path")
    if not isinstance(raw_dir, str) or not _strip_quotes(raw_dir):
        return int(HTTPStatus.BAD_REQUEST), {
            "valid": False,
            "ok": False,
            "error": "Field 'seq_dir' must be a non-empty directory path.",
        }
    seq_dir = _strip_quotes(raw_dir)

    expected_frames = body.get("expected_frames", None)
    if expected_frames is not None:
        if isinstance(expected_frames, bool) or not isinstance(expected_frames, int) or expected_frames <= 0:
            return int(HTTPStatus.BAD_REQUEST), {
                "valid": False,
                "ok": False,
                "error": "Field 'expected_frames' must be a positive integer or null.",
            }

    check_pixels = body.get("check_pixels", True)
    if not isinstance(check_pixels, bool):
        return int(HTTPStatus.BAD_REQUEST), {
            "valid": False,
            "ok": False,
            "error": "Field 'check_pixels' must be a boolean.",
        }

    try:
        safe_seq_dir = _validate_safe_local_dir(seq_dir, must_exist=True, field_name="seq_dir")
        res = CDNG.validate_cinemadng_sequence(
            str(safe_seq_dir),
            expected_frames=expected_frames,
            check_pixels=check_pixels,
        )
    except (FileNotFoundError, ValueError, TypeError, OverflowError, OSError) as exc:
        return int(HTTPStatus.BAD_REQUEST), {
            "valid": False,
            "ok": False,
            "error": _sanitize_error_no_pii(exc),
        }

    errors = [_sanitize_error_no_pii(ValueError(e)) for e in (res.get("errors") or [])]
    warnings = [_sanitize_error_no_pii(ValueError(w)) for w in (res.get("warnings") or [])]
    frames = list(res.get("frames") or [])
    w = int(res.get("width") or 0)
    h = int(res.get("height") or 0)
    fps_num = int(res.get("fps_num") or 0)
    fps_den = int(res.get("fps_den") or 0)
    sidecar_checked = bool(res.get("sidecar_checked", False))
    sidecar_valid = bool(sidecar_checked and not any("_CDNG.JSON" in e for e in errors))
    tc_continuous = bool(
        int(res.get("frame_count") or 0) > 0
        and not any("discontinuity" in e.lower() or "timecode" in e.lower() for e in errors)
    )

    return int(HTTPStatus.OK), {
        "valid": bool(res.get("ok")),
        "ok": bool(res.get("ok")),
        "action": "validate",
        "packager": str(res.get("packager") or ""),
        "sequence_name": Path(seq_dir).name or "CDNG",
        "frame_count": int(res.get("frame_count") or 0),
        "width": w,
        "height": h,
        "resolution": f"{w}x{h}" if w > 0 and h > 0 else "",
        "reel_name": str(res.get("reel_name") or ""),
        "fps_num": fps_num,
        "fps_den": fps_den,
        "fps_label": _format_fps_ratio(fps_num, fps_den),
        "drop_frame": bool(res.get("drop_frame", False)),
        "start_tc": str(res.get("start_tc") or ""),
        "end_tc": str(res.get("end_tc") or ""),
        "tc_continuous": tc_continuous,
        "sidecar_checked": sidecar_checked,
        "sidecar_valid": sidecar_valid,
        "errors": errors,
        "warnings": warnings,
        "frames": frames[:MAX_CDNG_RESPONSE_FRAMES],
        "frames_truncated": len(frames) > MAX_CDNG_RESPONSE_FRAMES,
        "pii_scrubbed": True,
    }


def cdng_package_payload(body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
    """Package a folder of 14-bit uncompressed .ARW bursts + optional SLATE.JSON into CinemaDNG 1.4 + EDL + CSV."""
    if CDNG is None:
        return int(HTTPStatus.SERVICE_UNAVAILABLE), {
            "valid": False,
            "ok": False,
            "error": "CinemaDNG 1.4 packager module not installed.",
        }
    if not isinstance(body, dict):
        return int(HTTPStatus.BAD_REQUEST), {"valid": False, "ok": False, "error": "JSON object expected."}

    raw_in = body.get("input_dir")
    raw_out = body.get("output_dir")
    if not isinstance(raw_in, str) or not _strip_quotes(raw_in):
        return int(HTTPStatus.BAD_REQUEST), {
            "valid": False,
            "ok": False,
            "error": "Field 'input_dir' must be a non-empty directory path containing uncompressed .ARW files.",
        }
    if not isinstance(raw_out, str) or not _strip_quotes(raw_out):
        return int(HTTPStatus.BAD_REQUEST), {
            "valid": False,
            "ok": False,
            "error": "Field 'output_dir' must be a non-empty destination directory path.",
        }

    clip_id = str(body.get("clip_id") or "C0001").strip() or "C0001"
    raw_reel = body.get("reel_name")
    reel_name = str(raw_reel).strip() if isinstance(raw_reel, str) and raw_reel.strip() else None

    raw_fps = body.get("fps")
    fps = str(raw_fps).strip() if raw_fps is not None and str(raw_fps).strip() else None

    raw_tc = body.get("start_tc")
    start_tc = str(raw_tc).strip() if isinstance(raw_tc, str) and raw_tc.strip() else None

    drop_frame = body.get("drop_frame", False)
    if not isinstance(drop_frame, bool):
        return int(HTTPStatus.BAD_REQUEST), {"valid": False, "ok": False, "error": "Field 'drop_frame' must be a boolean."}

    clamp14 = body.get("clamp14", True)
    if not isinstance(clamp14, bool):
        return int(HTTPStatus.BAD_REQUEST), {"valid": False, "ok": False, "error": "Field 'clamp14' must be a boolean."}

    raw_slate = body.get("slate_path")
    slate_path: str | None = None
    if raw_slate is not None:
        if not isinstance(raw_slate, str):
            return int(HTTPStatus.BAD_REQUEST), {"valid": False, "ok": False, "error": "Field 'slate_path' must be a string or null."}
        cleaned_slate = _strip_quotes(raw_slate)
        slate_path = cleaned_slate or None

    try:
        safe_in = _validate_safe_local_dir(raw_in, must_exist=True, field_name="input_dir")
        safe_out = _validate_safe_local_dir(raw_out, must_exist=False, field_name="output_dir")
        safe_slate = str(_validate_safe_local_file(slate_path, field_name="slate_path")) if slate_path else None
        has_arw = any(
            child.is_file() and not M.is_symlink_or_junction(child) and child.suffix.lower() == ".arw"
            for child in safe_in.iterdir()
        )
        if not has_arw:
            raise ValueError("No uncompressed .ARW files found in input_dir.")
        res = CDNG.package_arw_burst(
            input_dir=str(safe_in),
            output_dir=str(safe_out),
            clip_id=clip_id,
            reel_name=reel_name,
            fps=fps,
            start_tc=start_tc,
            drop_frame=drop_frame,
            slate_path=safe_slate,
            clamp14=clamp14,
        )
    except (FileNotFoundError, ValueError, TypeError, OverflowError, OSError) as exc:
        return int(HTTPStatus.BAD_REQUEST), {
            "valid": False,
            "ok": False,
            "error": _sanitize_error_no_pii(exc),
        }

    frames = list(res.get("frames") or [])
    w = int(res.get("width") or 0)
    h = int(res.get("height") or 0)
    return int(HTTPStatus.OK), {
        "valid": True,
        "ok": True,
        "action": "package",
        "packager": str(res.get("packager") or ""),
        "clip_id": str(res.get("clip_id") or clip_id),
        "reel_name": str(res.get("reel_name") or ""),
        "width": w,
        "height": h,
        "resolution": f"{w}x{h}" if w > 0 and h > 0 else "",
        "frame_count": int(res.get("frame_count") or 0),
        "fps_num": int(res.get("fps_num") or 0),
        "fps_den": int(res.get("fps_den") or 0),
        "fps_label": str(res.get("fps_label") or ""),
        "drop_frame": bool(res.get("drop_frame", False)),
        "start_tc": str(res.get("start_tc") or ""),
        "end_tc": str(res.get("end_tc") or ""),
        "end_tc_exclusive": str(res.get("end_tc_exclusive") or ""),
        "total_dng_bytes": int(res.get("total_dng_bytes") or 0),
        "outputs": dict(res.get("outputs") or {}),
        "frames": frames[:MAX_CDNG_RESPONSE_FRAMES],
        "frames_truncated": len(frames) > MAX_CDNG_RESPONSE_FRAMES,
        "pii_scrubbed": True,
    }


_W32_DEMO_EXTRA_FILES: tuple[dict[str, str], ...] = (
    {
        "name": "THERMAL_LOG.CSV",
        "content": (
            "elapsed_s,temp_c,trend_dc_min,batt_mv,batt_pct,sd_free_mb,est_rec_min,roll_deg10,pitch_deg10,shield_active\n"
            "0,36.8,10,8140,96,184000,82,1,-6,0\n"
            "120,41.4,23,8050,92,181500,80,2,-5,0\n"
            "240,45.8,22,7960,88,179000,79,0,-4,0\n"
            "360,48.3,12,7880,84,176500,78,-1,-3,1\n"
            "480,44.9,-17,7820,81,174000,77,0,-4,0\n"
        ),
    },
    {
        "name": "C0001_VFX.JSON",
        "content": json.dumps({
            "schema": "a7cii.vfx.v1",
            "clip": "C0001",
            "fps": "23.976",
            "width": 3840,
            "height": 2560,
            "crop_mode": "FF",
            "open_gate_mode": "4K 3:2 Open Gate",
            "anamorphic_par": 1.0,
            "frames": [
                {"frame": 1, "focal_mm": 35.0, "focus_m": 2.10, "fstop": 2.0, "pitch_deg": -0.6, "roll_deg": 0.2, "yaw_deg": 0.0},
                {"frame": 120, "focal_mm": 35.0, "focus_m": 1.85, "fstop": 2.0, "pitch_deg": -0.4, "roll_deg": 0.1, "yaw_deg": 1.5},
                {"frame": 240, "focal_mm": 35.0, "focus_m": 1.60, "fstop": 2.0, "pitch_deg": -0.2, "roll_deg": 0.0, "yaw_deg": 3.0},
            ],
        }),
    },
)


def _resolve_w32_shoot_bundle(body: dict[str, Any]) -> Any:
    par, default_fps, cam_id, _, title = _parse_common_options(body)
    raw_files = body.get("files")
    sd_path = body.get("sd_path")
    raw_demo = body.get("demo", False)
    if not isinstance(raw_demo, bool):
        raise ValueError("Field 'demo' must be a boolean.")
    use_demo = raw_demo

    if raw_files is not None:
        if not isinstance(raw_files, list) or len(raw_files) > MAX_UPLOAD_FILES:
            raise ValueError(f"Field 'files' must be a list of at most {MAX_UPLOAD_FILES} entries.")
        total_bytes = 0
        for idx, item in enumerate(raw_files):
            if not isinstance(item, dict):
                raise ValueError(f"files[{idx}] must be an object.")
            content = item.get("content")
            if not isinstance(content, str):
                raise ValueError(f"files[{idx}].content must be a string.")
            total_bytes += len(content.encode("utf-8", errors="ignore"))
            if total_bytes > MAX_TOTAL_UPLOAD_BYTES:
                raise ValueError(f"Uploaded files exceed {MAX_TOTAL_UPLOAD_BYTES:,} byte limit.")
        return PRV.scan_uploaded_shoot_files(
            raw_files,
            title=title,
            default_fps=default_fps,
            default_par=par,
            camera_id=cam_id,
        )

    if sd_path is not None and (not isinstance(sd_path, str) or sd_path.strip()):
        safe_sd = _validate_safe_local_dir(sd_path, must_exist=True, field_name="sd_path")
        return PRV.scan_shoot_folder(
            str(safe_sd),
            title=title,
            default_fps=default_fps,
            default_par=par,
            camera_id=cam_id,
        )

    if use_demo:
        return PRV.scan_uploaded_shoot_files(
            [*_DEMO_FILES, *_W32_DEMO_EXTRA_FILES],
            title=title if body.get("title") else "A7CII_DEMO_PRODUCTION",
            default_fps=default_fps,
            default_par=par,
            camera_id=cam_id,
        )

    raise ValueError("Provide 'files', 'sd_path', or set 'demo': true.")


def production_report_payload(body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
    """Wave 32 1-Click Production Camera Report (.HTML / .ALE / .CSV, 0 PII, 0 CDNs)."""
    if PRV is None:
        return int(HTTPStatus.SERVICE_UNAVAILABLE), {
            "valid": False,
            "error": "Wave 32 Production Report & VFX module not installed.",
        }
    if not isinstance(body, dict):
        return int(HTTPStatus.BAD_REQUEST), {"valid": False, "error": "JSON object expected."}

    fmt = str(body.get("format") or "all").strip().lower()
    allowed = {"html", "ale", "csv", "all"}
    if fmt not in allowed:
        return int(HTTPStatus.BAD_REQUEST), {
            "valid": False,
            "error": f"Unsupported report format '{fmt}'. Expected one of: {', '.join(sorted(allowed))}.",
        }

    try:
        bundle = _resolve_w32_shoot_bundle(body)
    except (FileNotFoundError, ValueError, TypeError, OSError) as exc:
        return int(HTTPStatus.BAD_REQUEST), {"valid": False, "error": _sanitize_error_no_pii(exc)}

    stem = bundle.title
    summary = {
        "title": stem,
        "clip_count": len(bundle.clips),
        "open_gate_clips": sum(1 for c in bundle.clips if c.is_open_gate),
        "vfx_track_count": len(bundle.vfx_tracks),
        "peak_temp_c": bundle.vitals.peak_temp_c,
        "thermal_shield_events": bundle.vitals.shield_triggers,
        "privacy_redacted": True,
    }

    if fmt == "html":
        return int(HTTPStatus.OK), {
            "valid": True,
            "version": PRV.EXPORTER_VERSION,
            "format": "html",
            "filename": f"{stem}_camera_report.html",
            "mime": "text/html;charset=utf-8",
            "content": PRV.export_html_camera_report(bundle),
            "summary": summary,
            "warnings": list(bundle.warnings),
            "privacy_redacted": True,
        }
    if fmt == "ale":
        return int(HTTPStatus.OK), {
            "valid": True,
            "version": PRV.EXPORTER_VERSION,
            "format": "ale",
            "filename": f"{stem}.ale",
            "mime": "text/plain;charset=utf-8",
            "content": PRV.export_production_ale(bundle),
            "summary": summary,
            "warnings": list(bundle.warnings),
            "privacy_redacted": True,
        }
    if fmt == "csv":
        return int(HTTPStatus.OK), {
            "valid": True,
            "version": PRV.EXPORTER_VERSION,
            "format": "csv",
            "filename": f"{stem}_shot_log.csv",
            "mime": "text/csv;charset=utf-8",
            "content": PRV.export_shot_log_csv(bundle),
            "summary": summary,
            "warnings": list(bundle.warnings),
            "privacy_redacted": True,
        }

    return int(HTTPStatus.OK), {
        "valid": True,
        "version": PRV.EXPORTER_VERSION,
        "format": "all",
        "summary": summary,
        "exports": {
            "html": {
                "filename": f"{stem}_camera_report.html",
                "mime": "text/html;charset=utf-8",
                "content": PRV.export_html_camera_report(bundle),
            },
            "ale": {
                "filename": f"{stem}.ale",
                "mime": "text/plain;charset=utf-8",
                "content": PRV.export_production_ale(bundle),
            },
            "csv": {
                "filename": f"{stem}_shot_log.csv",
                "mime": "text/csv;charset=utf-8",
                "content": PRV.export_shot_log_csv(bundle),
            },
        },
        "warnings": list(bundle.warnings),
        "privacy_redacted": True,
    }


def vfx_export_payload(body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
    """Wave 32 Nuke/Houdini .chan & 1-Click Blender 4.x Python Camera Exporter (IMX710 gate, 0 PII)."""
    if PRV is None:
        return int(HTTPStatus.SERVICE_UNAVAILABLE), {
            "valid": False,
            "error": "Wave 32 Production Report & VFX module not installed.",
        }
    if not isinstance(body, dict):
        return int(HTTPStatus.BAD_REQUEST), {"valid": False, "error": "JSON object expected."}

    fmt = str(body.get("format") or "all").strip().lower()
    allowed = {"chan", "blender_py", "all"}
    if fmt not in allowed:
        return int(HTTPStatus.BAD_REQUEST), {
            "valid": False,
            "error": f"Unsupported VFX format '{fmt}'. Expected one of: {', '.join(sorted(allowed))}.",
        }

    extended = body.get("extended", True)
    if not isinstance(extended, bool):
        return int(HTTPStatus.BAD_REQUEST), {"valid": False, "error": "Field 'extended' must be a boolean."}

    requested_clip = str(body.get("clip") or "").strip()

    try:
        bundle = _resolve_w32_shoot_bundle(body)
    except (FileNotFoundError, ValueError, TypeError, OSError) as exc:
        return int(HTTPStatus.BAD_REQUEST), {"valid": False, "error": _sanitize_error_no_pii(exc)}

    if not bundle.vfx_tracks:
        return int(HTTPStatus.BAD_REQUEST), {
            "valid": False,
            "error": "No clips or VFX camera tracks found in input.",
        }

    tracks_out: dict[str, dict[str, Any]] = {}
    for stem, trk in sorted(bundle.vfx_tracks.items()):
        entry: dict[str, Any] = {
            "clip_stem": stem,
            "source": trk.source,
            "fps": trk.fps,
            "fps_label": trk.fps_label,
            "width": trk.width,
            "height": trk.height,
            "open_gate_mode": trk.open_gate_mode,
            "anamorphic_par": trk.anamorphic_par,
            "sensor_width_mm": trk.sensor_width_mm,
            "sensor_height_mm": trk.sensor_height_mm,
            "frame_count": len(trk.frames),
        }
        if fmt in ("chan", "all"):
            entry["chan_filename"] = f"{stem}_camera.chan"
            entry["chan_content"] = PRV.export_nuke_chan(trk, extended=extended)
        if fmt in ("blender_py", "all"):
            entry["blender_filename"] = f"{stem}_blender_cam.py"
            entry["blender_content"] = PRV.export_blender_camera_script(trk)
        tracks_out[stem] = entry

    primary_key = requested_clip if requested_clip in tracks_out else sorted(tracks_out.keys())[0]
    primary = tracks_out[primary_key]
    resp: dict[str, Any] = {
        "valid": True,
        "version": PRV.EXPORTER_VERSION,
        "format": fmt,
        "primary_clip": primary_key,
        "track_count": len(tracks_out),
        "tracks": tracks_out,
        "warnings": list(bundle.warnings),
        "privacy_redacted": True,
    }
    if fmt == "chan":
        resp["filename"] = primary["chan_filename"]
        resp["mime"] = "text/plain;charset=utf-8"
        resp["content"] = primary["chan_content"]
    elif fmt == "blender_py":
        resp["filename"] = primary["blender_filename"]
        resp["mime"] = "text/x-python;charset=utf-8"
        resp["content"] = primary["blender_content"]
    return int(HTTPStatus.OK), resp
