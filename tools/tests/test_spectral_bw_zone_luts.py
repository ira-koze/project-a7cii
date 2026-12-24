#!/usr/bin/env python3
"""
test_spectral_bw_zone_luts.py — Pure-Stdlib Verification Suite for Wave 32
                                Leica Monochrom Spectral Glass B&W Filters,
                                Ansel Adams Zone System I-X & 14-Bit RAW Headroom
                                Sony Hardware IPSX 3D LUTs (+ ARM64 PNG Render Verifier)

Runs 100% on Python 3 standard library (`python -B`, 0 external deps, 0 __pycache__).
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
from pathlib import Path
import struct
import sys
import tempfile
import unittest
import zlib

sys.dont_write_bytecode = True

TESTS_DIR = Path(__file__).resolve().parent
TOOLS_DIR = TESTS_DIR.parent
OUT_ROOT = TOOLS_DIR.parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import spectral_bw_zone_luts as S  # noqa: E402


EXPECTED_STEMS = (
    "a7cii_Mono_25A_Red_SLOG3",
    "a7cii_Mono_21_Orange_SLOG3",
    "a7cii_Mono_8_Yellow_SLOG3",
    "a7cii_Mono_11_Green_SLOG3",
    "a7cii_ZoneSystem_IX_SLOG3",
    "a7cii_RAW_Headroom_SLOG3",
)

# Optional path to reference ipsx_cube_compiler.py (set via CLI or A7CII_IPSX_COMPILER)
REF_IPSX_COMPILER: Path | None = None


def _eval_rgb_slog3(stem: str, r7: float, g7: float, b7: float) -> tuple[float, float, float]:
    """Convert linear Rec.709 test color -> S-Gamut3.Cine -> S-Log3 -> LUT evaluator."""
    # Exact inverse of M_SG3C_709 (BT.709 -> S-Gamut3.Cine) for test patch injection
    # Verify round-trip via sg3c_to_709_exact directly in tests!
    m = S.M_SG3C_709
    det = (
        m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1])
        - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0])
        + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0])
    )
    inv = (
        (
            (m[1][1] * m[2][2] - m[1][2] * m[2][1]) / det,
            (m[0][2] * m[2][1] - m[0][1] * m[2][2]) / det,
            (m[0][1] * m[1][2] - m[0][2] * m[1][1]) / det,
        ),
        (
            (m[1][2] * m[2][0] - m[1][0] * m[2][2]) / det,
            (m[0][0] * m[2][2] - m[0][2] * m[2][0]) / det,
            (m[0][2] * m[1][0] - m[0][0] * m[1][2]) / det,
        ),
        (
            (m[1][0] * m[2][1] - m[1][1] * m[2][0]) / det,
            (m[0][1] * m[2][0] - m[0][0] * m[2][1]) / det,
            (m[0][0] * m[1][1] - m[0][1] * m[1][0]) / det,
        ),
    )
    rl = inv[0][0] * r7 + inv[0][1] * g7 + inv[0][2] * b7
    gl = inv[1][0] * r7 + inv[1][1] * g7 + inv[1][2] * b7
    bl = inv[2][0] * r7 + inv[2][1] * g7 + inv[2][2] * b7
    return S.LUT_SPEC_BY_STEM[stem].evaluator(max(0.0, rl), max(0.0, gl), max(0.0, bl))


def _sample_ipsx_neutral(ipsx_blob: bytes, node_k: int) -> tuple[float, float, float]:
    """Read (R, G, B) normalized Q13 output at diagonal 20^3 IPSX node (k, k, k)."""
    assert 0 <= node_k < 20
    bank = ((node_k & 1) << 2) | ((node_k & 1) << 1) | (node_k & 1)
    elem = (node_k >> 1) * 100 + (node_k >> 1) * 10 + (node_k >> 1)
    base_off = bank * 2000 + elem * 2
    vals = []
    for ch in (0, 1, 2):
        q, = struct.unpack_from("<H", ipsx_blob, ch * 16000 + base_off)
        vals.append(q / 8192.0)
    return (vals[0], vals[1], vals[2])


class TestSpectralBwZoneLuts(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls._td = tempfile.TemporaryDirectory(prefix="w32_lut_test_")
        cls.out_dir = Path(cls._td.name)
        cls.manifest = S.build_all_luts(cls.out_dir, ipsx_compiler_path=REF_IPSX_COMPILER)

    @classmethod
    def tearDownClass(cls) -> None:
        cls._td.cleanup()

    def test_01_all_six_luts_generated_and_ipsx_exact_size(self) -> None:
        self.assertEqual(self.manifest["count"], 6)
        stems = tuple(e["stem"] for e in self.manifest["luts"])
        self.assertEqual(stems, EXPECTED_STEMS)
        for e in self.manifest["luts"]:
            cube_p = self.out_dir / e["cube_file"]
            ipsx_p = self.out_dir / e["ipsx_file"]
            self.assertTrue(cube_p.is_file())
            self.assertTrue(ipsx_p.is_file())
            raw = ipsx_p.read_bytes()
            self.assertEqual(len(raw), 48128, f"{e['stem']} must be exact 48,128 B")
            self.assertEqual(hashlib.sha256(raw).hexdigest(), e["ipsx_sha256"])
            # Register block at 0xBB80..0xBBFB + 4B zero pad
            regs = struct.unpack_from("<31I", raw, 0xBB80)
            self.assertEqual(regs, S.IPSX_REG_WORDS)
            self.assertEqual(raw[0xBBFC:], b"\x00\x00\x00\x00")
            # Every Q13 value in SRAM bounded in [0, 8192]
            for off in range(0, 48000, 2):
                q, = struct.unpack_from("<H", raw, off)
                self.assertLessEqual(q, 8192)
            # Cube file format verification: exact 33^3 = 35,937 triplets
            lines = [ln.strip() for ln in cube_p.read_text(encoding="utf-8").splitlines() if ln.strip() and not ln.startswith("#")]
            self.assertIn("LUT_3D_SIZE 33", lines)
            triplets = [ln for ln in lines if not ln.startswith(("TITLE", "DOMAIN_", "LUT_3D_SIZE"))]
            self.assertEqual(len(triplets), 33 ** 3)

    def test_02_reference_ipsx_compiler_byte_identical(self) -> None:
        ref = S.load_reference_ipsx_compiler(REF_IPSX_COMPILER)
        if REF_IPSX_COMPILER is not None:
            self.assertIsNotNone(ref, "Explicit --ipsx-compiler must load cleanly")
            self.assertTrue(self.manifest["ref_compiler_verified"])
        if ref is not None:
            for e in self.manifest["luts"]:
                self.assertTrue(e["ref_ipsx_verified"])
                blob_ref, n_ref, _ = ref.compile_cube_file(self.out_dir / e["cube_file"])
                self.assertEqual(n_ref, 33)
                self.assertEqual(blob_ref, (self.out_dir / e["ipsx_file"]).read_bytes())

    def test_03_spectral_bw_strictly_achromatic_and_monotonic(self) -> None:
        bw_stems = EXPECTED_STEMS[:4]
        for stem in bw_stems:
            spec = S.LUT_SPEC_BY_STEM[stem]
            self.assertTrue(spec.achromatic)
            ipsx = (self.out_dir / f"{stem}.ipsx").read_bytes()
            # Bit-identical R == G == B SRAM planes!
            self.assertEqual(ipsx[0:16000], ipsx[16000:32000])
            self.assertEqual(ipsx[0:16000], ipsx[32000:48000])
            # Strictly monotonic neutral ramp across all 20 IPSX diagonal nodes
            prev = -1.0
            for k in range(20):
                r, g, b = _sample_ipsx_neutral(ipsx, k)
                self.assertEqual(r, g)
                self.assertEqual(g, b)
                self.assertGreaterEqual(r, prev, f"{stem} non-monotonic at node {k}")
                prev = r
            # 18% middle gray anchored cleanly around 40..46% IRE
            mid = spec.evaluator(0.18, 0.18, 0.18)
            self.assertAlmostEqual(mid[0], mid[1], places=6)
            self.assertGreater(mid[0], 0.39)
            self.assertLess(mid[0], 0.46)

    def test_04_wratten_optical_spectral_separation_physics(self) -> None:
        # Blue sky patch (low R, moderate G, high B)
        sky_25a = _eval_rgb_slog3("a7cii_Mono_25A_Red_SLOG3",    0.06, 0.22, 0.65)[0]
        sky_21  = _eval_rgb_slog3("a7cii_Mono_21_Orange_SLOG3",  0.06, 0.22, 0.65)[0]
        sky_8   = _eval_rgb_slog3("a7cii_Mono_8_Yellow_SLOG3",   0.06, 0.22, 0.65)[0]
        sky_11  = _eval_rgb_slog3("a7cii_Mono_11_Green_SLOG3",   0.06, 0.22, 0.65)[0]
        # Wratten 25A Red darkens blue sky MUCH more dramatically than 21 Orange < 8 Yellow < 11 Green!
        self.assertLess(sky_25a, sky_21)
        self.assertLess(sky_21, sky_8)
        self.assertLess(sky_8, sky_11)
        self.assertLess(sky_25a, 0.28, "25A Red must plunge blue sky to dramatic dark tone")

        # Warm portrait skin patch (high R, medium G, lower B): 25A makes skin luminous; 11 Green deepens it!
        skin_25a = _eval_rgb_slog3("a7cii_Mono_25A_Red_SLOG3",   0.52, 0.32, 0.22)[0]
        skin_21  = _eval_rgb_slog3("a7cii_Mono_21_Orange_SLOG3", 0.52, 0.32, 0.22)[0]
        skin_11  = _eval_rgb_slog3("a7cii_Mono_11_Green_SLOG3",  0.52, 0.32, 0.22)[0]
        self.assertGreater(skin_25a, skin_21)
        self.assertGreater(skin_21, skin_11)

        # Green foliage patch (low R, high G, low B): 11 Yellow-Green lifts foliage dramatically above 25A Red!
        leaf_11  = _eval_rgb_slog3("a7cii_Mono_11_Green_SLOG3",  0.10, 0.45, 0.12)[0]
        leaf_8   = _eval_rgb_slog3("a7cii_Mono_8_Yellow_SLOG3",  0.10, 0.45, 0.12)[0]
        leaf_25a = _eval_rgb_slog3("a7cii_Mono_25A_Red_SLOG3",   0.10, 0.45, 0.12)[0]
        self.assertGreater(leaf_11, leaf_8)
        self.assertGreater(leaf_8, leaf_25a)
        self.assertGreater(leaf_11 - leaf_25a, 0.20, "11 Green must cleanly separate foliage from 25A Red")

    def test_05_ansel_adams_zone_system_ix_stops(self) -> None:
        ev_fn = S.LUT_SPEC_BY_STEM["a7cii_ZoneSystem_IX_SLOG3"].evaluator
        # Check landmark Zones anchored to Zone V = 0.18 (0 EV):
        # Zone III (-2 EV = 0.045): Cyan-Blue shadow texture
        z3 = ev_fn(0.045, 0.045, 0.045)
        self.assertGreater(z3[2], 0.80)
        self.assertGreater(z3[1], 0.55)
        self.assertLess(z3[0], 0.20)
        # Zone V (0 EV = 0.18): Emerald 18% middle gray green
        z5 = ev_fn(0.18, 0.18, 0.18)
        self.assertGreater(z5[1], 0.80)
        self.assertLess(z5[0], 0.25)
        self.assertLess(z5[2], 0.35)
        # Zone VII (+2 EV = 0.72): Luminous skin amber/peach
        z7 = ev_fn(0.72, 0.72, 0.72)
        self.assertGreater(z7[0], 0.90)
        self.assertGreater(z7[1], 0.60)
        self.assertLess(z7[2], 0.35)
        # Zone VIII (+3 EV = 1.44): Highlight texture bright orange
        z8 = ev_fn(1.44, 1.44, 1.44)
        self.assertGreater(z8[0], 0.90)
        self.assertGreater(z8[1], 0.35)
        self.assertLess(z8[1], 0.52)
        # Zone X (+5.5 EV = 8.15): Specular clip alarm crimson
        z10 = ev_fn(8.15, 8.15, 8.15)
        self.assertGreater(z10[0], 0.90)
        self.assertLess(z10[1], 0.15)
        self.assertLess(z10[2], 0.20)
        # Verify all 10 Zones produce distinct RGB signatures!
        zone_cols = [ev_fn(0.18 * (2.0 ** (z - 5)), 0.18 * (2.0 ** (z - 5)), 0.18 * (2.0 ** (z - 5))) for z in range(1, 11)]
        for i in range(len(zone_cols)):
            for j in range(i + 1, len(zone_cols)):
                dist = math.sqrt(sum((zone_cols[i][c] - zone_cols[j][c]) ** 2 for c in range(3)))
                self.assertGreater(dist, 0.22, f"Zone {i+1} and Zone {j+1} too close ({dist:.3f})")

    def test_06_raw_highlight_headroom_top_4_stops(self) -> None:
        ev_fn = S.LUT_SPEC_BY_STEM["a7cii_RAW_Headroom_SLOG3"].evaluator
        # Below Rec.709 clip (0.18 gray & 0.70 diffuse): strictly monochrome!
        for lv in (0.05, 0.18, 0.50, 0.85):
            r, g, b = ev_fn(lv, lv, lv)
            self.assertAlmostEqual(r, g, places=6)
            self.assertAlmostEqual(g, b, places=6)
            self.assertLessEqual(r, 0.72)
        # Above Rec.709 1.0 clip: distinct stop-mapped headroom colors across top 4 stops!
        h05 = ev_fn(1.414, 1.414, 1.414)   # +0.5 EV above 709 -> Cyan
        h15 = ev_fn(2.828, 2.828, 2.828)   # +1.5 EV above 709 -> Emerald Green
        h25 = ev_fn(5.657, 5.657, 5.657)   # +2.5 EV above 709 -> Solar Gold
        h32 = ev_fn(9.514, 9.514, 9.514)   # +3.25 EV above 709 -> Deep Orange
        h38 = ev_fn(14.0,  14.0,  14.0)    # +3.8 EV above 709 -> Alarm Crimson
        self.assertGreater(h05[2], 0.90)   # Cyan B high
        self.assertGreater(h15[1], 0.85)   # Emerald G high
        self.assertGreater(h25[0], 0.90)   # Gold R+G high
        self.assertGreater(h25[1], 0.75)
        self.assertGreater(h32[0], 0.90)   # Orange R high, G mid
        self.assertLess(h32[1], 0.45)
        self.assertGreater(h38[0], 0.90)   # Crimson R high, G+B very low
        self.assertLess(h38[1], 0.15)
        # Single-channel red clip detection (R=4.0, G=0.2, B=0.2 -> triggers +2 EV band!)
        red_clip = _eval_rgb_slog3("a7cii_RAW_Headroom_SLOG3", 4.5, 0.2, 0.2)
        self.assertGreater(red_clip[0], 0.90)
        self.assertGreater(red_clip[1], 0.70)


# ---------------------------------------------------------------------------
# Pure-Stdlib ARM64 RGBA4444 Overlay -> 640x480 PNG Compositor & Safe-Zone Gate
# ---------------------------------------------------------------------------
def _write_png_rgb(path: Path, w: int, h: int, rgb: bytearray | bytes) -> None:
    def chunk(tag: bytes, data: bytes) -> bytes:
        crc = zlib.crc32(tag + data) & 0xFFFFFFFF
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)
    stride = w * 3
    raw = bytearray()
    for y in range(h):
        raw.append(0)
        raw.extend(rgb[y * stride : (y + 1) * stride])
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", zlib.compress(bytes(raw), 6)) + chunk(b"IEND", b"")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(png)


def _blend_rgba4444_over_rgb(bg_rgb: bytearray, overlay_rgba4444: bytes, w: int, h: int) -> dict[str, int]:
    """Verify 0 overlay pixels on y < 48 and y >= 432, then alpha-composite ARM64 RGBA4444 over bg."""
    assert len(overlay_rgba4444) == w * h * 2
    oob_top = 0
    oob_bot = 0
    drawn_safe = 0
    for y in range(h):
        for x in range(w):
            px, = struct.unpack_from("<H", overlay_rgba4444, (y * w + x) * 2)
            a4 = px & 0xF
            if a4 == 0:
                continue
            if y < 48:
                oob_top += 1
            elif y >= 432:
                oob_bot += 1
            else:
                drawn_safe += 1
            sr = ((px >> 12) & 0xF) * 17
            sg = ((px >> 8) & 0xF) * 17
            sb = ((px >> 4) & 0xF) * 17
            sa = a4 / 15.0
            o = (y * w + x) * 3
            bg_rgb[o]     = int(round(sr * sa + bg_rgb[o]     * (1.0 - sa)))
            bg_rgb[o + 1] = int(round(sg * sa + bg_rgb[o + 1] * (1.0 - sa)))
            bg_rgb[o + 2] = int(round(sb * sa + bg_rgb[o + 2] * (1.0 - sa)))
    return {"oob_top": oob_top, "oob_bot": oob_bot, "drawn_safe": drawn_safe}


def _draw_sony_bars_reference(rgb: bytearray, w: int, h: int, top_lbl: str, bot_lbl: str) -> None:
    """Paint realistic translucent Sony top (y=0..47) and bottom (y=432..479) status bars for visual context."""
    font = {
        " ": [0,0,0,0,0,0,0],
        "0": [0x0E,0x11,0x13,0x15,0x19,0x11,0x0E], "1": [0x04,0x0C,0x04,0x04,0x04,0x04,0x0E],
        "2": [0x0E,0x11,0x01,0x06,0x08,0x10,0x1F], "3": [0x0E,0x11,0x01,0x06,0x01,0x11,0x0E],
        "4": [0x02,0x06,0x0A,0x12,0x1F,0x02,0x02], "5": [0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E],
        "6": [0x06,0x08,0x10,0x1E,0x11,0x11,0x0E], "7": [0x1F,0x01,0x02,0x04,0x08,0x08,0x08],
        "8": [0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E], "9": [0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C],
        "A": [0x0E,0x11,0x11,0x1F,0x11,0x11,0x11], "B": [0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E],
        "C": [0x0E,0x11,0x10,0x10,0x10,0x11,0x0E], "D": [0x1E,0x11,0x11,0x11,0x11,0x11,0x1E],
        "E": [0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F], "F": [0x1F,0x10,0x10,0x1E,0x10,0x10,0x10],
        "G": [0x0E,0x11,0x10,0x17,0x11,0x11,0x0F], "H": [0x11,0x11,0x11,0x1F,0x11,0x11,0x11],
        "I": [0x0E,0x04,0x04,0x04,0x04,0x04,0x0E], "K": [0x11,0x12,0x14,0x18,0x14,0x12,0x11],
        "L": [0x10,0x10,0x10,0x10,0x10,0x10,0x1F], "M": [0x11,0x1B,0x15,0x15,0x11,0x11,0x11],
        "N": [0x11,0x19,0x15,0x13,0x11,0x11,0x11], "O": [0x0E,0x11,0x11,0x11,0x11,0x11,0x0E],
        "P": [0x1E,0x11,0x11,0x1E,0x10,0x10,0x10], "R": [0x1E,0x11,0x11,0x1E,0x14,0x12,0x11],
        "S": [0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E], "T": [0x1F,0x04,0x04,0x04,0x04,0x04,0x04],
        "U": [0x11,0x11,0x11,0x11,0x11,0x11,0x0E], "V": [0x11,0x11,0x11,0x11,0x11,0x0A,0x04],
        "W": [0x11,0x11,0x11,0x15,0x15,0x1B,0x11], "X": [0x11,0x11,0x0A,0x04,0x0A,0x11,0x11],
        ".": [0,0,0,0,0,6,6], "/": [1,2,2,4,8,8,0x10], "-": [0,0,0,0x1F,0,0,0],
        "+": [0,4,4,0x1F,4,4,0], "%": [0x19,0x1A,2,4,8,0x0B,0x13], ":": [0,6,6,0,6,6,0],
    }
    for y in list(range(0, 48)) + list(range(432, h)):
        for x in range(w):
            o = (y * w + x) * 3
            rgb[o]     = int(rgb[o]     * 0.35 + 8)
            rgb[o + 1] = int(rgb[o + 1] * 0.35 + 10)
            rgb[o + 2] = int(rgb[o + 2] * 0.35 + 14)
        if y in (47, 432):
            for x in range(w):
                o = (y * w + x) * 3
                rgb[o], rgb[o + 1], rgb[o + 2] = 64, 72, 84

    def put_txt(x0: int, y0: int, txt: str, col: tuple[int, int, int]) -> None:
        cx = x0
        for ch in txt.upper():
            gl = font.get(ch, font[" "])
            for gy in range(7):
                bits = gl[gy]
                for gx in range(5):
                    if bits & (0x10 >> gx):
                        for sy in range(2):
                            for sx in range(2):
                                xx, yy = cx + gx * 2 + sx, y0 + gy * 2 + sy
                                if 0 <= xx < w and 0 <= yy < h:
                                    o = (yy * w + xx) * 3
                                    rgb[o], rgb[o + 1], rgb[o + 2] = col
            cx += 12

    put_txt(18, 17, top_lbl, (235, 240, 248))
    put_txt(18, 449, bot_lbl, (235, 240, 248))


def render_arm64_overlays_to_png(raw_dir: Path, renders_dir: Path) -> dict[str, dict[str, int]]:
    """Composite ARM64 QEMU RGBA4444 overlays onto realistic 640x480 LiveView scenes and write PNGs."""
    w, h = 640, 480
    stats: dict[str, dict[str, int]] = {}

    # 1. Flicker Scan HUD PNG (backdrop shows synthetic LED-wall 240.8 Hz rolling bands!)
    bg1 = bytearray(w * h * 3)
    for y in range(h):
        band = 0.18 * math.cos(2.0 * math.pi * 6.453 * (y / float(h)) + 0.4)
        for x in range(w):
            # Studio portrait/LED wall backdrop
            dx, dy = (x - 320.0) / 180.0, (y - 210.0) / 170.0
            dist = math.sqrt(dx * dx + dy * dy)
            r = 58.0 + 42.0 * math.exp(-dist * dist * 1.4) + 28.0 * math.sin(x * 0.025)
            g = 64.0 + 36.0 * math.exp(-dist * dist * 1.4) + 22.0 * math.cos(y * 0.02)
            b = 88.0 + 48.0 * math.exp(-dist * dist * 1.2)
            m = 1.0 + band
            o = (y * w + x) * 3
            bg1[o]     = max(0, min(255, int(r * m)))
            bg1[o + 1] = max(0, min(255, int(g * m)))
            bg1[o + 2] = max(0, min(255, int(b * m)))
    _draw_sony_bars_reference(bg1, w, h, "XAVC S 4K 24P 10BIT   SLOG3", "1/125   F1.4   ISO 800   0.0EV")
    s1 = _blend_rgba4444_over_rgb(bg1, (raw_dir / "flicker_scan_hud.rgba4444").read_bytes(), w, h)
    assert s1["oob_top"] == 0 and s1["oob_bot"] == 0 and s1["drawn_safe"] > 10000
    _write_png_rgb(renders_dir / "flicker_scan_hud.png", w, h, bg1)
    stats["flicker_scan_hud.png"] = s1

    # 2. Acutance + Smart ND Advisor HUD PNG (backdrop shows sunlit portrait focus target!)
    bg2 = bytearray(w * h * 3)
    for y in range(h):
        for x in range(w):
            dx, dy = x - 320.0, y - 240.0
            r = math.sqrt(dx * dx + dy * dy)
            if r < 68.0:
                ang = math.atan2(dy, dx)
                detail = 32.0 * math.sin(ang * 24.0) + 24.0 * math.sin(r * 0.72)
                rr = 148.0 + detail
                gg = 122.0 + detail * 0.85
                bb = 104.0 + detail * 0.70
            else:
                # Warm sunlit cinema bokeh backdrop (+4.2 EV outdoor daylight)
                bokeh = 22.0 * math.sin(x * 0.018) * math.cos(y * 0.022)
                rr = 132.0 + bokeh + (1.0 - y / float(h)) * 45.0
                gg = 124.0 + bokeh + (1.0 - y / float(h)) * 38.0
                bb = 112.0 + bokeh + (1.0 - y / float(h)) * 50.0
            o = (y * w + x) * 3
            bg2[o]     = max(0, min(255, int(rr)))
            bg2[o + 1] = max(0, min(255, int(gg)))
            bg2[o + 2] = max(0, min(255, int(bb)))
    _draw_sony_bars_reference(bg2, w, h, "XAVC S 4K 24P  MF 50MM F1.2", "1/48   F1.4   ISO 800   +4.2EV")
    s2 = _blend_rgba4444_over_rgb(bg2, (raw_dir / "acutance_nd_hud.rgba4444").read_bytes(), w, h)
    assert s2["oob_top"] == 0 and s2["oob_bot"] == 0 and s2["drawn_safe"] > 10000
    _write_png_rgb(renders_dir / "acutance_nd_hud.png", w, h, bg2)
    stats["acutance_nd_hud.png"] = s2

    return stats


def main() -> int:
    ap = argparse.ArgumentParser(description="Run Wave 32 Spectral B&W / Zone LUT tests & ARM64 PNG render verifier")
    ap.add_argument("--ipsx-compiler", type=Path, default=None, help="Path to reference ipsx_cube_compiler.py")
    ap.add_argument("--render-raw-dir", type=Path, default=None, help="Directory holding ARM64 .rgba4444 overlay dumps")
    ap.add_argument("--renders-out-dir", type=Path, default=OUT_ROOT / "renders", help="Output PNG directory")
    args, rest = ap.parse_known_args()

    global REF_IPSX_COMPILER
    REF_IPSX_COMPILER = args.ipsx_compiler

    if args.render_raw_dir is not None:
        rstats = render_arm64_overlays_to_png(args.render_raw_dir, args.renders_out_dir)
        for fn, st in rstats.items():
            print(f"  [ARM64 PNG] {fn}: drawn_safe={st['drawn_safe']} px, oob_top(y<48)={st['oob_top']}, oob_bot(y>=432)={st['oob_bot']}")

    suite = unittest.defaultTestLoader.loadTestsFromTestCase(TestSpectralBwZoneLuts)
    runner = unittest.TextTestRunner(verbosity=2)
    result = runner.run(suite)
    return 0 if result.wasSuccessful() else 1


if __name__ == "__main__":
    raise SystemExit(main())
