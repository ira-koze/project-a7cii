#!/usr/bin/env python3
"""Comprehensive pure-stdlib unit tests for `tools/sooc_recipe_studio.py`."""
from __future__ import annotations

import io
import json
import sys
import tempfile
import unittest
from contextlib import redirect_stdout
from pathlib import Path

_TOOLS_DIR = Path(__file__).resolve().parent.parent
if str(_TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(_TOOLS_DIR))

import ipsx_cube_compiler as ipsx  # noqa: E402
import sooc_recipe_studio as srs  # noqa: E402


class TestSoocRecipeStudio(unittest.TestCase):
    def test_builtin_catalog_completeness(self) -> None:
        items = srs.list_builtin_recipes()
        ids = {it["recipe_id"] for it in items}
        required = {
            "classic_cuban_neg",
            "reggies_portra",
            "cinestill_night_mist",
            "leica_monochrom_hc",
            "kodak_gold_summer",
            "ricoh_positive_hdf",
            "fuji_velvia_chrome",
            "kodak_trix_street",
        }
        self.assertTrue(required.issubset(ids), f"Missing recipes: {required - ids}")
        for it in items:
            self.assertIn(it["optical_mist"], srs.MIST_MODES)
            self.assertIn(it["color_chrome"], srs.CHROME_MODES)
            self.assertTrue(0 <= it["stock_grain_level"] <= 9)

    def test_color_science_monotonicity_and_invariants(self) -> None:
        for rid, spec in srs.BUILTIN_RECIPES.items():
            gp = spec.grading
            prev_luma = -1.0
            for step in range(33):
                v = step / 32.0
                r, g, b = srs.evaluate_grading_rgb(v, v, v, gp)
                self.assertTrue(0.0 <= r <= 1.0 and 0.0 <= g <= 1.0 and 0.0 <= b <= 1.0, rid)
                luma = 0.2126 * r + 0.7152 * g + 0.0722 * b
                self.assertGreaterEqual(luma + 1e-6, prev_luma, f"Non-monotonic gray ramp on {rid} @ step {step}")
                prev_luma = luma
                if gp.monochrome:
                    self.assertAlmostEqual(r, g, places=7)
                    self.assertAlmostEqual(g, b, places=7)

        # Monochrome recipe must produce R == G == B even on saturated RGB inputs
        mono = srs.BUILTIN_RECIPES["leica_monochrom_hc"].grading
        for rgb in ((1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.1, 0.4, 0.9)):
            r, g, b = srs.evaluate_grading_rgb(*rgb, mono)
            self.assertAlmostEqual(r, g, places=7)
            self.assertAlmostEqual(g, b, places=7)

        # Warm negative recipe (Classic Cuban Neg) must warm mid-gray (R > B)
        cuban = srs.BUILTIN_RECIPES["classic_cuban_neg"].grading
        r, g, b = srs.evaluate_grading_rgb(0.5, 0.5, 0.5, cuban)
        self.assertGreater(r, b + 0.02)

        # Tungsten night recipe (CineStill Night Mist) must cool shadows (B > R)
        cs = srs.BUILTIN_RECIPES["cinestill_night_mist"].grading
        r, g, b = srs.evaluate_grading_rgb(0.15, 0.15, 0.15, cs)
        self.assertGreater(b, r + 0.02)

        # Fuji Color Chrome must deepen saturated blue luminance vs color_chrome_strength=0
        gp_base = srs.GradingParams(color_chrome_strength=0.0, contrast=0.0, highlight_rolloff=0.0)
        gp_chr = srs.GradingParams(color_chrome_strength=1.0, contrast=0.0, highlight_rolloff=0.0)
        r0, g0, b0 = srs.evaluate_grading_rgb(0.12, 0.22, 0.85, gp_base)
        r1, g1, b1 = srs.evaluate_grading_rgb(0.12, 0.22, 0.85, gp_chr)
        l0 = 0.2126 * r0 + 0.7152 * g0 + 0.0722 * b0
        l1 = 0.2126 * r1 + 0.7152 * g1 + 0.0722 * b1
        self.assertLess(l1, l0 - 0.03)
        # Neutral gray stays identical under Color Chrome
        self.assertEqual(
            srs.evaluate_grading_rgb(0.5, 0.5, 0.5, gp_base),
            srs.evaluate_grading_rgb(0.5, 0.5, 0.5, gp_chr),
        )

    def test_build_33_cube_and_48kb_ipsx_sd_export(self) -> None:
        with tempfile.TemporaryDirectory() as td_s:
            sd = Path(td_s)
            res = srs.export_pack_to_sd(
                sd,
                recipe_ids=["classic_cuban_neg", "reggies_portra", "cinestill_night_mist"],
                lut_size=33,
                emit_ipsx=True,
            )
            self.assertTrue(res["ok"])
            self.assertEqual(res["recipe_count"], 3)

            rec_dir = sd / "PRIVATE" / "CINEMALAB" / "RECIPES"
            pro_dir = sd / "PRIVATE" / "SONY" / "PRO" / "LUT"
            self.assertTrue((rec_dir / "PACK_INDEX.JSON").is_file())

            idx = json.loads((rec_dir / "PACK_INDEX.JSON").read_text(encoding="utf-8"))
            self.assertEqual(idx["nvram_writes"], 0)
            self.assertEqual(idx["nand_writes"], 0)
            self.assertEqual(idx["recipe_count"], 3)

            for rid in ("classic_cuban_neg", "reggies_portra", "cinestill_night_mist"):
                jp = rec_dir / f"{rid}.json"
                cp = rec_dir / f"{rid.upper()}.cube"
                bp = rec_dir / f"{rid.upper()}.bin"
                pp = pro_dir / f"{rid.upper()}.cube"
                self.assertTrue(jp.is_file())
                self.assertTrue(cp.is_file())
                self.assertTrue(bp.is_file())
                self.assertTrue(pp.is_file())
                self.assertEqual(cp.read_bytes(), pp.read_bytes())
                self.assertEqual(bp.stat().st_size, ipsx.IPSX_BIN_SIZE)
                rep = srs.validate_recipe_bundle(jp)
                self.assertTrue(rep["ok"], rep)

    def test_dry_run_writes_nothing(self) -> None:
        with tempfile.TemporaryDirectory() as td_s:
            out = Path(td_s) / "recipes_dry"
            res = srs.build_sooc_pack(out, recipe_ids=["kodak_gold_summer"], lut_size=17, dry_run=True)
            self.assertTrue(res["ok"])
            self.assertTrue(res["dry_run"])
            self.assertFalse(out.exists())

    def test_custom_recipe_override_and_validation_failures(self) -> None:
        with tempfile.TemporaryDirectory() as td_s:
            out = Path(td_s)
            custom = srs.spec_from_dict({
                "base_recipe": "reggies_portra",
                "recipe_id": "tokyo_rain_hdf",
                "name": "Tokyo Rain HDF",
                "wb_kelvin": 4400,
                "optical_mist": "white_hdf",
                "color_chrome": "strong",
                "stock_grain_level": 5,
                "grading": {"warmth": -0.06, "contrast": 0.20},
            })
            res = srs.build_recipe_bundle(custom, out, lut_size=17, emit_ipsx=True)
            jp = Path(res["json_path"])
            self.assertTrue(srs.validate_recipe_bundle(jp)["ok"])

            # Tamper IPSX binary -> validator MUST reject!
            bp = Path(res["ipsx_path"])
            bp.write_bytes(bp.read_bytes()[:-4])
            rep_bad_bin = srs.validate_recipe_bundle(jp)
            self.assertFalse(rep_bad_bin["ok"])
            self.assertTrue(any("size" in e.lower() for e in rep_bad_bin["errors"]))

            # Path traversal in cube_filename -> validator MUST reject!
            doc = json.loads(jp.read_text(encoding="utf-8"))
            doc["lut"]["cube_filename"] = "../escape.cube"
            doc["nvram_writes"] = 1
            jp.write_text(json.dumps(doc), encoding="utf-8")
            rep_bad_json = srs.validate_recipe_bundle(jp)
            self.assertFalse(rep_bad_json["ok"])
            self.assertTrue(any("Unsafe cube_filename" in e for e in rep_bad_json["errors"]))
            self.assertTrue(any("nvram_writes" in e for e in rep_bad_json["errors"]))

            # Reject bad slug in spec_from_dict
            with self.assertRaises(ValueError):
                srs.spec_from_dict({"recipe_id": "../bad_slug", "name": "Bad"})

    def test_cli_end_to_end(self) -> None:
        with tempfile.TemporaryDirectory() as td_s:
            td = Path(td_s)
            buf = io.StringIO()
            with redirect_stdout(buf):
                rc = srs.main(["list", "--json"])
            self.assertEqual(rc, 0)
            listed = json.loads(buf.getvalue())
            self.assertGreaterEqual(len(listed["recipes"]), 8)

            out_dir = td / "pack"
            buf = io.StringIO()
            with redirect_stdout(buf):
                rc = srs.main([
                    "build-pack", "--out", str(out_dir),
                    "--recipes", "leica_monochrom_hc", "kodak_gold_summer",
                    "--lut-size", "17", "--json",
                ])
            self.assertEqual(rc, 0)
            built = json.loads(buf.getvalue())
            self.assertEqual(built["recipe_count"], 2)

            buf = io.StringIO()
            with redirect_stdout(buf):
                rc = srs.main(["validate", str(out_dir), "--json"])
            self.assertEqual(rc, 0)
            val = json.loads(buf.getvalue())
            self.assertTrue(val["ok"])
            self.assertEqual(val["checked"], 2)

            spec_p = td / "custom.json"
            spec_p.write_text(json.dumps({
                "base_recipe": "classic_cuban_neg",
                "recipe_id": "havana_sunset_custom",
                "name": "Havana Sunset Custom",
                "optical_mist": "black_1_4",
            }), encoding="utf-8")
            buf = io.StringIO()
            with redirect_stdout(buf):
                rc = srs.main(["build-recipe", "--spec", str(spec_p), "--out", str(out_dir), "--lut-size", "17", "--json"])
            self.assertEqual(rc, 0)
            self.assertTrue(srs.validate_recipe_bundle(out_dir / "havana_sunset_custom.json")["ok"])

    def test_wave38_melanin_real_tone_recipes_and_cube_export(self) -> None:
        melanin_ids = (
            "melanin_luminous_500t",
            "deep_umber_portra",
            "mixed_tone_balanced",
            "studio_velvet_no_ash",
        )
        expected_cl = {
            "melanin_luminous_500t": ("FL", "lv2"),
            "deep_umber_portra": ("PT", "lv3"),
            "mixed_tone_balanced": ("VV2", "lv4"),
            "studio_velvet_no_ash": ("IN", "lv1"),
        }
        items = {it["recipe_id"]: it for it in srs.list_builtin_recipes()}
        for rid in melanin_ids:
            self.assertIn(rid, srs.BUILTIN_RECIPES)
            self.assertIn(rid, items)
            spec = srs.BUILTIN_RECIPES[rid]
            cl, dro = expected_cl[rid]
            self.assertEqual(spec.category, "melanin_real_tone")
            self.assertEqual(spec.creative_look_code, cl)
            self.assertEqual(spec.dro_level, dro)
            self.assertEqual(items[rid]["dro_level"], dro)
            self.assertEqual(spec.fade, 0, f"{rid} must have fade=0 (no ashy black lift)")
            self.assertEqual(spec.grading.shadow_lift, 0.0, f"{rid} must have shadow_lift=0.0")
            self.assertGreaterEqual(spec.wb_shift_ab, 1)
            self.assertGreaterEqual(spec.wb_shift_gm, 1)
            # Zero ashy black-point lift on pure black input
            self.assertEqual(srs.evaluate_grading_rgb(0.0, 0.0, 0.0, spec.grading), (0.0, 0.0, 0.0))

        # Green-cast suppression proof on MST 7-10 dark-skin olive swatches
        olive_swatches = (
            (0.32, 0.30, 0.19),
            (0.25, 0.23, 0.14),
            (0.18, 0.17, 0.10),
        )
        for rid in melanin_ids:
            gp = srs.BUILTIN_RECIPES[rid].grading
            gp_no_ag = srs.GradingParams(**{**srs.asdict(gp), "anti_green_shadow": 0.0})
            for r_in, g_in, b_in in olive_swatches:
                r0, g0, b0 = srs.evaluate_grading_rgb(r_in, g_in, b_in, gp_no_ag)
                r1, g1, b1 = srs.evaluate_grading_rgb(r_in, g_in, b_in, gp)
                exc0 = g0 - (0.54 * r0 + 0.46 * b0)
                exc1 = g1 - (0.54 * r1 + 0.46 * b1)
                self.assertLess(exc1, exc0 - 0.008, f"{rid} must suppress LED olive green cast")
                self.assertTrue(r1 > g1 > b1, f"{rid} must keep warm mahogany/umber R > G > B ordering")

        # Golden-amber specular sheen roll-off on cheekbone highlights without red clipping
        gp_500t = srs.BUILTIN_RECIPES["melanin_luminous_500t"].grading
        r_sh, g_sh, b_sh = srs.evaluate_grading_rgb(0.76, 0.62, 0.48, gp_500t)
        self.assertTrue(r_sh > g_sh > b_sh and r_sh < 0.995)

        # Mixed-Tone Balanced simultaneous dynamic range: MST 9 dark shadow breathing room + MST 2 fair highlight safety
        gp_mix = srs.BUILTIN_RECIPES["mixed_tone_balanced"].grading
        gp_vel = srs.BUILTIN_RECIPES["studio_velvet_no_ash"].grading
        md = srs.evaluate_grading_rgb(0.24, 0.17, 0.12, gp_mix)
        vd = srs.evaluate_grading_rgb(0.24, 0.17, 0.12, gp_vel)
        mf = srs.evaluate_grading_rgb(0.84, 0.74, 0.65, gp_mix)
        vf = srs.evaluate_grading_rgb(0.84, 0.74, 0.65, gp_vel)
        luma = lambda rgb: 0.2126 * rgb[0] + 0.7152 * rgb[1] + 0.0722 * rgb[2]
        self.assertGreater(luma(md), luma(vd) + 0.02)
        self.assertLess(luma(mf), luma(vf))
        self.assertLess(mf[0], 0.94)

        # Reject invalid dro_level in custom spec
        with self.assertRaises(ValueError):
            srs.spec_from_dict({"base_recipe": "melanin_luminous_500t", "recipe_id": "bad_dro", "dro_level": "lv9"})

        # Full 33^3 .cube + 48,128 B IPSX .bin + manifest SD export & strict validation for all 4 Melanin recipes!
        with tempfile.TemporaryDirectory() as td_s:
            sd = Path(td_s)
            res = srs.export_pack_to_sd(sd, recipe_ids=list(melanin_ids), lut_size=33, emit_ipsx=True)
            self.assertTrue(res["ok"])
            self.assertEqual(res["recipe_count"], 4)
            rec_dir = sd / "PRIVATE" / "CINEMALAB" / "RECIPES"
            pro_dir = sd / "PRIVATE" / "SONY" / "PRO" / "LUT"
            for rid in melanin_ids:
                jp = rec_dir / f"{rid}.json"
                cp = rec_dir / f"{rid.upper()}.cube"
                bp = rec_dir / f"{rid.upper()}.bin"
                pp = pro_dir / f"{rid.upper()}.cube"
                self.assertTrue(jp.is_file() and cp.is_file() and bp.is_file() and pp.is_file())
                self.assertEqual(bp.stat().st_size, ipsx.IPSX_BIN_SIZE)
                doc = json.loads(jp.read_text(encoding="utf-8"))
                self.assertEqual(doc["tone_controls"]["dro"], expected_cl[rid][1])
                self.assertEqual(doc["nvram_writes"], 0)
                self.assertEqual(doc["nand_writes"], 0)
                val = srs.validate_recipe_bundle(jp)
                self.assertTrue(val["ok"], val)

    def test_security_sd_symlink_containment_cube_title_sanitize_and_grading_bounds(self) -> None:
        from unittest import mock

        # 1. export_pack_to_sd rejects UNC paths and symlinked subdirs under SD root
        with self.assertRaises(ValueError):
            srs.export_pack_to_sd(Path(r"\\server\share\sd"))
        with tempfile.TemporaryDirectory() as td_s:
            sd = Path(td_s) / "SD"
            (sd / "PRIVATE" / "CINEMALAB").mkdir(parents=True)
            orig_sym = srs._is_symlink_or_junction
            with mock.patch.object(srs, "_is_symlink_or_junction", side_effect=lambda p: p.name == "CINEMALAB" or orig_sym(p)):
                with self.assertRaises(ValueError):
                    srs.export_pack_to_sd(sd, recipe_ids=["classic_cuban_neg"], lut_size=17, emit_ipsx=False)

        # 2. spec.name with CR/LF/quotes is sanitized before .cube TITLE directive (no directive injection)
        injected = srs.spec_from_dict({
            "base_recipe": "classic_cuban_neg",
            "recipe_id": "clean_title_test",
            "name": 'Look"\nLUT_3D_SIZE 99\r\n#evil',
        })
        cube_txt = srs.generate_cube_text(injected, lut_size=17)
        title_lines = [ln for ln in cube_txt.splitlines() if ln.startswith("TITLE ")]
        size_lines = [ln for ln in cube_txt.splitlines() if ln.startswith("LUT_3D_SIZE ")]
        self.assertEqual(len(title_lines), 1)
        self.assertEqual(size_lines, ["LUT_3D_SIZE 17"])
        self.assertEqual(title_lines[0].count('"'), 2)

        # 3. Out-of-bounds or non-finite contrast, channel_mix, mono_weights are rejected
        bad_gradings = [
            {"contrast": float("nan")},
            {"contrast": 5.0},
            {"channel_mix": [[1.0, 0.0], [0.0, 1.0]]},
            {"channel_mix": [[float("inf"), 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]]},
            {"channel_mix": [[9.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]]},
            {"mono_weights": [0.0, 0.0, 0.0]},
            {"mono_weights": [-0.5, 1.0, 0.5]},
            {"mono_weights": [float("nan"), 0.5, 0.5]},
        ]
        for bad_gp in bad_gradings:
            with self.assertRaises(ValueError, msg=f"Expected ValueError for {bad_gp}"):
                srs.spec_from_dict({
                    "base_recipe": "classic_cuban_neg",
                    "recipe_id": "bad_bounds_test",
                    "grading": bad_gp,
                })


if __name__ == "__main__":
    unittest.main()
