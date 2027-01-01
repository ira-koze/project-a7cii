#!/usr/bin/env python3
"""Unit tests for Wave 28 Camera-to-Timeline Post-Production Bridge (`cinema_post_bridge.py`)
and Studio Hub Post Bridge API (`post_bridge_api.py`).

Pure Python 3.10+ standard library — synthetic clean-room Sony M01.XML + DIGITAL_SLATE JSON fixtures.
Verifies:
  1. Exact SMPTE ST 12-1 TC <-> frame math across 23.976, 24, 25, 29.97 (DF + NDF), 50, 59.94 (DF + NDF).
  2. DaVinci Resolve CSV RFC 4180 quoting with commas/quotes in lens/comments & full metadata columns.
  3. Avid / Resolve ALE strict Heading / Column / Data tab-delimited compliance & tab-injection guard.
  4. CMX 3600 EDL formatting, continuous record TC progression & Digital Slate clap sync `* LOC:` markers.
  5. Sony NonRealTimeMeta XML parsing (namespaced + unnamespaced), serial redaction, XXE/DOCTYPE blocking.
  6. Gyroflow Open Gate (3:2 / 2.40:1 / 4:3) & Anamorphic PAR (1.33x..2.0x) readiness & crop-factor math.
  7. Strict SD card path-traversal (`..`, NUL byte) & symlink-escape security rejection.
  8. Studio Hub Post Bridge REST API (`scan_payload`, `export_payload`, demo bundle).
"""
from __future__ import annotations

import csv
import io
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest

TESTS_DIR = Path(__file__).resolve().parent
TOOLS_DIR = TESTS_DIR.parent
OUT_ROOT  = TOOLS_DIR.parent

sys.path.insert(0, str(TOOLS_DIR))
for _hub_cand in (OUT_ROOT / "studio_hub", OUT_ROOT / "apps" / "studio_hub"):
    if (_hub_cand / "post_bridge_api.py").is_file():
        sys.path.insert(0, str(_hub_cand))
        break

import cinema_post_bridge as pb  # noqa: E402


SAMPLE_M01_XML_OG_GYRO = """<?xml version="1.0" encoding="UTF-8"?>
<NonRealTimeMeta xmlns="urn:schemas-professionalDisc:nonRealTimeMeta:ver.2.00" lastUpdate="2026-03-14T15:20:30Z">
  <TargetMaterial umidRef="060A2B340101010501010D4313000000"/>
  <Duration value="336"/>
  <CreationDate value="2026-03-14T15:20:30+00:00"/>
  <LtcChangeTable tcFps="24" halfStep="false">
    <LtcChange frameCount="0" value="04030201" status="increment"/>
    <LtcChange frameCount="335" value="03170201" status="end"/>
  </LtcChangeTable>
  <VideoFormat>
    <VideoRecPort port="DIRECT"/>
    <VideoFrame videoCodec="AVC_3840_2560_HP@L52" captureFps="23.98p" formatFps="23.98p"/>
    <VideoLayout pixel="3840" numOfVerticalLine="2560" aspectRatio="3:2"/>
  </VideoFormat>
  <AudioFormat numOfChannel="2"/>
  <Device manufacturer="Sony" modelName="ILCE-7CM2" serialNo="999999SECRET"/>
  <AcquisitionRecord>
    <Group name="CameraUnitMetadataSet">
      <Item name="CaptureGammaEquation" value="s-log3-cine"/>
      <Item name="CaptureColorPrimaries" value="s-gamut3-cine"/>
      <Item name="ExposureIndexOfPhotoMeter" value="800"/>
      <Item name="WhiteBalance" value="5600K"/>
    </Group>
    <Group name="LensUnitMetadataSet">
      <Item name="LensModelName" value="FE 35mm F1.4 GM, &quot;Cinema&quot;"/>
      <Item name="FocalLength" value="35.0mm"/>
      <Item name="IrisFNumber" value="2.8"/>
      <Item name="FocusDistance" value="1.85m"/>
    </Group>
    <Group name="StabilizerMetadataSet">
      <Item name="ImageStabilizerEnabled" value="Off"/>
      <Item name="GyroDataPresent" value="true"/>
    </Group>
  </AcquisitionRecord>
</NonRealTimeMeta>
"""

SAMPLE_M01_XML_NO_GYRO_ACTIVE = """<?xml version="1.0" encoding="UTF-8"?>
<NonRealTimeMeta xmlns="urn:schemas-professionalDisc:nonRealTimeMeta:ver.2.10">
  <Duration value="600"/>
  <LtcChangeTable tcFps="30" halfStep="false">
    <LtcChange frameCount="0" value="42000100" status="increment"/>
  </LtcChangeTable>
  <VideoFormat>
    <VideoFrame videoCodec="HEVC_3840_1600_MP@L51" captureFps="29.97p" formatFps="29.97p"/>
    <VideoLayout pixel="3840" numOfVerticalLine="1600" aspectRatio="2.40:1"/>
  </VideoFormat>
  <AudioFormat numOfChannel="4"/>
  <Device manufacturer="Sony" modelName="ILCE-7CM2" serialNo="ABCDEF012345"/>
  <AcquisitionRecord>
    <Group name="StabilizerMetadataSet">
      <Item name="ImageStabilizerMode" value="Active"/>
      <Item name="GyroDataPresent" value="false"/>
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
    "scene": 4,
    "take": 2,
    "tc": "01:02:03:04",
    "rec_time_s": 14,
    "focal_mm": 35,
    "aperture_x10": 28,
    "shutter": "1/48",
    "iso": 800,
    "wb_k": 5600,
    "picture_profile": 8,
    "log_shooting": True,
    "crop": "FF",
    "cmos_c": 39,
    "board_c": 42,
    "hours_m": 128,
    "pitch_x10": -12,
    "roll_x10": 3,
    "beep_sync": True,
    "auto_log": False,
    "slate_seq": 7,
    "clap_offset_frames": 24,
    "mlut": "Kodak_2383_Neutral",
    "comments": "Hero close-up, soft key, \"best take\"",
}


class CinemaPostBridgeTests(unittest.TestCase):
    def test_smpte_timecode_math_all_6_frame_rates(self) -> None:
        # Non-drop rates: 23.976, 24, 25, 29.97 NDF, 50, 59.94 NDF
        for fps, tb in ((23.976, 24), (24, 24), (25, 25), (29.97, 30), (50, 50), (59.94, 60)):
            with self.subTest(fps=fps, mode="NDF"):
                # 1 hour exact = 3600 * tb frames
                f_1h = pb.tc_to_frames("01:00:00:00", fps=fps, drop_frame=False)
                self.assertEqual(f_1h, 3600 * tb)
                self.assertEqual(pb.frames_to_tc(f_1h, fps=fps, drop_frame=False), "01:00:00:00")
                # Minute rollover
                nxt = pb.add_frames_to_tc(f"00:00:59:{tb - 1:02d}", 1, fps=fps, drop_frame=False)
                self.assertEqual(nxt, "00:01:00:00")

        # 29.97 Drop-Frame exact SMPTE ST 12-1 boundaries
        self.assertEqual(pb.add_frames_to_tc("00:00:59;29", 1, fps=29.97, drop_frame=True), "00:01:00;02")
        self.assertEqual(pb.add_frames_to_tc("00:09:59;29", 1, fps=29.97, drop_frame=True), "00:10:00;00")
        self.assertEqual(pb.tc_to_frames("00:01:00;02", fps=29.97, drop_frame=True), 1800)
        self.assertEqual(pb.tc_to_frames("00:10:00;00", fps=29.97, drop_frame=True), 17982)
        self.assertEqual(pb.tc_to_frames("01:00:00;00", fps=29.97, drop_frame=True), 107892)
        for fr in (0, 1799, 1800, 17981, 17982, 107891, 107892, 2589407):
            tc = pb.frames_to_tc(fr, fps=29.97, drop_frame=True)
            self.assertEqual(pb.tc_to_frames(tc, fps=29.97, drop_frame=True), fr)
        with self.assertRaises(ValueError):
            pb.tc_to_frames("00:01:00;00", fps=29.97, drop_frame=True)  # dropped frame!

        # 59.94 Drop-Frame exact SMPTE ST 12-1 boundaries (drops frames 00, 01, 02, 03)
        self.assertEqual(pb.add_frames_to_tc("00:00:59;59", 1, fps=59.94, drop_frame=True), "00:01:00;04")
        self.assertEqual(pb.add_frames_to_tc("00:09:59;59", 1, fps=59.94, drop_frame=True), "00:10:00;00")
        self.assertEqual(pb.tc_to_frames("00:01:00;04", fps=59.94, drop_frame=True), 3600)
        self.assertEqual(pb.tc_to_frames("00:10:00;00", fps=59.94, drop_frame=True), 35964)
        for fr in (0, 3599, 3600, 35963, 35964, 215784):
            tc = pb.frames_to_tc(fr, fps=59.94, drop_frame=True)
            self.assertEqual(pb.tc_to_frames(tc, fps=59.94, drop_frame=True), fr)
        with self.assertRaises(ValueError):
            pb.tc_to_frames("00:01:00;03", fps=59.94, drop_frame=True)

    def test_sony_xml_parsing_serial_redaction_and_xxe_rejection(self) -> None:
        info = pb.parse_sony_m01_xml_text(SAMPLE_M01_XML_OG_GYRO, filename="C0001M01.XML")
        self.assertEqual(info["_stem"], "C0001")
        self.assertEqual(info["duration_frames"], 336)
        self.assertEqual(info["start_tc"], "01:02:03:04")
        self.assertFalse(info["drop_frame"])
        self.assertEqual((info["width"], info["height"]), (3840, 2560))
        self.assertEqual(info["model_name"], "ILCE-7CM2")
        self.assertTrue(info["gyro_present"])
        self.assertNotIn("999999SECRET", json.dumps(info))

        # Drop-frame reversed BCD decoding (0x42 = DF + 02 frames -> 00:01:00;02)
        info2 = pb.parse_sony_m01_xml_text(SAMPLE_M01_XML_NO_GYRO_ACTIVE, filename="C0002M01.XML")
        self.assertEqual(info2["start_tc"], "00:01:00;02")
        self.assertTrue(info2["drop_frame"])
        self.assertFalse(info2["gyro_present"])
        self.assertNotIn("ABCDEF012345", json.dumps(info2))

        # XXE / DOCTYPE rejection
        with self.assertRaises(ValueError):
            pb.parse_sony_m01_xml_text('<!DOCTYPE foo [<!ENTITY xxe "bad">]><NonRealTimeMeta/>', filename="evilM01.XML")

    def test_sd_scan_csv_ale_edl_and_gyroflow_exports(self) -> None:
        with tempfile.TemporaryDirectory() as td_s:
            sd = Path(td_s)
            slate_dir = sd / "PRIVATE" / "CINEMALAB"
            clip_dir = sd / "PRIVATE" / "M4ROOT" / "CLIP"
            slate_dir.mkdir(parents=True)
            clip_dir.mkdir(parents=True)

            (slate_dir / "C0001_SLATE.JSON").write_text(json.dumps(SAMPLE_SLATE_C0001), encoding="utf-8")
            (clip_dir / "C0001M01.XML").write_text(SAMPLE_M01_XML_OG_GYRO, encoding="utf-8")
            (clip_dir / "C0002M01.XML").write_text(SAMPLE_M01_XML_NO_GYRO_ACTIVE, encoding="utf-8")
            # Synthetic companion MP4 containing Sony `rtmd` fourcc marker for C0001
            (clip_dir / "C0001.MP4").write_bytes(b"\x00\x00\x00\x18ftypmp42" + b"\x00" * 64 + b"moov....rtmd....")

            clips, warnings = pb.scan_sd_card(sd, anamorphic_par=1.5, camera_id="A")
            self.assertEqual(warnings, [])
            self.assertEqual(len(clips), 2)

            c1, c2 = clips[0], clips[1]
            self.assertEqual(c1.clip_stem, "C0001")
            self.assertEqual(c1.reel, "A001")
            self.assertEqual(c1.scene, "04")
            self.assertEqual(c1.take, "02")
            self.assertEqual(c1.start_tc, "01:02:03:04")
            self.assertEqual(c1.end_tc, "01:02:17:04")
            self.assertEqual(c1.duration_tc, "00:00:14:00")
            self.assertEqual(c1.aspect_mode, "4K 3:2 Open Gate")
            self.assertTrue(c1.open_gate)
            self.assertEqual(c1.anamorphic_par, 1.5)
            self.assertAlmostEqual(c1.desqueezed_aspect, 2.25, places=2)
            self.assertEqual(c1.gyroflow_status, "READY")
            self.assertEqual(c1.gyroflow_crop_factor, 1.0)
            self.assertEqual(c1.sensor_temp_c, 39)

            # C0002 has Active EIS (1.10x crop) and GyroDataPresent=false
            self.assertEqual(c2.clip_stem, "C0002")
            self.assertEqual(c2.gyroflow_status, "MISSING_GYRO")
            self.assertAlmostEqual(c2.gyroflow_crop_factor, 1.10, places=2)

            # 1. DaVinci Resolve CSV RFC 4180 quoting verification
            csv_text = pb.export_resolve_csv(clips)
            self.assertNotIn("999999SECRET", csv_text)
            rows = list(csv.reader(io.StringIO(csv_text)))
            self.assertEqual(len(rows), 3)
            self.assertEqual(tuple(rows[0]), pb.RESOLVE_CSV_COLUMNS)
            r1 = dict(zip(rows[0], rows[1]))
            self.assertEqual(r1["Lens Model"], 'FE 35mm F1.4 GM, "Cinema"')
            self.assertIn('Hero close-up, soft key, "best take"', r1["Comments"])
            self.assertEqual(r1["Anamorphic PAR"], "1.50x")
            self.assertEqual(r1["Sensor Temp (C)"], "39")

            # 2. Avid / Resolve ALE Heading / Column / Data compliance
            ale_text = pb.export_avid_ale(clips)
            ale_lines = ale_text.splitlines()
            self.assertEqual(ale_lines[0], "Heading")
            self.assertIn("FIELD_DELIM\tTABS", ale_lines)
            self.assertIn("Column", ale_lines)
            self.assertIn("Data", ale_lines)
            col_idx = ale_lines.index("Column") + 1
            data_idx = ale_lines.index("Data") + 1
            cols = ale_lines[col_idx].split("\t")
            vals1 = ale_lines[data_idx].split("\t")
            vals2 = ale_lines[data_idx + 1].split("\t")
            self.assertEqual(len(cols), len(vals1))
            self.assertEqual(len(cols), len(vals2))
            self.assertEqual(vals1[0], "C0001.MP4")
            self.assertEqual(vals1[1], "VA1A2")

            # 3. CMX 3600 EDL + Digital Slate clap sync marker offset
            edl_text = pb.export_cmx3600_edl(clips, title="TEST_REEL")
            self.assertIn("TITLE: TEST_REEL", edl_text)
            self.assertIn("FCM: NON-DROP FRAME", edl_text)
            self.assertIn("001  A001     V     C        01:02:03:04 01:02:17:04 01:00:00:00 01:00:14:00", edl_text)
            self.assertIn("* FROM CLIP NAME: C0001.MP4", edl_text)
            self.assertIn("* LOC: 01:00:01:00 CYAN   SLATE CLAP+BEEP SYNC (+24F SRC 01:02:04:04) A001_S04_T02", edl_text)

            # 4. Gyroflow JSON & Human Report
            gf = pb.build_gyroflow_report(clips)
            self.assertEqual(gf["summary"]["total_clips"], 2)
            self.assertEqual(gf["summary"]["ready"], 1)
            self.assertEqual(gf["summary"]["missing_gyro"], 1)
            self.assertEqual(gf["summary"]["open_gate_clips"], 2)
            summary_txt = pb.format_gyroflow_summary(gf)
            self.assertIn("C0001", summary_txt)
            self.assertIn("READY", summary_txt)
            self.assertIn("MISSING_GYRO", summary_txt)

            # 5. CLI end-to-end export
            out_dir = sd / "exports"
            rc = pb.main(["--sd-root", str(sd), "--out-dir", str(out_dir), "--par", "1.5", "--title", "REEL_A"])
            self.assertEqual(rc, 0)
            for fname in ("REEL_A_resolve.csv", "REEL_A.ale", "REEL_A.edl", "REEL_A_gyroflow.json", "REEL_A_gyroflow.txt"):
                self.assertTrue((out_dir / fname).is_file(), f"Missing CLI output {fname}")

    def test_sd_path_traversal_and_symlink_escape_rejected(self) -> None:
        with self.assertRaises(ValueError):
            pb.validate_sd_root("../outside")
        with self.assertRaises(ValueError):
            pb.validate_sd_root("C:\\fake\\..\\Windows")
        with self.assertRaises(ValueError):
            pb.validate_sd_root("sd_card\x00evil")
        with self.assertRaises(ValueError):
            pb.validate_sd_root("   ")

        # Symlink escape check (skip gracefully if OS lacks symlink privilege)
        with tempfile.TemporaryDirectory() as outer_s:
            outer = Path(outer_s)
            secret = outer / "secret_SLATE.JSON"
            secret.write_text('{"clip":"SECRET"}', encoding="utf-8")
            sd = outer / "sd"
            slate_dir = sd / "PRIVATE" / "CINEMALAB"
            slate_dir.mkdir(parents=True)
            link = slate_dir / "ESCAPE_SLATE.JSON"
            try:
                os.symlink(secret, link)
            except (OSError, NotImplementedError):
                return
            clips, warnings = pb.scan_sd_card(sd)
            self.assertEqual(clips, [])
            self.assertTrue(any("Symlink escape" in w for w in warnings))

    def test_studio_hub_post_bridge_api(self) -> None:
        try:
            import post_bridge_api as pba  # noqa: E402
        except ImportError:
            self.skipTest("post_bridge_api not adjacent to tests")

        # Uploaded files scan + export
        scan_st, scan_d = pba.scan_payload({
            "files": [
                {"name": "C0001_SLATE.JSON", "content": json.dumps(SAMPLE_SLATE_C0001)},
                {"name": "C0001M01.XML", "content": SAMPLE_M01_XML_OG_GYRO},
            ],
            "anamorphic_par": 1.6,
            "camera_id": "B",
        })
        self.assertEqual(scan_st, 200)
        self.assertTrue(scan_d["valid"])
        self.assertEqual(scan_d["summary"]["total_clips"], 1)
        self.assertEqual(scan_d["clips"][0]["reel"], "B001")
        self.assertAlmostEqual(scan_d["clips"][0]["anamorphic_par"], 1.6, places=2)

        for fmt, ext in (
            ("csv", ".csv"),
            ("ale", ".ale"),
            ("edl", ".edl"),
            ("fcpxml", ".fcpxml"),
            ("gyroflow_json", ".json"),
            ("gyroflow_txt", ".txt"),
        ):
            ex_st, ex_d = pba.export_payload({
                "files": [
                    {"name": "C0001_SLATE.JSON", "content": json.dumps(SAMPLE_SLATE_C0001)},
                    {"name": "C0001M01.XML", "content": SAMPLE_M01_XML_OG_GYRO},
                ],
                "format": fmt,
                "anamorphic_par": 1.6,
            })
            self.assertEqual(ex_st, 200)
            self.assertTrue(ex_d["valid"])
            self.assertTrue(ex_d["filename"].endswith(ext))
            self.assertGreater(len(ex_d["content"]), 32)

        # Path traversal rejected via API with 400
        bad_st, bad_d = pba.scan_payload({"sd_path": "../../etc"})
        self.assertEqual(bad_st, 400)
        self.assertFalse(bad_d["valid"])

        # Demo shoot bundle works offline (both scan & direct format export including FCPXML)
        demo_st, demo_d = pba.demo_payload()
        self.assertEqual(demo_st, 200)
        self.assertTrue(demo_d["valid"])
        self.assertGreaterEqual(len(demo_d["clips"]), 2)
        demo_edl_st, demo_edl = pba.demo_payload(fmt="edl")
        self.assertEqual(demo_edl_st, 200)
        self.assertTrue(demo_edl["valid"])
        self.assertIn("TITLE: A7CII_DEMO_OPENGATE", demo_edl["content"])
        demo_fcp_st, demo_fcp = pba.demo_payload(fmt="fcpxml")
        self.assertEqual(demo_fcp_st, 200)
        self.assertTrue(demo_fcp["valid"])
        self.assertTrue(demo_fcp["filename"].endswith(".fcpxml"))
        self.assertIn('<fcpxml version="1.10">', demo_fcp["content"])

        # Bundle 'all' format returns all 6 outputs (including fcpxml)
        all_st, all_d = pba.export_payload({
            "files": [{"name": "C0001_SLATE.JSON", "content": json.dumps(SAMPLE_SLATE_C0001)}],
            "format": "all",
        })
        self.assertEqual(all_st, 200)
        self.assertEqual(
            set(all_d["exports"].keys()),
            {"csv", "ale", "edl", "fcpxml", "gyroflow_json", "gyroflow_txt"},
        )

    def test_anamorphic_pars_open_gate_rasters_and_gyroflow_matrix(self) -> None:
        # Verify all standard anamorphic PARs (1.33x / 1.5x / 1.6x / 1.8x / 2.0x) on 3:2 Open Gate
        for par in (1.33, 1.5, 1.6, 1.8, 2.0):
            clips, _ = pb.scan_uploaded_files(
                [{"name": "C0001M01.XML", "content": SAMPLE_M01_XML_OG_GYRO}],
                anamorphic_par=par,
            )
            self.assertEqual(len(clips), 1)
            self.assertAlmostEqual(clips[0].desqueezed_aspect, 1.5 * par, places=2)

        # Verify 5.7K 4:3 anamorphic native PAR 1.10x auto-detection + APS-C crop factor 1.50x
        xml_43 = (
            '<?xml version="1.0" encoding="UTF-8"?><NonRealTimeMeta>'
            '<Duration value="250"/><LtcChangeTable tcFps="25"><LtcChange frameCount="0" value="00000001"/></LtcChangeTable>'
            '<VideoFormat><VideoFrame captureFps="25.00p"/><VideoLayout pixel="5760" numOfVerticalLine="4224"/></VideoFormat>'
            '<Device manufacturer="Sony" modelName="ILCE-7CM2"/></NonRealTimeMeta>'
        )
        slate_apsc = dict(SAMPLE_SLATE_C0001, clip="C0099", crop="APSC", comments="Tab\there\nNewline")
        clips, _ = pb.scan_uploaded_files([
            {"name": "C0099M01.XML", "content": xml_43},
            {"name": "C0099_SLATE.JSON", "content": json.dumps(slate_apsc)},
        ], anamorphic_par=1.0)
        c = clips[0]
        self.assertEqual(c.aspect_mode, "5.7K 4:3 Anamorphic")
        self.assertAlmostEqual(c.anamorphic_par, 1.10, places=2)
        self.assertEqual(c.gyroflow_status, "CHECK_MP4_RTMD")
        self.assertAlmostEqual(c.gyroflow_crop_factor, 1.50, places=2)

        # Verify ALE tab/newline sanitization keeps exact column count
        ale = pb.export_avid_ale(clips)
        lines = ale.splitlines()
        cols = lines[lines.index("Column") + 1].split("\t")
        row = lines[lines.index("Data") + 1].split("\t")
        self.assertEqual(len(cols), len(row))
        self.assertIn("Tab here Newline", row[-1])

    def test_drop_frame_edl_and_slate_only_clip_fallback(self) -> None:
        # 29.97 DF clip with clap crossing 00:00:59;29 -> 00:01:00;02 boundary
        slate_df = dict(SAMPLE_SLATE_C0001, clip="C0002", tc="00:00:59;20", clap_offset_frames=12)
        clips, _ = pb.scan_uploaded_files([
            {"name": "C0002M01.XML", "content": SAMPLE_M01_XML_NO_GYRO_ACTIVE},
            {"name": "C0002_SLATE.JSON", "content": json.dumps(slate_df)},
            {"name": "R01_S02_T03_SLATE.JSON", "content": json.dumps(dict(SAMPLE_SLATE_C0001, clip="R01_S02_T03", rec_time_s=8))},
        ])
        self.assertEqual(len(clips), 2)
        edl = pb.export_cmx3600_edl([clips[0]], title="DF_TEST", record_start_tc="00:00:59;20")
        self.assertIn("FCM: DROP FRAME", edl)
        # 00:00:59;20 + 12 frames = 00:01:00;04 (skipping ;00 and ;01!)
        self.assertIn("* LOC: 00:01:00;04 CYAN", edl)

        # Slate-only clip uses rec_time_s fallback duration & flags MISSING_GYRO
        slate_only = clips[1]
        self.assertEqual(slate_only.clip_stem, "R01_S02_T03")
        self.assertFalse(slate_only.has_xml)
        self.assertTrue(slate_only.has_slate)
        self.assertEqual(slate_only.gyroflow_status, "MISSING_GYRO")
        self.assertEqual(slate_only.duration_frames, 8 * 24)

    def test_wave31_apple_fcpxml_v110_export_formats_markers_and_zero_pii(self) -> None:
        import xml.etree.ElementTree as ET

        xml_6k30 = (
            '<?xml version="1.0" encoding="UTF-8"?>'
            '<NonRealTimeMeta>'
            '<Duration value="300"/>'
            '<LtcChangeTable tcFps="30" halfStep="false">'
            '<LtcChange frameCount="0" value="00100201" status="increment"/>'
            '</LtcChangeTable>'
            '<VideoFormat>'
            '<VideoFrame videoCodec="HEVC_5760_2400" captureFps="29.97p" formatFps="29.97p"/>'
            '<VideoLayout pixel="5760" numOfVerticalLine="2400" aspectRatio="2.40:1"/>'
            '</VideoFormat>'
            '<AudioFormat numOfChannel="2"/>'
            '<Device manufacturer="Sony" modelName="ILCE-7CM2" serialNo="999888777"/>'
            '<AcquisitionRecord>'
            '<Group name="LensUnitMetadataSet"><Item name="LensModelName" value="FE 50mm F1.4 GM"/></Group>'
            '</AcquisitionRecord>'
            '</NonRealTimeMeta>'
        )
        xml_pal25 = (
            '<?xml version="1.0" encoding="UTF-8"?>'
            '<NonRealTimeMeta>'
            '<Duration value="250"/>'
            '<LtcChangeTable tcFps="25" halfStep="false">'
            '<LtcChange frameCount="0" value="00050301" status="increment"/>'
            '</LtcChangeTable>'
            '<VideoFormat>'
            '<VideoFrame videoCodec="AVC_3840_2560" captureFps="25.00p" formatFps="25.00p"/>'
            '<VideoLayout pixel="3840" numOfVerticalLine="2560" aspectRatio="3:2"/>'
            '</VideoFormat>'
            '<AudioFormat numOfChannel="2"/>'
            '<Device manufacturer="Sony" modelName="ILCE-7CM2" serialNo="SECRET_SN_12345"/>'
            '</NonRealTimeMeta>'
        )
        slate_6k = dict(SAMPLE_SLATE_C0001, clip="C0010", scene=7, take=3, mlut="Kodak_2383_D65", focal_mm=50)
        slate_pal = dict(SAMPLE_SLATE_C0001, clip="C0011", scene=8, take=1, mlut="Fuji_3513DI", focal_mm=35)

        clips, _ = pb.scan_uploaded_files(
            [
                {"name": "C0001_SLATE.JSON", "content": json.dumps(SAMPLE_SLATE_C0001)},
                {"name": "C0001M01.XML", "content": SAMPLE_M01_XML_OG_GYRO},
                {"name": "C0010_SLATE.JSON", "content": json.dumps(slate_6k)},
                {"name": "C0010M01.XML", "content": xml_6k30},
                {"name": "C0011_SLATE.JSON", "content": json.dumps(slate_pal)},
                {"name": "C0011M01.XML", "content": xml_pal25},
            ],
            anamorphic_par=1.5,
        )
        self.assertEqual(len(clips), 3)
        self.assertEqual(clips[1].aspect_mode, "6K 2.40:1 CinemaScope")

        fcpxml_text = pb.export_fcpxml(clips, project_name="Project_a7CII_Reel")
        # Must parse cleanly via xml.etree.ElementTree.fromstring with zero DOCTYPE
        self.assertNotIn("<!DOCTYPE", fcpxml_text)
        root = ET.fromstring(fcpxml_text)
        self.assertEqual(root.tag, "fcpxml")
        self.assertEqual(root.attrib.get("version"), "1.10")

        # Verify exact <format> entries for 3840x2560 @ 1001/24000s, 5760x2400 @ 1001/30000s, 3840x2560 @ 1/25s + PAR
        formats = root.findall("./resources/format")
        self.assertEqual(len(formats), 3)
        fmt_tuples = {
            (f.attrib["width"], f.attrib["height"], f.attrib["frameDuration"], f.attrib.get("pixelAspectRatio"))
            for f in formats
        }
        self.assertIn(("3840", "2560", "1001/24000s", "1.50"), fmt_tuples)
        self.assertIn(("5760", "2400", "1001/30000s", "1.50"), fmt_tuples)
        self.assertIn(("3840", "2560", "1/25s", "1.50"), fmt_tuples)

        # Verify <asset> entries, <spine> <asset-clip> entries, and <marker> scene/take/lens/lut annotations
        assets = root.findall("./resources/asset")
        self.assertEqual(len(assets), 3)
        for a in assets:
            self.assertIn("start", a.attrib)
            rep = a.find("media-rep")
            self.assertIsNotNone(rep)
            assert rep is not None
            self.assertTrue(rep.attrib["src"].startswith("file:///PRIVATE/M4ROOT/CLIP/"))

        spine_clips = root.findall("./library/event/project/sequence/spine/asset-clip")
        self.assertEqual(len(spine_clips), 3)
        markers = [sc.find("marker") for sc in spine_clips]
        self.assertTrue(all(m is not None for m in markers))
        m0_val = markers[0].attrib["value"]  # type: ignore[union-attr]
        self.assertIn("Scene 04", m0_val)
        self.assertIn("Take 02", m0_val)
        self.assertIn("FE 35mm F1.4 GM", m0_val)
        self.assertIn("Kodak_2383_Neutral", m0_val)

        m1_val = markers[1].attrib["value"]  # type: ignore[union-attr]
        self.assertIn("Scene 07", m1_val)
        self.assertIn("Take 03", m1_val)
        self.assertIn("FE 50mm F1.4 GM", m1_val)
        self.assertIn("Kodak_2383_D65", m1_val)

        # Strict 0 PII / 0 serial number leak check (build path tokens dynamically)
        win_home_tok = "C:\\" + "Users"
        mac_home_tok = "/" + "Users/"
        for forbidden in ("999888777", "SECRET_SN_12345", "1234567", win_home_tok, mac_home_tok):
            self.assertNotIn(forbidden, fcpxml_text)

    def test_security_unc_symlink_dropframe_edl_alnum_slate_and_csv_formula(self) -> None:
        from unittest import mock

        # 1. Reject UNC/device paths & symlinks/junctions BEFORE .resolve()
        for bad in (r"\\server\share\card", "//server/share", r"\\?\C:\card", "/tmp/bad\x07card"):
            with self.assertRaises(ValueError):
                pb.validate_sd_root(bad)
        with tempfile.TemporaryDirectory() as td:
            with mock.patch.object(pb, "_is_symlink_or_junction", return_value=True):
                with self.assertRaises(ValueError):
                    pb.validate_sd_root(td)

        # 2. Alphanumeric roll/scene/take + formula payload in comments/lens
        alnum_slate = dict(
            SAMPLE_SLATE_C0001,
            clip="C0020",
            roll="B007",
            scene="14A",
            take="3B",
            fps="29.97",
            tc="01:00:00;00",
            lens_model="=CMD|' /C calc'!A0",
            comments="+SUM(1,2) | @evil | -1+1",
        )
        parsed_alnum = pb.parse_slate_json_text(json.dumps(alnum_slate), "C0020_SLATE.JSON")
        clips = pb.merge_clip_records([parsed_alnum], [])
        self.assertEqual(len(clips), 1)
        self.assertEqual(clips[0].reel, "B007")
        self.assertEqual(clips[0].scene, "14A")
        self.assertEqual(clips[0].take, "3B")
        self.assertTrue(clips[0].drop_frame)

        # 3. Drop-frame EDL with default NDF record_start_tc='01:00:00:00' MUST NOT crash!
        edl = pb.export_cmx3600_edl(clips, record_start_tc="01:00:00:00")
        self.assertIn("FCM: DROP FRAME", edl)
        self.assertIn("01:00:00;00", edl)

        # 4. CSV formula neutralization prefixes dangerous cells with single quote
        csv_txt = pb.export_resolve_csv(clips)
        rows = list(csv.DictReader(io.StringIO(csv_txt)))
        self.assertEqual(len(rows), 1)
        self.assertTrue(rows[0]["Lens Model"].startswith("'="))
        self.assertTrue(rows[0]["Comments"].startswith("'"))


    def test_wave54_clip_flags_csv_and_selects_only_all_exporters(self) -> None:
        import xml.etree.ElementTree as ET

        flags_csv = (
            "clip_name,rating,smpte_tc,scene,take,utc_epoch\n"
            "C0001.MP4,NG,01:02:03:04,04,02,1798765400\n"
            "C0001.MP4,KEEP,01:02:03:04,04,02,1798765410\n"
            "C0002.MP4,OK,00:01:00;02,04,03,1798765420\n"
            "C0003.MP4,NG,01:05:00:00,04,04,1798765430\n"
            "TAKE_0099,KEEP,01:06:00:00,05,01,1798765440\n"
        )
        parsed = pb.parse_clip_flags_csv_text(flags_csv)
        # Chronologically later row wins on re-flag (C0001: NG -> KEEP)
        self.assertEqual(parsed["C0001"]["rating"], "KEEP")
        self.assertEqual(parsed["C0002"]["rating"], "OK")
        self.assertEqual(parsed["C0003"]["rating"], "NG")
        self.assertEqual(parsed["TAKE_0099"]["rating"], "KEEP")

        with tempfile.TemporaryDirectory() as td_s:
            sd = Path(td_s)
            slate_dir = sd / "PRIVATE" / "CINEMALAB"
            clip_dir = sd / "PRIVATE" / "M4ROOT" / "CLIP"
            slate_dir.mkdir(parents=True)
            clip_dir.mkdir(parents=True)

            (slate_dir / "CLIP_FLAGS.CSV").write_text(flags_csv, encoding="utf-8", newline="\n")
            (slate_dir / "C0001_SLATE.JSON").write_text(json.dumps(SAMPLE_SLATE_C0001), encoding="utf-8")
            (clip_dir / "C0001M01.XML").write_text(SAMPLE_M01_XML_OG_GYRO, encoding="utf-8")
            (clip_dir / "C0002M01.XML").write_text(SAMPLE_M01_XML_NO_GYRO_ACTIVE, encoding="utf-8")
            (slate_dir / "C0003_SLATE.JSON").write_text(
                json.dumps(dict(SAMPLE_SLATE_C0001, clip="C0003", scene=4, take=4, tc="01:05:00:00")),
                encoding="utf-8",
            )
            (slate_dir / "C0004_SLATE.JSON").write_text(
                json.dumps(dict(SAMPLE_SLATE_C0001, clip="C0004", scene=4, take=5, tc="01:06:00:00")),
                encoding="utf-8",
            )

            all_clips, warnings = pb.scan_sd_card(sd, selects_only=False)
            self.assertEqual(warnings, [])
            self.assertEqual([c.clip_stem for c in all_clips], ["C0001", "C0002", "C0003", "C0004"])
            self.assertEqual([c.rating for c in all_clips], ["KEEP", "OK", "NG", ""])
            # Scene/take filled from CLIP_FLAGS.CSV for XML-only C0002
            self.assertEqual((all_clips[1].scene, all_clips[1].take), ("04", "03"))

            # selects_only=True at scan level keeps KEEP + OK and skips NG + unflagged
            sel_clips, _ = pb.scan_sd_card(sd, selects_only=True)
            self.assertEqual([c.clip_stem for c in sel_clips], ["C0001", "C0002"])
            self.assertEqual([c.rating for c in sel_clips], ["KEEP", "OK"])

            # Selects-only filtering across Resolve CSV, Avid ALE, CMX 3600 EDL, Apple FCPXML, and Gyroflow
            csv_sel = pb.export_resolve_csv(all_clips, selects_only=True)
            csv_rows = list(csv.DictReader(io.StringIO(csv_sel)))
            self.assertEqual([r["Clip Name"] for r in csv_rows], ["C0001", "C0002"])
            self.assertEqual([r["Rating"] for r in csv_rows], ["KEEP", "OK"])
            self.assertNotIn("C0003", csv_sel)

            ale_sel = pb.export_avid_ale(all_clips, selects_only=True)
            self.assertIn("Rating", ale_sel)
            self.assertIn("C0001.MP4", ale_sel)
            self.assertIn("C0002.MP4", ale_sel)
            self.assertNotIn("C0003.MP4", ale_sel)
            self.assertNotIn("C0004.MP4", ale_sel)

            edl_sel = pb.export_cmx3600_edl(all_clips, selects_only=True)
            self.assertIn("FROM CLIP NAME: C0001.MP4", edl_sel)
            self.assertIn("RATING KEEP", edl_sel)
            self.assertIn("FROM CLIP NAME: C0002.MP4", edl_sel)
            self.assertIn("RATING OK", edl_sel)
            self.assertNotIn("C0003.MP4", edl_sel)
            self.assertNotIn("C0004.MP4", edl_sel)

            fcp_sel = pb.export_fcpxml(all_clips, selects_only=True)
            root = ET.fromstring(fcp_sel)
            spine_names = [el.attrib["name"] for el in root.findall("./library/event/project/sequence/spine/asset-clip")]
            self.assertEqual(spine_names, ["C0001", "C0002"])
            md_ratings = [el.attrib["value"] for el in root.findall(".//md[@key='com.projecta7cii.rating']")]
            self.assertEqual(md_ratings, ["KEEP", "OK"])

            gf_sel = pb.build_gyroflow_report(all_clips, selects_only=True)
            self.assertEqual(gf_sel["summary"]["total_clips"], 2)
            self.assertTrue(gf_sel["summary"]["selects_only"])

            # CLI --selects-only end-to-end
            out_sel = sd / "exports_selects"
            rc = pb.main(["--sd-root", str(sd), "--out-dir", str(out_sel), "--title", "SEL", "--selects-only"])
            self.assertEqual(rc, 0)
            self.assertNotIn("C0003", (out_sel / "SEL_resolve.csv").read_text(encoding="utf-8"))
            self.assertIn("C0001", (out_sel / "SEL.fcpxml").read_text(encoding="utf-8"))

        # Uploaded browser dropzone + Studio Hub post_bridge_api selects_only
        try:
            import post_bridge_api as pba  # noqa: E402
        except ImportError:
            return
        st_demo_all, demo_all = pba.demo_payload(selects_only=False)
        self.assertEqual(st_demo_all, 200)
        self.assertEqual(demo_all["summary"]["total_clips"], 3)
        self.assertEqual(demo_all["summary"]["selects_count"], 2)
        self.assertEqual(demo_all["summary"]["ng_count"], 1)
        st_demo_sel, demo_sel = pba.demo_payload(fmt="csv", selects_only=True)
        self.assertEqual(st_demo_sel, 200)
        self.assertEqual(demo_sel["clip_count"], 2)
        self.assertTrue(demo_sel["selects_only"])
        self.assertNotIn("C0003", demo_sel["content"])
        st_bad, _ = pba.export_payload({"files": [], "format": "csv", "selects_only": "yes"})
        self.assertEqual(st_bad, 400)


if __name__ == "__main__":
    unittest.main(verbosity=2)
