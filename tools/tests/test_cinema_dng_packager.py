#!/usr/bin/env python3
"""
test_cinema_dng_packager.py — Comprehensive Unit & Security Test Suite for
                              `cinema_dng_packager.py` (Wave 29 Track 3 Part C).

Zero external dependencies (pure Python 3.10+ unittest stdlib).
"""
from __future__ import annotations

import csv
import io
import json
import os
from pathlib import Path
import struct
import sys
import tempfile
import unittest

sys.dont_write_bytecode = True

TOOLS_DIR = Path(__file__).resolve().parents[1]
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import cinema_dng_packager as cdp  # noqa: E402


def _make_synthetic_sony_arw(
    width: int,
    height: int,
    pixels: list[int],
    *,
    use_subifd: bool = True,
    multi_strip: int = 1,
    compression: int = 1,
    photometric: int = 32803,
    bps: int = 16,
    black_level: int = 512,
    white_level: int = 16383,
    include_exif_serial: bool = False,
) -> bytes:
    """Construct a realistic Sony ILCE-7CM2 little-endian TIFF/SubIFD `.ARW` binary in memory."""
    assert len(pixels) == width * height
    pixel_bytes = struct.pack(f"<{len(pixels)}H", *pixels)

    if multi_strip > 1:
        assert height % multi_strip == 0
        rows_per_strip = height // multi_strip
        strip_size = width * rows_per_strip * 2
        strip_chunks = [
            pixel_bytes[i * strip_size : (i + 1) * strip_size]
            for i in range(multi_strip)
        ]
    else:
        rows_per_strip = height
        strip_chunks = [pixel_bytes]

    # Build layout:
    #   [0..8)      TIFF header
    #   IFD0 -> optional SubIFD + optional EXIF IFD -> extra payloads -> pixel strips
    buf = bytearray()
    buf.extend(b"II")
    buf.extend(struct.pack("<HI", 42, 8))

    def _emit_ifd(entries: list[tuple[int, int, int, bytes | int]], base_off: int) -> tuple[bytes, int]:
        entries_sorted = sorted(entries, key=lambda e: e[0])
        nent = len(entries_sorted)
        ifd_len = 2 + nent * 12 + 4
        extra_start = base_off + ifd_len
        extra = bytearray()
        body = bytearray()
        body.extend(struct.pack("<H", nent))
        for tag, typ, cnt, val in entries_sorted:
            if isinstance(val, int):
                body.extend(struct.pack("<HHII", tag, typ, cnt, val & 0xFFFFFFFF))
            else:
                if len(val) <= 4:
                    body.extend(struct.pack("<HHI", tag, typ, cnt))
                    body.extend(val.ljust(4, b"\x00"))
                else:
                    while (extra_start + len(extra)) & 3:
                        extra.append(0)
                    voff = extra_start + len(extra)
                    extra.extend(val)
                    body.extend(struct.pack("<HHII", tag, typ, cnt, voff))
        body.extend(struct.pack("<I", 0))
        body.extend(extra)
        while (base_off + len(body)) & 3:
            body.append(0)
        return bytes(body), base_off + len(body)

    make_b = b"Sony\x00"
    model_b = b"ILCE-7CM2\x00"
    neut_b = struct.pack("<IIIIII", 4300, 10000, 10000, 10000, 6200, 10000)

    def _build_cfa_entries(strip_offs: list[int], strip_cnts: list[int]) -> list[tuple[int, int, int, bytes | int]]:
        off_val: bytes | int = strip_offs[0] if len(strip_offs) == 1 else struct.pack(f"<{len(strip_offs)}I", *strip_offs)
        cnt_val: bytes | int = strip_cnts[0] if len(strip_cnts) == 1 else struct.pack(f"<{len(strip_cnts)}I", *strip_cnts)
        entries: list[tuple[int, int, int, bytes | int]] = [
            (254, 4, 1, 0),
            (256, 4, 1, width),
            (257, 4, 1, height),
            (258, 3, 1, bps),
            (259, 3, 1, compression),
            (262, 3, 1, photometric),
            (273, 4, len(strip_offs), off_val),
            (277, 3, 1, 1),
            (278, 4, 1, rows_per_strip),
            (279, 4, len(strip_cnts), cnt_val),
            (33421, 3, 2, struct.pack("<HH", 2, 2)),
            (33422, 1, 4, bytes((0, 1, 1, 2))),
            (50714, 4, 1, black_level),
            (50717, 4, 1, white_level),
            (50728, 5, 3, neut_b),
        ]
        if not use_subifd:
            entries.extend([
                (271, 2, len(make_b), make_b),
                (272, 2, len(model_b), model_b),
            ])
        return entries

    # Two-pass layout so offsets are exact
    if not use_subifd:
        dummy_offs = [0x1000 + i * 16 for i in range(len(strip_chunks))]
        dummy_cnts = [len(c) for c in strip_chunks]
        ifd_probe, pix_base = _emit_ifd(_build_cfa_entries(dummy_offs, dummy_cnts), 8)
        pix_base = (pix_base + 15) & ~15
        real_offs = []
        cur = pix_base
        for c in strip_chunks:
            real_offs.append(cur)
            cur += len(c)
        ifd_real, end_ifd = _emit_ifd(_build_cfa_entries(real_offs, dummy_cnts), 8)
        buf.extend(ifd_real)
        buf.extend(b"\x00" * (pix_base - len(buf)))
        for c in strip_chunks:
            buf.extend(c)
        return bytes(buf)

    # SubIFD layout: IFD0 has Make, Model, dummy preview Photometric=2, SubIFD pointer, optional ExifIFD
    exif_entries: list[tuple[int, int, int, bytes | int]] = []
    if include_exif_serial:
        lens_b = b"FE 35mm F1.4 GM\x00"
        body_sn = b"PERSONAL-BODY-SN-987654\x00"
        lens_sn = b"PERSONAL-LENS-SN-123456\x00"
        exif_entries = [
            (33434, 5, 1, struct.pack("<II", 1, 48)),        # ExposureTime 1/48
            (33437, 5, 1, struct.pack("<II", 14, 10)),       # FNumber f/1.4
            (34855, 3, 1, 800),                              # ISO 800
            (37386, 5, 1, struct.pack("<II", 35, 1)),        # FocalLength 35mm
            (42033, 2, len(body_sn), body_sn),               # BodySerialNumber (MUST BE IGNORED!)
            (42036, 2, len(lens_b), lens_b),                 # LensModel
            (42037, 2, len(lens_sn), lens_sn),               # LensSerialNumber (MUST BE IGNORED!)
        ]

    ifd0_stub: list[tuple[int, int, int, bytes | int]] = [
        (254, 4, 1, 1),          # Reduced-res preview in IFD0
        (262, 3, 1, 2),          # RGB preview
        (271, 2, len(make_b), make_b),
        (272, 2, len(model_b), model_b),
        (330, 4, 1, 0),          # SubIFD offset (patched)
    ]
    if include_exif_serial:
        ifd0_stub.append((34665, 4, 1, 0))

    _, subifd_off = _emit_ifd(ifd0_stub, 8)
    dummy_offs = [0x2000 + i * 16 for i in range(len(strip_chunks))]
    dummy_cnts = [len(c) for c in strip_chunks]
    _, after_sub = _emit_ifd(_build_cfa_entries(dummy_offs, dummy_cnts), subifd_off)

    exif_off = 0
    pix_base = after_sub
    if include_exif_serial:
        exif_off = after_sub
        _, pix_base = _emit_ifd(exif_entries, exif_off)

    pix_base = (pix_base + 15) & ~15
    real_offs = []
    cur = pix_base
    for c in strip_chunks:
        real_offs.append(cur)
        cur += len(c)

    ifd0_real = [
        (254, 4, 1, 1),
        (262, 3, 1, 2),
        (271, 2, len(make_b), make_b),
        (272, 2, len(model_b), model_b),
        (330, 4, 1, subifd_off),
    ]
    if include_exif_serial:
        ifd0_real.append((34665, 4, 1, exif_off))

    b_ifd0, off1 = _emit_ifd(ifd0_real, 8)
    assert off1 == subifd_off
    b_sub, off2 = _emit_ifd(_build_cfa_entries(real_offs, dummy_cnts), subifd_off)
    assert off2 == after_sub

    buf.extend(b_ifd0)
    buf.extend(b_sub)
    if include_exif_serial:
        b_exif, off3 = _emit_ifd(exif_entries, exif_off)
        buf.extend(b_exif)
        assert len(buf) == off3
    buf.extend(b"\x00" * (pix_base - len(buf)))
    for c in strip_chunks:
        buf.extend(c)
    return bytes(buf)


def _make_pattern_pixels(width: int, height: int, seed: int) -> list[int]:
    return [512 + ((y * 37 + x * 13 + seed * 101) % 14000) for y in range(height) for x in range(width)]


class TestSmpteTimecodeEngine(unittest.TestCase):
    def test_rollover_24_and_25_and_24h_wrap(self) -> None:
        self.assertEqual(cdp.frames_to_tc(23, 24), "00:00:00:23")
        self.assertEqual(cdp.frames_to_tc(24, 24), "00:00:01:00")
        self.assertEqual(cdp.frames_to_tc(24 * 60 - 1, 24), "00:00:59:23")
        self.assertEqual(cdp.frames_to_tc(24 * 60, 24), "00:01:00:00")
        self.assertEqual(cdp.frames_to_tc(25 * 60 - 1, 25), "00:00:59:24")
        self.assertEqual(cdp.frames_to_tc(25 * 60, 25), "00:01:00:00")
        # 24-hour wrap
        f_day_24 = 24 * 3600 * 24
        self.assertEqual(cdp.frames_to_tc(f_day_24 - 1, 24), "23:59:59:23")
        self.assertEqual(cdp.frames_to_tc(f_day_24, 24), "00:00:00:00")

    def test_bcd_roundtrip_and_invalid_nibbles(self) -> None:
        fidx = cdp.tc_to_frames("12:34:56:19", timebase=24)
        bcd = cdp.frames_to_smpte_bcd(fidx, timebase=24)
        self.assertEqual(bcd, bytes((0x19, 0x56, 0x34, 0x12, 0, 0, 0, 0)))
        tc_str, df, parts = cdp.decode_smpte_bcd(bcd, timebase=24)
        self.assertEqual(tc_str, "12:34:56:19")
        self.assertFalse(df)
        self.assertEqual(parts, (12, 34, 56, 19))

        # Reject invalid BCD nibble (0x0A) and wrong length
        with self.assertRaises(ValueError):
            cdp.decode_smpte_bcd(bytes((0x0A, 0, 0, 0, 0, 0, 0, 0)), timebase=24)
        with self.assertRaises(ValueError):
            cdp.decode_smpte_bcd(bytes((0, 0, 0, 0)), timebase=24)

    def test_drop_frame_2997_boundaries(self) -> None:
        # Minute 1 drops frames 00 and 01
        f_end_m0 = cdp.tc_to_frames("00:00:59;29", timebase=30, drop_frame=True)
        self.assertEqual(cdp.frames_to_tc(f_end_m0 + 1, timebase=30, drop_frame=True), "00:01:00;02")
        # Minute 10 does NOT drop frames 00 and 01
        f_end_m9 = cdp.tc_to_frames("00:09:59;29", timebase=30, drop_frame=True)
        self.assertEqual(cdp.frames_to_tc(f_end_m9 + 1, timebase=30, drop_frame=True), "00:10:00;00")
        # Dropped frame itself is rejected
        with self.assertRaises(ValueError):
            cdp.tc_to_frames("00:01:00;00", timebase=30, drop_frame=True)


class TestArwParserAndErrors(unittest.TestCase):
    def test_parse_subifd_and_multistrip_lossless(self) -> None:
        w, h = 64, 48
        px = _make_pattern_pixels(w, h, seed=7)
        arw = _make_synthetic_sony_arw(w, h, px, use_subifd=True, multi_strip=4, include_exif_serial=True)
        info = cdp.parse_arw_bytes(arw, "DSC00001.ARW")
        self.assertEqual((info.width, info.height), (w, h))
        self.assertEqual(len(info.strip_offsets), 4)
        self.assertEqual(info.iso, 800)
        self.assertEqual(info.focal_mm, 35)
        self.assertEqual(info.lens_model, "FE 35mm F1.4 GM")
        extracted = list(struct.unpack(f"<{w * h}H", cdp.extract_arw_pixels_bytes(arw, info)))
        self.assertEqual(extracted, px)

    def test_reject_compressed_and_malformed_arws(self) -> None:
        w, h = 32, 32
        px = _make_pattern_pixels(w, h, seed=1)
        # Sony Lossy ARW2 (32767)
        arw_lossy = _make_synthetic_sony_arw(w, h, px, compression=32767)
        with self.assertRaisesRegex(ValueError, "Compression=32767"):
            cdp.parse_arw_bytes(arw_lossy, "lossy.ARW")
        # Sony Lossless JPEG (7)
        arw_ljpeg = _make_synthetic_sony_arw(w, h, px, compression=7)
        with self.assertRaisesRegex(ValueError, "Compression=7"):
            cdp.parse_arw_bytes(arw_ljpeg, "lossless.ARW")
        # Non-CFA RGB image
        arw_rgb = _make_synthetic_sony_arw(w, h, px, photometric=2)
        with self.assertRaisesRegex(ValueError, "no Bayer CFA IFD"):
            cdp.parse_arw_bytes(arw_rgb, "rgb.ARW")
        # Truncated pixel strip
        arw_ok = _make_synthetic_sony_arw(w, h, px)
        with self.assertRaisesRegex(ValueError, "truncated"):
            cdp.parse_arw_bytes(arw_ok[:-64], "trunc.ARW")


class TestPackageAndValidateRoundtrip(unittest.TestCase):
    def test_package_23976_rollover_lossless_and_header_layout(self) -> None:
        w, h = 64, 48
        with tempfile.TemporaryDirectory() as td:
            in_dir = Path(td) / "arw_in"
            out_dir = Path(td) / "cdng_out"
            in_dir.mkdir()
            src_frames: list[list[int]] = []
            for i in range(6):
                px = _make_pattern_pixels(w, h, seed=i + 1)
                src_frames.append(px)
                arw = _make_synthetic_sony_arw(w, h, px, use_subifd=True, multi_strip=2)
                (in_dir / f"DSC000{i + 1:02d}.ARW").write_bytes(arw)

            res = cdp.package_arw_burst(
                input_dir=in_dir,
                output_dir=out_dir,
                clip_id="C0001",
                reel_name="A001_C0001",
                fps="23.976",
                start_tc="00:59:59:22",
            )
            self.assertTrue(res["ok"])
            self.assertEqual(res["frame_count"], 6)
            self.assertEqual(res["start_tc"], "00:59:59:22")
            self.assertEqual(res["end_tc"], "01:00:00:03")
            self.assertEqual(res["end_tc_exclusive"], "01:00:00:04")
            # Header layout matches raw_stack_neon.c (656 B 16-byte aligned for "A001_C0001")
            self.assertEqual(res["frames"][0]["pixel_offset"], 656)

            clip_dir = out_dir / "C0001"
            val = cdp.validate_cinemadng_sequence(clip_dir, expected_frames=6)
            self.assertTrue(val["ok"], f"Unexpected validation errors: {val['errors']}")
            self.assertTrue(val["sidecar_checked"])
            self.assertEqual(
                [f["timecode"] for f in val["frames"]],
                [
                    "00:59:59:22",
                    "00:59:59:23",
                    "01:00:00:00",
                    "01:00:00:01",
                    "01:00:00:02",
                    "01:00:00:03",
                ],
            )

            # Verify bit-for-bit lossless 14-bit pixel fidelity across every single frame
            for i, expected_px in enumerate(src_frames):
                dng_bytes = (clip_dir / f"C0001_{i + 1:06d}.DNG").read_bytes()
                pix_off = res["frames"][i]["pixel_offset"]
                actual_px = list(struct.unpack_from(f"<{w * h}H", dng_bytes, pix_off))
                self.assertEqual(actual_px, expected_px, f"Pixel mismatch on frame {i + 1}")

    def test_package_pal25_and_14bit_clamp(self) -> None:
        w, h = 32, 32
        with tempfile.TemporaryDirectory() as td:
            in_dir = Path(td) / "in"
            out_dir = Path(td) / "out"
            in_dir.mkdir()
            px = _make_pattern_pixels(w, h, seed=3)
            px[0] = 20000  # Exceeds 14-bit max -> must clamp to 16383
            for i in range(3):
                (in_dir / f"A{i + 1}.ARW").write_bytes(_make_synthetic_sony_arw(w, h, px, use_subifd=False))

            res = cdp.package_arw_burst(
                input_dir=in_dir,
                output_dir=out_dir,
                clip_id="C0002",
                fps="25",
                start_tc="00:00:59:24",
            )
            self.assertEqual((res["fps_num"], res["fps_den"]), (25, 1))
            self.assertEqual(res["end_tc"], "00:01:00:01")

            clip_dir = out_dir / "C0002"
            val = cdp.validate_cinemadng_sequence(clip_dir, expected_frames=3)
            self.assertTrue(val["ok"], val["errors"])
            dng0 = (clip_dir / "C0002_000001.DNG").read_bytes()
            first_px, = struct.unpack_from("<H", dng0, res["frames"][0]["pixel_offset"])
            self.assertEqual(first_px, 16383)

    def test_package_drop_frame_2997_sequence(self) -> None:
        w, h = 32, 32
        with tempfile.TemporaryDirectory() as td:
            in_dir = Path(td) / "in"
            out_dir = Path(td) / "out"
            in_dir.mkdir()
            px = _make_pattern_pixels(w, h, seed=9)
            for i in range(4):
                (in_dir / f"F{i + 1:02d}.ARW").write_bytes(_make_synthetic_sony_arw(w, h, px))

            res = cdp.package_arw_burst(
                input_dir=in_dir,
                output_dir=out_dir,
                clip_id="C0003",
                fps="29.97",
                start_tc="00:00:59;28",
                drop_frame=True,
            )
            self.assertTrue(res["drop_frame"])
            val = cdp.validate_cinemadng_sequence(out_dir / "C0003", expected_frames=4)
            self.assertTrue(val["ok"], val["errors"])
            self.assertEqual(
                [f["timecode"] for f in val["frames"]],
                ["00:00:59;28", "00:00:59;29", "00:01:00;02", "00:01:00;03"],
            )

    def test_slate_merge_and_zero_serial_pii_leak(self) -> None:
        w, h = 32, 32
        with tempfile.TemporaryDirectory() as td:
            in_dir = Path(td) / "in"
            out_dir = Path(td) / "out"
            in_dir.mkdir()
            px = _make_pattern_pixels(w, h, seed=2)
            for i in range(2):
                (in_dir / f"DSC0000{i + 1}.ARW").write_bytes(
                    _make_synthetic_sony_arw(w, h, px, use_subifd=True, include_exif_serial=True)
                )

            slate_p = Path(td) / "C0007_SLATE.JSON"
            slate_p.write_text(
                json.dumps({
                    "clip": "C0007",
                    "reel": "B004",
                    "scene": "14A",
                    "shot": "WS",
                    "take": "3",
                    "camera_id": "B",
                    "fps": "23.976",
                    "start_tc": "02:15:00:00",
                    "lens_model": "FE 35mm F1.4 GM",
                    "iso": 800,
                    "wb_k": 5600,
                    "comments": "Hero night exterior",
                    "serialNo": "SECRET-SN-999999",
                    "body_id": "SECRET-BODY-888888",
                    "nested": {"deviceId": "SECRET-DEV-777777"},
                }),
                encoding="utf-8",
            )

            res = cdp.package_arw_burst(
                input_dir=in_dir,
                output_dir=out_dir,
                clip_id="C0007",
                slate_path=slate_p,
            )
            self.assertEqual(res["reel_name"], "B004_C0007")
            self.assertEqual(res["start_tc"], "02:15:00:00")

            clip_dir = out_dir / "C0007"
            edl_text = (clip_dir / "C0007.edl").read_text(encoding="utf-8")
            csv_text = (clip_dir / "C0007_resolve_manifest.csv").read_text(encoding="utf-8")
            sc_text = (clip_dir / "C0007_CDNG.JSON").read_text(encoding="utf-8")

            self.assertIn("TITLE: C0007_CINEMADNG", edl_text)
            self.assertIn("02:15:00:00 02:15:00:02", edl_text)
            self.assertIn("SCENE=14A", edl_text)

            rows = list(csv.DictReader(io.StringIO(csv_text)))
            self.assertEqual(len(rows), 1)
            self.assertEqual(rows[0]["Reel Name"], "B004_C0007")
            self.assertEqual(rows[0]["Scene"], "14A")
            self.assertEqual(rows[0]["Take"], "3")
            self.assertEqual(rows[0]["White Balance"], "5600K")

            # Strict PII/serial redaction check across ALL emitted artifacts (JSON, EDL, CSV, DNG)
            forbidden_tokens = (
                b"SECRET-SN-999999",
                b"SECRET-BODY-888888",
                b"SECRET-DEV-777777",
                b"PERSONAL-BODY-SN-987654",
                b"PERSONAL-LENS-SN-123456",
                b"serialNo",
            )
            for p in clip_dir.iterdir():
                blob = p.read_bytes()
                for tok in forbidden_tokens:
                    self.assertNotIn(tok, blob, f"Forbidden serial token {tok!r} leaked into {p.name}!")


class TestValidatorFailureDetectionAndSecurity(unittest.TestCase):
    def _build_valid_clip(self, root: Path, n_frames: int = 3) -> Path:
        in_dir = root / "in"
        out_dir = root / "out"
        in_dir.mkdir()
        px = _make_pattern_pixels(32, 32, seed=5)
        for i in range(n_frames):
            (in_dir / f"F{i + 1:02d}.ARW").write_bytes(_make_synthetic_sony_arw(32, 32, px))
        cdp.package_arw_burst(input_dir=in_dir, output_dir=out_dir, clip_id="C0001")
        return out_dir / "C0001"

    def test_validator_catches_unsorted_tags(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            clip_dir = self._build_valid_clip(Path(td), n_frames=2)
            p = clip_dir / "C0001_000001.DNG"
            raw = bytearray(p.read_bytes())
            # Swap IFD0 entries 0 and 1 (at offsets 10..22 and 22..34)
            e0 = bytes(raw[10:22])
            e1 = bytes(raw[22:34])
            raw[10:22] = e1
            raw[22:34] = e0
            p.write_bytes(bytes(raw))

            val = cdp.validate_cinemadng_sequence(clip_dir)
            self.assertFalse(val["ok"])
            self.assertTrue(any("NOT strictly ascending" in e for e in val["errors"]))

    def test_validator_catches_timecode_gap(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            clip_dir = self._build_valid_clip(Path(td), n_frames=3)
            # Delete frame 2 -> leaves TC 00:00:00:00 -> 00:00:00:02 gap!
            (clip_dir / "C0001_000002.DNG").unlink()
            val = cdp.validate_cinemadng_sequence(clip_dir)
            self.assertFalse(val["ok"])
            self.assertTrue(any("discontinuity" in e for e in val["errors"]))

    def test_validator_catches_truncated_strip_and_bad_pixel_ceiling(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            clip_dir = self._build_valid_clip(Path(td), n_frames=2)
            p = clip_dir / "C0001_000002.DNG"
            raw = bytearray(p.read_bytes())
            # Corrupt last pixel to 16500 (> 16383)
            struct.pack_into("<H", raw, len(raw) - 2, 16500)
            p.write_bytes(bytes(raw))
            val = cdp.validate_cinemadng_sequence(clip_dir)
            self.assertFalse(val["ok"])
            self.assertTrue(any("exceeds 14-bit ceiling" in e for e in val["errors"]))

            # Now truncate file by 16 bytes
            p.write_bytes(bytes(raw[:-16]))
            val2 = cdp.validate_cinemadng_sequence(clip_dir)
            self.assertFalse(val2["ok"])
            self.assertTrue(any("file size" in e for e in val2["errors"]))

    def test_validator_catches_sidecar_mismatch(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            clip_dir = self._build_valid_clip(Path(td), n_frames=2)
            sc_p = clip_dir / "C0001_CDNG.JSON"
            sc = json.loads(sc_p.read_text(encoding="utf-8"))
            sc["frame_count"] = 99
            sc_p.write_text(json.dumps(sc), encoding="utf-8")
            val = cdp.validate_cinemadng_sequence(clip_dir)
            self.assertFalse(val["ok"])
            self.assertTrue(any("frame_count" in e for e in val["errors"]))

    def test_path_traversal_nul_and_symlink_rejection(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            safe_in = root / "in"
            safe_in.mkdir()
            with self.assertRaisesRegex(ValueError, "Path traversal"):
                cdp.package_arw_burst(input_dir=str(safe_in) + "/../in", output_dir=root / "out")
            with self.assertRaisesRegex(ValueError, "Path traversal"):
                cdp.validate_cinemadng_sequence(str(safe_in) + "/../in")
            with self.assertRaisesRegex(ValueError, "NUL"):
                cdp.validate_existing_dir(str(safe_in) + "\x00bad")

            # Outside-root file check via validate_file_inside_root
            outside_f = root / "outside.ARW"
            outside_f.write_bytes(b"II*\x00")
            with self.assertRaisesRegex(ValueError, "escape rejected"):
                cdp.validate_file_inside_root(outside_f, safe_in.resolve())

            # Test real symlink escape if OS user privilege allows creating symlinks
            sym_path = safe_in / "escape.ARW"
            try:
                os.symlink(outside_f, sym_path)
            except OSError:
                sym_path = None
            if sym_path is not None and sym_path.is_symlink():
                with self.assertRaisesRegex(ValueError, "Symlink escape"):
                    cdp.validate_file_inside_root(sym_path, safe_in.resolve())

    def test_cli_package_and_validate_end_to_end(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            in_dir = root / "in"
            out_dir = root / "out"
            in_dir.mkdir()
            px = _make_pattern_pixels(32, 32, seed=11)
            for i in range(3):
                (in_dir / f"IMG_{i + 1:04d}.ARW").write_bytes(_make_synthetic_sony_arw(32, 32, px))

            pkg_rpt = root / "pkg_report.json"
            val_rpt = root / "val_report.json"

            rc_pkg = cdp.main([
                "package",
                "--input-dir", str(in_dir),
                "--output-dir", str(out_dir),
                "--clip-id", "C0010",
                "--fps", "23.976",
                "--start-tc", "01:00:00:00",
                "--json-report", str(pkg_rpt),
            ])
            self.assertEqual(rc_pkg, 0)
            self.assertTrue(json.loads(pkg_rpt.read_text(encoding="utf-8"))["ok"])

            rc_val = cdp.main([
                "validate",
                "--seq-dir", str(out_dir / "C0010"),
                "--expected-frames", "3",
                "--json-report", str(val_rpt),
            ])
            self.assertEqual(rc_val, 0)
            vdata = json.loads(val_rpt.read_text(encoding="utf-8"))
            self.assertTrue(vdata["ok"])
            self.assertEqual(vdata["start_tc"], "01:00:00:00")
            self.assertEqual(vdata["end_tc"], "01:00:00:02")

            # Missing expected-frames mismatch returns non-zero (1)
            rc_bad = cdp.main([
                "validate",
                "--seq-dir", str(out_dir / "C0010"),
                "--expected-frames", "99",
            ])
            self.assertEqual(rc_bad, 1)

    def test_security_unc_no_premature_mkdir_tiff_tag_types_sidecar_and_csv_formula(self) -> None:
        from unittest import mock

        # 1. UNC / device / control paths rejected BEFORE any OS call
        for bad in (r"\\server\share\in", "//server/share", r"\\?\C:\in", "/tmp/a\x07b"):
            with self.assertRaises(ValueError):
                cdp.validate_existing_dir(bad)
            with self.assertRaises(ValueError):
                cdp.validate_output_dir(bad)

        # 2. Empty input_dir MUST fail BEFORE creating output_dir!
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            empty_in = root / "empty_in"
            empty_in.mkdir()
            uncreated_out = root / "must_not_exist"
            with self.assertRaisesRegex(ValueError, "No .ARW files"):
                cdp.package_arw_burst(input_dir=empty_in, output_dir=uncreated_out)
            self.assertFalse(uncreated_out.exists())

            # 3. Malformed TIFF tag type/count and non-dict sidecar JSON report clean errors (zero crashes!)
            in_dir = root / "in"
            out_dir = root / "out"
            in_dir.mkdir()
            px = _make_pattern_pixels(32, 32, seed=7)
            (in_dir / "IMG_0001.ARW").write_bytes(_make_synthetic_sony_arw(32, 32, px))
            cdp.package_arw_burst(input_dir=in_dir, output_dir=out_dir, clip_id="C0099")
            seq_dir = out_dir / "C0099"
            # Corrupt sidecar to JSON list instead of dict
            (seq_dir / "C0099_CDNG.JSON").write_text("[1, 2, 3]\n", encoding="utf-8")
            val_res = cdp.validate_cinemadng_sequence(seq_dir)
            self.assertFalse(val_res["ok"])
            self.assertTrue(any("object" in e for e in val_res["errors"]), msg=val_res["errors"])

            # Mutate ImageWidth (tag 256) in DNG IFD0 from LONG(4) x1 to ASCII(2) x4 -> must return clean error, not crash!
            dng_p = seq_dir / "C0099_000001.DNG"
            raw = bytearray(dng_p.read_bytes())
            ifd0_off = struct.unpack_from("<I", raw, 4)[0]
            nent = struct.unpack_from("<H", raw, ifd0_off)[0]
            for i in range(nent):
                eoff = ifd0_off + 2 + i * 12
                tag = struct.unpack_from("<H", raw, eoff)[0]
                if tag == 256:
                    struct.pack_into("<HHI", raw, eoff, 256, 2, 4)
                    raw[eoff + 8 : eoff + 12] = b"bad\x00"
            dng_p.write_bytes(bytes(raw))
            tags, errs = cdp.parse_and_validate_cdng_frame(dng_p)
            self.assertTrue(any("256" in e for e in errs), msg=errs)

            # 4. Symlink destination rejected on --json-report
            with mock.patch.object(cdp, "_is_symlink_or_junction", return_value=True):
                with self.assertRaises(ValueError):
                    cdp._write_json_report(root / "rep.json", {"ok": True})

        # 5. CSV formula neutralization
        csv_out = cdp.build_resolve_manifest_csv({"Lens": "=HYPERLINK(\"x\")", "Comments": "+1+1", "Scene": "@A"})
        self.assertIn("'=HYPERLINK", csv_out)
        self.assertIn("'+1+1", csv_out)
        self.assertIn("'@A", csv_out)


if __name__ == "__main__":
    unittest.main(verbosity=2)
