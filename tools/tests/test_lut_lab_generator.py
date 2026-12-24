#!/usr/bin/env python3
"""Unit tests for Wave 28 Open-Source Spectral LUT Lab Engine (`lut_lab_generator.py` v28.0)
and Studio Hub LUT Lab API (`lut_lab_api.py`).

Pure Python 3.10+ standard library — zero external dependencies.
"""
from __future__ import annotations

import math
from pathlib import Path
import sys
import tempfile
import unittest

TESTS_DIR = Path(__file__).resolve().parent
TOOLS_DIR = TESTS_DIR.parent
OUT_ROOT  = TOOLS_DIR.parent

# Resolve both staged Wave 28 layout (`out/{tools,studio_hub}`) and integrated repo layout
# (`tools/` + `apps/studio_hub/`).
sys.path.insert(0, str(TOOLS_DIR))
for _hub_cand in (OUT_ROOT / "studio_hub", OUT_ROOT / "apps" / "studio_hub"):
    if (_hub_cand / "lut_lab_api.py").is_file():
        sys.path.insert(0, str(_hub_cand))
        break

# Optionally locate ipsx_cube_compiler.py in tools/ or sibling reference checkout
_IPSX_AVAILABLE = False
for _ic_cand in (
    TOOLS_DIR,
    OUT_ROOT.parent / "sony-a7cii-feature-research" / "tools",
    OUT_ROOT.parent.parent / "sony-a7cii-feature-research" / "tools",
):
    if (_ic_cand / "ipsx_cube_compiler.py").is_file():
        if str(_ic_cand) not in sys.path:
            sys.path.append(str(_ic_cand))
        _IPSX_AVAILABLE = True
        break

import lut_lab_generator as lg  # noqa: E402
import lut_lab_api as ll        # noqa: E402

if _IPSX_AVAILABLE:
    import ipsx_cube_compiler as ic  # noqa: E402
else:
    ic = None  # type: ignore[assignment]


class LutLabGeneratorV28Tests(unittest.TestCase):
    def test_recipe_catalog_contains_all_11_recipes(self) -> None:
        self.assertEqual(len(lg.RECIPES), 11)
        for rid in lg.WAVE27_RECIPE_IDS:
            self.assertIn(rid, lg.RECIPES)
        for rid in lg.WAVE28_NEW_RECIPE_IDS:
            self.assertIn(rid, lg.RECIPES)
        listed = lg.list_recipes()
        self.assertEqual(len(listed), 11)
        for item in listed:
            self.assertIn("input_space", item)
            self.assertIn("output_space", item)
            self.assertIn("category", item)

    def test_all_11_recipes_valid_17_finite_and_ipsx_compile(self) -> None:
        for rid in lg.RECIPES:
            p = lg.LutRecipeParams(recipe=rid, size=17)
            txt = lg.generate_cube_text(p)
            self.assertIn("LUT_3D_SIZE 17", txt)
            _, tbl = lg.generate_cube_table(p)
            self.assertEqual(len(tbl), 17 ** 3)
            for r, g, b in tbl:
                self.assertTrue(math.isfinite(r) and 0.0 <= r <= 1.0)
                self.assertTrue(math.isfinite(g) and 0.0 <= g <= 1.0)
                self.assertTrue(math.isfinite(b) and 0.0 <= b <= 1.0)
            if ic is not None:
                n, parsed_tbl, title = ic.parse_cube_text(txt)
                self.assertEqual(n, 17)
                self.assertTrue(bool(title))
                blob = ic.compile_table_to_ipsx(n, parsed_tbl)
                self.assertEqual(len(blob), ic.IPSX_BIN_SIZE)

    def test_65_cube_mastering_generation(self) -> None:
        p = lg.LutRecipeParams(recipe="slog3_to_rec709_cst", title="CST 65 Master", size=65)
        txt = lg.generate_cube_text(p)
        self.assertIn('TITLE "CST 65 Master"', txt)
        self.assertIn("LUT_3D_SIZE 65", txt)
        data_lines = [
            ln for ln in txt.splitlines()
            if ln and not ln.startswith(("#", "TITLE", "DOMAIN_", "LUT_"))
        ]
        self.assertEqual(len(data_lines), 65 ** 3)

    def test_slog3_to_rec709_cst_exact_tracking(self) -> None:
        p = lg.LutRecipeParams(recipe="slog3_to_rec709_cst", size=33).validated()
        # 18% neutral gray maps to exact ITU-R BT.709 OETF(0.18) = 0.4090077
        sl18 = lg.lin_to_slog3(0.18)
        r, g, b = lg.evaluate_recipe_rgb(p, sl18, sl18, sl18)
        expected = lg.bt709_oetf(0.18)
        self.assertAlmostEqual(r, expected, places=5)
        self.assertAlmostEqual(g, expected, places=5)
        self.assertAlmostEqual(b, expected, places=5)

        # Strict 15-stop exposure ramp monotonicity
        prev = -1.0
        for k in range(-70, 71):
            sl = lg.lin_to_slog3(0.18 * (2.0 ** (k * 0.1)))
            ro, go, bo = lg.evaluate_recipe_rgb(p, sl, sl, sl)
            self.assertAlmostEqual(ro, go, places=6)
            self.assertAlmostEqual(go, bo, places=6)
            self.assertGreaterEqual(ro, prev - 1e-6)
            prev = ro

    def test_slog3_to_acescct_exact_roundtrip(self) -> None:
        p = lg.LutRecipeParams(recipe="slog3_to_acescct_utility", size=33).validated()
        sl18 = lg.lin_to_slog3(0.18)
        r, g, b = lg.evaluate_recipe_rgb(p, sl18, sl18, sl18)
        # AMPAS S-2016-001: (log2(0.18) + 9.72) / 17.52 = 0.4135884
        exp_cct = (math.log2(0.18) + 9.72) / 17.52
        self.assertAlmostEqual(r, exp_cct, places=5)
        self.assertAlmostEqual(g, exp_cct, places=5)
        self.assertAlmostEqual(b, exp_cct, places=5)

        # Round-trip chromatic color via M_AP1_TO_709 matches M_SG3C_709
        slr, slg, slb = lg.lin_to_slog3(0.28), lg.lin_to_slog3(0.16), lg.lin_to_slog3(0.11)
        rc, gc, bc = lg.evaluate_recipe_rgb(p, slr, slg, slb)
        ra, ga, ba = lg.acescct_to_lin(rc), lg.acescct_to_lin(gc), lg.acescct_to_lin(bc)
        m = lg.M_AP1_TO_709
        r7_rt = m[0][0] * ra + m[0][1] * ga + m[0][2] * ba
        g7_rt = m[1][0] * ra + m[1][1] * ga + m[1][2] * ba
        b7_rt = m[2][0] * ra + m[2][1] * ga + m[2][2] * ba
        r7_ref, g7_ref, b7_ref = lg.sg3c_to_709_exact(0.28, 0.16, 0.11)
        self.assertAlmostEqual(r7_rt, r7_ref, places=5)
        self.assertAlmostEqual(g7_rt, g7_ref, places=5)
        self.assertAlmostEqual(b7_rt, b7_ref, places=5)

    def test_open_filmic_rolloff_desaturates_extreme_highlights(self) -> None:
        p = lg.LutRecipeParams(recipe="open_filmic_rolloff", size=33).validated()
        # Warm skin-like ratio at 0 EV vs +5 EV
        r0, g0, b0 = lg.evaluate_recipe_rgb(
            p, lg.lin_to_slog3(0.32), lg.lin_to_slog3(0.18), lg.lin_to_slog3(0.11)
        )
        r5, g5, b5 = lg.evaluate_recipe_rgb(
            p, lg.lin_to_slog3(0.32 * 32.0), lg.lin_to_slog3(0.18 * 32.0), lg.lin_to_slog3(0.11 * 32.0)
        )
        chroma0 = max(r0, g0, b0) - min(r0, g0, b0)
        chroma5 = max(r5, g5, b5) - min(r5, g5, b5)
        # Extreme +5 EV highlights must smoothly desaturate while preserving R >= G >= B warm skin ordering
        self.assertLess(chroma5, chroma0 * 0.45)
        self.assertGreaterEqual(r5, g5)
        self.assertGreaterEqual(g5, b5)
        self.assertLess(r5, 1.0)

    def test_kodak_2383_neutral_print_zero_cyan_green_shadow_cast(self) -> None:
        p = lg.LutRecipeParams(recipe="kodak_2383_neutral_print", size=33).validated()
        for ev in (-5.0, -4.0, -3.0, -2.0, -1.0):
            sl = lg.lin_to_slog3(0.18 * (2.0 ** ev))
            r, g, b = lg.evaluate_recipe_rgb(p, sl, sl, sl)
            self.assertLessEqual(g - r, 1e-4, f"Unexpected green shadow cast at {ev} EV")
            self.assertLessEqual(b - r, 1e-4, f"Unexpected cyan shadow cast at {ev} EV")

    def test_wave28_new_parametric_controls_effect(self) -> None:
        sl_mid = lg.lin_to_slog3(0.18)
        sl_hi = lg.lin_to_slog3(1.80)

        # 1. pivot changes exposure balance when contrast != 0
        p_c0 = lg.LutRecipeParams(recipe="open_filmic_rolloff", contrast=0.35, pivot=-0.40).validated()
        p_c1 = lg.LutRecipeParams(recipe="open_filmic_rolloff", contrast=0.35, pivot=+0.40).validated()
        self.assertNotAlmostEqual(
            lg.evaluate_recipe_rgb(p_c0, sl_mid, sl_mid, sl_mid)[1],
            lg.evaluate_recipe_rgb(p_c1, sl_mid, sl_mid, sl_mid)[1],
            places=3,
        )

        # 2. highlight_rolloff softens high-EV luminance
        p_r0 = lg.LutRecipeParams(recipe="open_filmic_rolloff", highlight_rolloff=-0.40).validated()
        p_r1 = lg.LutRecipeParams(recipe="open_filmic_rolloff", highlight_rolloff=+0.45).validated()
        self.assertLess(
            lg.evaluate_recipe_rgb(p_r1, sl_hi, sl_hi, sl_hi)[1],
            lg.evaluate_recipe_rgb(p_r0, sl_hi, sl_hi, sl_hi)[1],
        )

        # 3. halation_tint warms highlights while leaving shadows untouched
        p_h0 = lg.LutRecipeParams(recipe="kodak_2383_neutral_print", halation_tint=0.0).validated()
        p_h1 = lg.LutRecipeParams(recipe="kodak_2383_neutral_print", halation_tint=0.90).validated()
        sl_sh = lg.lin_to_slog3(0.03)
        self.assertEqual(
            lg.evaluate_recipe_rgb(p_h0, sl_sh, sl_sh, sl_sh),
            lg.evaluate_recipe_rgb(p_h1, sl_sh, sl_sh, sl_sh),
        )
        hi0 = lg.evaluate_recipe_rgb(p_h0, sl_hi, sl_hi, sl_hi)
        hi1 = lg.evaluate_recipe_rgb(p_h1, sl_hi, sl_hi, sl_hi)
        self.assertGreater(hi1[0] - hi1[2], hi0[0] - hi0[2])

        # 4. film_density deepens saturated colors while leaving neutral gray unchanged
        p_d0 = lg.LutRecipeParams(recipe="open_filmic_rolloff", film_density=0.0).validated()
        p_d1 = lg.LutRecipeParams(recipe="open_filmic_rolloff", film_density=0.45).validated()
        self.assertEqual(
            lg.evaluate_recipe_rgb(p_d0, sl_mid, sl_mid, sl_mid),
            lg.evaluate_recipe_rgb(p_d1, sl_mid, sl_mid, sl_mid),
        )
        sat0 = lg.evaluate_recipe_rgb(p_d0, lg.lin_to_slog3(0.45), lg.lin_to_slog3(0.10), lg.lin_to_slog3(0.08))
        sat1 = lg.evaluate_recipe_rgb(p_d1, lg.lin_to_slog3(0.45), lg.lin_to_slog3(0.10), lg.lin_to_slog3(0.08))
        self.assertLess(sat1[0], sat0[0])

    def test_trix_neutral_and_mono_clip_bounds(self) -> None:
        trix = lg.LutRecipeParams(recipe="kodak_trix_400", size=17)
        r, g, b = lg.evaluate_recipe_rgb(trix, 0.45, 0.35, 0.55)
        self.assertAlmostEqual(r, g, places=6)
        self.assertAlmostEqual(g, b, places=6)

        mc = lg.LutRecipeParams(recipe="mono_clip_check", size=17)
        low = lg.evaluate_recipe_rgb(mc, 0.093, 0.093, 0.093)
        mid = lg.evaluate_recipe_rgb(mc, 0.411, 0.411, 0.411)
        hi  = lg.evaluate_recipe_rgb(mc, 0.869, 0.869, 0.869)
        self.assertGreater(low[2], 0.85)
        self.assertAlmostEqual(mid[0], mid[1], places=6)
        self.assertGreater(hi[0], 0.85)

    def test_parameter_validation_and_clamping(self) -> None:
        with self.assertRaises(ValueError):
            lg.LutRecipeParams(recipe="nonexistent").validated()
        with self.assertRaises(ValueError):
            lg.LutRecipeParams(recipe="kodak_2383_d65", size=64).validated()
        with self.assertRaises(ValueError):
            lg.LutRecipeParams(recipe="kodak_2383_d65", size=True).validated()  # type: ignore[arg-type]
        with self.assertRaises(ValueError):
            lg.LutRecipeParams(contrast=float("nan")).validated()
        with self.assertRaises(ValueError):
            lg.LutRecipeParams(pivot=float("inf")).validated()
        with self.assertRaises(ValueError):
            lg.LutRecipeParams(halation_tint=True).validated()  # type: ignore[arg-type]

        clamped = lg.LutRecipeParams(
            title="Line1\nLine2\r\n  Extra",
            contrast=5.0,
            pivot=-9.0,
            highlight_rolloff=3.0,
            halation_tint=4.0,
            film_density=-3.0,
            saturation=-2.0,
            exposure_ev=9.0,
        ).validated()
        self.assertEqual(clamped.contrast, 0.50)
        self.assertEqual(clamped.pivot, -0.50)
        self.assertEqual(clamped.highlight_rolloff, 0.50)
        self.assertEqual(clamped.halation_tint, 1.00)
        self.assertEqual(clamped.film_density, -0.50)
        self.assertEqual(clamped.saturation, 0.00)
        self.assertEqual(clamped.exposure_ev, 2.00)
        self.assertEqual(clamped.title, "Line1 Line2 Extra")

    def test_cli_generate_packs(self) -> None:
        with tempfile.TemporaryDirectory() as td_s:
            rc = lg.main(["--size", "17", "--generate-pack", td_s])
            self.assertEqual(rc, 0)
            self.assertEqual(len(list(Path(td_s).glob("*.cube"))), 11)
        with tempfile.TemporaryDirectory() as td_w28:
            rc = lg.main(["--size", "17", "--generate-w28-pack", td_w28])
            self.assertEqual(rc, 0)
            self.assertEqual(len(list(Path(td_w28).glob("*.cube"))), 4)

    def test_studio_hub_lut_lab_api_v28(self) -> None:
        rec = ll.recipes_payload()
        self.assertEqual(rec["version"], "v32.0")
        self.assertEqual(len(rec["recipes"]), 17)
        self.assertEqual(rec["bounds"]["size"], [17, 33, 65])
        for k in ("pivot", "highlight_rolloff", "halation_tint", "film_density"):
            self.assertIn(k, rec["bounds"])
            self.assertIn(k, rec["defaults"])

        # 17^3 IPSX generation
        st17, d17 = ll.generate_lut_payload({
            "recipe": "open_filmic_rolloff",
            "title": "Filmic 17 Studio",
            "size": 17,
            "contrast": 0.10,
            "pivot": -0.10,
            "highlight_rolloff": 0.25,
            "halation_tint": 0.30,
            "film_density": 0.15,
            "saturation": 1.05,
        })
        self.assertEqual(st17, 200)
        self.assertTrue(d17["valid"])
        self.assertTrue(d17["inspection"]["ipsx_compatible"])
        self.assertEqual(d17["inspection"]["grid_size"], 17)

        # 65^3 Mastering generation
        st65, d65 = ll.generate_lut_payload({
            "recipe": "slog3_to_rec709_cst",
            "size": 65,
        })
        self.assertEqual(st65, 200)
        self.assertTrue(d65["valid"])
        self.assertFalse(d65["inspection"]["ipsx_compatible"])
        self.assertEqual(d65["inspection"]["grid_size"], 65)
        self.assertEqual(d65["inspection"]["entries"], 65 ** 3)

        # Fast 17^3 preview grid payload
        st_pg, pg = ll.preview_grid_payload({"recipe": "kodak_2383_neutral_print", "contrast": 0.15})
        self.assertEqual(st_pg, 200)
        self.assertTrue(pg["valid"])
        self.assertEqual(pg["size"], 17)
        self.assertEqual(len(pg["grid_q16"]), 17 * 17 * 17 * 3)

        # Bad input rejections
        for bad_body in (
            {"recipe": "invalid_stock"},
            {"recipe": "kodak_2383_d65", "size": 99},
            {"recipe": "kodak_2383_d65", "size": True},
            {"recipe": "kodak_2383_d65", "pivot": float("nan")},
        ):
            bad_st, bad_d = ll.generate_lut_payload(bad_body)
            self.assertEqual(bad_st, 400)
            self.assertFalse(bad_d["valid"])

    def test_wave31_cinema_look_forge_33_cube_and_ipsx_48128(self) -> None:
        # Import Sony IPSX 20^3 hardware compiler directly
        import ipsx_cube_compiler as icc  # type: ignore[import-not-found]

        # Test all 11 base recipes with realistic Look Forge grades
        for rid in sorted(lg.RECIPES.keys()):
            cube_txt = lg.generate_forged_cube(
                {
                    "base_recipe": rid,
                    "title": f"Forge_{rid}",
                    "exposure_ev": 0.35,
                    "contrast": 1.18,
                    "saturation": 1.12,
                    "warmth": 14.0,
                    "tint": -6.0,
                    "lift_r": 0.01,
                    "lift_g": 0.0,
                    "lift_b": -0.01,
                    "gain_r": 1.04,
                    "gain_g": 1.0,
                    "gain_b": 0.96,
                    "filmic_rolloff": 45.0,
                    "print_density": 40.0,
                },
                size=33,
            )
            self.assertIn("LUT_3D_SIZE 33", cube_txt)
            self.assertIn("DOMAIN_MIN 0.0 0.0 0.0", cube_txt)
            self.assertIn("DOMAIN_MAX 1.0 1.0 1.0", cube_txt)

            n, flat_table, title = icc.parse_cube_text(cube_txt)
            self.assertEqual(n, 33)
            self.assertEqual(len(flat_table), 3 * (33 ** 3))
            self.assertTrue(title.startswith("Forge_"))

            # Bounded [0, 1] gamut on every single channel value
            self.assertGreaterEqual(min(flat_table), 0.0)
            self.assertLessEqual(max(flat_table), 1.0)

            # Monotonic neutral ramp for all 10 photographic/CST/print/B&W recipes
            if rid != "mono_clip_check":
                prev_y = -1.0
                for idx in range(33):
                    base = 3 * (idx + idx * 33 + idx * 33 * 33)
                    r, g, b = flat_table[base], flat_table[base + 1], flat_table[base + 2]
                    y = 0.2126 * r + 0.7152 * g + 0.0722 * b
                    self.assertGreaterEqual(y + 1e-6, prev_y, f"Non-monotonic neutral ramp on {rid} at {idx}")
                    prev_y = y

            # Bit-clean IPSX 48,128 B hardware binary compilation
            ipsx_blob = icc.compile_table_to_ipsx(n, flat_table)
            self.assertEqual(len(ipsx_blob), 48128)

    def test_wave31_look_forge_clamping_determinism_and_api(self) -> None:
        # Clamping extreme values safely without error + exact determinism
        extreme = {
            "base_recipe": "slog3_to_rec709_cst",
            "exposure_ev": 99.0,
            "contrast": 9.0,
            "saturation": -5.0,
            "warmth": 999.0,
            "tint": -999.0,
            "lift_r": 2.0,
            "lift_g": -2.0,
            "lift_b": 0.5,
            "gain_r": 9.0,
            "gain_g": 0.01,
            "gain_b": -3.0,
            "filmic_rolloff": 500.0,
            "print_density": -50.0,
        }
        norm = lg.normalize_forge_params(extreme)
        self.assertEqual(norm["exposure_ev"], 2.0)
        self.assertEqual(norm["contrast"], 1.6)
        self.assertEqual(norm["saturation"], 0.0)
        self.assertEqual(norm["warmth"], 50.0)
        self.assertEqual(norm["tint"], -50.0)
        self.assertEqual(norm["lift_r"], 0.25)
        self.assertEqual(norm["lift_g"], -0.25)
        self.assertEqual(norm["gain_r"], 1.5)
        self.assertEqual(norm["gain_g"], 0.5)
        self.assertEqual(norm["filmic_rolloff"], 100.0)
        self.assertEqual(norm["print_density"], 0.0)

        c1 = lg.generate_forged_cube(extreme, size=17)
        c2 = lg.generate_forged_cube(extreme, size=17)
        self.assertEqual(c1, c2)

        # Reject invalid types / NaN / unknown base recipe
        for bad in (
            {"base_recipe": "not_a_stock"},
            {"exposure_ev": float("nan")},
            {"contrast": True},
            {"warmth": float("inf")},
        ):
            with self.assertRaises(ValueError):
                lg.normalize_forge_params(bad)

        # API forge_compile_payload returns 33^3 .cube + SHA-256 + 48,128 B IPSX preview
        st, data = ll.forge_compile_payload({
            "base_recipe": "kodak_2383_neutral_print",
            "title": "Anamorphic Sunset",
            "exposure_ev": 0.2,
            "contrast": 1.15,
            "saturation": 1.08,
            "warmth": 18,
            "tint": -4,
            "filmic_rolloff": 55,
            "print_density": 60,
        })
        self.assertEqual(st, 200)
        self.assertTrue(data["valid"])
        self.assertEqual(data["version"], "v31.0")
        self.assertEqual(data["size"], 33)
        self.assertEqual(data["ipsx_bytes"], 48128)
        self.assertTrue(data["ipsx_compatible"])
        self.assertTrue(data["ipsx_verified"])
        self.assertEqual(len(data["sha256"]), 64)
        self.assertEqual(len(data["ipsx_sha256"]), 64)
        self.assertIn("LUT_3D_SIZE 33", data["cube_text"])

        # Bad API inputs rejected with 400
        for bad_api in (
            {"base_recipe": "bad_stock"},
            {"size": 99},
            {"size": True},
            {"contrast": float("nan")},
        ):
            bst, bd = ll.forge_compile_payload(bad_api)
            self.assertEqual(bst, 400)
            self.assertFalse(bd["valid"])


if __name__ == "__main__":
    unittest.main(verbosity=2)
