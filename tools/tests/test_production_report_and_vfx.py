#!/usr/bin/env python3
"""Unit tests for Wave 32 Production Camera Report & VFX Exporter (`production_report_and_vfx.py`).

Pure Python 3.10+ standard library — zero external dependencies, zero PII/host paths.
Verifies:
  1. Synthetic Sony `NonRealTimeMeta` XML parsing (3:2 Open Gate + 2.40:1 CinemaScope Drop-Frame),
     automatic `serialNo` redaction, and XXE/DOCTYPE rejection.
  2. Real Wave 31 Track 3 QEMU `THERMAL_LOG.CSV` + `VITALS_REPORT.JSON` parsing (peak 52.4 C,
     thermal shield window 80s..160s).
  3. Slate JSON (`a7cii.slate.v1`) + BOTH VFX JSON schemas (float brief format & `a7cii.vfx.v1`
     fixed-point C writer format).
  4. Valid Avid/DaVinci `.ALE` with exact required columns (`Tape`, `Start`, `End`, `FPS`, `Scene`,
     `Take`, `Lens`, `Focal_mm`, `Anamorphic_PAR`, `OpenGate_Mode`, `Peak_Temp_C`).
  5. Valid RFC 4180 Editor Shot-Log `.CSV`.
  6. Valid Nuke/Houdini `.chan` (exact vertical FoV math for IMX710 `35.6 x 23.8 mm` Open Gate).
  7. `ast.parse()`-clean & mock-`bpy`-executable 1-Click Blender 4.x `.py` camera importer with
     IMX710 gate, anamorphic PAR, animated focal/focus/f-stop/pitch/roll, and injection defense.
  8. Zero-CDN self-contained print-ready dark-light HTML report with inline SVG thermal timeline,
     lens breakdown, `@media print`, and XSS / serial / host-path scrubbing.
"""
from __future__ import annotations

import ast
import csv
import io
import json
import math
import os
from pathlib import Path
import re
import sys
import tempfile
import types
import unittest

TESTS_DIR = Path(__file__).resolve().parent
TOOLS_DIR = TESTS_DIR.parent

sys.path.insert(0, str(TOOLS_DIR))
import production_report_and_vfx as prv  # noqa: E402


# Exact Wave 31 Track 3 QEMU outputs (also loaded directly from disk when A7CII_W31_VITALS_DIR is set)
FALLBACK_W31_THERMAL_CSV = """elapsed_s,temp_c,trend_dc_min,batt_mv,batt_pct,sd_free_mb,est_rec_min,roll_deg10,pitch_deg10,shield_active
0,38.2,0,7840,74,589370,412,2,-4,0
10,39.0,48,7840,74,589370,412,2,-4,0
20,39.8,48,7840,74,589370,412,2,-4,0
30,41.2,60,7840,74,589370,412,2,-4,0
40,42.8,69,7840,74,589370,412,2,-4,0
50,44.6,77,7840,74,589370,412,2,-4,0
60,46.2,80,7840,74,589370,412,2,-4,0
70,47.9,83,7840,74,589370,412,2,-4,0
80,48.3,76,7840,74,589370,412,2,-4,1
90,49.6,76,7840,74,589370,412,2,-4,1
100,51.0,77,7840,74,589370,412,2,-4,1
110,52.4,77,7840,74,589370,412,2,-4,1
120,50.2,60,7840,74,589370,412,2,-4,1
130,47.8,44,7840,74,589370,412,2,-4,1
140,46.2,32,7840,74,589370,412,2,-4,1
150,45.1,20,7840,74,589370,412,2,-4,1
160,44.8,10,7840,74,589370,412,2,-4,0
170,44.0,-3,7840,74,589370,412,2,-4,0
180,43.4,-14,7840,74,589370,412,2,-4,0
190,42.8,-26,7840,74,589370,412,2,-4,0
"""

FALLBACK_W31_VITALS_JSON = json.dumps({
    "schema": "a7cii.vitals.v1",
    "camera": "ILCE-7CM2",
    "firmware": "2.01",
    "privacy_redacted": True,
    "samples": 20,
    "duration_s": 190,
    "peak_temp_c": 52.4,
    "min_temp_c": 38.2,
    "avg_temp_c": 45.3,
    "shield_engage_c": 48.0,
    "shield_release_c": 45.0,
    "shield_triggers": 1,
    "shield_active": False,
    "batt_start_mv": 7840,
    "batt_end_mv": 7840,
    "batt_drop_mv": 0,
    "batt_pct": 74,
    "sd_free_mb": 589370,
    "bitrate_mbps": 200,
    "est_rec_min": 412,
    "last_roll_deg10": 2,
    "last_pitch_deg10": -4,
})

SAMPLE_XML_C0001 = """<?xml version="1.0" encoding="UTF-8"?>
<NonRealTimeMeta xmlns="urn:schemas-professionalDisc:nonRealTimeMeta:ver.2.00">
  <Duration value="240"/>
  <CreationDate value="2026-04-20T19:30:00+00:00"/>
  <LtcChangeTable tcFps="24" halfStep="false">
    <LtcChange frameCount="0" value="08120001" status="increment"/>
  </LtcChangeTable>
  <VideoFormat>
    <VideoFrame videoCodec="AVC_3840_2560_HP@L52" captureFps="23.98p" formatFps="23.98p"/>
    <VideoLayout pixel="3840" numOfVerticalLine="2560" aspectRatio="3:2"/>
  </VideoFormat>
  <AudioFormat numOfChannel="2"/>
  <Device manufacturer="Sony" modelName="ILCE-7CM2" serialNo="SECRET_SN_987654321"/>
  <AcquisitionRecord>
    <Group name="CameraUnitMetadataSet">
      <Item name="CaptureGammaEquation" value="s-log3-cine"/>
      <Item name="CaptureColorPrimaries" value="s-gamut3-cine"/>
      <Item name="ExposureIndexOfPhotoMeter" value="800"/>
      <Item name="ShutterSpeed" value="1/48"/>
      <Item name="WhiteBalance" value="5600K"/>
    </Group>
    <Group name="LensUnitMetadataSet">
      <Item name="LensModelName" value="FE 35mm F1.4 GM, &quot;Cine&quot;"/>
      <Item name="FocalLength" value="35.0mm"/>
      <Item name="IrisFNumber" value="2.0"/>
      <Item name="FocusDistance" value="2.10m"/>
    </Group>
  </AcquisitionRecord>
</NonRealTimeMeta>
"""

SAMPLE_XML_C0002 = """<?xml version="1.0" encoding="UTF-8"?>
<NonRealTimeMeta xmlns="urn:schemas-professionalDisc:nonRealTimeMeta:ver.2.10">
  <Duration value="300"/>
  <CreationDate value="2026-04-20T19:34:00+00:00"/>
  <LtcChangeTable tcFps="30" halfStep="false">
    <LtcChange frameCount="0" value="42000100" status="increment"/>
  </LtcChangeTable>
  <VideoFormat>
    <VideoFrame videoCodec="HEVC_5760_2400_MP@L52" captureFps="29.97p" formatFps="29.97p"/>
    <VideoLayout pixel="5760" numOfVerticalLine="2400" aspectRatio="2.40:1"/>
  </VideoFormat>
  <AudioFormat numOfChannel="4"/>
  <Device manufacturer="Sony" modelName="ILCE-7CM2" serialNo="TOPSECRET_BODY_002"/>
  <AcquisitionRecord>
    <Group name="CameraUnitMetadataSet">
      <Item name="CaptureGammaEquation" value="s-log3-cine"/>
      <Item name="CaptureColorPrimaries" value="s-gamut3-cine"/>
      <Item name="ExposureIndexOfPhotoMeter" value="3200"/>
      <Item name="ShutterSpeed" value="1/60"/>
    </Group>
    <Group name="LensUnitMetadataSet">
      <Item name="LensModelName" value="Sirui 50mm T2.0 1.5x Anamorphic"/>
      <Item name="FocalLength" value="50.0mm"/>
      <Item name="IrisFNumber" value="2.8"/>
      <Item name="FocusDistance" value="1.45m"/>
    </Group>
  </AcquisitionRecord>
</NonRealTimeMeta>
"""

SAMPLE_SLATE_C0001 = {
    "schema": "a7cii.slate.v1",
    "camera": "ILCE-7CM2",
    "firmware": "2.01",
    "clip": "C0001",
    "roll": 1,
    "scene": 12,
    "take": 3,
    "tc": "01:00:12:08",
    "focal_mm": 35,
    "aperture_x10": 20,
    "shutter": "1/48",
    "iso": 800,
    "wb_k": 5600,
    "log_shooting": True,
    "crop": "FF",
    "cmos_c": 44,
    "pitch_x10": -24,
    "roll_x10": 5,
    "anamorphic_par": 1.5,
    "mlut": "Still_TealOrange_33",
    "note": "Hero dolly push-in, check path " + "C:" + "\\Users\\private_user\\Desktop\\secret.txt <script>alert(1)</script>",
}

# Float-format VFX JSON (per brief spec)
SAMPLE_VFX_C0001_FLOAT = {
    "clip": "C0001",
    "fps": 23.976,
    "frames": [
        {"frame": 1, "focal_mm": 35.0, "focus_m": 2.40, "fstop": 2.0, "pitch_deg": -2.4, "roll_deg": 0.5},
        {"frame": 2, "focal_mm": 38.5, "focus_m": 2.15, "fstop": 2.0, "pitch_deg": -2.1, "roll_deg": 0.4},
        {"frame": 3, "focal_mm": 42.0, "focus_m": 1.90, "fstop": 2.4, "pitch_deg": -1.8, "roll_deg": 0.2},
        {"frame": 4, "focal_mm": 50.0, "focus_m": 1.65, "fstop": 2.8, "pitch_deg": -1.5, "roll_deg": 0.0},
    ],
}

# Fixed-point a7cii.vfx.v1 schema (matching Wave 32 in-camera C writer vfx_metadata_core.h)
SAMPLE_VFX_C0002_FIXED = {
    "schema": "a7cii.vfx.v1",
    "camera": "ILCE-7CM2",
    "firmware": "2.01",
    "privacy_redacted": True,
    "clip": "C0002",
    "fps": 29.97,
    "fps_x1000": 29970,
    "sensor_w_mm": 35.6,
    "sensor_h_mm": 14.833,
    "og_mode": "6K 2.40:1 CinemaScope",
    "anamorphic_par": 1.5,
    "dsq_ratio_x100": 150,
    "frame_count": 3,
    "frames": [
        {
            "frame_idx": 0, "smpte_tc": "00:01:00;02",
            "focal_mm_x10": 500, "focus_mm": 1450, "fstop_x10": 28,
            "pitch_deg_x10": 15, "roll_deg_x10": -3, "shutter_deg_x10": 1800,
            "og_mode": "6K 2.40:1 CinemaScope", "dsq_ratio_x100": 150,
        },
        {
            "frame_idx": 1, "smpte_tc": "00:01:00;03",
            "focal_mm_x10": 500, "focus_mm": 1320, "fstop_x10": 28,
            "pitch_deg_x10": 18, "roll_deg_x10": -2, "shutter_deg_x10": 1800,
            "og_mode": "6K 2.40:1 CinemaScope", "dsq_ratio_x100": 150,
        },
        {
            "frame_idx": 2, "smpte_tc": "00:01:00;04",
            "focal_mm_x10": 500, "focus_mm": 1200, "fstop_x10": 28,
            "pitch_deg_x10": 21, "roll_deg_x10": 0, "shutter_deg_x10": 1800,
            "og_mode": "6K 2.40:1 CinemaScope", "dsq_ratio_x100": 150,
        },
    ],
}


def _load_w31_vitals_fixtures() -> tuple[str, str]:
    env_dir = os.environ.get("A7CII_W31_VITALS_DIR", "").strip()
    if env_dir:
        d = Path(env_dir)
        csv_p = d / "THERMAL_LOG.CSV"
        json_p = d / "VITALS_REPORT.JSON"
        if csv_p.is_file() and json_p.is_file():
            return csv_p.read_text(encoding="utf-8"), json_p.read_text(encoding="utf-8")
    return FALLBACK_W31_THERMAL_CSV, FALLBACK_W31_VITALS_JSON


def _make_mock_bpy():
    """Minimal pure-Python mock of Blender 4.x `bpy` to runtime-test generated `.py` scripts."""
    state: dict[str, object] = {"keyframes": [], "cameras": {}, "objects": {}}

    class _Dof:
        def __init__(self) -> None:
            self.use_dof = False
            self.focus_distance = 0.0
            self.aperture_fstop = 0.0

        def keyframe_insert(self, data_path: str, frame: int) -> None:
            val = getattr(self, data_path)
            state["keyframes"].append(("dof." + data_path, frame, val))  # type: ignore[union-attr]

    class _CamData:
        def __init__(self, name: str) -> None:
            self.name = name
            self.sensor_fit = ""
            self.sensor_width = 0.0
            self.sensor_height = 0.0
            self.clip_start = 0.0
            self.clip_end = 0.0
            self.lens = 0.0
            self.dof = _Dof()

        def keyframe_insert(self, data_path: str, frame: int) -> None:
            val = getattr(self, data_path)
            state["keyframes"].append(("cam." + data_path, frame, val))  # type: ignore[union-attr]

    class _CamObj:
        def __init__(self, name: str, data: _CamData) -> None:
            self.name = name
            self.data = data
            self.rotation_mode = ""
            self.location = (0.0, 0.0, 0.0)
            self.rotation_euler = (0.0, 0.0, 0.0)

        def keyframe_insert(self, data_path: str, frame: int) -> None:
            val = getattr(self, data_path)
            state["keyframes"].append(("obj." + data_path, frame, val))  # type: ignore[union-attr]

    bpy_mod = types.ModuleType("bpy")
    render = types.SimpleNamespace(
        resolution_x=0, resolution_y=0, pixel_aspect_x=1.0, pixel_aspect_y=1.0, fps=24, fps_base=1.0
    )
    scene = types.SimpleNamespace(render=render, frame_start=1, frame_end=1, camera=None)
    linked: list[object] = []

    def _new_cam(name: str) -> _CamData:
        c = _CamData(name)
        state["cameras"][name] = c  # type: ignore[index]
        return c

    def _new_obj(name: str, object_data: _CamData) -> _CamObj:
        o = _CamObj(name, object_data)
        state["objects"][name] = o  # type: ignore[index]
        return o

    bpy_mod.context = types.SimpleNamespace(  # type: ignore[attr-defined]
        scene=scene,
        collection=types.SimpleNamespace(objects=types.SimpleNamespace(link=linked.append)),
    )
    bpy_mod.data = types.SimpleNamespace(  # type: ignore[attr-defined]
        cameras=types.SimpleNamespace(new=_new_cam),
        objects=types.SimpleNamespace(new=_new_obj),
    )
    state["scene"] = scene
    state["linked"] = linked
    return bpy_mod, state


class ProductionReportAndVfxTests(unittest.TestCase):
    def test_full_shoot_folder_scan_and_all_four_exports(self) -> None:
        thermal_csv, vitals_json = _load_w31_vitals_fixtures()

        with tempfile.TemporaryDirectory() as td_s:
            shoot = Path(td_s) / "SD_SHOOT"
            clip_dir = shoot / "PRIVATE" / "M4ROOT" / "CLIP"
            lab_dir = shoot / "PRIVATE" / "CINEMALAB"
            clip_dir.mkdir(parents=True)
            lab_dir.mkdir(parents=True)

            (clip_dir / "C0001M01.XML").write_text(SAMPLE_XML_C0001, encoding="utf-8")
            (clip_dir / "C0002M01.XML").write_text(SAMPLE_XML_C0002, encoding="utf-8")
            (lab_dir / "C0001_SLATE.JSON").write_text(json.dumps(SAMPLE_SLATE_C0001), encoding="utf-8")
            (lab_dir / "THERMAL_LOG.CSV").write_text(thermal_csv, encoding="utf-8")
            (lab_dir / "VITALS_REPORT.JSON").write_text(vitals_json, encoding="utf-8")
            (lab_dir / "C0001_VFX.JSON").write_text(json.dumps(SAMPLE_VFX_C0001_FLOAT), encoding="utf-8")
            (lab_dir / "C0002_VFX.JSON").write_text(json.dumps(SAMPLE_VFX_C0002_FIXED), encoding="utf-8")

            bundle = prv.scan_shoot_folder(shoot, title="WAVE32_TEST_SHOOT")
            self.assertEqual(bundle.warnings, [])
            self.assertEqual(len(bundle.clips), 2)

            # Verify Wave 31 Track 3 QEMU Thermal & Vitals telemetry
            self.assertAlmostEqual(bundle.vitals.peak_temp_c or 0.0, 52.4, places=1)
            self.assertAlmostEqual(bundle.vitals.min_temp_c or 0.0, 38.2, places=1)
            self.assertEqual(bundle.vitals.shield_triggers, 1)
            self.assertEqual(len(bundle.vitals.shield_events), 1)
            ev0 = bundle.vitals.shield_events[0]
            self.assertEqual(ev0.start_s, 80.0)
            self.assertEqual(ev0.end_s, 160.0)
            self.assertEqual(ev0.duration_s, 80.0)
            self.assertAlmostEqual(ev0.peak_temp_c, 52.4, places=1)

            c1, c2 = bundle.clips[0], bundle.clips[1]
            self.assertEqual(c1.clip_stem, "C0001")
            self.assertEqual(c1.scene, "12")
            self.assertEqual(c1.take, "03")
            self.assertEqual(c1.start_tc, "01:00:12:08")
            self.assertEqual(c1.end_tc, "01:00:22:08")
            self.assertEqual(c1.open_gate_mode, "4K 3:2 Open Gate")
            self.assertAlmostEqual(c1.anamorphic_par, 1.5, places=2)
            self.assertAlmostEqual(c1.peak_temp_c or 0.0, 52.4, places=1)
            self.assertTrue(c1.has_vfx_track)
            self.assertEqual(c1.vfx_frame_count, 4)

            self.assertEqual(c2.clip_stem, "C0002")
            self.assertEqual(c2.start_tc, "00:01:00;02")
            self.assertTrue(c2.drop_frame)
            self.assertEqual(c2.open_gate_mode, "6K 2.40:1 CinemaScope")
            self.assertTrue(c2.has_vfx_track)
            self.assertEqual(c2.vfx_frame_count, 3)

            # 1. Verify Avid / DaVinci Resolve `.ALE`
            ale = prv.export_production_ale(bundle)
            self.assertNotIn("SECRET_SN_987654321", ale)
            self.assertNotIn("TOPSECRET_BODY_002", ale)
            self.assertNotIn("private_user", ale)
            ale_lines = ale.splitlines()
            self.assertEqual(ale_lines[0], "Heading")
            self.assertIn("FIELD_DELIM\tTABS", ale_lines)
            col_idx = ale_lines.index("Column") + 1
            data_idx = ale_lines.index("Data") + 1
            cols = ale_lines[col_idx].split("\t")
            for req in ("Tape", "Start", "End", "FPS", "Scene", "Take", "Lens", "Focal_mm", "Anamorphic_PAR", "OpenGate_Mode", "Peak_Temp_C"):
                self.assertIn(req, cols)
            row1 = dict(zip(cols, ale_lines[data_idx].split("\t")))
            row2 = dict(zip(cols, ale_lines[data_idx + 1].split("\t")))
            self.assertEqual(len(ale_lines[data_idx].split("\t")), len(cols))
            self.assertEqual(len(ale_lines[data_idx + 1].split("\t")), len(cols))
            self.assertEqual(row1["Tape"], "A001")
            self.assertEqual(row1["Start"], "01:00:12:08")
            self.assertEqual(row1["Scene"], "12")
            self.assertEqual(row1["Take"], "03")
            self.assertEqual(row1["Focal_mm"], "35")
            self.assertEqual(row1["Anamorphic_PAR"], "1.50x")
            self.assertEqual(row1["OpenGate_Mode"], "4K 3:2 Open Gate")
            self.assertEqual(row1["Peak_Temp_C"], "52.4")
            self.assertEqual(row2["OpenGate_Mode"], "6K 2.40:1 CinemaScope")

            # 2. Verify Editor Shot-Log `.CSV`
            csv_txt = prv.export_shot_log_csv(bundle)
            self.assertNotIn("SECRET_SN_987654321", csv_txt)
            self.assertNotIn("private_user", csv_txt)
            csv_rows = list(csv.reader(io.StringIO(csv_txt)))
            self.assertEqual(len(csv_rows), 3)
            self.assertEqual(tuple(csv_rows[0]), prv.SHOT_LOG_CSV_COLUMNS)
            r1 = dict(zip(csv_rows[0], csv_rows[1]))
            self.assertEqual(r1["Lens"], 'FE 35mm F1.4 GM, "Cine"')
            self.assertEqual(r1["Peak_Temp_C"], "52.4")
            self.assertEqual(r1["Thermal_Shield_Events"], "1")

            # 3. Verify Self-Contained Zero-CDN Print-Ready HTML Report
            html_txt = prv.export_html_camera_report(bundle)
            self.assertIn("<!DOCTYPE html>", html_txt)
            self.assertIn("@media print", html_txt)
            self.assertIn("@page", html_txt)
            self.assertIn("prefers-color-scheme: dark", html_txt)
            self.assertIn("<svg", html_txt)
            self.assertIn("<polyline", html_txt)
            self.assertIn("Peak 52.4C", html_txt)
            self.assertIn("SHIELD 80s", html_txt)
            # Zero external CDNs / zero external URLs
            self.assertNotRegex(html_txt, r"https?://")
            # Zero XSS / serials / host paths
            self.assertNotIn("<script>alert(1)</script>", html_txt)
            self.assertIn("&lt;script&gt;alert(1)&lt;/script&gt;", html_txt)
            self.assertNotIn("SECRET_SN_987654321", html_txt)
            self.assertNotIn("private_user", html_txt)

            # 4. Verify Nuke / Houdini `.chan` Camera Track (both Open Gate 3:2 & 2.40:1 fixed-point!)
            t1 = bundle.vfx_tracks["C0001"]
            self.assertAlmostEqual(t1.sensor_width_mm, 35.6, places=2)
            self.assertAlmostEqual(t1.sensor_height_mm, 23.8, places=2)
            chan1 = prv.export_nuke_chan(t1, extended=True)
            chan1_lines = [ln for ln in chan1.splitlines() if ln.strip()]
            self.assertEqual(len(chan1_lines), 4)
            parts0 = chan1_lines[0].split("\t")
            self.assertEqual(len(parts0), 11)
            nums0 = [float(p) for p in parts0]
            self.assertEqual(nums0[0], 1.0)
            self.assertAlmostEqual(nums0[4], -2.4, places=3)  # rx = pitch
            self.assertAlmostEqual(nums0[6], 0.5, places=3)   # rz = roll
            expected_vfov_35 = 2.0 * math.degrees(math.atan(23.8 / (2.0 * 35.0)))
            self.assertAlmostEqual(nums0[7], expected_vfov_35, places=4)
            self.assertAlmostEqual(nums0[8], 35.0, places=3)
            self.assertAlmostEqual(nums0[9], 2.40, places=3)
            self.assertAlmostEqual(nums0[10], 2.0, places=2)

            # Also verify strict 8-column Nuke mode
            chan1_8 = prv.export_nuke_chan(t1, extended=False)
            self.assertEqual(len(chan1_8.splitlines()[0].split("\t")), 8)

            # Verify fixed-point C writer track (C0002) decoded accurately
            t2 = bundle.vfx_tracks["C0002"]
            self.assertAlmostEqual(t2.sensor_width_mm, 35.6, places=2)
            self.assertAlmostEqual(t2.sensor_height_mm, 14.833, places=2)
            self.assertEqual(len(t2.frames), 3)
            self.assertAlmostEqual(t2.frames[0].focal_mm, 50.0, places=2)
            self.assertAlmostEqual(t2.frames[0].focus_m, 1.45, places=3)
            self.assertAlmostEqual(t2.frames[0].fstop, 2.8, places=2)
            self.assertAlmostEqual(t2.frames[0].pitch_deg, 1.5, places=2)
            self.assertAlmostEqual(t2.frames[0].roll_deg, -0.3, places=2)

            # 5. Verify 1-Click Blender 4.x Python Camera Importer (`.py`) — ast.parse + mock bpy execution!
            py_src = prv.export_blender_camera_script(t1)
            tree = ast.parse(py_src)
            self.assertIsInstance(tree, ast.Module)
            self.assertNotIn("SECRET_SN_987654321", py_src)
            self.assertNotIn("private_user", py_src)

            mock_bpy, bstate = _make_mock_bpy()
            old_bpy = sys.modules.get("bpy")
            sys.modules["bpy"] = mock_bpy
            try:
                ns: dict[str, object] = {"__name__": "__main__"}
                exec(compile(tree, "C0001_blender_cam.py", "exec"), ns)
            finally:
                if old_bpy is None:
                    sys.modules.pop("bpy", None)
                else:
                    sys.modules["bpy"] = old_bpy

            scene = bstate["scene"]
            self.assertEqual(scene.render.resolution_x, 3840)  # type: ignore[attr-defined]
            self.assertEqual(scene.render.resolution_y, 2560)  # type: ignore[attr-defined]
            self.assertAlmostEqual(scene.render.pixel_aspect_x, 1.5, places=3)  # type: ignore[attr-defined]
            self.assertEqual(scene.render.fps, 24)  # type: ignore[attr-defined]
            self.assertAlmostEqual(scene.render.fps_base, 1.001, places=4)  # type: ignore[attr-defined]
            cam_data = bstate["cameras"]["A7CII_IMX710_C0001"]  # type: ignore[index]
            self.assertAlmostEqual(cam_data.sensor_width, 35.6, places=2)
            self.assertAlmostEqual(cam_data.sensor_height, 23.8, places=2)
            self.assertTrue(cam_data.dof.use_dof)
            # 4 frames x 5 animated channels (lens, focus_distance, aperture_fstop, location, rotation_euler) = 20 keyframes!
            kfs = bstate["keyframes"]
            self.assertEqual(len(kfs), 20)  # type: ignore[arg-type]

            # 6. Verify CLI end-to-end export to folder
            out_dir = Path(td_s) / "EXPORT_OUT"
            rc = prv.main(["--shoot-dir", str(shoot), "--out-dir", str(out_dir), "--title", "CLI_SHOOT"])
            self.assertEqual(rc, 0)
            self.assertTrue((out_dir / "CLI_SHOOT.ale").is_file())
            self.assertTrue((out_dir / "CLI_SHOOT_shot_log.csv").is_file())
            self.assertTrue((out_dir / "CLI_SHOOT_camera_report.html").is_file())
            self.assertTrue((out_dir / "C0001_camera.chan").is_file())
            self.assertTrue((out_dir / "C0001_blender_cam.py").is_file())
            self.assertTrue((out_dir / "C0002_camera.chan").is_file())
            self.assertTrue((out_dir / "C0002_blender_cam.py").is_file())

    def test_security_xxe_traversal_and_blender_code_injection_defense(self) -> None:
        # XXE / DOCTYPE blocked
        with self.assertRaises(ValueError):
            prv.parse_sony_nrt_xml('<!DOCTYPE foo [<!ENTITY xxe "pwn">]><NonRealTimeMeta/>', filename="badM01.XML")

        # Path traversal & NUL bytes blocked
        with self.assertRaises(ValueError):
            prv.validate_shoot_root("../outside")
        with self.assertRaises(ValueError):
            prv.validate_shoot_root("C:\\valid\x00evil")

        # Hostile clip stem & mode string cannot inject Python code into Blender exporter
        hostile_track = prv.VfxCameraTrack(
            clip_stem='C0001"); __import__("os").system("echo pwn") #',
            source="per_frame_vfx_json",
            fps=23.976,
            fps_label="23.976",
            width=3840,
            height=2560,
            crop_mode="FF",
            open_gate_mode='4K 3:2 """ + __import__("os").name',
            anamorphic_par=1.33,
            sensor_width_mm=35.6,
            sensor_height_mm=23.8,
            frames=[prv.VfxFrameSample(frame=1, focal_mm=35.0, focus_m=1.8, fstop=2.0, pitch_deg=0.0, roll_deg=0.0)],
        )
        script = prv.export_blender_camera_script(hostile_track)
        ast.parse(script)
        self.assertNotIn('__import__("os").system', script)

    def test_sensor_gate_geometry_and_uploaded_bundle_api(self) -> None:
        # Exact IMX710 gates across all modes
        self.assertEqual(prv.resolve_imx710_sensor_gate(3840, 2560, "FF"), (35.6, 23.8))
        self.assertEqual(prv.resolve_imx710_sensor_gate(5760, 2400, "FF"), (35.6, 14.833))
        self.assertEqual(prv.resolve_imx710_sensor_gate(3840, 2160, "FF"), (35.6, 20.025))
        self.assertEqual(prv.resolve_imx710_sensor_gate(3840, 2560, "APSC"), (23.733, 15.867))

        # In-memory uploaded files scan (for Studio Hub browser drag-and-drop)
        thermal_csv, vitals_json = _load_w31_vitals_fixtures()
        bundle = prv.scan_uploaded_shoot_files(
            [
                {"name": "C0001M01.XML", "content": SAMPLE_XML_C0001},
                {"name": "C0001_SLATE.JSON", "content": json.dumps(SAMPLE_SLATE_C0001)},
                {"name": "THERMAL_LOG.CSV", "content": thermal_csv},
                {"name": "VITALS_REPORT.JSON", "content": vitals_json},
            ],
            title="UPLOAD_BUNDLE",
        )
        self.assertEqual(len(bundle.clips), 1)
        self.assertEqual(bundle.vitals.shield_triggers, 1)
        # Static VFX track fallback generated cleanly when no VFX JSON was uploaded
        self.assertEqual(bundle.vfx_tracks["C0001"].source, "static_from_clip_meta")
        self.assertEqual(len(bundle.vfx_tracks["C0001"].frames), 2)

    def test_m4root_without_private_and_empty_thermal_graceful_html(self) -> None:
        with tempfile.TemporaryDirectory() as td_s:
            shoot = Path(td_s) / "FLAT_CARD"
            m4 = shoot / "M4ROOT" / "CLIP"
            m4.mkdir(parents=True)
            (m4 / "C0009M01.XML").write_text(SAMPLE_XML_C0001, encoding="utf-8")

            bundle = prv.scan_shoot_folder(shoot, title="XML_ONLY_SHOOT")
            self.assertEqual(len(bundle.clips), 1)
            self.assertEqual(bundle.clips[0].clip_stem, "C0009")
            self.assertEqual(bundle.vitals.samples, [])

            html_txt = prv.export_html_camera_report(bundle)
            self.assertIn("No THERMAL_LOG.CSV samples recorded", html_txt)
            self.assertNotRegex(html_txt, r"https?://")

    def test_smpte_drop_frame_and_ndf_roundtrip(self) -> None:
        self.assertEqual(prv.add_frames_to_tc("00:00:59;29", 1, fps=29.97, drop_frame=True), "00:01:00;02")
        self.assertEqual(prv.add_frames_to_tc("00:09:59;29", 1, fps=29.97, drop_frame=True), "00:10:00;00")
        self.assertEqual(prv.tc_to_frames("01:00:00:00", fps=23.976, drop_frame=False), 86400)
        self.assertEqual(prv.frames_to_tc(86400, fps=23.976, drop_frame=False), "01:00:00:00")

    def test_validate_shoot_root_rejects_unc_control_and_symlinks(self) -> None:
        from unittest import mock

        for bad in (r"\\server\share\shoot", "//server/share/shoot", r"\\?\C:\shoot", "/tmp/bad\x07shoot"):
            with self.assertRaises(ValueError):
                prv.validate_shoot_root(bad)
        with tempfile.TemporaryDirectory() as td:
            with mock.patch.object(prv, "_is_symlink_or_junction", return_value=True):
                with self.assertRaises(ValueError):
                    prv.validate_shoot_root(td)


if __name__ == "__main__":
    unittest.main(verbosity=2)
