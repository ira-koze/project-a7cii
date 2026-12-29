#!/usr/bin/env python3
"""Comprehensive pure-stdlib unit tests for `tools/clean_media_organizer.py`."""
from __future__ import annotations

import hashlib
import io
import json
import os
import struct
import sys
import tempfile
import unittest
from contextlib import redirect_stdout
from pathlib import Path

_TOOLS_DIR = Path(__file__).resolve().parent.parent
if str(_TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(_TOOLS_DIR))

import clean_media_organizer as cmo  # noqa: E402


def _make_jpeg_with_exif_date(date_str: str, payload_tag: bytes = b"IMG") -> bytes:
    """Build a minimal valid JPEG with APP1 TIFF EXIF DateTimeOriginal (0x9003) for stdlib date tests."""
    # Little-endian TIFF: header(8) + IFD0(2 + 1*12 + 4 = 18) + ExifIFD(2 + 1*12 + 4 = 18) + ASCII date(20)
    date_bytes = (date_str + " 14:22:05\x00").encode("ascii")
    assert len(date_bytes) == 20
    ifd0_off = 8
    exif_ifd_off = 26
    date_val_off = 44
    tiff = bytearray()
    tiff += b"II" + struct.pack("<HI", 42, ifd0_off)
    # IFD0: 1 entry -> ExifIFDPointer (0x8769), LONG(4), count=1, value=exif_ifd_off
    tiff += struct.pack("<H", 1)
    tiff += struct.pack("<HHII", 0x8769, 4, 1, exif_ifd_off)
    tiff += struct.pack("<I", 0)
    assert len(tiff) == exif_ifd_off
    # ExifIFD: 1 entry -> DateTimeOriginal (0x9003), ASCII(2), count=20, offset=date_val_off
    tiff += struct.pack("<H", 1)
    tiff += struct.pack("<HHII", 0x9003, 2, 20, date_val_off)
    tiff += struct.pack("<I", 0)
    assert len(tiff) == date_val_off
    tiff += date_bytes

    app1_body = b"Exif\x00\x00" + bytes(tiff)
    app1 = b"\xff\xe1" + struct.pack(">H", len(app1_body) + 2) + app1_body
    return b"\xff\xd8" + app1 + b"\xff\xfe\x00\x05" + payload_tag[:3].ljust(3, b"X") + b"\xff\xd9"


def _make_sony_xml(creation_iso: str) -> bytes:
    return (
        '<?xml version="1.0" encoding="UTF-8"?>\n'
        '<NonRealTimeMeta xmlns="urn:schemas-professionalDisc:nonRealTimeMeta:ver.2.20">\n'
        f'  <CreationDate value="{creation_iso}T18:30:00-05:00"/>\n'
        '  <AcquisitionRecord><Group name="CameraUnitMetadataSet"/></AcquisitionRecord>\n'
        "</NonRealTimeMeta>\n"
    ).encode("utf-8")


def _snapshot_tree(root: Path) -> dict[str, tuple[int, str]]:
    snap: dict[str, tuple[int, str]] = {}
    for p in sorted(root.rglob("*")):
        if p.is_file():
            rel = p.relative_to(root).as_posix()
            raw = p.read_bytes()
            snap[rel] = (len(raw), hashlib.sha256(raw).hexdigest())
    return snap


def _build_mock_sony_sd(sd: Path) -> None:
    """Populate a realistic Sony a7C II + Cinema Lab SD card tree."""
    # Standard DCF stills (JPEG + ARW + HEIF)
    d100 = sd / "DCIM" / "100MSDCF"
    d100.mkdir(parents=True)
    (d100 / "DSC00001.JPG").write_bytes(_make_jpeg_with_exif_date("2026:12:20", b"J01"))
    (d100 / "DSC00001.ARW").write_bytes(b"SONY_ARW_RAW_0001" * 16)
    (d100 / "DSC00002.HIF").write_bytes(b"SONY_HEIF_10BIT_0002" * 8)

    # Side-by-side Clean Copy backup (stills_fx_c2_v1)
    d101 = sd / "DCIM" / "101CLEAN"
    d101.mkdir(parents=True)
    (d101 / "CLN00001.JPG").write_bytes(_make_jpeg_with_exif_date("2026:12:20", b"CLN"))

    # Pure-RAW lossless stills (103RAWN)
    d103 = sd / "DCIM" / "103RAWN"
    d103.mkdir(parents=True)
    (d103 / "RWN00001.DNG").write_bytes(b"RAWN_LOSSLESS_DNG" * 12)

    # CinemaDNG 1.4 sequence (104CDNG/C0001/)
    d104 = sd / "DCIM" / "104CDNG" / "C0001"
    d104.mkdir(parents=True)
    (d104 / "C0001_000000.DNG").write_bytes(b"CDNG_FRAME_0" * 10)
    (d104 / "C0001_000001.DNG").write_bytes(b"CDNG_FRAME_1" * 10)

    # Ultra HDR Gain-Map JPEG (105UHDR)
    d105 = sd / "DCIM" / "105UHDR"
    d105.mkdir(parents=True)
    (d105 / "UHD00001.JPG").write_bytes(_make_jpeg_with_exif_date("2026:12:21", b"HDR"))

    # Sony Video maze: PRIVATE/M4ROOT/CLIP + Gyroflow XML + SUB proxies + system DB files
    clip = sd / "PRIVATE" / "M4ROOT" / "CLIP"
    sub = sd / "PRIVATE" / "M4ROOT" / "SUB"
    thmb = sd / "PRIVATE" / "M4ROOT" / "THMBNL"
    clip.mkdir(parents=True)
    sub.mkdir(parents=True)
    thmb.mkdir(parents=True)
    (clip / "C0001.MP4").write_bytes(b"XAVC_S_4K_OPENGATE_CLIP_1" * 32)
    (clip / "C0001M01.XML").write_bytes(_make_sony_xml("2026-12-22"))
    (clip / "C0002_S03.MP4").write_bytes(b"INLINE_PROXY_CLIP_2" * 8)
    (sub / "C0001S03.MP4").write_bytes(b"SUB_PROXY_CLIP_1" * 8)
    (sd / "PRIVATE" / "M4ROOT" / "MEDIAPRO.XML").write_bytes(b"<MediaPro/>")
    (sd / "PRIVATE" / "M4ROOT" / "STATUS.BIN").write_bytes(b"\x00" * 64)
    (sd / "AVF_INFO").mkdir(parents=True)
    (sd / "AVF_INFO" / "AVIN0001.INP").write_bytes(b"SONY_AVINDEX_DO_NOT_TOUCH")

    # Cinema Lab digital slate & thermal logs
    clab = sd / "PRIVATE" / "CINEMALAB"
    clab.mkdir(parents=True)
    (clab / "THERMAL_LOG.CSV").write_bytes(b"ts,temp_c\n0,38.5\n")
    (clab / "SLATE_LOG.ALE").write_bytes(b"Heading\nFIELD_DELIM\tTABS\n")
    (clab / "PROFILE.JSON").write_bytes(b'{"schema_version": 1}\n')


class TestCleanMediaOrganizer(unittest.TestCase):
    def test_full_organize_read_only_invariance_and_xml_pairing(self) -> None:
        with tempfile.TemporaryDirectory() as td_s:
            td = Path(td_s)
            sd = td / "SONY_SD"
            dst = td / "CLEAN_OUT"
            _build_mock_sony_sd(sd)
            before_sd = _snapshot_tree(sd)

            res = cmo.organize_sony_sd_card(sd, dst, mode="copy", verify_sha256=True)
            self.assertEqual(res.errors, [])
            self.assertEqual(res.copied_files, 15)
            self.assertEqual(res.skipped_duplicates, 0)
            self.assertEqual(res.paired_xml_sidecars, 1)

            # Verify every clean human folder!
            self.assertTrue((dst / "Photos" / "JPEG" / "DSC00001.JPG").is_file())
            self.assertTrue((dst / "Photos" / "JPEG" / "DSC00002.HIF").is_file())
            self.assertTrue((dst / "Photos" / "RAW" / "DSC00001.ARW").is_file())
            self.assertTrue((dst / "Photos" / "RAW" / "RWN00001.DNG").is_file())
            self.assertTrue((dst / "Photos" / "Clean_Originals" / "CLN00001.JPG").is_file())
            self.assertTrue((dst / "Photos" / "UltraHDR" / "UHD00001.JPG").is_file())
            self.assertTrue((dst / "Videos" / "C0001.MP4").is_file())
            self.assertTrue((dst / "Videos" / "C0001M01.XML").is_file())
            self.assertTrue((dst / "Videos" / "Proxies" / "C0001S03.MP4").is_file())
            self.assertTrue((dst / "Videos" / "Proxies" / "C0002_S03.MP4").is_file())
            self.assertTrue((dst / "CinemaDNG" / "C0001" / "C0001_000000.DNG").is_file())
            self.assertTrue((dst / "CinemaDNG" / "C0001" / "C0001_000001.DNG").is_file())
            self.assertTrue((dst / "Slate_Logs" / "THERMAL_LOG.CSV").is_file())
            self.assertTrue((dst / "Slate_Logs" / "SLATE_LOG.ALE").is_file())
            self.assertTrue((dst / "Slate_Logs" / "PROFILE.JSON").is_file())

            # Sony system DB files MUST NOT leak into clean export!
            self.assertFalse((dst / "Videos" / "MEDIAPRO.XML").exists())
            self.assertFalse((dst / "Videos" / "STATUS.BIN").exists())

            # Source SD card MUST BE 100% UNCHANGED byte-for-byte!
            after_sd = _snapshot_tree(sd)
            self.assertEqual(before_sd, after_sd)

            # Re-running incremental offload skips ALL 14 duplicates cleanly!
            res2 = cmo.organize_sony_sd_card(sd, dst, mode="copy", verify_sha256=True)
            self.assertEqual(res2.errors, [])
            self.assertEqual(res2.copied_files, 0)
            self.assertEqual(res2.skipped_duplicates, 15)

    def test_collision_safety_never_overwrites_different_file(self) -> None:
        with tempfile.TemporaryDirectory() as td_s:
            td = Path(td_s)
            sd1 = td / "SD_CARD_A"
            sd2 = td / "SD_CARD_B"
            dst = td / "OUT"
            (sd1 / "DCIM" / "100MSDCF").mkdir(parents=True)
            (sd2 / "DCIM" / "100MSDCF").mkdir(parents=True)
            b1 = _make_jpeg_with_exif_date("2026:12:20", b"AAA")
            b2 = _make_jpeg_with_exif_date("2026:12:20", b"BBB")
            (sd1 / "DCIM" / "100MSDCF" / "DSC00001.JPG").write_bytes(b1)
            (sd2 / "DCIM" / "100MSDCF" / "DSC00001.JPG").write_bytes(b2)

            r1 = cmo.organize_sony_sd_card(sd1, dst)
            r2 = cmo.organize_sony_sd_card(sd2, dst)
            self.assertEqual(r1.copied_files, 1)
            self.assertEqual(r2.copied_files, 1)
            self.assertEqual(r2.renamed_collisions, 1)

            sha2 = hashlib.sha256(b2).hexdigest()[:8]
            self.assertEqual((dst / "Photos" / "JPEG" / "DSC00001.JPG").read_bytes(), b1)
            self.assertEqual((dst / "Photos" / "JPEG" / f"DSC00001_{sha2}.JPG").read_bytes(), b2)

            # Re-running SD_CARD_B skips the suffixed duplicate too!
            r2_again = cmo.organize_sony_sd_card(sd2, dst)
            self.assertEqual(r2_again.copied_files, 0)
            self.assertEqual(r2_again.skipped_duplicates, 1)

    def test_group_by_date_uses_exif_and_sony_xml_dates(self) -> None:
        with tempfile.TemporaryDirectory() as td_s:
            td = Path(td_s)
            sd = td / "SD"
            dst = td / "BY_DATE"
            _build_mock_sony_sd(sd)

            res = cmo.organize_sony_sd_card(sd, dst, group_by_date=True)
            self.assertEqual(res.errors, [])
            # EXIF DateTimeOriginal 2026-12-20 on DSC00001.JPG & 2026-12-21 on UHD00001.JPG
            self.assertTrue((dst / "Photos" / "JPEG" / "2026-12-20" / "DSC00001.JPG").is_file())
            self.assertTrue((dst / "Photos" / "UltraHDR" / "2026-12-21" / "UHD00001.JPG").is_file())
            # Video C0001.MP4 inherits companion C0001M01.XML CreationDate 2026-12-22 so both stay paired!
            self.assertTrue((dst / "Videos" / "2026-12-22" / "C0001.MP4").is_file())
            self.assertTrue((dst / "Videos" / "2026-12-22" / "C0001M01.XML").is_file())

    def test_dry_run_hardlink_skip_flags_and_inside_source_guard(self) -> None:
        with tempfile.TemporaryDirectory() as td_s:
            td = Path(td_s)
            sd = td / "SD"
            _build_mock_sony_sd(sd)

            # Reject destination inside source SD card!
            with self.assertRaises(ValueError):
                cmo.organize_sony_sd_card(sd, sd / "Photos_Inside")

            # Dry run writes zero files
            dry_dst = td / "DRY"
            rdry = cmo.organize_sony_sd_card(sd, dry_dst, dry_run=True, include_proxies=False, include_logs=False)
            self.assertFalse(dry_dst.exists())
            self.assertEqual(rdry.copied_files, 0)
            self.assertNotIn("Videos/Proxies", rdry.category_counts)
            self.assertNotIn("Slate_Logs", rdry.category_counts)

            # Hardlink mode (zero extra disk bytes on same volume!)
            hl_dst = td / "HL"
            rhl = cmo.organize_sony_sd_card(sd, hl_dst, mode="hardlink")
            self.assertEqual(rhl.errors, [])
            self.assertEqual(rhl.linked_files, 15)
            self.assertTrue(
                os.path.samefile(sd / "DCIM" / "100MSDCF" / "DSC00001.JPG", hl_dst / "Photos" / "JPEG" / "DSC00001.JPG")
            )

    def test_cli_json_summary(self) -> None:
        with tempfile.TemporaryDirectory() as td_s:
            td = Path(td_s)
            sd = td / "SD"
            dst = td / "OUT"
            _build_mock_sony_sd(sd)

            buf = io.StringIO()
            with redirect_stdout(buf):
                rc = cmo.main(["--source", str(sd), "--dest", str(dst), "--group-by-date", "--json"])
            self.assertEqual(rc, 0)
            payload = json.loads(buf.getvalue())
            self.assertTrue(payload["ok"])
            self.assertEqual(payload["copied_files"], 15)
            self.assertEqual(payload["paired_xml_sidecars"], 1)
            self.assertIn("Photos/JPEG", payload["category_counts"])
            self.assertIn("Videos", payload["category_counts"])

    def test_xml_dtd_and_size_cap_and_symlink_containment(self) -> None:
        from unittest import mock

        with tempfile.TemporaryDirectory() as td_s:
            td = Path(td_s)
            xxe_xml = td / "xxe.xml"
            xxe_xml.write_text(
                '<?xml version="1.0"?><!DOCTYPE foo [<!ENTITY xxe "boom">]>'
                '<NonRealTimeMeta><CreationDate value="2026-12-22T00:00:00Z"/></NonRealTimeMeta>',
                encoding="utf-8",
            )
            self.assertIsNone(cmo._extract_sony_xml_date(xxe_xml))

            big_xml = td / "big.xml"
            big_xml.write_bytes(b"<NonRealTimeMeta>" + (b"A" * (cmo.MAX_XML_BYTES + 64)) + b"</NonRealTimeMeta>")
            self.assertIsNone(cmo._extract_sony_xml_date(big_xml))

            sd = td / "SD"
            dst = td / "OUT"
            _build_mock_sony_sd(sd)
            orig_sym = cmo._is_symlink_or_junction
            with mock.patch.object(cmo, "_is_symlink_or_junction", side_effect=lambda p: p.name == "DSC00001.JPG" or orig_sym(p)):
                items, _ = cmo.scan_sony_sd_card(sd)
            self.assertNotIn("DSC00001.JPG", [it.dest_name for it in items])

            with mock.patch.object(cmo, "_is_symlink_or_junction", side_effect=lambda p: p.name == "Photos" or orig_sym(p)):
                res = cmo.organize_sony_sd_card(sd, dst)
            self.assertTrue(any("symlink" in e.lower() for e in res.errors), msg=res.errors)
            self.assertFalse((dst / "Photos" / "JPEG" / "DSC00001.JPG").exists())


if __name__ == "__main__":
    unittest.main()
