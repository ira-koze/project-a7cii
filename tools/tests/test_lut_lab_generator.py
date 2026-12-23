#!/usr/bin/env python3
"""Unit tests for Wave 27 `lut_lab_generator.py` & Studio Hub LUT Lab API patch."""
from __future__ import annotations

import os
from pathlib import Path
import sys
import tempfile
import unittest

TESTS_DIR = Path(__file__).resolve().parent
TOOLS_DIR = TESTS_DIR.parent
REPO_ROOT = TOOLS_DIR.parent
HUB_DIR   = REPO_ROOT / "apps" / "studio_hub"

sys.path.insert(0, str(TOOLS_DIR))
sys.path.insert(0, str(HUB_DIR))

import ipsx_cube_compiler as ic  # noqa: E402
import lut_lab_generator as lg   # noqa: E402
import hub_model as hm           # noqa: E402


class LutLabGeneratorTests(unittest.TestCase):
    def test_all_recipes_valid_17_and_ipsx_compile(self) -> None:
        for rid in lg.RECIPES:
            p = lg.LutRecipeParams(recipe=rid, size=17)
            txt = lg.generate_cube_text(p)
            insp = hm.inspect_cube_text(txt, filename=f"{rid}.cube")
            self.assertTrue(insp["valid"], f"{rid} failed hub inspect: {insp}")
            self.assertEqual(insp["grid_size"], 17)
            self.assertEqual(insp["entries"], 17 ** 3)
            # Compile via exact Sony Ver. 2.01 IPSX compiler
            n, tbl, title = ic.parse_cube_text(txt)
            self.assertEqual(n, 17)
            self.assertTrue(bool(title))
            blob = ic.compile_table_to_ipsx(n, tbl)
            self.assertEqual(len(blob), ic.IPSX_BIN_SIZE)

    def test_33_cube_kodak_2383_parametric_controls(self) -> None:
        base = lg.LutRecipeParams(recipe="kodak_2383_d65", size=33)
        warm = lg.LutRecipeParams(
            recipe="kodak_2383_d65",
            title="Custom Warm 2383",
            size=33,
            contrast=0.25,
            split_warmth=0.60,
            shadow_density=0.20,
            highlight_shoulder=0.15,
            saturation=1.15,
            exposure_ev=0.30,
        )
        txt = lg.generate_cube_text(warm)
        insp = hm.inspect_cube_text(txt, filename="warm2383.cube")
        self.assertTrue(insp["valid"])
        self.assertEqual(insp["grid_size"], 33)
        self.assertEqual(insp["entries"], 33 ** 3)
        self.assertEqual(insp["title"], "Custom Warm 2383")

        # Verify warm split shifts midtone R-B warmer than base
        sl18 = 420.0 / 1023.0
        rb0 = lg.evaluate_recipe_rgb(base, sl18, sl18, sl18)
        rb1 = lg.evaluate_recipe_rgb(warm, sl18, sl18, sl18)
        self.assertGreater(rb1[0] - rb1[2], rb0[0] - rb0[2])

        # Verify IPSX compile succeeds cleanly for 33^3
        n, tbl, _ = ic.parse_cube_text(txt)
        blob = ic.compile_table_to_ipsx(n, tbl)
        self.assertEqual(len(blob), ic.IPSX_BIN_SIZE)

    def test_trix_neutral_and_mono_clip_bounds(self) -> None:
        trix = lg.LutRecipeParams(recipe="kodak_trix_400", size=17)
        r, g, b = lg.evaluate_recipe_rgb(trix, 0.45, 0.35, 0.55)
        self.assertAlmostEqual(r, g, places=6)
        self.assertAlmostEqual(g, b, places=6)

        mc = lg.LutRecipeParams(recipe="mono_clip_check", size=17)
        low = lg.evaluate_recipe_rgb(mc, 0.093, 0.093, 0.093)
        mid = lg.evaluate_recipe_rgb(mc, 0.411, 0.411, 0.411)
        hi  = lg.evaluate_recipe_rgb(mc, 0.869, 0.869, 0.869)
        self.assertGreater(low[2], 0.85)  # Cobalt crush
        self.assertAlmostEqual(mid[0], mid[1], places=6)
        self.assertGreater(hi[0], 0.85)   # Crimson clip

    def test_parameter_validation_and_clamping(self) -> None:
        with self.assertRaises(ValueError):
            lg.LutRecipeParams(recipe="nonexistent").validated()
        with self.assertRaises(ValueError):
            lg.LutRecipeParams(recipe="kodak_2383_d65", size=65).validated()
        with self.assertRaises(ValueError):
            lg.LutRecipeParams(recipe="kodak_2383_d65", size=True).validated()  # type: ignore[arg-type]
        with self.assertRaises(ValueError):
            lg.LutRecipeParams(contrast=float("nan")).validated()
        with self.assertRaises(ValueError):
            lg.LutRecipeParams(exposure_ev=float("inf")).validated()
        clamped = lg.LutRecipeParams(
            title="Line1\nLine2\r\n  Extra",
            contrast=5.0,
            saturation=-2.0,
            exposure_ev=9.0,
        ).validated()
        self.assertEqual(clamped.contrast, 0.50)
        self.assertEqual(clamped.saturation, 0.00)
        self.assertEqual(clamped.exposure_ev, 2.00)
        self.assertEqual(clamped.title, "Line1 Line2 Extra")

    def test_cli_generate_pack(self) -> None:
        with tempfile.TemporaryDirectory() as td_s:
            rc = lg.main(["--size", "17", "--generate-pack", td_s])
            self.assertEqual(rc, 0)
            files = sorted(Path(td_s).glob("*.cube"))
            self.assertEqual(len(files), len(lg.RECIPES))

    def test_studio_hub_lut_lab_api(self) -> None:
        import lut_lab_api as ll  # noqa: E402

        rec = ll.recipes_payload()
        self.assertEqual(len(rec["recipes"]), len(lg.RECIPES))
        status, data = ll.generate_lut_payload({
            "recipe": "fuji_3513di",
            "title": "Fuji 3513 Studio",
            "size": 17,
            "contrast": 0.15,
            "split_warmth": -0.2,
            "saturation": 1.05,
        })
        self.assertEqual(status, 200)
        self.assertTrue(data["valid"])
        self.assertEqual(data["inspection"]["grid_size"], 17)
        self.assertEqual(data["inspection"]["title"], "Fuji 3513 Studio")

        bad_status, bad_data = ll.generate_lut_payload({"recipe": "invalid_stock"})
        self.assertEqual(bad_status, 400)
        self.assertFalse(bad_data["valid"])

        nan_status, nan_data = ll.generate_lut_payload({"recipe": "kodak_2383_d65", "contrast": float("nan")})
        self.assertEqual(nan_status, 400)
        self.assertFalse(nan_data["valid"])

        bool_status, bool_data = ll.generate_lut_payload({"recipe": "kodak_2383_d65", "size": True})
        self.assertEqual(bool_status, 400)
        self.assertFalse(bool_data["valid"])


if __name__ == "__main__":
    unittest.main(verbosity=2)
