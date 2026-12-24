#!/usr/bin/env python3
"""Unit tests for Wave 32 Still-to-LUT Cloner (`still_to_lut_cloner.py`).

Pure Python 3.10+ standard library — zero external dependencies, zero PII/host paths.
Verifies:
  1. Pure-stdlib PNG decoder across all 5 RFC 2083 scanline filters (None/Sub/Up/Avg/Paeth),
     RGB & RGBA 8-bit PNGs, plus PPM (P6/P3), BMP (24/32-bit), and raw RGB stats dicts.
  2. Deterministic synthesis of 4 distinct cinematic looks:
       - Teal-Orange Night
       - Warm Kodak Golden Hour
       - Bleach-Bypass Noir
       - Emerald Cyberpunk
  3. Exact 48,128 B Sony IPSX hardware binary compile + byte-for-byte SHA-256 parity with
     reference `ipsx_cube_compiler.py`.
  4. Adaptive 123-deg human skin-tone protection (< 6 deg OKLab hue delta across all 4 looks).
  5. Smooth 33^3 LUT monotonicity, [0.0, 1.0] gamut, zero NaN/Inf (S-Log3 & Rec.709 inputs).
  6. 6-swatch cinema palette JSON (`hex`, `oklab`, `contrast_ratio`, `wb_shift_hint`, `dominant_harmony`).
  7. Live source-frame calibration (relative source -> reference Cholesky transfer).
  8. Strict rejection of corrupt, truncated, bad-CRC, invalid-filter, oversized, & zip-bomb PNGs.
"""
from __future__ import annotations

import hashlib
import json
import math
import os
from pathlib import Path
import struct
import sys
import tempfile
import unittest
import zlib

TESTS_DIR = Path(__file__).resolve().parent
TOOLS_DIR = TESTS_DIR.parent
OUT_ROOT = TOOLS_DIR.parent

sys.path.insert(0, str(TOOLS_DIR))
import still_to_lut_cloner as cloner  # noqa: E402


def _load_reference_ipsx_compiler():
    """Locate reference `ipsx_cube_compiler.py` via env var or sibling tools directory."""
    candidates: list[Path] = []
    env_dir = os.environ.get("A7CII_IPSX_COMPILER_DIR", "").strip()
    if env_dir:
        candidates.append(Path(env_dir))
    candidates.extend([
        TOOLS_DIR,
        OUT_ROOT.parent / "sony-a7cii-feature-research" / "tools",
        OUT_ROOT.parent.parent / "sony-a7cii-feature-research" / "tools",
    ])
    for cand in candidates:
        if (cand / "ipsx_cube_compiler.py").is_file():
            cstr = str(cand)
            if cstr not in sys.path:
                sys.path.append(cstr)
            import ipsx_cube_compiler as ref_ic  # type: ignore[import-not-found]
            return ref_ic
    return None


REF_IPSX = _load_reference_ipsx_compiler()


def _clamp_u8(v: float) -> int:
    return max(0, min(255, int(round(v * 255.0))))


def _make_synthetic_still_rgb(look: str, w: int = 96, h: int = 54) -> bytes:
    """Synthesize deterministic 96x54 cinematic movie stills with distinct OKLab tonal signatures."""
    buf = bytearray(w * h * 3)
    idx = 0
    for y in range(h):
        ny = y / float(max(1, h - 1))
        for x in range(w):
            nx = x / float(max(1, w - 1))
            # Smooth cinema lighting gradient: dark shadows -> midtones -> highlights
            luma = max(0.0, min(1.0, 0.04 + 0.90 * (0.65 * (1.0 - ny) + 0.35 * nx)))
            wave = 0.08 * math.sin(nx * math.pi * 3.0) * math.cos(ny * math.pi * 2.0)

            if look == "teal_orange_night":
                # Deep cyan-teal shadows + saturated warm orange practical highlights
                sh = max(0.0, 1.0 - luma * 1.8)
                hi = max(0.0, (luma - 0.45) / 0.55)
                r = luma * 0.82 - 0.14 * sh + 0.32 * hi + 0.5 * wave
                g = luma * 0.88 + 0.06 * sh + 0.10 * hi
                b = luma * 0.78 + 0.24 * sh - 0.26 * hi - 0.4 * wave
            elif look == "warm_kodak_golden":
                # Warm golden-hour sunlit look with creamy amber highlights & lifted golden shadows
                r = 0.08 + luma * 0.94 + 0.09 * math.sin(luma * math.pi) + 0.3 * wave
                g = 0.06 + luma * 0.82 + 0.04 * math.sin(luma * math.pi)
                b = 0.04 + luma * 0.58 - 0.04 * luma + 0.2 * wave
            elif look == "bleach_bypass_noir":
                # High-contrast silver-retention low-saturation steel noir
                c_luma = (luma ** 1.35) if luma < 0.5 else (1.0 - ((1.0 - luma) ** 1.35))
                r = c_luma * 0.97 + 0.01 * wave
                g = c_luma * 0.99
                b = c_luma * 1.03 - 0.01 * wave
            elif look == "emerald_cyberpunk":
                # Moody neon emerald-green shadows/midtones + cyan-emerald highlights
                mid = math.sin(luma * math.pi)
                r = luma * 0.46 - 0.08 * mid + 0.4 * wave
                g = 0.06 + luma * 0.92 + 0.18 * mid
                b = 0.05 + luma * 0.72 + 0.08 * mid - 0.3 * wave
            else:
                raise ValueError(f"Unknown look '{look}'")

            buf[idx] = _clamp_u8(r)
            buf[idx + 1] = _clamp_u8(g)
            buf[idx + 2] = _clamp_u8(b)
            idx += 3
    return bytes(buf)


def _make_bmp_24(width: int, height: int, rgb_bytes: bytes, top_down: bool = False) -> bytes:
    stride = ((width * 3 + 3) // 4) * 4
    img_size = stride * height
    file_size = 54 + img_size
    file_hdr = struct.pack("<2sIHHI", b"BM", file_size, 0, 0, 54)
    h_val = -height if top_down else height
    dib_hdr = struct.pack("<IiiHHIIiiII", 40, width, h_val, 1, 24, 0, img_size, 2835, 2835, 0, 0)
    payload = bytearray(img_size)
    for y in range(height):
        src_y = y if top_down else (height - 1 - y)
        row_off = y * stride
        for x in range(width):
            s = (src_y * width + x) * 3
            d = row_off + x * 3
            payload[d] = rgb_bytes[s + 2]
            payload[d + 1] = rgb_bytes[s + 1]
            payload[d + 2] = rgb_bytes[s]
    return file_hdr + dib_hdr + bytes(payload)


def _oklab_hue_delta_deg(rgb1: tuple[float, float, float], rgb2: tuple[float, float, float]) -> float:
    _, a1, b1 = cloner.srgb_to_oklab(*rgb1)
    _, a2, b2 = cloner.srgb_to_oklab(*rgb2)
    h1 = math.degrees(math.atan2(b1, a1)) % 360.0
    h2 = math.degrees(math.atan2(b2, a2)) % 360.0
    return abs(((h2 - h1 + 180.0) % 360.0) - 180.0)


class StillToLutClonerTests(unittest.TestCase):
    def test_png_decoder_all_five_filters_rgb_and_rgba(self) -> None:
        w, h = 23, 17
        rgb = _make_synthetic_still_rgb("teal_orange_night", w=w, h=h)
        for ftype in (0, 1, 2, 3, 4):
            with self.subTest(filter_type=ftype, mode="RGB"):
                png = cloner.encode_png_bytes(w, h, rgb, color_type=2, filter_type=ftype)
                img = cloner.decode_png_bytes(png)
                self.assertEqual((img.width, img.height), (w, h))
                self.assertEqual(img.source_format, "PNG")
                self.assertEqual(img.rgb_bytes, rgb)

        # RGBA 8-bit PNG with Paeth filter
        rgba = bytearray(w * h * 4)
        for i in range(w * h):
            rgba[i * 4:i * 4 + 3] = rgb[i * 3:i * 3 + 3]
            rgba[i * 4 + 3] = 255 if (i % 7 != 0) else 0
        png_rgba = cloner.encode_png_bytes(w, h, bytes(rgba), color_type=6, filter_type=4)
        img_rgba = cloner.decode_png_bytes(png_rgba)
        self.assertEqual((img_rgba.width, img_rgba.height), (w, h))
        self.assertEqual(img_rgba.rgb_bytes, rgb)
        self.assertIsNotNone(img_rgba.alpha_bytes)

    def test_ppm_p6_p3_bmp_and_rgb_stats_inputs(self) -> None:
        w, h = 16, 12
        rgb = _make_synthetic_still_rgb("warm_kodak_golden", w=w, h=h)

        # PPM P6
        ppm_p6 = f"P6\n# synthetic still\n{w} {h}\n255\n".encode("ascii") + rgb
        img_p6 = cloner.decode_image_bytes(ppm_p6)
        self.assertEqual((img_p6.width, img_p6.height), (w, h))
        self.assertEqual(img_p6.rgb_bytes, rgb)

        # PPM P3
        vals = " ".join(str(b) for b in rgb)
        ppm_p3 = f"P3\n{w} {h}\n255\n{vals}\n".encode("ascii")
        img_p3 = cloner.decode_image_bytes(ppm_p3)
        self.assertEqual(img_p3.rgb_bytes, rgb)

        # BMP 24-bit bottom-up and top-down
        for td in (False, True):
            bmp = _make_bmp_24(w, h, rgb, top_down=td)
            img_bmp = cloner.decode_image_bytes(bmp)
            self.assertEqual((img_bmp.width, img_bmp.height), (w, h))
            self.assertEqual(img_bmp.rgb_bytes, rgb)

        # Raw RGB stats dict
        stats_res = cloner.clone_still_to_lut(
            {
                "shadow_rgb": [18, 42, 54],
                "mid_rgb": [112, 118, 110],
                "highlight_rgb": [244, 212, 166],
            },
            title="Stats_Still_Clone",
            size=17,
        )
        self.assertEqual(len(stats_res.ipsx_bytes), cloner.IPSX_BIN_SIZE)
        self.assertTrue(stats_res.validation["valid"])

    def test_four_cinematic_looks_deterministic_ipsx_skin_and_monotonicity(self) -> None:
        looks = (
            ("teal_orange_night", "Teal_Orange_Night"),
            ("warm_kodak_golden", "Warm_Kodak_Golden"),
            ("bleach_bypass_noir", "Bleach_Bypass_Noir"),
            ("emerald_cyberpunk", "Emerald_Cyberpunk"),
        )
        # Canonical human skin tones across the 123-deg cone (MacBeth CC1/CC2, Warm, I-Line)
        skin_patches = (
            ("DarkSkin_CC1", (0x73 / 255.0, 0x52 / 255.0, 0x44 / 255.0)),
            ("LightSkin_CC2", (0xC2 / 255.0, 0x96 / 255.0, 0x82 / 255.0)),
            ("WarmPortrait", (0xD9 / 255.0, 0xA7 / 255.0, 0x8B / 255.0)),
            ("Rec709_I_123", (0.78, 0.56, 0.44)),
        )

        cube_hashes: dict[str, str] = {}
        ipsx_hashes: dict[str, str] = {}
        harmonies: dict[str, str] = {}

        for look_id, title in looks:
            with self.subTest(look=look_id):
                rgb = _make_synthetic_still_rgb(look_id, w=96, h=54)
                png = cloner.encode_png_bytes(96, 54, rgb, color_type=2, filter_type=4)

                res1 = cloner.clone_still_to_lut(png, title=title, size=33, input_space="slog3_sgamut3cine")
                res2 = cloner.clone_still_to_lut(png, title=title, size=33, input_space="slog3_sgamut3cine")

                # 1. Exact determinism
                self.assertEqual(res1.cube_sha256, res2.cube_sha256)
                self.assertEqual(res1.ipsx_sha256, res2.ipsx_sha256)
                self.assertEqual(res1.palette, res2.palette)

                # 2. Validated 33^3 .cube + smooth monotonic neutral ramp + [0, 1] gamut + zero NaN/Inf
                self.assertIn("LUT_3D_SIZE 33", res1.cube_text)
                self.assertTrue(res1.validation["valid"])
                self.assertEqual(res1.validation["entries"], 33 ** 3)
                self.assertTrue(res1.validation["neutral_monotonic"])
                self.assertTrue(res1.validation["zero_nan_inf"])
                self.assertGreaterEqual(res1.validation["gamut_min"], 0.0)
                self.assertLessEqual(res1.validation["gamut_max"], 1.0)
                self.assertLess(res1.validation["max_neutral_step"], 0.14)

                # 3. Exact 48,128 B Sony IPSX hardware binary & byte-for-byte parity with reference compiler
                self.assertEqual(len(res1.ipsx_bytes), 48128)
                if REF_IPSX is not None:
                    rn, rtbl, _ = REF_IPSX.parse_cube_text(res1.cube_text)
                    self.assertEqual(rn, 33)
                    ref_blob = REF_IPSX.compile_table_to_ipsx(rn, rtbl)
                    self.assertEqual(len(ref_blob), 48128)
                    self.assertEqual(
                        res1.ipsx_bytes,
                        ref_blob,
                        f"IPSX binary for {look_id} diverged from ipsx_cube_compiler.py!",
                    )
                    self.assertEqual(res1.ipsx_sha256, hashlib.sha256(ref_blob).hexdigest())

                # 4. 6-swatch cinema palette JSON completeness
                pal = res1.palette
                self.assertEqual(pal["swatch_count"], 6)
                self.assertEqual(len(pal["hex"]), 6)
                self.assertEqual(len(pal["oklab"]), 6)
                self.assertEqual(len(pal["swatches"]), 6)
                for hx in pal["hex"]:
                    self.assertRegex(hx, r"^#[0-9a-f]{6}$")
                self.assertGreater(pal["contrast_ratio"], 1.5)
                self.assertIn("sony_wb_grid", pal["wb_shift_hint"])
                self.assertTrue(bool(pal["dominant_harmony"]))

                # 5. Adaptive 123-deg skin-tone protection (< 6 deg OKLab hue delta!)
                for patch_name, patch_rgb in skin_patches:
                    out_prot = cloner.evaluate_cloned_grade_rec709(
                        *patch_rgb, res1.profile, strength=0.80, skin_protect=0.90
                    )
                    delta_deg = _oklab_hue_delta_deg(patch_rgb, out_prot)
                    self.assertLess(
                        delta_deg,
                        6.0,
                        f"{look_id} shifted {patch_name} by {delta_deg:.2f} deg (>= 6.0 deg limit!)",
                    )

                cube_hashes[look_id] = res1.cube_sha256
                ipsx_hashes[look_id] = res1.ipsx_sha256
                harmonies[look_id] = pal["dominant_harmony"]

        # All 4 cinematic looks must synthesize genuinely distinct LUTs & IPSX binaries
        self.assertEqual(len(set(cube_hashes.values())), 4)
        self.assertEqual(len(set(ipsx_hashes.values())), 4)
        # Specific harmony checks for signature cinema looks
        self.assertEqual(harmonies["teal_orange_night"], "complementary_teal_orange")
        self.assertEqual(harmonies["bleach_bypass_noir"], "monochromatic_noir")
        self.assertEqual(harmonies["emerald_cyberpunk"], "emerald_cyberpunk_cool")

        # Verify skin-tone protection measurably reduces hue shift on aggressive Emerald Cyberpunk
        em_rgb = _make_synthetic_still_rgb("emerald_cyberpunk", w=64, h=36)
        em_prof = cloner.analyze_reference_still(cloner.encode_png_bytes(64, 36, em_rgb))
        skin = (0xC2 / 255.0, 0x96 / 255.0, 0x82 / 255.0)
        unprot = cloner.evaluate_cloned_grade_rec709(*skin, em_prof, strength=0.85, skin_protect=0.0)
        prot = cloner.evaluate_cloned_grade_rec709(*skin, em_prof, strength=0.85, skin_protect=0.90)
        self.assertGreater(_oklab_hue_delta_deg(skin, unprot), _oklab_hue_delta_deg(skin, prot) + 10.0)

    def test_rec709_input_space_and_source_frame_calibration(self) -> None:
        ref_png = cloner.encode_png_bytes(48, 32, _make_synthetic_still_rgb("warm_kodak_golden", 48, 32))
        src_png = cloner.encode_png_bytes(48, 32, _make_synthetic_still_rgb("teal_orange_night", 48, 32))

        res_no_src = cloner.clone_still_to_lut(ref_png, title="Rec709_NoSrc", size=33, input_space="rec709")
        res_with_src = cloner.clone_still_to_lut(
            ref_png, source_frame=src_png, title="Rec709_WithSrc", size=33, input_space="rec709"
        )
        self.assertTrue(res_no_src.validation["valid"])
        self.assertTrue(res_with_src.validation["valid"])
        self.assertFalse(res_no_src.profile.has_source_frame)
        self.assertTrue(res_with_src.profile.has_source_frame)
        self.assertNotEqual(res_no_src.ipsx_sha256, res_with_src.ipsx_sha256)
        self.assertEqual(len(res_with_src.ipsx_bytes), 48128)

    def test_corrupt_and_oversized_png_rejection(self) -> None:
        valid_png = cloner.encode_png_bytes(8, 8, _make_synthetic_still_rgb("teal_orange_night", 8, 8))

        # 1. Bad signature
        with self.assertRaises(ValueError):
            cloner.decode_png_bytes(b"NOT_A_PNG" + valid_png[8:])

        # 2. Corrupt chunk CRC-32 (flip last byte of IDAT payload)
        corrupt_crc = bytearray(valid_png)
        corrupt_crc[36] ^= 0x5A
        with self.assertRaises(ValueError):
            cloner.decode_png_bytes(bytes(corrupt_crc))

        # 3. Truncated PNG (missing IEND)
        with self.assertRaises(ValueError):
            cloner.decode_png_bytes(valid_png[:-12])

        # 4. Oversized dimensions in valid-CRC IHDR (16000 x 16000)
        def _chunk(ctype: bytes, payload: bytes) -> bytes:
            crc = zlib.crc32(ctype + payload) & 0xFFFFFFFF
            return struct.pack(">I", len(payload)) + ctype + payload + struct.pack(">I", crc)

        huge_ihdr = struct.pack(">IIBBBBB", 16000, 16000, 8, 2, 0, 0, 0)
        huge_png = b"\x89PNG\r\n\x1a\n" + _chunk(b"IHDR", huge_ihdr) + _chunk(b"IDAT", zlib.compress(b"\x00")) + _chunk(b"IEND", b"")
        with self.assertRaises(ValueError):
            cloner.decode_png_bytes(huge_png)

        # 5. Invalid scanline filter type (filter = 9)
        bad_scan_ihdr = struct.pack(">IIBBBBB", 4, 4, 8, 2, 0, 0, 0)
        bad_scan_raw = b"\x09" + b"\x00" * 12 + (b"\x00" + b"\x00" * 12) * 3
        bad_scan_png = (
            b"\x89PNG\r\n\x1a\n"
            + _chunk(b"IHDR", bad_scan_ihdr)
            + _chunk(b"IDAT", zlib.compress(bad_scan_raw))
            + _chunk(b"IEND", b"")
        )
        with self.assertRaises(ValueError):
            cloner.decode_png_bytes(bad_scan_png)

        # 6. Oversized file exceeding MAX_IMAGE_FILE_BYTES
        oversized = b"\x89PNG\r\n\x1a\n" + b"\x00" * (cloner.MAX_IMAGE_FILE_BYTES + 16)
        with self.assertRaises(ValueError):
            cloner.decode_png_bytes(oversized)

        # 7. Zlib decompression bomb (> 64 MiB uncompressed from ~68 KB compressed zeros)
        bomb_ihdr = struct.pack(">IIBBBBB", 4000, 4000, 8, 6, 0, 0, 0)  # 4000*4000 = 16M px (< 24M), raw > 64 MiB!
        bomb_comp = zlib.compress(b"\x00" * (65 * 1024 * 1024), level=1)
        bomb_png = b"\x89PNG\r\n\x1a\n" + _chunk(b"IHDR", bomb_ihdr) + _chunk(b"IDAT", bomb_comp) + _chunk(b"IEND", b"")
        with self.assertRaises(ValueError):
            cloner.decode_png_bytes(bomb_png)

    def test_cli_end_to_end_exports(self) -> None:
        with tempfile.TemporaryDirectory() as td_s:
            td = Path(td_s)
            still_p = td / "ref_golden.png"
            still_p.write_bytes(cloner.encode_png_bytes(32, 24, _make_synthetic_still_rgb("warm_kodak_golden", 32, 24)))
            out_cube = td / "out.cube"
            out_ipsx = td / "out.ipsx"
            out_pal = td / "out_palette.json"

            rc = cloner.main([
                "--still", str(still_p),
                "--title", "Golden_CLI_Test",
                "--size", "33",
                "--out-cube", str(out_cube),
                "--out-ipsx", str(out_ipsx),
                "--out-palette", str(out_pal),
            ])
            self.assertEqual(rc, 0)
            self.assertTrue(out_cube.is_file())
            self.assertEqual(out_ipsx.stat().st_size, 48128)
            pal = json.loads(out_pal.read_text(encoding="utf-8"))
            self.assertEqual(len(pal["hex"]), 6)

    def test_png_grayscale_plte_and_bmp32_support(self) -> None:
        def _chunk(ctype: bytes, payload: bytes) -> bytes:
            crc = zlib.crc32(ctype + payload) & 0xFFFFFFFF
            return struct.pack(">I", len(payload)) + ctype + payload + struct.pack(">I", crc)

        # 8-bit Grayscale PNG (color_type=0)
        w, h = 8, 6
        gray_raw = b"".join(b"\x00" + bytes((x * 30 + y * 10) & 0xFF for x in range(w)) for y in range(h))
        gray_ihdr = struct.pack(">IIBBBBB", w, h, 8, 0, 0, 0, 0)
        gray_png = b"\x89PNG\r\n\x1a\n" + _chunk(b"IHDR", gray_ihdr) + _chunk(b"IDAT", zlib.compress(gray_raw)) + _chunk(b"IEND", b"")
        g_img = cloner.decode_png_bytes(gray_png)
        self.assertEqual((g_img.width, g_img.height), (w, h))
        self.assertEqual(g_img.rgb_bytes[0:3], bytes([0, 0, 0]))
        self.assertEqual(g_img.rgb_bytes[3:6], bytes([30, 30, 30]))

        # 8-bit Indexed PLTE PNG (color_type=3)
        plte = bytes([10, 40, 80, 220, 140, 50])
        idx_raw = b"".join(b"\x00" + bytes((x + y) % 2 for x in range(w)) for y in range(h))
        idx_ihdr = struct.pack(">IIBBBBB", w, h, 8, 3, 0, 0, 0)
        idx_png = (
            b"\x89PNG\r\n\x1a\n"
            + _chunk(b"IHDR", idx_ihdr)
            + _chunk(b"PLTE", plte)
            + _chunk(b"IDAT", zlib.compress(idx_raw))
            + _chunk(b"IEND", b"")
        )
        p_img = cloner.decode_png_bytes(idx_png)
        self.assertEqual(p_img.rgb_bytes[0:3], bytes([10, 40, 80]))
        self.assertEqual(p_img.rgb_bytes[3:6], bytes([220, 140, 50]))

        # Uncompressed 32-bit BGRA BMP
        file_hdr = struct.pack("<2sIHHI", b"BM", 54 + 4 * 4 * 4, 0, 0, 54)
        dib_hdr = struct.pack("<IiiHHIIiiII", 40, 4, -4, 1, 32, 0, 64, 2835, 2835, 0, 0)
        bgra = bytes([100, 150, 200, 255] * 16)
        b_img = cloner.decode_bmp_bytes(file_hdr + dib_hdr + bgra)
        self.assertEqual(b_img.rgb_bytes[0:3], bytes([200, 150, 100]))

    def test_oklab_roundtrip_accuracy(self) -> None:
        samples = (
            (0.0, 0.0, 0.0),
            (1.0, 1.0, 1.0),
            (0.5, 0.5, 0.5),
            (0.82, 0.54, 0.39),
            (0.12, 0.48, 0.62),
            (0.20, 0.72, 0.38),
        )
        for r, g, b in samples:
            L, a, b_ = cloner.srgb_to_oklab(r, g, b)
            ro, go, bo = cloner.oklab_to_srgb_gamut_mapped(L, a, b_)
            self.assertAlmostEqual(r, ro, places=4)
            self.assertAlmostEqual(g, go, places=4)
            self.assertAlmostEqual(b, bo, places=4)


if __name__ == "__main__":
    unittest.main(verbosity=2)
