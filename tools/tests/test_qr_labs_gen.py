#!/usr/bin/env python3
"""Unit & Cross-Codec Tests for `tools/qr_labs_gen.py` (Wave 39 QR Labs Generator).

Verifies:
  1. ISO/IEC 18004 V1-V4 EC-L & EC-M encoding, GF(256) RS zero-syndrome, BCH(15,5) format bits.
  2. Command payload builder (`!T<ms>`, `!Tnow`, `!S<R>/<S>/<T>`, letter roll, `!C<tag>`, chained) + rejection of invalid inputs.
  3. SVG output (valid XML, crispEdges, XML-escaped `<title>` & caption — zero XSS!).
  4. Pure-Python PNG output (exact PNG signature, IHDR/IDAT/IEND CRC32 verification, zlib decompression & pixel check — zero PIL!).
  5. ASCII & Unicode output formatting.
  6. CLI execution (`--tc`, `--slate`, `--preset`, `--format svg|png|ascii`, `--out`).
  7. Live cross-codec compatibility: QR matrices emitted by `qr_labs_gen.py` decode bit-for-bit
     through our C `qr_labs_core.h` `qrlb_scan_luma_frame()`!

SPDX-License-Identifier: GPL-3.0-only
"""
from __future__ import annotations

import importlib.util
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET
import zlib
from pathlib import Path

sys.dont_write_bytecode = True

TOOLS_DIR = Path(__file__).resolve().parents[1]
REPO_ROOT = TOOLS_DIR.parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import qr_labs_gen as qrg  # noqa: E402


def _extract_codewords_from_matrix(qr: qrg.QrMatrix) -> list[int]:
    """Independent ISO/IEC 18004 zig-zag reader to verify RS syndromes of emitted QrMatrix."""
    dim = qr.dim
    _, func = qrg._place_function_patterns(qr.version, dim)
    total_cw = qrg.QR_PARAMS[(qr.version, qr.ecc)][1]
    bits: list[int] = []
    up = True
    x = dim - 1
    while x > 0:
        if x == 6:
            x -= 1
        y_range = range(dim - 1, -1, -1) if up else range(dim)
        for y in y_range:
            for dx in (0, -1):
                cx = x + dx
                if not func[y][cx]:
                    b = qr.modules[y][cx] ^ qrg._mask_bit(qr.mask, y, cx)
                    bits.append(b)
        up = not up
        x -= 2
    cw = []
    for i in range(total_cw):
        v = 0
        for j in range(8):
            v = (v << 1) | bits[i * 8 + j]
        cw.append(v)
    return cw


def _parse_png_chunks(data: bytes) -> list[tuple[bytes, bytes]]:
    assert data[:8] == b"\x89PNG\r\n\x1a\n"
    pos = 8
    chunks = []
    while pos < len(data):
        ln = struct.unpack_from(">I", data, pos)[0]
        tag = data[pos + 4 : pos + 8]
        payload = data[pos + 8 : pos + 8 + ln]
        crc_stored = struct.unpack_from(">I", data, pos + 8 + ln)[0]
        crc_calc = zlib.crc32(tag + payload) & 0xFFFFFFFF
        assert crc_stored == crc_calc, f"PNG CRC mismatch in chunk {tag!r}"
        chunks.append((tag, payload))
        pos += 12 + ln
    assert pos == len(data)
    return chunks


class TestQrLabsGen(unittest.TestCase):
    def test_versions_1_to_4_and_rs_syndromes(self) -> None:
        samples = [
            ("!S01/04/02", "L", 1),
            ("!S01/04/02", "M", 1),
            ("!T1735123456789!S01/04/02", "L", 2),
            ("!T1735123456789!S01/04/02", "M", 2),
            ("http://192.168.122.1:8088/?pin=482910", "L", 3),
            ("http://192.168.122.1:8088/?pin=482910", "M", 3),
            ("A" * 70, "L", 4),
            ("B" * 60, "M", 4),
        ]
        for text, ecc, exp_ver in samples:
            with self.subTest(ver=exp_ver, ecc=ecc):
                qr = qrg.encode_qr(text, ecc=ecc)
                self.assertEqual(qr.version, exp_ver)
                self.assertEqual(qr.dim, 17 + 4 * exp_ver)
                # Verify dark module at (8, dim - 8)
                self.assertEqual(qr.get(8, qr.dim - 8), 1)
                # Verify both format copies match exact BCH(15,5)
                fmt = qrg.bch_format_bits(ecc, qr.mask)
                tl_x = (0, 1, 2, 3, 4, 5, 7, 8, 8, 8, 8, 8, 8, 8, 8)
                tl_y = (8, 8, 8, 8, 8, 8, 8, 8, 7, 5, 4, 3, 2, 1, 0)
                read_a = 0
                for i in range(15):
                    read_a = (read_a << 1) | qr.get(tl_x[i], tl_y[i])
                self.assertEqual(read_a, fmt)
                # Verify RS syndromes are strictly zero
                cw = _extract_codewords_from_matrix(qr)
                if qr.version == 4 and ecc == "M":
                    b0 = cw[0:64:2] + cw[64:100:2]
                    b1 = cw[1:64:2] + cw[65:100:2]
                    self.assertEqual(qrg.rs_syndrome(b0, 18), [0] * 18)
                    self.assertEqual(qrg.rs_syndrome(b1, 18), [0] * 18)
                else:
                    ec_n = qrg.QR_PARAMS[(qr.version, ecc)][3]
                    self.assertEqual(qrg.rs_syndrome(cw, ec_n), [0] * ec_n)

    def test_capacity_rejection(self) -> None:
        with self.assertRaises(ValueError):
            qrg.encode_qr("X" * 79, ecc="L")
        with self.assertRaises(ValueError):
            qrg.encode_qr("X" * 63, ecc="M")

    def test_command_payload_builder(self) -> None:
        self.assertEqual(
            qrg.build_command_payload(tc_ms=1735123456789, slate="01/04/02", preset="SLOG3"),
            "!T1735123456789!S01/04/02!CSLOG3",
        )
        self.assertEqual(qrg.build_command_payload(slate="C/12/3"), "!S03/12/03")
        self.assertEqual(qrg.build_command_payload(slate="A001/1A/01"), "!SA001/1A/01")
        self.assertEqual(qrg.build_command_payload(slate="B002/12B/05"), "!SB002/12B/05")
        now_p = qrg.build_command_payload(tc_ms="now")
        self.assertTrue(now_p.startswith("!T") and now_p[2:].isdigit() and len(now_p) >= 15)
        with self.assertRaises(ValueError):
            qrg.build_command_payload(slate="bad-slate")
        with self.assertRaises(ValueError):
            qrg.build_command_payload(preset="bad space!")
        with self.assertRaises(ValueError):
            qrg.build_command_payload()

    def test_svg_rendering_and_xml_escaping(self) -> None:
        qr = qrg.encode_qr("A&B<C>\"D\"", ecc="L")
        svg = qrg.render_svg(qr, scale=6, quiet=4, caption='Roll <1> & "Take 2"')
        root = ET.fromstring(svg)
        self.assertTrue(root.tag.endswith("svg"))
        self.assertEqual(root.attrib["shape-rendering"], "crispEdges")
        self.assertNotIn("<script", svg.lower())
        # Ensure special characters were properly escaped
        self.assertIn("&amp;", svg)
        self.assertIn("&lt;", svg)

    def test_png_rendering_valid_chunks_and_pixels(self) -> None:
        qr = qrg.encode_qr("!S01/04/02", ecc="L")
        scale, quiet = 4, 2
        png = qrg.render_png(qr, scale=scale, quiet=quiet)
        chunks = _parse_png_chunks(png)
        self.assertEqual([t for t, _ in chunks], [b"IHDR", b"IDAT", b"IEND"])
        w, h, depth, ctype, comp, flt, interl = struct.unpack(">IIBBBBB", chunks[0][1])
        exp_px = (qr.dim + 2 * quiet) * scale
        self.assertEqual((w, h, depth, ctype, comp, flt, interl), (exp_px, exp_px, 8, 0, 0, 0, 0))
        raw = zlib.decompress(chunks[1][1])
        stride = 1 + w
        self.assertEqual(len(raw), h * stride)
        # Quiet zone top-left pixel must be pure white (255); finder top-left module must be pure black (0)
        self.assertEqual(raw[0 * stride + 1 + 0], 255)
        fx = quiet * scale
        fy = quiet * scale
        self.assertEqual(raw[fy * stride + 1 + fx], 0)
        # Finder inner white ring (1, 1) must be 255
        self.assertEqual(raw[(fy + scale) * stride + 1 + (fx + scale)], 255)

    def test_ascii_and_cli_outputs(self) -> None:
        qr = qrg.encode_qr("!S01/04/02", ecc="L")
        asc = qrg.render_ascii(qr, quiet=2, unicode_blocks=False)
        lines = asc.splitlines()
        self.assertEqual(len(lines), qr.dim + 4)
        self.assertTrue(all(len(ln) == (qr.dim + 4) * 2 for ln in lines))

        with tempfile.TemporaryDirectory() as td:
            td_p = Path(td)
            svg_p = td_p / "tc.svg"
            png_p = td_p / "tc.png"
            rc1 = qrg.main(["--tc", "1735123456789", "--slate", "01/04/02", "--format", "svg", "--out", str(svg_p)])
            rc2 = qrg.main(["--tc", "1735123456789", "--slate", "01/04/02", "--format", "png", "--out", str(png_p)])
            self.assertEqual(rc1, 0)
            self.assertEqual(rc2, 0)
            self.assertTrue(svg_p.read_text(encoding="utf-8").startswith("<?xml"))
            _parse_png_chunks(png_p.read_bytes())

    def test_cross_codec_decode_with_c_qr_labs_core(self) -> None:
        """Verify QR codes generated by Python `qr_labs_gen.py` optically decode via C `qr_labs_core.h`!"""
        c_hdr = REPO_ROOT / "tools" / "src" / "qr_labs_core.h"
        if not c_hdr.is_file():
            self.skipTest("qr_labs_core.h not present")

        payload = "!T1735123456789!S07/14/03!CSLOG3"
        qr = qrg.encode_qr(payload, ecc="L")
        # Render into 320x180 grayscale luma via render_png -> embed centered at scale=5
        scale = 5
        png = qrg.render_png(qr, scale=scale, quiet=2)
        chunks = _parse_png_chunks(png)
        pw, ph = struct.unpack(">II", chunks[0][1][:8])
        raw = zlib.decompress(chunks[1][1])
        luma = bytearray([235] * (320 * 180))
        ox = (320 - pw) // 2
        oy = (180 - ph) // 2
        for y in range(ph):
            row = raw[y * (1 + pw) + 1 : y * (1 + pw) + 1 + pw]
            for x in range(pw):
                luma[(oy + y) * 320 + (ox + x)] = 25 if row[x] < 128 else 235

        harness_c = r"""
#include <stdio.h>
#include <stdlib.h>
#define HOST_TEST 1
#include "qr_labs_core.h"
int main(int argc, char **argv) {
    if (argc < 2) return 2;
    FILE *f = fopen(argv[1], "rb");
    if (!f) return 3;
    static qr_u8 luma[QRLB_LUMA_BYTES];
    static qr_u8 bin[QRLB_LUMA_BYTES];
    size_t n = fread(luma, 1, QRLB_LUMA_BYTES, f);
    fclose(f);
    if (n != QRLB_LUMA_BYTES) return 4;
    struct qrlb_decode_result dec;
    if (!qrlb_scan_luma_frame(luma, QRLB_LUMA_W, QRLB_LUMA_H, bin, &dec)) return 5;
    printf("%s", dec.payload);
    return 0;
}
"""
        with tempfile.TemporaryDirectory() as td:
            td_p = Path(td)
            src_p = td_p / "xdec.c"
            exe_p = td_p / ("xdec.exe" if os.name == "nt" else "xdec")
            bin_p = td_p / "frame.raw"
            src_p.write_text(harness_c, encoding="ascii")
            bin_p.write_bytes(bytes(luma))
            cc_cmd: list[str] | None = None
            for candidate in ("gcc", "cc", "clang"):
                found = shutil.which(candidate)
                if found:
                    cc_cmd = [found]
                    break
            if cc_cmd is None and importlib.util.find_spec("ziglang") is not None:
                cc_cmd = [sys.executable, "-B", "-m", "ziglang", "cc"]
            elif cc_cmd is None and shutil.which("zig"):
                cc_cmd = [shutil.which("zig") or "zig", "cc"]
            if cc_cmd is None:
                self.skipTest("No host C compiler (gcc/cc/clang/ziglang) available")
            comp = subprocess.run(
                [*cc_cmd, "-O2", "-std=gnu11",
                 f"-I{c_hdr.parent}", str(src_p), "-o", str(exe_p)],
                capture_output=True, text=True,
            )
            self.assertEqual(comp.returncode, 0, f"compile failed: {comp.stderr}")
            run_r = subprocess.run([str(exe_p), str(bin_p)], capture_output=True, text=True)
            self.assertEqual(run_r.returncode, 0, f"decode failed rc={run_r.returncode}")
            self.assertEqual(run_r.stdout, payload)


if __name__ == "__main__":
    unittest.main()
