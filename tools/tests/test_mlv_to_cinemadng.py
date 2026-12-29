#!/usr/bin/env python3
"""Unit, Round-Trip, C/NEON Cross-Validation & Security Test Suite
for tools/mlv_to_cinemadng.py (Wave 34 Path A Pure-Stdlib CinemaDNG 1.4 Converter).
"""
from __future__ import annotations

import json
import os
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.dont_write_bytecode = True

REPO_ROOT = Path(__file__).resolve().parents[2]
TOOLS_DIR = REPO_ROOT / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import mlv_to_cinemadng as conv  # noqa: E402


def _make_bayer_pixels(w: int, h: int, seed: int = 0) -> list[int]:
    px = []
    for y in range(h):
        for x in range(w):
            ch = ((y & 1) << 1) | (x & 1)
            v = (512 + ((x * 29 + y * 17 + seed * 113 + ch * 190) % 3400)) & 0x0FFF
            px.append(v)
    return px


def _pack_12bit(pixels: list[int], w: int, h: int) -> tuple[int, bytes]:
    aligned = (w + 15) & ~15
    pitch = (aligned * 3) // 2
    out = bytearray(pitch * h)
    for y in range(h):
        ro = y * pitch
        for x in range(0, aligned, 2):
            p0 = pixels[y * w + x] if x < w else 0
            p1 = pixels[y * w + x + 1] if (x + 1) < w else 0
            j = (x // 2) * 3
            out[ro + j]     = p0 & 0xFF
            out[ro + j + 1] = ((p0 >> 8) & 0x0F) | ((p1 & 0x0F) << 4)
            out[ro + j + 2] = (p1 >> 4) & 0xFF
    return pitch, bytes(out)


def _lj92_encode_py(pixels: list[int], w: int, h: int) -> bytes:
    """Reference ITU-T T.81 SOF3 12-bit 2-component Bayer encoder matching raw_video_neon.c."""
    dht_bits = [0, 2, 2, 2, 2, 2, 2, 1, 0, 0, 0, 0, 0, 0, 0, 0]
    dht_vals = [4, 5, 3, 6, 2, 7, 1, 8, 0, 9, 10, 11, 12]
    codes = [0x3C, 0x1C, 0x0C, 0x04, 0x00, 0x01, 0x05, 0x0D, 0x1D, 0x3D, 0x7C, 0x7D, 0xFC]
    lens  = [6, 5, 4, 3, 2, 2, 3, 4, 5, 6, 7, 7, 8]
    comp_w = w // 2
    out = bytearray()
    out += b"\xFF\xD8"
    out += struct.pack(">BBHBBHHBBBBBBB", 0xFF, 0xC3, 14, 12, h, comp_w, 2, 0, 0x11, 0, 1, 0x11, 0, 0)[:-1]
    # Re-pack SOF3 cleanly (exact 16 bytes)
    out = bytearray(b"\xFF\xD8")
    out += struct.pack(">2sHBHHB", b"\xFF\xC3", 14, 12, h, comp_w, 2) + bytes([0, 0x11, 0, 1, 0x11, 0])
    out += struct.pack(">2sHB", b"\xFF\xC4", 32, 0) + bytes(dht_bits) + bytes(dht_vals)
    out += struct.pack(">2sHB", b"\xFF\xDA", 10, 2) + bytes([0, 0, 1, 0, 1, 0, 0])

    acc = 0
    nbits = 0

    def put_bits(val: int, n: int):
        nonlocal acc, nbits
        if n == 0:
            return
        acc = (acc << n) | (val & ((1 << n) - 1))
        nbits += n
        while nbits >= 8:
            nbits -= 8
            b = (acc >> nbits) & 0xFF
            out.append(b)
            if b == 0xFF:
                out.append(0x00)

    for y in range(h):
        p0 = 2048 if y == 0 else pixels[(y - 1) * w]
        p1 = 2048 if y == 0 else pixels[(y - 1) * w + 1]
        for j in range(comp_w):
            for c in (0, 1):
                cur = pixels[y * w + j * 2 + c]
                diff = cur - (p0 if c == 0 else p1)
                if c == 0:
                    p0 = cur
                else:
                    p1 = cur
                a = -diff if diff < 0 else diff
                ssss = a.bit_length()
                put_bits(codes[ssss], lens[ssss])
                if ssss > 0:
                    extra = (diff + (1 << ssss) - 1) if diff < 0 else diff
                    put_bits(extra, ssss)
    if nbits > 0:
        pad = 8 - nbits
        b = ((acc << pad) | ((1 << pad) - 1)) & 0xFF
        out.append(b)
        if b == 0xFF:
            out.append(0x00)
    out += b"\xFF\xD9"
    return bytes(out)


def _write_synthetic_mlv(path: Path, w: int, h: int, bpp: int, use_lj92: bool,
                         frame_pixels_list: list[list[int]], fps_num: int = 24000, fps_den: int = 1001):
    out = bytearray()
    vclass = (conv.MLV_CLASS_RAW_UNCOMP | conv.MLV_CLASS_FLAG_LJ92) if use_lj92 else conv.MLV_CLASS_RAW_UNCOMP
    # MLVI (52 B)
    mlvi = bytearray(52)
    mlvi[0:4] = b"MLVI"
    struct.pack_into("<I", mlvi, 4, 52)
    mlvi[8:12] = b"v2.0"
    struct.pack_into("<Q", mlvi, 16, 0x52415756DEADBEEF)
    struct.pack_into("<HHIIII", mlvi, 32, vclass, 0, len(frame_pixels_list), 0, fps_num, fps_den)
    out += mlvi

    # RAWI (164 B)
    pitch = (((w + 15) & ~15) * 3 // 2) if bpp == 12 else (w * 2)
    rawi = bytearray(164)
    rawi[0:4] = b"RAWI"
    struct.pack_into("<I", rawi, 4, 164)
    struct.pack_into("<HH", rawi, 16, w, h)
    struct.pack_into("<I", rawi, 20, 1)
    struct.pack_into("<7I", rawi, 24, w, h, pitch, pitch * h, bpp, 512, 4095)
    struct.pack_into("<II", rawi, 68, h, w)
    struct.pack_into("<II", rawi, 76, 0x02010100, 21)
    for i, val in enumerate(conv.IMX710_CM2_D65):
        struct.pack_into("<ii", rawi, 84 + i * 8, val, 10000)
    out += rawi

    # WAVI (40 B)
    wavi = bytearray(40)
    wavi[0:4] = b"WAVI"
    struct.pack_into("<I", wavi, 4, 40)
    struct.pack_into("<HHIIHH", wavi, 16, 1, 2, 48000, 288000, 6, 24)
    out += wavi

    # INFO (32 B)
    info = bytearray(32)
    info[0:4] = b"INFO"
    struct.pack_into("<I", info, 4, 32)
    info[16:30] = b"SONY ILCE-7CM2"
    out += info

    # RTCI (36 B) -> 2026-12-24 14:30:15
    rtci = bytearray(36)
    rtci[0:4] = b"RTCI"
    struct.pack_into("<I", rtci, 4, 36)
    struct.pack_into("<6H", rtci, 16, 15, 30, 14, 24, 11, 126)
    out += rtci

    # EXPO (40 B)
    expo = bytearray(40)
    expo[0:4] = b"EXPO"
    struct.pack_into("<I", expo, 4, 40)
    struct.pack_into("<IIQ", expo, 20, 800, 800, 20833)
    out += expo

    # LENS (72 B)
    lens = bytearray(72)
    lens[0:4] = b"LENS"
    struct.pack_into("<I", lens, 4, 72)
    struct.pack_into("<HHH", lens, 16, 35, 0, 180)
    lens[40:52] = b"FE 35mm F1.8"
    out += lens

    for idx, px in enumerate(frame_pixels_list):
        if use_lj92:
            pay = _lj92_encode_py(px, w, h)
        elif bpp == 12:
            _, pay = _pack_12bit(px, w, h)
        else:
            pay = struct.pack(f"<{len(px)}H", *px)
        pad = (4 - (len(pay) & 3)) & 3
        total = 32 + len(pay) + pad
        vhdr = bytearray(32)
        vhdr[0:4] = b"VIDF"
        struct.pack_into("<I", vhdr, 4, total)
        struct.pack_into("<Q", vhdr, 8, idx * 41708)
        struct.pack_into("<I", vhdr, 16, idx)
        out += vhdr + pay + (b"\x00" * pad)

    path.write_bytes(bytes(out))


class TestMlvToCinemaDNG(unittest.TestCase):
    def _verify_converted_pixels(self, dng_path: Path, expected_pixels: list[int]):
        rep = conv.validate_cinemadng_file(dng_path)
        self.assertEqual(rep["tag_count"], 31)
        self.assertEqual(rep["dng_version"], "1.4.0.0")
        buf = dng_path.read_bytes()
        raw_px = buf[rep["strip_offset"] : rep["strip_offset"] + rep["strip_bytes"]]
        got = list(struct.unpack(f"<{len(expected_pixels)}H", raw_px))
        self.assertEqual(got, expected_pixels)
        return rep

    def test_roundtrip_12bit_packed(self):
        with tempfile.TemporaryDirectory() as td:
            td_p = Path(td)
            w, h = 50, 32  # intentionally non-multiple of 16 to test Sony RdcL0 stride alignment!
            frames = [_make_bayer_pixels(w, h, 0), _make_bayer_pixels(w, h, 1)]
            mlv = td_p / "clip_12b.mlv"
            out = td_p / "dng_12b"
            _write_synthetic_mlv(mlv, w, h, 12, False, frames)
            sc = conv.convert_mlv_to_cinemadng(mlv, out, reel_name="A001R012", base_dir=td_p)
            self.assertEqual(sc["encoding"], "12bit_uncompressed")
            self.assertEqual(sc["frame_count"], 2)
            self.assertEqual(sc["dng_tag_count"], 31)
            self.assertEqual(sc["iso"], 800)
            self.assertEqual(sc["lens"], "FE 35mm F1.8")
            self.assertTrue((out / "A001R012_sidecar.json").is_file())
            r0 = self._verify_converted_pixels(out / "A001R012_000000.dng", frames[0])
            r1 = self._verify_converted_pixels(out / "A001R012_000001.dng", frames[1])
            self.assertEqual(r0["reel"], "A001R012")
            self.assertEqual(r0["fps"], [24000, 1001])
            self.assertNotEqual(r0["timecode_hex"], r1["timecode_hex"])  # SMPTE frame incremented!

    def test_roundtrip_16bit_uncompressed(self):
        with tempfile.TemporaryDirectory() as td:
            td_p = Path(td)
            w, h = 64, 40
            frames = [_make_bayer_pixels(w, h, 3)]
            mlv = td_p / "clip_16b.mlv"
            out = td_p / "dng_16b"
            _write_synthetic_mlv(mlv, w, h, 16, False, frames, fps_num=25000, fps_den=1000)
            sc = conv.convert_mlv_to_cinemadng(mlv, out, reel_name="B002R016", base_dir=td_p)
            self.assertEqual(sc["encoding"], "16bit_uncompressed")
            r0 = self._verify_converted_pixels(out / "B002R016_000000.dng", frames[0])
            self.assertEqual(r0["fps"], [25000, 1000])

    def test_roundtrip_lj92_lossless(self):
        with tempfile.TemporaryDirectory() as td:
            td_p = Path(td)
            w, h = 66, 36  # odd pair count (w/2 = 33) + extremes 0 & 4095
            f0 = _make_bayer_pixels(w, h, 7)
            f1 = [0 if ((i >> 1) & 1) == 0 else 4095 for i in range(w * h)]  # forces ssss=12 + 0xFF stuffing
            mlv = td_p / "clip_lj92.mlv"
            out = td_p / "dng_lj92"
            _write_synthetic_mlv(mlv, w, h, 12, True, [f0, f1])
            sc = conv.convert_mlv_to_cinemadng(mlv, out, reel_name="C003LJ92", base_dir=td_p)
            self.assertEqual(sc["encoding"], "lj92")
            self._verify_converted_pixels(out / "C003LJ92_000000.dng", f0)
            self._verify_converted_pixels(out / "C003LJ92_000001.dng", f1)

    def test_cross_validate_c_emitted_mlv_fixtures(self):
        """Compile & run test_raw_video_v1.c --emit-mlv-dir and decode all 3 C-generated .MLV files!"""
        test_c = REPO_ROOT / "tools" / "tests" / "test_raw_video_v1.c"
        with tempfile.TemporaryDirectory() as td:
            td_p = Path(td)
            exe = td_p / ("emit_fix.exe" if os.name == "nt" else "emit_fix")
            env = dict(os.environ, PYTHONDONTWRITEBYTECODE="1")
            r = subprocess.run(
                [sys.executable, "-B", "-m", "ziglang", "cc", "-O2", "-std=c11", str(test_c), "-o", str(exe)],
                capture_output=True, text=True, env=env,
            )
            if r.returncode != 0:
                self.skipTest(f"ziglang cc unavailable: {r.stderr[:200]}")
            r2 = subprocess.run([str(exe), "--emit-mlv-dir", str(td_p)], capture_output=True, text=True, env=env)
            self.assertEqual(r2.returncode, 0, r2.stderr)
            for nm, exp_enc in [
                ("fixture_12b.mlv", "12bit_uncompressed"),
                ("fixture_16b.mlv", "16bit_uncompressed"),
                ("fixture_lj92.mlv", "lj92"),
            ]:
                out_dir = td_p / f"out_{nm[:-4]}"
                sc = conv.convert_mlv_to_cinemadng(td_p / nm, out_dir, base_dir=td_p, validate=True)
                self.assertEqual(sc["encoding"], exp_enc)
                self.assertEqual(sc["width"], 64)
                self.assertEqual(sc["height"], 48)
                self.assertEqual(sc["frame_count"], 2)
                self.assertEqual(sc["dng_tag_count"], 31)
                # Pixel parity across all 3 C-emitted encodings (frame 0 is identical synthetic Bayer!)
            b12 = (td_p / "out_fixture_12b" / "fixture_12b_000000.dng").read_bytes()
            b16 = (td_p / "out_fixture_16b" / "fixture_16b_000000.dng").read_bytes()
            blj = (td_p / "out_fixture_lj92" / "fixture_lj92_000000.dng").read_bytes()
            rep12 = conv.validate_cinemadng_file(td_p / "out_fixture_12b" / "fixture_12b_000000.dng")
            rep16 = conv.validate_cinemadng_file(td_p / "out_fixture_16b" / "fixture_16b_000000.dng")
            replj = conv.validate_cinemadng_file(td_p / "out_fixture_lj92" / "fixture_lj92_000000.dng")
            px12 = b12[rep12["strip_offset"] : rep12["strip_offset"] + rep12["strip_bytes"]]
            px16 = b16[rep16["strip_offset"] : rep16["strip_offset"] + rep16["strip_bytes"]]
            pxlj = blj[replj["strip_offset"] : replj["strip_offset"] + replj["strip_bytes"]]
            self.assertEqual(px12, px16, "C 12-bit packed vs 16-bit Bayer pixels must be bit-exact!")
            self.assertEqual(px12, pxlj, "C LJ92 vs 12-bit packed Bayer pixels must be bit-exact!")

    def test_validator_rejects_unsorted_and_corrupt_dng(self):
        with tempfile.TemporaryDirectory() as td:
            td_p = Path(td)
            px = struct.pack("<64H", *([1024] * 64))
            dng_ok = conv.build_cinemadng_bytes(px, 8, 8)
            p_ok = td_p / "ok.dng"
            p_ok.write_bytes(dng_ok)
            rep = conv.validate_cinemadng_file(p_ok)
            self.assertEqual(rep["tag_count"], 31)

            # Swap IFD0 entries 0 and 1 -> violates strictly ascending tag order!
            bad = bytearray(dng_ok)
            e0 = bytes(bad[10:22])
            e1 = bytes(bad[22:34])
            bad[10:22] = e1
            bad[22:34] = e0
            p_unsorted = td_p / "unsorted.dng"
            p_unsorted.write_bytes(bytes(bad))
            with self.assertRaisesRegex(ValueError, "strictly ascending"):
                conv.validate_cinemadng_file(p_unsorted)

            # Truncated file
            p_trunc = td_p / "trunc.dng"
            p_trunc.write_bytes(dng_ok[:-10])
            with self.assertRaisesRegex(ValueError, "strip bounds"):
                conv.validate_cinemadng_file(p_trunc)

    def test_security_path_traversal_unc_and_malformed_mlv(self):
        with tempfile.TemporaryDirectory() as td:
            td_p = Path(td)
            mlv = td_p / "ok.mlv"
            _write_synthetic_mlv(mlv, 16, 16, 16, False, [_make_bayer_pixels(16, 16, 0)])

            # 1. Path traversal `..` rejected on both input and output
            with self.assertRaisesRegex(ValueError, "traversal"):
                conv.convert_mlv_to_cinemadng("../escape.mlv", td_p / "out", base_dir=td_p)
            with self.assertRaisesRegex(ValueError, "traversal"):
                conv.convert_mlv_to_cinemadng(mlv, str(td_p / "sub" / ".." / ".." / "escape"), base_dir=td_p)

            # 2. Windows UNC & device prefix paths rejected BEFORE any OS filesystem call!
            for unc in (
                r"\\127.0.0.1\c$\Windows",
                "//127.0.0.1/share/clip.mlv",
                r"\\?\C:\Windows\System32",
                r"\\.\PhysicalDrive0",
                "\\/attacker/share",
            ):
                with self.assertRaisesRegex(ValueError, "UNC or Windows device"):
                    conv.resolve_safe_input_file(unc)
                with self.assertRaisesRegex(ValueError, "UNC or Windows device"):
                    conv.resolve_safe_output_dir(unc)

            # 3. Control characters & NUL bytes rejected
            with self.assertRaisesRegex(ValueError, "control character"):
                conv.resolve_safe_input_file("clip\x00.mlv")
            with self.assertRaisesRegex(ValueError, "control character"):
                conv.resolve_safe_output_dir("out\x07dir")

            # 4. Unsafe reel names (traversal, slashes, quotes) rejected
            for bad_reel in ("../evil", "A/B", "A\\B", "", "A" * 33, "reel;rm -rf"):
                with self.assertRaises(ValueError):
                    conv.sanitize_reel_name(bad_reel)

            # 5. Base directory boundary escape rejected
            outside = td_p.parent / "outside_dir_probe"
            with self.assertRaisesRegex(ValueError, "escapes base_dir"):
                conv.resolve_safe_output_dir(outside, base_dir=td_p)

            # 6. Malformed / truncated / bad-magic MLV rejected cleanly
            bad_mlv = td_p / "bad.mlv"
            bad_mlv.write_bytes(b"NOTM" + b"\x00" * 60)
            with self.assertRaisesRegex(ValueError, "missing MLVI"):
                conv.parse_mlv(bad_mlv)

            trunc_blk = bytearray(52)
            trunc_blk[0:4] = b"MLVI"
            struct.pack_into("<I", trunc_blk, 4, 999999)
            bad_mlv.write_bytes(bytes(trunc_blk))
            with self.assertRaisesRegex(ValueError, "corrupt block"):
                conv.parse_mlv(bad_mlv)

            # 7. Symlink defense (best-effort when OS permits unprivileged symlinks)
            sym_in = td_p / "sym_in.mlv"
            try:
                os.symlink(mlv, sym_in)
            except (OSError, NotImplementedError):
                pass
            else:
                with self.assertRaisesRegex(ValueError, "symlink"):
                    conv.resolve_safe_input_file(sym_in, base_dir=td_p)

    def test_lj92_max_pixels_mlv_cap_tiff_lengths_and_validate_symlink_skip(self) -> None:
        from unittest import mock

        # 1. LJ92 16384x16384 exceeds MAX_PIXELS (36M) and MUST fail BEFORE allocating pixels!
        sof3_huge = bytes([0xFF, 0xD8, 0xFF, 0xC3, 0x00, 0x08, 12, 0x40, 0x00, 0x20, 0x00, 2])  # 16384 x 16384
        dht_min = bytes([0xFF, 0xC4, 0x00, 0x14, 0x00] + [1] + [0] * 15 + [0])
        sos_min = bytes([0xFF, 0xDA, 0x00, 0x04, 0x00, 0x00, 0x00] + [0] * 40)
        with self.assertRaisesRegex(ValueError, "invalid geometry"):
            conv.decode_lj92(sof3_huge + dht_min + sos_min)

        # 2. Oversized MLV rejected cleanly before read_bytes
        with tempfile.TemporaryDirectory() as td:
            td_p = Path(td)
            fake_big = td_p / "big.mlv"
            fake_big.write_bytes(b"MLVI" + b"\x00" * 60)
            with mock.patch.object(conv, "MAX_MLV_BYTES", 32):
                with self.assertRaisesRegex(ValueError, "max file size"):
                    conv.parse_mlv(fake_big)

            # 3. Malformed TIFF tag type/length raises ValueError (never struct.error)
            px = struct.pack("<256H", *_make_bayer_pixels(16, 16, 0))
            dng_bytes = bytearray(conv.build_cinemadng_bytes(px, 16, 16))
            ifd_off = struct.unpack_from("<I", dng_bytes, 4)[0]
            cnt = struct.unpack_from("<H", dng_bytes, ifd_off)[0]
            for i in range(cnt):
                eoff = ifd_off + 2 + i * 12
                tag = struct.unpack_from("<H", dng_bytes, eoff)[0]
                if tag == 258:
                    # Corrupt BitsPerSample to BYTE x1 (len=1 != 2)
                    struct.pack_into("<HHI", dng_bytes, eoff, 258, 1, 1)
            bad_dng = td_p / "bad_tag.dng"
            bad_dng.write_bytes(bytes(dng_bytes))
            with self.assertRaises(ValueError):
                conv.validate_cinemadng_file(bad_dng)

            # 4. --validate directory scan skips symlinks
            good_dir = td_p / "seq"
            good_dir.mkdir()
            (good_dir / "A_000000.dng").write_bytes(conv.build_cinemadng_bytes(px, 16, 16))
            (good_dir / "Z_sym.dng").write_bytes(b"not-a-dng")
            orig_sym = conv._is_symlink_or_junction
            with mock.patch.object(conv, "_is_symlink_or_junction", side_effect=lambda p: p.name == "Z_sym.dng" or orig_sym(p)):
                rc = conv.main(["--validate", str(good_dir)])
            self.assertEqual(rc, 0)


if __name__ == "__main__":
    unittest.main(verbosity=2)
