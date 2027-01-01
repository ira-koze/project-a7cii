"""Unit tests for apps/desktop/loader_model.py (pure domain logic, zero USB touched).

Run with:
    python -B -m unittest discover -s apps/desktop -p "test_*.py" -v
"""
from __future__ import annotations

import json
import plistlib
from pathlib import Path
import sys
import tempfile
import unittest

HERE = Path(__file__).resolve().parent
if str(HERE) not in sys.path:
    sys.path.insert(0, str(HERE))

import loader_model as M  # noqa: E402


class TestSuitePlanValidationAndCli(unittest.TestCase):
    def test_default_multi_ntsc_selftest_and_go(self) -> None:
        self.assertEqual(M.APP_VERSION, "47.0")
        self.assertEqual(len(M.MODULE_TOGGLES), 53)
        plan = M.SuitePlan()
        self.assertEqual(plan.mode, "multi")
        self.assertTrue(plan.wake_heal)
        self.assertEqual(M.validate_plan(plan), [])
        self.assertEqual(plan.effective_family(), "NTSC")
        self.assertEqual(M.build_cli_args(plan, "selftest"), ["--mode", "multi", "--selftest"])
        self.assertEqual(M.build_cli_args(plan, "go"), ["--mode", "multi", "--go"])
        self.assertEqual(M.build_cli_args(plan, "dry-run"), ["--mode", "multi"])
        # Plain NTSC multi (Gate 1, no --lab-ff60p-2f): 68 steps in v46.0 (incl. default-ON rec_mag)
        self.assertEqual(M.estimate_step_count(plan), 69)

    def test_multi_pal_and_4k_ntsc(self) -> None:
        plan_multi_pal = M.SuitePlan(mode="multi", pal=True, hevc25=True)
        self.assertEqual(M.validate_plan(plan_multi_pal), [])
        self.assertEqual(M.build_cli_args(plan_multi_pal, "go"), ["--mode", "multi", "--pal", "--hevc25", "--go"])
        # Flagship PAL (69 incl. PAL Wake-Heal + Wave 43 rec_mag) + 1 hevc25 = 70
        self.assertEqual(M.estimate_step_count(plan_multi_pal), 71)

        plan_4k = M.SuitePlan(mode="4k")
        self.assertEqual(M.validate_plan(plan_4k), [])
        self.assertEqual(M.build_cli_args(plan_4k, "selftest"), ["--mode", "4k", "--selftest"])
        # Single-res Open Gate: 65 steps in v46.0
        self.assertEqual(M.estimate_step_count(plan_4k), 66)

        plan_4k_pro = M.SuitePlan(mode="4k", hevc30=True, pro_bitrate=True)
        self.assertEqual(M.validate_plan(plan_4k_pro), [])
        self.assertEqual(
            M.build_cli_args(plan_4k_pro, "go"),
            ["--mode", "4k", "--hevc30", "--pro-bitrate", "--go"],
        )
        self.assertEqual(M.estimate_step_count(plan_4k_pro), 68)

    def test_all_nine_modes_valid_with_defaults(self) -> None:
        expected_modes = ("multi", "4k", "5.7k", "6.9k", "6.1k", "6.5k", "5.7k-4x3", "menus-only", "shutter-only")
        self.assertEqual(tuple(M.MODES_BY_ID.keys()), expected_modes)
        self.assertTrue(M.MODES[0].id == "multi" and M.MODES[0].recommended)
        for mode in expected_modes:
            plan = M.SuitePlan(mode=mode)
            self.assertEqual(M.validate_plan(plan), [], msg=f"mode={mode}")
            args = M.build_cli_args(plan, "selftest")
            self.assertEqual(args[:2], ["--mode", mode])
            self.assertEqual(args[-1], "--selftest")
            self.assertGreaterEqual(M.estimate_step_count(plan), 1)

    def test_pal_only_modes_force_pal_family_without_redundant_flag(self) -> None:
        for mode in ("6.1k", "6.5k", "5.7k-4x3"):
            plan = M.SuitePlan(mode=mode, pal=True)
            self.assertEqual(plan.effective_family(), "PAL")
            args = M.build_cli_args(plan, "go")
            self.assertNotIn("--pal", args)

    def test_pal_and_hevc25_combinations(self) -> None:
        plan_ok = M.SuitePlan(mode="4k", pal=True, hevc25=True)
        self.assertEqual(M.validate_plan(plan_ok), [])
        self.assertEqual(M.build_cli_args(plan_ok, "go"), ["--mode", "4k", "--pal", "--hevc25", "--go"])

        plan_61_ok = M.SuitePlan(mode="6.1k", hevc25=True)
        self.assertEqual(M.validate_plan(plan_61_ok), [])
        self.assertIn("--hevc25", M.build_cli_args(plan_61_ok, "go"))

        # NTSC + --hevc25 rejected
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="4k", pal=False, hevc25=True)))
        # 6.5k + --hevc25 rejected (4:2:0 8-bit only)
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="6.5k", hevc25=True)))

    def test_57k_si_and_si_hevc_rules(self) -> None:
        p_sih = M.SuitePlan(mode="5.7k", si_hevc=True)
        self.assertEqual(M.validate_plan(p_sih), [])
        self.assertEqual(M.build_cli_args(p_sih, "go"), ["--mode", "5.7k", "--si-hevc", "--go"])
        self.assertEqual(M.estimate_step_count(p_sih), 67)

        # Both --si and --si-hevc rejected
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="5.7k", si=True, si_hevc=True)))
        # --si-hevc on non-5.7k rejected
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="4k", si_hevc=True)))

    def test_disabled_modules_emit_exact_no_flags(self) -> None:
        plan = M.SuitePlan(
            mode="4k",
            disabled_modules=frozenset({"dsq", "cineei", "play57proxy", "battery", "cinema_pro", "frontier", "scopes", "film_fx_live"}),
        )
        args = M.build_cli_args(plan, "selftest")
        self.assertIn("--no-dsq", args)
        self.assertIn("--no-cineei", args)
        self.assertIn("--no-play57proxy", args)
        self.assertIn("--no-battery", args)
        self.assertIn("--no-cinema-pro", args)
        self.assertIn("--no-frontier", args)
        self.assertIn("--no-scopes", args)
        self.assertIn("--no-film-fx-live", args)
        # 65 - (2 dsq + 2 cineei + 2 play57proxy + 1 battery + 1 cinema_pro + 1 frontier + 1 scopes + 1 film_fx_live) = 54
        self.assertEqual(M.estimate_step_count(plan), 55)

    def test_menus_only_drops_open_gate_only_no_flags(self) -> None:
        # Wave 43: 57 default steps in menus-only (58 with --pro-bitrate / --imola-master / --tune-grain, 59 with --bt-mic)
        self.assertEqual(M.estimate_step_count(M.SuitePlan(mode="menus-only")), 58)
        self.assertEqual(M.estimate_step_count(M.SuitePlan(mode="menus-only", pro_bitrate=True)), 59)
        self.assertEqual(M.estimate_step_count(M.SuitePlan(mode="menus-only", imola_master=True)), 59)
        self.assertEqual(M.estimate_step_count(M.SuitePlan(mode="menus-only", tune_grain=True)), 59)
        self.assertEqual(M.estimate_step_count(M.SuitePlan(mode="menus-only", bt_mic=True)), 60)
        plan = M.SuitePlan(
            mode="menus-only",
            disabled_modules=frozenset({"play2560", "play57proxy", "dsq", "fx3", "main_ctrl"}),
        )
        self.assertEqual(M.validate_plan(plan), [])
        args = M.build_cli_args(plan, "go")
        self.assertIn("--no-fx3", args)
        self.assertIn("--no-main-ctrl", args)
        self.assertNotIn("--no-play2560", args)
        self.assertNotIn("--no-play57proxy", args)
        self.assertIn("--no-dsq", args)
        # 57 default steps - 2 dsq - 1 fx3 - 1 main_ctrl = 53
        self.assertEqual(M.estimate_step_count(plan), 54)

    def test_module_dependency_and_wave6_conflict_validation(self) -> None:
        # --no-big6 without --no-big6-pro rejected
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="multi", disabled_modules=frozenset({"big6"}))))
        self.assertEqual(
            M.validate_plan(M.SuitePlan(mode="multi", disabled_modules=frozenset({"big6", "big6_pro"}))),
            [],
        )
        # --no-fx3 without --no-main-ctrl rejected
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="multi", disabled_modules=frozenset({"fx3"}))))
        self.assertEqual(
            M.validate_plan(M.SuitePlan(mode="multi", disabled_modules=frozenset({"fx3", "main_ctrl"}))),
            [],
        )
        # --precap on shutter-only or without --no-sleepers rejected; with --no-sleepers accepted
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="shutter-only", precap=True)))
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="multi", precap=True)))
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="menus-only", precap=True)))
        self.assertEqual(
            M.validate_plan(M.SuitePlan(mode="menus-only", precap=True, disabled_modules=frozenset({"sleepers"}))),
            [],
        )
        # --pro-bitrate strictly allowed ONLY on 4k and menus-only
        self.assertEqual(M.validate_plan(M.SuitePlan(mode="4k", pro_bitrate=True)), [])
        self.assertEqual(M.validate_plan(M.SuitePlan(mode="menus-only", pro_bitrate=True)), [])
        for bad_mode in ("multi", "5.7k", "6.9k", "6.1k", "6.5k", "5.7k-4x3", "shutter-only"):
            self.assertTrue(
                M.validate_plan(M.SuitePlan(mode=bad_mode, pro_bitrate=True)),
                msg=f"expected --pro-bitrate rejection for mode={bad_mode}",
            )
        # --hevc30 strictly NTSC only, mutually exclusive with --hevc25 / --si / --si-hevc / shutter-only
        self.assertEqual(M.validate_plan(M.SuitePlan(mode="multi", hevc30=True)), [])
        self.assertEqual(M.validate_plan(M.SuitePlan(mode="4k", hevc30=True)), [])
        self.assertEqual(M.validate_plan(M.SuitePlan(mode="menus-only", hevc30=True)), [])
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="4k", pal=True, hevc30=True)))
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="6.1k", hevc30=True)))
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="4k", pal=True, hevc25=True, hevc30=True)))
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="5.7k", si_hevc=True, hevc30=True)))
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="shutter-only", hevc30=True)))
        # --hevc25 + --si / --si-hevc rejected
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="5.7k", pal=True, hevc25=True, si=True)))
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="5.7k", pal=True, hevc25=True, si_hevc=True)))
        # --legacy-4k outside 4k rejected
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="multi", legacy_4k=True)))

    def test_clear_result_strict_hex64_validation(self) -> None:
        good_sha = "A" * 64
        plan_ok = M.SuitePlan(mode="4k", clear_result=good_sha)
        self.assertEqual(M.validate_plan(plan_ok), [])
        args = M.build_cli_args(plan_ok, "go")
        self.assertEqual(args[-3:], ["--clear-result", "a" * 64, "--go"])

        for bad in ("short", "g" * 64, "a" * 63 + "; rm -rf /", "--go"):
            errs = M.validate_plan(M.SuitePlan(mode="4k", clear_result=bad))
            self.assertTrue(errs, msg=f"expected rejection for {bad!r}")
            with self.assertRaises(ValueError):
                M.build_cli_args(M.SuitePlan(mode="4k", clear_result=bad), "go")

    def test_plan_from_dict_blocks_injection_and_unknown_fields(self) -> None:
        plan, action, errs = M.plan_from_dict({"mode": "4k; whoami", "action": "selftest"})
        self.assertIsNone(plan)
        self.assertTrue(errs)

        plan, action, errs = M.plan_from_dict({"mode": "4k", "action": "selftest", "extra_cmd": "--evil"})
        self.assertIsNone(plan)
        self.assertTrue(any("Unexpected field" in e for e in errs))

        plan, action, errs = M.plan_from_dict({"mode": "4k", "action": "exec"})
        self.assertIsNone(plan)
        self.assertTrue(errs)

        plan, action, errs = M.plan_from_dict({"mode": "4k", "pal": "yes", "action": "selftest"})
        self.assertIsNone(plan)
        self.assertTrue(errs)

        plan, action, errs = M.plan_from_dict(
            {
                "mode": "4k",
                "hevc30": True,
                "pro_bitrate": True,
                "disabled_modules": ["cinema_pro", "frontier", "scopes"],
                "action": "go",
            }
        )
        self.assertEqual(errs, [])
        self.assertEqual(action, "go")
        assert plan is not None
        self.assertEqual(
            M.build_cli_args(plan, action),
            ["--mode", "4k", "--hevc30", "--pro-bitrate", "--no-cinema-pro", "--no-frontier", "--no-scopes", "--go"],
        )

        # Progress parser test remains below
        u1 = M.parse_progress_line("Plan (multi, NTSC): 22 steps in ONE USB session:")
        assert u1 is not None
        self.assertEqual((u1.step, u1.total_steps, u1.phase), (0, 22, "plan"))


class TestWave30StepCountsAndToggles(unittest.TestCase):
    EXPECTED: tuple[tuple[str, dict, int], ...] = (
        # Flagship NTSC (--mode multi --lab-ff60p-2f) — v46.0: 69 default steps w/ Wake-Heal, 68 plain Gate 1, 71 with --unfilter-lens --arcade
        ("multi --lab-ff60p-2f (Wake-Heal ON)", {"lab_ff60p_2f": True, "wake_heal": True}, 70),
        ("multi --lab-ff60p-2f --unfilter-lens --arcade", {"lab_ff60p_2f": True, "wake_heal": True, "unfilter_lens": True, "arcade": True}, 72),
        ("multi --lab-ff60p-2f --no-wake-heal", {"lab_ff60p_2f": True, "wake_heal": False}, 69),
        ("multi --lab-ff60p-2f --no-rec-mag", {"lab_ff60p_2f": True, "wake_heal": True, "disabled_modules": frozenset({"rec_mag"})}, 69),
        ("multi --lab-ff60p-2f --no-proxy-autogate", {"lab_ff60p_2f": True, "wake_heal": True, "disabled_modules": frozenset({"proxy_autogate"})}, 69),
        ("multi --lab-ff60p-2f --no-hw-ctrl", {"lab_ff60p_2f": True, "wake_heal": True, "disabled_modules": frozenset({"hw_ctrl"})}, 69),
        ("multi --lab-ff60p-2f --no-vertical-ntsc", {"lab_ff60p_2f": True, "wake_heal": True, "disabled_modules": frozenset({"vertical_ntsc"})}, 69),
        ("multi --lab-ff60p-2f --no-ddx", {"lab_ff60p_2f": True, "wake_heal": True, "disabled_modules": frozenset({"ddx_badpixel"})}, 69),
        ("multi --lab-ff60p-2f --no-auto-recog", {"lab_ff60p_2f": True, "wake_heal": True, "disabled_modules": frozenset({"auto_recog"})}, 69),
        ("multi --lab-ff60p-2f --no-focus-hold", {"lab_ff60p_2f": True, "wake_heal": True, "disabled_modules": frozenset({"focus_hold"})}, 69),
        ("multi --lab-ff60p-2f --no-ultra-hdr", {"lab_ff60p_2f": True, "wake_heal": True, "disabled_modules": frozenset({"ultra_hdr"})}, 69),
        ("multi --lab-ff60p-2f --no-ibis-assist", {"lab_ff60p_2f": True, "wake_heal": True, "disabled_modules": frozenset({"ibis_assist"})}, 69),
        ("multi --lab-ff60p-2f --no-menu-icons", {"lab_ff60p_2f": True, "wake_heal": True, "disabled_modules": frozenset({"menu_icons_ux"})}, 69),
        ("multi --lab-ff60p-2f --no-ghost-overlay", {"lab_ff60p_2f": True, "wake_heal": True, "disabled_modules": frozenset({"ghost_overlay"})}, 69),
        ("multi --lab-ff60p-2f --no-pro-audio", {"lab_ff60p_2f": True, "wake_heal": True, "disabled_modules": frozenset({"pro_audio_lab"})}, 69),
        ("multi --lab-ff60p-2f --no-cinema-vitals", {"lab_ff60p_2f": True, "wake_heal": True, "disabled_modules": frozenset({"cinema_vitals"})}, 69),
        ("multi --lab-ff60p-2f --no-cine-fiz", {"lab_ff60p_2f": True, "wake_heal": True, "disabled_modules": frozenset({"cine_fiz"})}, 69),
        ("multi --lab-ff60p-2f --no-session-snap", {"lab_ff60p_2f": True, "wake_heal": True, "disabled_modules": frozenset({"session_snap"})}, 69),
        ("multi --lab-ff60p-2f --no-raw-stack", {"lab_ff60p_2f": True, "wake_heal": True, "disabled_modules": frozenset({"raw_stack"})}, 69),
        ("multi --lab-ff60p-2f --force-english", {"lab_ff60p_2f": True, "wake_heal": True, "force_english": True}, 71),
        ("multi --lab-ff60p-2f --unlock-lang", {"lab_ff60p_2f": True, "wake_heal": True, "unlock_lang": True}, 71),
        ("multi --lab-ff60p-2f --imola-master", {"lab_ff60p_2f": True, "wake_heal": True, "imola_master": True}, 71),
        ("multi --lab-ff60p-2f --tune-grain", {"lab_ff60p_2f": True, "wake_heal": True, "tune_grain": True}, 71),
        ("multi --lab-ff60p-2f --bt-mic", {"lab_ff60p_2f": True, "wake_heal": True, "bt_mic": True}, 72),
        ("multi --lab-ff60p-2f --tc-jamsync", {"lab_ff60p_2f": True, "wake_heal": True, "tc_jamsync": True}, 72),
        ("multi --lab-ff60p-2f --freed-vp", {"lab_ff60p_2f": True, "wake_heal": True, "freed_vp": True}, 71),
        ("multi --lab-ff60p-2f --midi-fiz", {"lab_ff60p_2f": True, "wake_heal": True, "midi_fiz": True}, 71),
        ("multi --lab-ff60p-2f --instax-print", {"lab_ff60p_2f": True, "wake_heal": True, "instax_print": True}, 71),
        ("multi --lab-ff60p-2f --imola-master --bt-mic", {"lab_ff60p_2f": True, "wake_heal": True, "imola_master": True, "bt_mic": True}, 73),
        ("multi --lab-ff60p-2f --af-spot --no-wake-heal", {"lab_ff60p_2f": True, "wake_heal": False, "af_spot": True}, 72),
        # Flagship PAL (--mode multi --pal)
        ("multi --pal (Wake-Heal ON)", {"pal": True, "wake_heal": True}, 70),
        ("multi --pal --imola-master", {"pal": True, "wake_heal": True, "imola_master": True}, 71),
        ("multi --pal --tune-grain", {"pal": True, "wake_heal": True, "tune_grain": True}, 71),
        ("multi --pal --bt-mic", {"pal": True, "wake_heal": True, "bt_mic": True}, 72),
        ("multi --pal --no-wake-heal", {"pal": True, "wake_heal": False}, 69),
        ("multi --pal --hevc25", {"pal": True, "hevc25": True}, 71),
        # Multi Gate 1 NTSC & other gates
        ("multi (Gate 1 NTSC)", {}, 69),
        ("multi --hevc30", {"hevc30": True}, 70),
        ("multi --lab-ff60p", {"lab_ff60p": True}, 69),
        ("multi --lab-ff60p-og32", {"lab_ff60p_og32": True}, 69),
        ("multi --lab-ff60p-baseline", {"lab_ff60p_baseline": True}, 69),
        ("multi --pal --lab-pal50-ff", {"pal": True, "lab_pal50_ff": True}, 69),
        # Single-res Open Gate (65 steps)
        ("4k", {}, 66),
        ("4k --pro-bitrate", {"pro_bitrate": True}, 67),
        ("4k --hevc30 --pro-bitrate", {"hevc30": True, "pro_bitrate": True}, 68),
        ("4k --pal --hevc25 --pro-bitrate", {"pal": True, "hevc25": True, "pro_bitrate": True}, 68),
        ("5.7k", {}, 66),
        ("5.7k --si-hevc", {"si_hevc": True}, 67),
        ("5.7k --pal", {"pal": True}, 66),
        ("6.9k", {}, 66),
        ("6.1k", {}, 66),
        ("6.1k --hevc25", {"hevc25": True}, 67),
        ("6.5k", {}, 66),
        ("5.7k-4x3", {}, 66),
        # Base menus-only & Silicon Lab modes
        ("menus-only", {}, 58),
        ("menus-only --imola-master", {"imola_master": True}, 59),
        ("menus-only --tune-grain", {"tune_grain": True}, 59),
        ("menus-only --bt-mic", {"bt_mic": True}, 60),
        ("menus-only --no-ff60p", {"no_ff60p": True}, 56),
        ("menus-only --pro-bitrate", {"pro_bitrate": True}, 59),
        ("menus-only --hevc30 --pro-bitrate", {"hevc30": True, "pro_bitrate": True}, 60),
        ("menus-only --precap --no-sleepers", {"precap": True, "disabled_modules": frozenset({"sleepers"})}, 57),
        ("menus-only --lab-ff60p", {"lab_ff60p": True}, 58),
        ("menus-only --lab-ff60p-baseline", {"lab_ff60p_baseline": True}, 58),
        ("menus-only --lab-allfps", {"lab_allfps": True}, 64),
        ("menus-only --lab-allfps --no-wake-heal", {"lab_allfps": True, "wake_heal": False}, 63),
        ("menus-only --pal --lab-allfps", {"pal": True, "lab_allfps": True}, 64),
        ("menus-only --lab-6k30p-scope", {"lab_6k30p_scope": True}, 65),
        ("menus-only --lab-6k30p-scope --no-wake-heal", {"lab_6k30p_scope": True, "wake_heal": False}, 64),
        ("menus-only --lab-6k30p-scope --no-play57proxy", {"lab_6k30p_scope": True, "disabled_modules": frozenset({"play57proxy"})}, 64),
        ("menus-only --lab-sq240p", {"lab_sq240p": True}, 63),
        ("menus-only --lab-sq240p --no-wake-heal", {"lab_sq240p": True, "wake_heal": False}, 62),
        ("menus-only --pal --lab-sq240p", {"pal": True, "lab_sq240p": True}, 63),
        ("menus-only --lab-og30p-4k", {"lab_og30p_4k": True}, 63),
        ("menus-only --lab-og30p-4k --no-wake-heal", {"lab_og30p_4k": True, "wake_heal": False}, 62),
        ("menus-only --lab-scope30p-12b", {"lab_scope30p_12b": True}, 63),
        ("menus-only --lab-og1080-hfr", {"lab_og1080_hfr": True}, 63),
        ("menus-only --lab-og1080-120p", {"lab_og1080_120p": True}, 63),
        ("menus-only --pal --lab-og1080-120p", {"pal": True, "lab_og1080_120p": True}, 63),
        ("menus-only --pal --lab-gate3-pal50", {"pal": True, "lab_gate3_pal50": True}, 63),
        ("menus-only --pal --lab-58k-50p", {"pal": True, "lab_58k_50p": True}, 65),
        ("menus-only --lab-scope120p", {"lab_scope120p": True}, 63),
        ("menus-only --lab-scope120p --no-wake-heal", {"lab_scope120p": True, "wake_heal": False}, 62),
        ("menus-only --highfps-scope", {"highfps_scope": True}, 62),
        ("menus-only --highfps-scope --no-play2560", {"highfps_scope": True, "disabled_modules": frozenset({"play2560"})}, 58),
        ("shutter-only", {}, 1),
    )
    FULL_MODES = ("multi", "4k", "5.7k", "6.9k", "6.1k", "6.5k", "5.7k-4x3", "menus-only")

    def test_selftest_summary_step_counts_exact(self) -> None:
        for label, kwargs, expected in self.EXPECTED:
            mode = label.split()[0]
            plan = M.SuitePlan(mode=mode, **kwargs)
            self.assertEqual(M.validate_plan(plan), [], msg=label)
            self.assertEqual(M.estimate_step_count(plan), expected, msg=label)

    def test_v30_toggle_specs_37_modules(self) -> None:
        self.assertEqual(len(M.MODULE_TOGGLES), 53)
        expect = {
            "film_rolls": ("--no-film-rolls", 1),
            "xpan": ("--no-xpan", 2),
            "stills_fx": ("--no-stills-fx", 1),
            "dsq": ("--no-dsq", 2),
            "focusmap_og": ("--no-focusmap-og", 1),
            "markers_og": ("--no-markers-og", 1),
            "frame_guides": ("--no-frame-guides", 1),
            "mlut_ram": ("--no-mlut-ram", 1),
            "focus_rack": ("--no-focus-rack", 1),
            "cinema_lab": ("--no-cinema-lab", 2),
            "film_recipes": ("--no-film-recipes", 1),
            "pixel_shift": ("--no-pixel-shift", 1),
            "sd_speed_unlock": ("--no-sd-unlock", 1),
            "digital_slate": ("--no-digital-slate", 1),
            "lcd_d65_cal": ("--no-lcd-cal", 1),
            "precap_timeshift": ("--no-precap-timeshift", 2),
            "evf_auto_debounce": ("--no-evf-debounce", 2),
            "cinema_textures": ("--no-cinema-textures", 1),
            "astro_macro_lab": ("--no-astro-macro", 1),
            "film_fx_live": ("--no-film-fx-live", 1),
            "motion_lab": ("--no-motion-lab", 1),
            "raw_stack": ("--no-raw-stack", 1),
            "ghost_overlay": ("--no-ghost-overlay", 1),
            "pro_audio_lab": ("--no-pro-audio", 1),
            "cinema_vitals": ("--no-cinema-vitals", 1),
            "cine_fiz": ("--no-cine-fiz", 1),
            "session_snap": ("--no-session-snap", 1),
            "hw_ctrl": ("--no-hw-ctrl", 1),
            "vertical_ntsc": ("--no-vertical-ntsc", 1),
            "proxy_autogate": ("--no-proxy-autogate", 1),
            "swipe_clean_ui": ("--no-swipe-clean-ui", 1),
            "shutter_sound": ("--no-shutter-sound", 1),
            "ddx_badpixel": ("--no-ddx", 1),
            "auto_recog": ("--no-auto-recog", 1),
            "focus_hold": ("--no-focus-hold", 1),
            "ultra_hdr": ("--no-ultra-hdr", 1),
            "ibis_assist": ("--no-ibis-assist", 1),
            "menu_icons_ux": ("--no-menu-icons", 1),
            "rec_mag": ("--no-rec-mag", 1),
        }
        for key, (flag, weight) in expect.items():
            spec = M.MODULES_BY_KEY[key]
            self.assertEqual(spec.cli_flag, flag)
            self.assertEqual(spec.step_weight, weight)
            self.assertFalse(spec.open_gate_only, msg=key)
        self.assertEqual(M.MODULES_BY_KEY["play_cinema"].cli_flag, "--no-play-cinema")
        self.assertTrue(M.MODULES_BY_KEY["play_cinema"].open_gate_only)
        self.assertIn("scope_dmm_yield", M.MODULES_BY_KEY["scopes"].description)
        self.assertIn("61 KB", M.MODULES_BY_KEY["film_rolls"].description)
        self.assertIn("film_fx_live_c2_v1", M.MODULES_BY_KEY["film_fx_live"].description)
        self.assertIn("motion_lab_c2_v1", M.MODULES_BY_KEY["motion_lab"].description)
        self.assertIn("raw_stack_c2_v1", M.MODULES_BY_KEY["raw_stack"].description)
        self.assertIn("ghost_overlay_c2_v1", M.MODULES_BY_KEY["ghost_overlay"].description)
        flags = [m.cli_flag for m in M.MODULE_TOGGLES]
        self.assertEqual(len(flags), len(set(flags)))

    def test_wave24_28_conflict_guards_and_proxy_warnings(self) -> None:
        # Existing lab conflict guards
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="multi", lab_pal50_ff=True)))
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="multi", pal=True, lab_pal50_ff=True, lab_ff60p=True)))
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="multi", lab_ff60p=True, lab_ff60p_baseline=True)))
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="4k", lab_ff60p=True)))
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="menus-only", lab_ff60p_og32=True)))
        self.assertEqual(M.validate_plan(M.SuitePlan(mode="multi", pal=True, lab_pal50_ff=True)), [])
        self.assertEqual(M.validate_plan(M.SuitePlan(mode="multi", lab_ff60p=True, lab_ff60p_og32=True)), [])
        self.assertEqual(M.validate_plan(M.SuitePlan(mode="menus-only", highfps_scope=True)), [])
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="multi", highfps_scope=True)))
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="4k", highfps_scope=True)))

        # Wave 24-27 conflict guards
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="multi", lab_ff60p_2f=True, wake_heal=True, af_spot=True)))
        self.assertEqual(M.validate_plan(M.SuitePlan(mode="multi", lab_ff60p_2f=True, wake_heal=False, af_spot=True)), [])
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="multi", pal=True, wake_heal=True, af_spot=True)))
        self.assertEqual(M.validate_plan(M.SuitePlan(mode="multi", pal=True, wake_heal=False, af_spot=True)), [])
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="shutter-only", imola_master=True)))
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="shutter-only", tune_grain=True)))
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="shutter-only", bt_mic=True)))
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="shutter-only", af_spot=True)))
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="multi", imola_master=True, tune_grain=True)))
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="menus-only", pal=False, lab_gate3_pal50=True)))
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="multi", pal=True, lab_gate3_pal50=True)))
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="menus-only", pal=True, lab_og30p_4k=True)))
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="multi", lab_og30p_4k=True)))
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="menus-only", pal=True, lab_scope30p_12b=True)))
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="multi", lab_scope30p_12b=True)))
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="menus-only", lab_og30p_4k=True, lab_scope30p_12b=True)))
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="multi", lab_og1080_hfr=True)))
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="multi", lab_og1080_120p=True)))
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="multi", lab_allfps=True)))
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="menus-only", lab_allfps=True, af_spot=True, wake_heal=True)))
        self.assertEqual(M.validate_plan(M.SuitePlan(mode="menus-only", lab_allfps=True, af_spot=True, wake_heal=False)), [])
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="menus-only", lab_allfps=True, lab_og1080_120p=True)))
        self.assertIn("--lab-allfps", M.build_cli_args(M.SuitePlan(mode="menus-only", lab_allfps=True), "go"))
        self.assertIn("--no-ghost-overlay", M.build_cli_args(M.SuitePlan(mode="multi", disabled_modules=frozenset({"ghost_overlay"})), "go"))
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="multi", lab_scope120p=True)))
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="menus-only", lab_og1080_hfr=True, lab_scope120p=True)))
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="menus-only", lab_og1080_120p=True, lab_scope120p=True)))
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="multi", lab_ff60p_2f=True, no_ff60p=True)))

        # CLI emission for Wave 28 flags
        self.assertIn("--no-wake-heal", M.build_cli_args(M.SuitePlan(mode="multi", lab_ff60p_2f=True, wake_heal=False), "go"))
        self.assertNotIn("--no-wake-heal", M.build_cli_args(M.SuitePlan(mode="multi", lab_ff60p_2f=True, wake_heal=True), "go"))
        af_argv = M.build_cli_args(M.SuitePlan(mode="multi", lab_ff60p_2f=True, wake_heal=False, af_spot=True), "go")
        self.assertIn("--af-spot", af_argv)
        self.assertIn("--no-wake-heal", af_argv)
        w28_argv = M.build_cli_args(M.SuitePlan(mode="multi", lab_ff60p_2f=True, imola_master=True, bt_mic=True), "go")
        self.assertIn("--imola-master", w28_argv)
        self.assertIn("--bt-mic", w28_argv)
        self.assertIn("--lab-og30p-4k", M.build_cli_args(M.SuitePlan(mode="menus-only", lab_og30p_4k=True), "go"))
        self.assertIn("--lab-scope30p-12b", M.build_cli_args(M.SuitePlan(mode="menus-only", lab_scope30p_12b=True), "go"))
        self.assertIn("--lab-og1080-120p", M.build_cli_args(M.SuitePlan(mode="menus-only", lab_og1080_120p=True), "go"))
        self.assertIn("--no-motion-lab", M.build_cli_args(M.SuitePlan(mode="multi", disabled_modules=frozenset({"motion_lab"})), "go"))
        self.assertIn("--no-raw-stack", M.build_cli_args(M.SuitePlan(mode="multi", disabled_modules=frozenset({"raw_stack"})), "go"))

        # Proxy Recording = Off warnings on Silicon Lab modes
        for lab_plan in (
            M.SuitePlan(mode="menus-only", lab_allfps=True),
            M.SuitePlan(mode="menus-only", lab_og1080_hfr=True),
            M.SuitePlan(mode="menus-only", lab_og1080_120p=True),
            M.SuitePlan(mode="menus-only", pal=True, lab_gate3_pal50=True),
            M.SuitePlan(mode="menus-only", lab_scope120p=True),
            M.SuitePlan(mode="menus-only", highfps_scope=True),
            M.SuitePlan(mode="menus-only", lab_scope30p_12b=True),
            M.SuitePlan(mode="menus-only", lab_sq240p=True),
            M.SuitePlan(mode="menus-only", pal=True, lab_58k_50p=True),
        ):
            warns = M.plan_warnings(lab_plan)
            self.assertTrue(any("Smart Proxy Auto-Gate active" in w for w in warns), msg=str(lab_plan))
            warns_off = M.plan_warnings(M.SuitePlan(**{**lab_plan.__dict__, "disabled_modules": frozenset({"proxy_autogate"})}))
            self.assertTrue(any("Proxy Recording = Off" in w for w in warns_off), msg=str(lab_plan))

    def test_each_new_flag_subtracts_its_weight_in_every_full_mode(self) -> None:
        for mode in self.FULL_MODES:
            base = M.estimate_step_count(M.SuitePlan(mode=mode))
            for key, delta in (("film_rolls", 1), ("stills_fx", 1), ("xpan", 2), ("dsq", 2), ("focusmap_og", 1), ("markers_og", 1), ("film_fx_live", 1), ("motion_lab", 1), ("raw_stack", 1)):
                plan = M.SuitePlan(mode=mode, disabled_modules=frozenset({key}))
                self.assertEqual(M.validate_plan(plan), [], msg=f"{mode} {key}")
                self.assertEqual(M.estimate_step_count(plan), base - delta, msg=f"{mode} {key}")
                args = M.build_cli_args(plan, "selftest")
                self.assertIn(M.MODULES_BY_KEY[key].cli_flag, args, msg=f"{mode} {key}")
            all_off = M.SuitePlan(mode=mode, disabled_modules=frozenset({"film_rolls", "stills_fx", "xpan", "dsq", "focusmap_og", "markers_og", "film_fx_live", "motion_lab", "raw_stack"}))
            self.assertEqual(M.estimate_step_count(all_off), base - 11, msg=mode)

    def test_build_cli_args_new_flags_order_and_shutter_only_drop(self) -> None:
        plan = M.SuitePlan(mode="menus-only", disabled_modules=frozenset({"dsq", "film_rolls", "xpan", "stills_fx", "film_fx_live", "motion_lab", "raw_stack"}))
        self.assertEqual(
            M.build_cli_args(plan, "go"),
            ["--mode", "menus-only", "--no-dsq", "--no-film-rolls", "--no-xpan", "--no-stills-fx", "--no-film-fx-live", "--no-motion-lab", "--no-raw-stack", "--go"],
        )
        plan_multi = M.SuitePlan(mode="multi", disabled_modules=frozenset({"xpan"}))
        self.assertEqual(M.build_cli_args(plan_multi, "selftest"), ["--mode", "multi", "--no-xpan", "--selftest"])
        plan_so = M.SuitePlan(mode="shutter-only", disabled_modules=frozenset({"dsq", "film_rolls", "xpan", "stills_fx", "motion_lab", "raw_stack"}))
        self.assertEqual(M.build_cli_args(plan_so, "selftest"), ["--mode", "shutter-only", "--selftest"])
        self.assertEqual(M.estimate_step_count(plan_so), 1)

    def test_plan_from_dict_accepts_v28_fields_and_module_keys(self) -> None:
        plan, action, errs = M.plan_from_dict(
            {
                "mode": "6.9k",
                "disabled_modules": ["film_rolls", "xpan", "stills_fx", "dsq", "film_fx_live", "motion_lab", "raw_stack"],
                "action": "selftest",
            }
        )
        self.assertEqual(errs, [])
        assert plan is not None
        self.assertEqual(
            M.build_cli_args(plan, action or "selftest"),
            ["--mode", "6.9k", "--no-dsq", "--no-film-rolls", "--no-xpan", "--no-stills-fx", "--no-film-fx-live", "--no-motion-lab", "--no-raw-stack", "--selftest"],
        )
        # 65 - (1 + 2 + 1 + 2 + 1 + 1 + 1) = 56
        self.assertEqual(M.estimate_step_count(plan), 57)
        plan_bad, _, errs_bad = M.plan_from_dict({"mode": "4k", "disabled_modules": ["xpan_cp"]})
        self.assertIsNone(plan_bad)
        self.assertTrue(any("Unknown module" in e for e in errs_bad))

        plan_f, action_f, errs_f = M.plan_from_dict(
            {"mode": "multi", "lab_ff60p_2f": True, "imola_master": True, "bt_mic": True, "wake_heal": True, "action": "go"}
        )
        self.assertEqual(errs_f, [])
        assert plan_f is not None
        self.assertEqual(M.estimate_step_count(plan_f), 73)
        self.assertEqual(
            M.build_cli_args(plan_f, action_f or "go"),
            ["--mode", "multi", "--lab-ff60p-2f", "--imola-master", "--bt-mic", "--go"],
        )

        plan_120, action_120, errs_120 = M.plan_from_dict(
            {"mode": "menus-only", "lab_og1080_120p": True, "action": "go"}
        )
        self.assertEqual(errs_120, [])
        assert plan_120 is not None
        self.assertEqual(M.estimate_step_count(plan_120), 63)
        self.assertEqual(
            M.build_cli_args(plan_120, action_120 or "go"),
            ["--mode", "menus-only", "--lab-og1080-120p", "--go"],
        )

        plan_af, action_af, errs_af = M.plan_from_dict(
            {"mode": "menus-only", "lab_allfps": True, "action": "go"}
        )
        self.assertEqual(errs_af, [])
        assert plan_af is not None
        self.assertEqual(M.estimate_step_count(plan_af), 64)
        self.assertEqual(
            M.build_cli_args(plan_af, action_af or "go"),
            ["--mode", "menus-only", "--lab-allfps", "--go"],
        )

        # Wave 35-37 opt-in --bt-a2dp, --lab-58k-50p & 6 Wave 36-37 frontier flags (default OFF)
        plan_a2dp, act_a2dp, errs_a2dp = M.plan_from_dict(
            {"mode": "multi", "lab_ff60p_2f": True, "bt_a2dp": True, "wake_heal": True, "action": "go"}
        )
        self.assertEqual(errs_a2dp, [])
        assert plan_a2dp is not None
        self.assertEqual(M.estimate_step_count(plan_a2dp), 72)
        self.assertEqual(
            M.build_cli_args(plan_a2dp, act_a2dp or "go"),
            ["--mode", "multi", "--lab-ff60p-2f", "--bt-a2dp", "--go"],
        )
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="shutter-only", bt_a2dp=True)))

        # Shared avcam_bt_audio_c2_v1 deduplicates ONCE across --bt-mic + --bt-earbud-mic + --bt-a2dp
        plan_bt3, _, errs_bt3 = M.plan_from_dict(
            {"mode": "multi", "lab_ff60p_2f": True, "bt_mic": True, "bt_earbud_mic": True, "bt_a2dp": True, "wake_heal": True, "action": "go"}
        )
        self.assertEqual(errs_bt3, [])
        assert plan_bt3 is not None
        self.assertEqual(M.estimate_step_count(plan_bt3), 74)

        plan_58k, act_58k, errs_58k = M.plan_from_dict(
            {"mode": "menus-only", "pal": True, "lab_58k_50p": True, "action": "go"}
        )
        self.assertEqual(errs_58k, [])
        assert plan_58k is not None
        self.assertEqual(M.wake_heal_family(plan_58k), "LAB")
        self.assertEqual(M.estimate_step_count(plan_58k), 65)
        self.assertEqual(
            M.build_cli_args(plan_58k, act_58k or "go"),
            ["--mode", "menus-only", "--pal", "--lab-58k-50p", "--go"],
        )
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="multi", pal=True, lab_58k_50p=True)))
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="menus-only", pal=True, lab_58k_50p=True, lab_sq240p=True)))
        # --lab-58k-50p strictly requires PAL (--pal) just like --lab-gate3-pal50
        errs_58k_ntsc = M.validate_plan(M.SuitePlan(mode="menus-only", pal=False, lab_58k_50p=True))
        self.assertTrue(any("--pal" in e or "PAL" in e for e in errs_58k_ntsc), msg=str(errs_58k_ntsc))
        self.assertIsNone(M.wake_heal_family(M.SuitePlan(mode="menus-only", pal=False, lab_58k_50p=True)))
        p_58k_ntsc, _, errs_58k_dict = M.plan_from_dict({"mode": "menus-only", "lab_58k_50p": True, "action": "go"})
        self.assertIsNone(p_58k_ntsc)
        self.assertTrue(any("--pal" in e or "PAL" in e for e in errs_58k_dict), msg=str(errs_58k_dict))

        # Wave 39 --usb-mic & Wave 43 --tc-jamsync standalone (+2 = avcam_bt_audio + module -> 71 w/ Wake-Heal) & deduplication
        plan_umic, _, errs_umic = M.plan_from_dict(
            {"mode": "multi", "lab_ff60p_2f": True, "usb_mic": True, "wake_heal": True, "action": "go"}
        )
        self.assertEqual(errs_umic, [])
        assert plan_umic is not None
        self.assertEqual(M.estimate_step_count(plan_umic), 72)
        plan_tc, _, errs_tc = M.plan_from_dict(
            {"mode": "multi", "lab_ff60p_2f": True, "tc_jamsync": True, "wake_heal": True, "action": "go"}
        )
        self.assertEqual(errs_tc, [])
        assert plan_tc is not None
        self.assertEqual(M.estimate_step_count(plan_tc), 72)
        plan_bt5, _, errs_bt5 = M.plan_from_dict(
            {"mode": "multi", "lab_ff60p_2f": True, "bt_mic": True, "bt_earbud_mic": True, "bt_a2dp": True, "usb_mic": True, "tc_jamsync": True, "wake_heal": True, "action": "go"}
        )
        self.assertEqual(errs_bt5, [])
        assert plan_bt5 is not None
        self.assertEqual(M.estimate_step_count(plan_bt5), 76)

        # MAX Frontier Opt-In (Flagship + 16 Wave 35-43 frontier flags + arcade = 87 steps w/ Wake-Heal)
        plan_max, act_max, errs_max = M.plan_from_dict(
            {
                "mode": "multi",
                "lab_ff60p_2f": True,
                "wake_heal": True,
                "bt_a2dp": True,
                "bt_earbud_mic": True,
                "field_triggers": True,
                "vintage_lens": True,
                "wifi_gallery": True,
                "apple_live_photo": True,
                "face_af_burst": True,
                "melanin_lab": True,
                "af_pro": True,
                "usb_mic": True,
                "qr_labs": True,
                "srt_monitor": True,
                "anamorphic_ibis": True,
                "tc_jamsync": True,
                "freed_vp": True,
                "midi_fiz": True,
                "instax_print": True,
                "arcade": True,
                "action": "go",
            }
        )
        self.assertEqual(errs_max, [])
        assert plan_max is not None
        self.assertEqual(M.estimate_step_count(plan_max), 89)
        max_argv = M.build_cli_args(plan_max, act_max or "go")
        for flag in ("--bt-a2dp", "--bt-earbud-mic", "--field-triggers", "--vintage-lens", "--wifi-gallery", "--apple-live-photo", "--face-af-burst", "--melanin-lab", "--af-pro", "--usb-mic", "--qr-labs", "--srt-monitor", "--anamorphic-ibis", "--tc-jamsync", "--freed-vp", "--midi-fiz", "--instax-print", "--arcade"):
            self.assertIn(flag, max_argv)
        for key in ("bt_earbud_mic", "field_triggers", "vintage_lens", "wifi_gallery", "apple_live_photo", "face_af_burst", "melanin_lab", "af_pro", "usb_mic", "qr_labs", "srt_monitor", "anamorphic_ibis", "tc_jamsync", "freed_vp", "midi_fiz", "instax_print"):
            self.assertTrue(M.validate_plan(M.SuitePlan(mode="shutter-only", **{key: True})), msg=key)

    def test_pro_bitrate_error_mentions_multi_native(self) -> None:
        errs = M.validate_plan(M.SuitePlan(mode="multi", pro_bitrate=True))
        self.assertTrue(errs)
        self.assertIn("multi already includes", " ".join(errs))

    def test_plan_warnings_fx3_without_film_rolls(self) -> None:
        self.assertEqual(M.plan_warnings(M.SuitePlan()), [])
        plan = M.SuitePlan(mode="multi", disabled_modules=frozenset({"fx3", "main_ctrl"}))
        self.assertEqual(M.validate_plan(plan), [])  # warning is non-fatal
        warns = M.plan_warnings(plan)
        self.assertEqual(len(warns), 1)
        self.assertIn("FL2/FL3", warns[0])
        self.assertTrue(warns[0].startswith("WARNING"))
        M.build_cli_args(plan, "go")  # must not raise
        quiet = M.SuitePlan(mode="menus-only", disabled_modules=frozenset({"fx3", "main_ctrl", "film_rolls"}))
        self.assertEqual(M.plan_warnings(quiet), [])
        self.assertEqual(
            M.plan_warnings(M.SuitePlan(mode="shutter-only", disabled_modules=frozenset({"fx3", "main_ctrl"}))),
            [],
        )
        self.assertEqual(M.plan_warnings(M.SuitePlan(mode="bogus")), [])


class TestProgressParser(unittest.TestCase):
    def test_parse_plan_steps_and_completion(self) -> None:
        u1 = M.parse_progress_line("Plan (4k, NTSC): 18 steps in ONE USB session:")
        assert u1 is not None
        self.assertEqual((u1.step, u1.total_steps, u1.phase), (0, 18, "plan"))

        u2 = M.parse_progress_line("Step 7 of 18: play2560_c2_v2, Dual-Res playback")
        assert u2 is not None
        self.assertEqual((u2.step, u2.total_steps, u2.phase), (7, 18, "live"))

        u3 = M.parse_progress_line("PASS  offline_checks: L19 shutter_dial_c2_v21")
        assert u3 is not None
        self.assertEqual(u3.phase, "offline")

        u4 = M.parse_progress_line("ALL 18 STEPS APPLIED CLEANLY IN ONE USB SESSION!")
        assert u4 is not None
        self.assertEqual((u4.step, u4.total_steps, u4.phase), (18, 18, "done"))

        u5 = M.parse_progress_line("STOPPED at step 3: refused")
        assert u5 is not None
        self.assertEqual(u5.phase, "error")


class TestUsbParsersAndSerialMasking(unittest.TestCase):
    def test_windows_pnp_parsing_and_serial_masking(self) -> None:
        sample = json.dumps(
            [
                {
                    "PNPDeviceID": "USB\\VID_054C&PID_0E8A\\1234567890ABCDEF",
                    "Name": "Sony Mass Storage",
                    "Service": "libusb0",
                },
                {
                    "PNPDeviceID": "USB\\VID_054C&PID_0336\\998877665544",
                    "Name": "Sony Service Device",
                    "Service": "libusb0",
                },
            ]
        )
        cams = M.parse_windows_pnp_json(sample)
        self.assertEqual(len(cams), 2)
        self.assertEqual(cams[0].state, "mass_storage")
        self.assertEqual(cams[0].vid_pid, "054C:0E8A")
        self.assertNotIn("1234567890", cams[0].masked_id)
        self.assertTrue(cams[0].masked_id.endswith("***EF"))
        self.assertEqual(cams[1].state, "service_mode")
        self.assertEqual(cams[1].vid_pid, "054C:0336")

    def test_macos_ioreg_parsing(self) -> None:
        card = {
            "IOObjectClass": "IOMedia",
            "BSD Name": "disk4",
            "Whole": True,
            "IORegistryEntryChildren": [
                {"IOObjectClass": "IOMedia", "BSD Name": "disk4s1", "Whole": False}
            ],
        }
        cam_node = {
            "IOObjectClass": "IOUSBHostDevice",
            "idVendor": 0x054C,
            "idProduct": 0x0E8A,
            "USB Product Name": "ILCE-7CM2",
            "IORegistryEntryChildren": [
                {
                    "IOObjectClass": "IOUSBHostInterface",
                    "bInterfaceClass": 8,
                    "IORegistryEntryChildren": [
                        {
                            "IOObjectClass": "IOUSBMassStorageDriver",
                            "IORegistryEntryChildren": [card],
                        }
                    ],
                }
            ],
        }
        raw_plist = plistlib.dumps([cam_node], fmt=plistlib.FMT_XML)
        cams = M.parse_macos_ioreg_plist(raw_plist)
        self.assertEqual(len(cams), 1)
        self.assertEqual(cams[0].state, "mass_storage")
        self.assertEqual(cams[0].disks, ("disk4",))
        self.assertEqual(cams[0].driver, "IOUSBMassStorageDriver")


class TestResolveSuiteScript(unittest.TestCase):
    def test_resolves_via_anchored_env_frozen_and_blocks_cwd_parent_hijack(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            fake_meipass = root / "_meipass_bundle"
            fake_meipass.mkdir()

            # 1. A7CII_MOD_ROOT pointing to parent workspace containing sony-a7cii-feature-research/
            mod_root = root / "mod_workspace"
            nested_script = mod_root / "sony-a7cii-feature-research" / "tools" / "apply_a7cii_suite.py"
            nested_script.parent.mkdir(parents=True)
            nested_script.write_text("# stub\n", encoding="utf-8")

            found_env = M.resolve_suite_script(
                start_dir=fake_meipass,
                env={"A7CII_MOD_ROOT": str(mod_root)},
                cwd=fake_meipass,
            )
            self.assertEqual(found_env, nested_script.resolve())

            # 2. Anchored PyInstaller frozen executable at <repo>/apps/desktop/dist/a7cii-loader.exe
            dist_dir = mod_root / "sony-a7cii-feature-research" / "apps" / "desktop" / "dist"
            dist_dir.mkdir(parents=True)
            fake_exe = dist_dir / "a7cii-loader.exe"
            found_frozen = M.resolve_suite_script(
                start_dir=fake_meipass,
                env={},
                cwd=fake_meipass,
                frozen_exe=fake_exe,
            )
            self.assertEqual(found_frozen, nested_script.resolve())

            # 3. Anchored source checkout layout: <repo>/apps/desktop -> <repo>/tools/apply_a7cii_suite.py
            anchored_start = mod_root / "sony-a7cii-feature-research" / "apps" / "desktop"
            found_anchored = M.resolve_suite_script(start_dir=anchored_start, env={}, cwd=fake_meipass)
            self.assertEqual(found_anchored, nested_script.resolve())

            # 4. DT_1: Untrusted CWD & arbitrary parent directory MUST NEVER hijack resolve_suite_script
            evil_parent_script = root / "tools" / "apply_a7cii_suite.py"
            evil_parent_script.parent.mkdir(parents=True)
            evil_parent_script.write_text("# evil parent hijack\n", encoding="utf-8")

            direct_repo = root / "direct_checkout"
            direct_script = direct_repo / "tools" / "apply_a7cii_suite.py"
            direct_script.parent.mkdir(parents=True)
            direct_script.write_text("# evil cwd hijack\n", encoding="utf-8")

            found_hijack = M.resolve_suite_script(
                start_dir=fake_meipass,
                env={},
                cwd=direct_repo,
            )
            self.assertNotEqual(found_hijack.resolve(), direct_script.resolve())
            self.assertNotEqual(found_hijack.resolve(), evil_parent_script.resolve())
            self.assertFalse(found_hijack.is_file())

            # Arbitrary non-repo frozen exe location MUST NOT walk up to evil parent
            random_exe = root / "downloads" / "a7cii-loader.exe"
            random_exe.parent.mkdir(parents=True)
            found_random_exe = M.resolve_suite_script(
                start_dir=fake_meipass,
                env={},
                cwd=direct_repo,
                frozen_exe=random_exe,
            )
            self.assertNotEqual(found_random_exe.resolve(), evil_parent_script.resolve())
            self.assertNotEqual(found_random_exe.resolve(), direct_script.resolve())
            self.assertFalse(found_random_exe.is_file())


class TestDesktopSecurityHardening(unittest.TestCase):
    def test_anamorphic_ibis_rejects_af_spot_and_highfps_scope(self) -> None:
        # Wave 54 relocation (0x00C2FD00..0x00C2FD3F): anamorphic_ibis coexists with af_spot & highfps_scope,
        # and rejects lab_allfps, lab_58k_50p, and lab_og1080_hfr.
        self.assertEqual(M.validate_plan(M.SuitePlan(mode="menus-only", anamorphic_ibis=True, af_spot=True, wake_heal=False)), [])
        self.assertEqual(M.validate_plan(M.SuitePlan(mode="menus-only", anamorphic_ibis=True, highfps_scope=True, wake_heal=False)), [])
        for flag, kw in (
            ("--lab-allfps", {"lab_allfps": True}),
            ("--lab-58k-50p", {"pal": True, "lab_58k_50p": True}),
            ("--lab-og1080-hfr", {"lab_og1080_hfr": True}),
        ):
            errs = M.validate_plan(M.SuitePlan(mode="menus-only", anamorphic_ibis=True, wake_heal=False, **kw))
            self.assertTrue(any("--anamorphic-ibis" in e and flag in e for e in errs), msg=(flag, errs))

    def test_sony_service_pids_and_rec_mag_docstring(self) -> None:
        self.assertNotIn(0x02A9, M.SONY_SERVICE_PIDS)
        self.assertEqual(M.SONY_SERVICE_PIDS, (0x0336,))
        state_02a9, _ = M.classify_sony_pid(0x02A9)
        self.assertEqual(state_02a9, "other_sony")
        rec_mag = M.MODULES_BY_KEY["rec_mag"]
        self.assertIn("L36/L37/L38", rec_mag.description)
        self.assertNotIn("(L19,", rec_mag.description)

    def test_mask_device_id_hardened_for_short_and_non_backslash(self) -> None:
        self.assertEqual(M.mask_device_id("USB\\VID_054C&PID_0E8A\\1234567890ABCDEF"), "USB\\VID_054C&PID_0E8A\\***EF")
        self.assertEqual(M.mask_device_id("USB\\VID_054C&PID_0E8A\\1234"), "USB\\VID_054C&PID_0E8A\\***")
        self.assertEqual(M.mask_device_id("USB\\VID_054C&PID_0E8A\\AB"), "USB\\VID_054C&PID_0E8A\\***")
        hash_id = "usb#vid_054c&pid_0e8a#998877665544#{a5dcbf10-6530-11d2-901f-00c04fb951ed}"
        masked_hash = M.mask_device_id(hash_id)
        self.assertNotIn("9988776655", masked_hash)
        self.assertIn("***44", masked_hash)
        self.assertNotIn("SECRET99", M.mask_device_id("usb/054c/0e8a/SECRET99"))
        self.assertEqual(M.mask_device_id("AB12"), "***")
        self.assertEqual(M.mask_device_id("RAW_SERIAL_123456"), "***56")

    def test_gui_cancel_escalates_to_kill_on_timeout(self) -> None:
        import subprocess as _sp
        import a7cii_loader_gui as G

        class _StubbornProc:
            def __init__(self) -> None:
                self.terminated = False
                self.killed = False

            def poll(self) -> None:
                return None

            def terminate(self) -> None:
                self.terminated = True

            def wait(self, timeout: float | None = None) -> int:
                raise _sp.TimeoutExpired(cmd=["stub"], timeout=timeout or 0.01)

            def kill(self) -> None:
                self.killed = True

        proc = _StubbornProc()
        G.A7CIILoaderApp._terminate_with_kill_fallback(proc, timeout_sec=0.01)
        self.assertTrue(proc.terminated)
        self.assertTrue(proc.killed)

    def test_build_scripts_hardening_and_outdir(self) -> None:
        ps1 = (HERE / "build_windows.ps1").read_text(encoding="utf-8")
        self.assertIn("$OutDir", ps1)
        self.assertIn("$LASTEXITCODE -ne 0", ps1)
        self.assertGreaterEqual(ps1.count("$LASTEXITCODE -ne 0"), 2)
        self.assertIn("--distpath", ps1)

        sh_bytes = (HERE / "build_macos.sh").read_bytes()
        self.assertNotIn(b"\r\n", sh_bytes, msg="build_macos.sh must use LF line endings")
        sh = sh_bytes.decode("utf-8")
        self.assertIn("--out-dir", sh)
        self.assertIn("codesign --force --deep --sign -", sh)
        self.assertIn("CFBundleShortVersionString", sh)
        self.assertIn("loader_model.APP_VERSION", sh)

    def test_stuck_service_pid_096f_classification(self) -> None:
        state, label = M.classify_sony_pid(0x096F)
        self.assertEqual(state, "stuck_service")
        self.assertIn("096F", label)
        self.assertIn("battery", label.lower())

        pnp = json.dumps([{"PNPDeviceID": "USB\\VID_054C&PID_096F\\11223344", "Name": "Sony", "Service": "libusb0"}])
        cams = M.parse_windows_pnp_json(pnp)
        self.assertEqual(len(cams), 1)
        self.assertEqual(cams[0].state, "stuck_service")
        self.assertEqual(cams[0].vid_pid, "054C:096F")

    def test_putback_actions_nonce_proof_and_manifest_resolution(self) -> None:
        self.assertIn("putback", M.ALLOWED_ACTIONS)
        self.assertIn("putback-selftest", M.ALLOWED_ACTIONS)

        nonce = M.generate_recovery_nonce()
        self.assertEqual(len(nonce), 32)
        plan = M.SuitePlan(mode="menus-only", lab_allfps=True, wake_heal=False)

        self.assertEqual(
            M.build_cli_args(plan, "putback", use_putback_last=True, recovery_nonce=nonce),
            ["--putback-last", "--go", "--recovery-nonce", nonce],
        )
        self.assertEqual(
            M.build_cli_args(plan, "putback-selftest", use_putback_last=False),
            ["--mode", "menus-only", "--lab-allfps", "--no-wake-heal", "--putback", "--selftest"],
        )
        self.assertEqual(
            M.build_putback_cli_args(plan, live=True, use_putback_last=False, recovery_nonce=nonce),
            ["--mode", "menus-only", "--lab-allfps", "--no-wake-heal", "--putback", "--go", "--recovery-nonce", nonce],
        )
        with self.assertRaises(ValueError):
            M.build_putback_cli_args(plan, live=True, recovery_nonce=None)
        with self.assertRaises(ValueError):
            M.build_cli_args(plan, "putback", recovery_nonce="short")
        with self.assertRaises(ValueError):
            M.build_cli_args(plan, "go", recovery_nonce=nonce)

        # Sticky nonce-bound verify_putback_output_lines()
        wrong = "f" * 32 if nonce != "f" * 32 else "0" * 32
        self.assertTrue(
            M.verify_putback_output_lines([f"RECOVERY_VERIFIED: RESTORED [nonce={nonce}]"], nonce)
        )
        self.assertFalse(M.verify_putback_output_lines(["RECOVERY_VERIFIED: RESTORED"], nonce))
        self.assertFalse(M.verify_putback_output_lines([f"RECOVERY_VERIFIED: RESTORED [nonce={wrong}]"], nonce))
        self.assertFalse(M.verify_putback_output_lines([f"DEBUG RECOVERY_VERIFIED: RESTORED [nonce={nonce}]"], nonce))
        for poison in (
            "RECOVERY_STATUS: UNVERIFIED: CP drift",
            "recovery_status: unverified",
            "WARN  Recovery_Status: Unverified (mixed case)",
        ):
            self.assertTrue(M.is_recovery_unverified_line(poison), msg=poison)
            self.assertFalse(
                M.verify_putback_output_lines(
                    [poison, f"RECOVERY_VERIFIED: RESTORED [nonce={nonce}]"],
                    nonce,
                ),
                msg=poison,
            )
        self.assertFalse(
            M.verify_putback_output_lines(
                [f"RECOVERY_VERIFIED: RESTORED [nonce={nonce}]"],
                nonce,
                exit_code=1,
            )
        )
        self.assertFalse(
            M.verify_putback_output_lines(
                [f"RECOVERY_VERIFIED: RESTORED [nonce={nonce}]"],
                nonce,
                cancelled=True,
            )
        )

        # Manifest resolution matches windows/camera_private/last_applied_suite.json
        with tempfile.TemporaryDirectory() as td:
            repo = Path(td) / "repo"
            script = repo / "tools" / "apply_a7cii_suite.py"
            script.parent.mkdir(parents=True)
            script.write_text("# stub\n", encoding="utf-8")
            manifest = repo / "a7cii-open-gate-test" / "windows" / "camera_private" / "last_applied_suite.json"
            manifest.parent.mkdir(parents=True)
            manifest.write_text(
                json.dumps({"mode": "multi", "family": "NTSC", "steps": [[37, "shutter_dial_c2_v22"]]}),
                encoding="utf-8",
            )
            self.assertEqual(M.resolve_last_applied_suite_path(script, env={}), manifest)
            self.assertIsNotNone(M.load_last_applied_suite(manifest))

    def test_gui_handle_run_complete_distinguishes_actions_cancel_and_putback_nonce(self) -> None:
        import a7cii_loader_gui as G

        class _Var:
            def __init__(self, value=None) -> None:
                self.value = value

            def set(self, value) -> None:
                self.value = value

            def get(self):
                return self.value

        class _Widget:
            def __init__(self) -> None:
                self.cfg: dict = {}

            def configure(self, **kw) -> None:
                self.cfg.update(kw)

        def _make_headless_app() -> tuple[G.A7CIILoaderApp, list[tuple[str, str | None]]]:
            app = object.__new__(G.A7CIILoaderApp)
            logs: list[tuple[str, str | None]] = []
            app._running = False
            app._proc = None
            app._usb_polling = False
            app._active_action = None
            app._cancelled = False
            app._recovery_nonce = None
            app._putback_tracker = None
            app._saw_selftest_pass = False
            app._saw_applied_pass = False
            app._last_run_outcome = None
            app.selftest_btn = _Widget()
            app.apply_btn = _Widget()
            app.putback_selftest_btn = _Widget()
            app.putback_btn = _Widget()
            app.cancel_btn = _Widget()
            app.usb_badge = _Widget()
            app.usb_status_var = _Var("")
            app.usb_detail_var = _Var("")
            app.progress_value_var = _Var(0.0)
            app.progress_label_var = _Var("")
            app._append_log = lambda text, tag=None: logs.append((text, tag))  # type: ignore[method-assign]
            app._trigger_usb_scan = lambda: None  # type: ignore[method-assign]
            return app, logs

        # 1. USB badge handles stuck_service (054C:096F)
        app, _ = _make_headless_app()
        app._update_usb_badge(
            [M.DetectedCamera(vid=0x054C, pid=0x096F, state="stuck_service", label="Stuck", driver="libusb0")],
            None,
        )
        self.assertIn("096F", app.usb_status_var.get())
        self.assertIn("battery", app.usb_detail_var.get().lower())

        # 2. Selftest distinguishes 0-USB simulation and requires pass line
        app, _ = _make_headless_app()
        app._running = True
        app._active_action = "selftest"
        app._handle_output_line("ALL 68 STEPS PASSED ONE-SESSION SELFTEST (no USB touched).")
        app._handle_run_complete(0)
        assert app._last_run_outcome is not None
        self.assertEqual(app._last_run_outcome.status, "selftest_passed")
        self.assertIn("0 USB touched", app.progress_label_var.get())
        self.assertEqual(app.progress_value_var.get(), 100.0)

        app, _ = _make_headless_app()
        app._running = True
        app._active_action = "selftest"
        app._handle_run_complete(0)  # no pass line -> fail closed
        assert app._last_run_outcome is not None
        self.assertEqual(app._last_run_outcome.status, "unverified")
        self.assertNotEqual(app.progress_value_var.get(), 100.0)

        # 3. Live apply ('go') requires APPLIED pass line and respects _cancel_run()
        app, _ = _make_headless_app()
        app._running = True
        app._active_action = "go"
        app._handle_output_line("ALL 68 STEPS APPLIED CLEANLY IN ONE USB SESSION!")
        app._handle_run_complete(0)
        assert app._last_run_outcome is not None
        self.assertEqual(app._last_run_outcome.status, "applied")

        app, _ = _make_headless_app()
        app._running = True
        app._active_action = "go"
        app._cancel_run()
        self.assertTrue(app._cancelled)
        app._handle_output_line("ALL 68 STEPS APPLIED CLEANLY IN ONE USB SESSION!")
        app._handle_run_complete(0)
        assert app._last_run_outcome is not None
        self.assertEqual(app._last_run_outcome.status, "cancelled")
        self.assertIn("battery", app.progress_label_var.get().lower())

        # 4. Live putback requires per-run nonce-bound sticky proof + exit 0 + not cancelled
        nonce = M.generate_recovery_nonce()
        app, _ = _make_headless_app()
        app._running = True
        app._active_action = "putback"
        app._recovery_nonce = nonce
        app._putback_tracker = M.PutbackProofTracker(expected_nonce=nonce)
        app._handle_output_line(f"RECOVERY_VERIFIED: RESTORED [nonce={nonce}]")
        app._handle_run_complete(0)
        assert app._last_run_outcome is not None
        self.assertEqual(app._last_run_outcome.status, "restored")
        self.assertEqual(app._last_run_outcome.recovery_label, "Restored")
        self.assertEqual(app.progress_value_var.get(), 100.0)

        # Putback with UNVERIFIED substring + matching nonce + exit 0 -> Recovery unverified
        app, _ = _make_headless_app()
        app._running = True
        app._active_action = "putback"
        app._recovery_nonce = nonce
        app._putback_tracker = M.PutbackProofTracker(expected_nonce=nonce)
        app._handle_output_line("WARN  RECOVERY_STATUS: UNVERIFIED: readback mismatch")
        app._handle_output_line(f"RECOVERY_VERIFIED: RESTORED [nonce={nonce}]")
        app._handle_run_complete(0)
        assert app._last_run_outcome is not None
        self.assertEqual(app._last_run_outcome.status, "unverified")
        self.assertEqual(app._last_run_outcome.recovery_label, "Recovery unverified")
        self.assertIn("Recovery unverified", app.progress_label_var.get())
        self.assertNotEqual(app.progress_value_var.get(), 100.0)

        # Putback cancelled + matching nonce + exit 0 -> Recovery unverified
        app, _ = _make_headless_app()
        app._running = True
        app._active_action = "putback"
        app._recovery_nonce = nonce
        app._putback_tracker = M.PutbackProofTracker(expected_nonce=nonce)
        app._cancel_run()
        app._handle_output_line(f"RECOVERY_VERIFIED: RESTORED [nonce={nonce}]")
        app._handle_run_complete(0)
        assert app._last_run_outcome is not None
        self.assertEqual(app._last_run_outcome.status, "cancelled")
        self.assertEqual(app._last_run_outcome.recovery_label, "Recovery unverified")
        self.assertIn("Recovery unverified", app.progress_label_var.get())

        # Putback selftest with empty stdout -> fails closed ('unverified'), never claims pass or Restored
        app, _ = _make_headless_app()
        app._running = True
        app._active_action = "putback-selftest"
        app._handle_run_complete(0)
        assert app._last_run_outcome is not None
        self.assertEqual(app._last_run_outcome.status, "unverified")
        self.assertNotEqual(app.progress_value_var.get(), 100.0)
        self.assertNotIn("Restored", app.progress_label_var.get())

        # Putback selftest with real ONE-SESSION SELFTEST pass line -> selftest_passed (never Restored)
        app, _ = _make_headless_app()
        app._running = True
        app._active_action = "putback-selftest"
        app._handle_output_line("ALL 68 STEPS PASSED ONE-SESSION SELFTEST (no USB touched).")
        app._handle_run_complete(0)
        assert app._last_run_outcome is not None
        self.assertEqual(app._last_run_outcome.status, "selftest_passed")
        self.assertEqual(app.progress_value_var.get(), 100.0)
        self.assertNotIn("Restored", app.progress_label_var.get())

        # Pre-Popen cancel race: clicking Stop before worker spawns Popen MUST NOT call Popen
        import queue as _q
        import threading as _th
        from unittest import mock as _mock

        with tempfile.TemporaryDirectory() as td_race:
            stub_suite = Path(td_race) / "tools" / "apply_a7cii_suite.py"
            stub_suite.parent.mkdir(parents=True)
            stub_suite.write_text("# stub '--putback'\n", encoding="utf-8")

            app, _ = _make_headless_app()
            app._proc_lock = _th.Lock()
            app._event_queue = _q.Queue()
            app._subprocess_timeout_sec = 5.0
            app.suite_script = stub_suite
            app.current_plan = lambda: M.SuitePlan(mode="shutter-only")  # type: ignore[method-assign]

            class _FakeMsgBox:
                @staticmethod
                def showerror(*_a, **_kw) -> None:
                    raise AssertionError("Unexpected showerror")

                @staticmethod
                def askyesno(*_a, **_kw) -> bool:
                    return True

            app.messagebox = _FakeMsgBox()
            popen_called = False

            def _forbid_popen(*_a, **_kw):
                nonlocal popen_called
                popen_called = True
                raise AssertionError("Popen must not run when _cancelled is already True")

            # Hold _proc_lock while _start_run launches worker, cancel before releasing lock
            app._proc_lock.acquire()
            try:
                with _mock.patch.object(G.subprocess, "Popen", side_effect=_forbid_popen):
                    app._start_run("selftest")
                    self.assertTrue(app._running)
                    app._cancelled = True
                    app._proc_lock.release()
                    assert app._worker is not None
                    app._worker.join(timeout=2.0)
            except BaseException:
                if app._proc_lock.locked():
                    app._proc_lock.release()
                raise

            self.assertFalse(popen_called)
            kind, payload = app._event_queue.get(timeout=1.0)
            self.assertEqual(kind, "done")
            self.assertEqual(payload[0], 130)


if __name__ == "__main__":
    unittest.main()
