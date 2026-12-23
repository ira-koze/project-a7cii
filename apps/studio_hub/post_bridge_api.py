"""Studio Hub Wave 28 Camera-to-Timeline Post-Production Bridge REST API Helper (`apps/studio_hub/post_bridge_api.py`).

Clean-room module for `apps/studio_hub/server.py` adding:
  - GET  /api/post-bridge/demo   -> synthetic Open Gate + Anamorphic shoot preview bundle (offline demo)
  - POST /api/post-bridge/scan   -> read-only scan of uploaded XML/JSON files OR validated local SD card root
  - POST /api/post-bridge/export -> generate DaVinci Resolve CSV, Avid ALE, CMX 3600 EDL, or Gyroflow Report

Zero external dependencies (Python 3.10+ stdlib only), strictly read-only on SD paths,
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

MAX_UPLOAD_FILES = 128
MAX_TOTAL_UPLOAD_BYTES = 4 * 1024 * 1024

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
    if isinstance(raw_off, bool):
        raise ValueError("Field 'clap_offset_frames' must be an integer.")
    clap_off = max(0, min(6000, int(raw_off)))

    title = re.sub(r"[^A-Za-z0-9_-]+", "_", str(body.get("title") or "A7CII_SHOOT").strip()).strip("_")[:48] or "A7CII_SHOOT"
    return par, default_fps, cam_id, clap_off, title


def _resolve_clips(body: dict[str, Any]) -> tuple[list[PB.ClipMetadata], list[str], tuple[float, str, str, int, str]]:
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
        )
        return clips, warnings, opts

    if sd_path is not None and str(sd_path).strip():
        clips, warnings = PB.scan_sd_card(
            str(sd_path).strip(),
            anamorphic_par=par,
            default_fps=default_fps,
            camera_id=cam_id,
            clap_offset_frames=clap_off,
        )
        return clips, warnings, opts

    raise ValueError("Provide either 'files' (uploaded *_SLATE.JSON / *M01.XML) or 'sd_path'.")


def demo_payload(fmt: str | None = None) -> tuple[int, dict[str, Any]]:
    """Return an offline synthetic Open Gate shoot scan (or direct export when `fmt` is set)."""
    base = {
        "files": list(_DEMO_FILES),
        "anamorphic_par": 1.5,
        "camera_id": "A",
        "title": "A7CII_DEMO_OPENGATE",
    }
    if fmt:
        return export_payload({**base, "format": fmt})
    return scan_payload(base)


def scan_payload(body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
    if not isinstance(body, dict):
        return int(HTTPStatus.BAD_REQUEST), {"valid": False, "error": "JSON object expected."}
    try:
        clips, warnings, (par, default_fps, cam_id, clap_off, title) = _resolve_clips(body)
    except (FileNotFoundError, ValueError, TypeError) as exc:
        return int(HTTPStatus.BAD_REQUEST), {"valid": False, "error": str(exc)}

    gf = PB.build_gyroflow_report(clips)
    peak_c = max((c.sensor_temp_c for c in clips if c.sensor_temp_c is not None), default=None)
    return int(HTTPStatus.OK), {
        "valid": True,
        "version": PB.BRIDGE_VERSION,
        "options": {
            "anamorphic_par": par,
            "default_fps": default_fps,
            "camera_id": cam_id,
            "clap_offset_frames": clap_off,
            "title": title,
        },
        "summary": {
            **gf["summary"],
            "slates_matched": sum(1 for c in clips if c.has_slate),
            "xmls_matched": sum(1 for c in clips if c.has_xml),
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
    allowed = {"csv", "ale", "edl", "gyroflow_json", "gyroflow_txt", "all"}
    if fmt not in allowed:
        return int(HTTPStatus.BAD_REQUEST), {
            "valid": False,
            "error": f"Unsupported export format '{fmt}'. Expected one of: {', '.join(sorted(allowed))}.",
        }
    try:
        clips, warnings, (_, default_fps, _, _, title) = _resolve_clips(body)
    except (FileNotFoundError, ValueError, TypeError) as exc:
        return int(HTTPStatus.BAD_REQUEST), {"valid": False, "error": str(exc)}

    gf = PB.build_gyroflow_report(clips)
    if fmt == "csv":
        return int(HTTPStatus.OK), {
            "valid": True,
            "format": "csv",
            "filename": f"{title}_resolve.csv",
            "mime": "text/csv;charset=utf-8",
            "content": PB.export_resolve_csv(clips),
            "clip_count": len(clips),
            "warnings": warnings,
        }
    if fmt == "ale":
        return int(HTTPStatus.OK), {
            "valid": True,
            "format": "ale",
            "filename": f"{title}.ale",
            "mime": "text/plain;charset=utf-8",
            "content": PB.export_avid_ale(clips, default_fps=default_fps),
            "clip_count": len(clips),
            "warnings": warnings,
        }
    if fmt == "edl":
        return int(HTTPStatus.OK), {
            "valid": True,
            "format": "edl",
            "filename": f"{title}.edl",
            "mime": "text/plain;charset=utf-8",
            "content": PB.export_cmx3600_edl(clips, title=title),
            "clip_count": len(clips),
            "warnings": warnings,
        }
    if fmt == "gyroflow_json":
        return int(HTTPStatus.OK), {
            "valid": True,
            "format": "gyroflow_json",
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
        "clip_count": len(clips),
        "warnings": warnings,
        "exports": {
            "csv": {"filename": f"{title}_resolve.csv", "content": PB.export_resolve_csv(clips)},
            "ale": {"filename": f"{title}.ale", "content": PB.export_avid_ale(clips, default_fps=default_fps)},
            "edl": {"filename": f"{title}.edl", "content": PB.export_cmx3600_edl(clips, title=title)},
            "gyroflow_json": {"filename": f"{title}_gyroflow.json", "content": json.dumps(gf, indent=2) + "\n"},
            "gyroflow_txt": {"filename": f"{title}_gyroflow.txt", "content": PB.format_gyroflow_summary(gf)},
        },
    }
