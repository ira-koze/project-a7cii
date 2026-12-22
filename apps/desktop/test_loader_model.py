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
        plan = M.SuitePlan()
        self.assertEqual(plan.mode, "multi")
        self.assertEqual(M.validate_plan(plan), [])
        self.assertEqual(plan.effective_family(), "NTSC")
        self.assertEqual(M.build_cli_args(plan, "selftest"), ["--mode", "multi", "--selftest"])
        self.assertEqual(M.build_cli_args(plan, "go"), ["--mode", "multi", "--go"])
        self.assertEqual(M.build_cli_args(plan, "dry-run"), ["--mode", "multi"])
        # 5 base + 1 og_menu + 2 play2560 + 1 play57proxy + 26 universal (incl. Wave 15 frame_guides/mlut_ram/focus_rack/cinema_lab(2)/film_recipes) = 35
        self.assertEqual(M.estimate_step_count(plan), 35)

    def test_multi_pal_and_4k_ntsc(self) -> None:
        plan_multi_pal = M.SuitePlan(mode="multi", pal=True, hevc25=True)
        self.assertEqual(M.validate_plan(plan_multi_pal), [])
        self.assertEqual(M.build_cli_args(plan_multi_pal, "go"), ["--mode", "multi", "--pal", "--hevc25", "--go"])
        self.assertEqual(M.estimate_step_count(plan_multi_pal), 36)

        plan_4k = M.SuitePlan(mode="4k")
        self.assertEqual(M.validate_plan(plan_4k), [])
        self.assertEqual(M.build_cli_args(plan_4k, "selftest"), ["--mode", "4k", "--selftest"])
        # 5 base + 2 play2560 + 1 play57proxy + 26 universal = 34
        self.assertEqual(M.estimate_step_count(plan_4k), 34)

        plan_4k_pro = M.SuitePlan(mode="4k", hevc30=True, pro_bitrate=True)
        self.assertEqual(M.validate_plan(plan_4k_pro), [])
        self.assertEqual(
            M.build_cli_args(plan_4k_pro, "go"),
            ["--mode", "4k", "--hevc30", "--pro-bitrate", "--go"],
        )
        self.assertEqual(M.estimate_step_count(plan_4k_pro), 36)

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
        self.assertEqual(M.estimate_step_count(p_sih), 35)

        # Both --si and --si-hevc rejected
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="5.7k", si=True, si_hevc=True)))
        # --si-hevc on non-5.7k rejected
        self.assertTrue(M.validate_plan(M.SuitePlan(mode="4k", si_hevc=True)))

    def test_disabled_modules_emit_exact_no_flags(self) -> None:
        plan = M.SuitePlan(
            mode="4k",
            disabled_modules=frozenset({"dsq", "cineei", "play57proxy", "battery", "cinema_pro", "frontier", "scopes"}),
        )
        args = M.build_cli_args(plan, "selftest")
        self.assertIn("--no-dsq", args)
        self.assertIn("--no-cineei", args)
        self.assertIn("--no-play57proxy", args)
        self.assertIn("--no-battery", args)
        self.assertIn("--no-cinema-pro", args)
        self.assertIn("--no-frontier", args)
        self.assertIn("--no-scopes", args)
        # 34 - (2 dsq + 2 cineei + 1 play57proxy + 1 battery + 1 cinema_pro + 1 frontier + 1 scopes) = 25
        self.assertEqual(M.estimate_step_count(plan), 25)

    def test_menus_only_drops_open_gate_only_no_flags(self) -> None:
        # Wave 15: 26 default steps in menus-only (+6 Wave 15 Cinema Lab modules)
        self.assertEqual(M.estimate_step_count(M.SuitePlan(mode="menus-only")), 26)
        self.assertEqual(M.estimate_step_count(M.SuitePlan(mode="menus-only", pro_bitrate=True)), 27)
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
        self.assertIn("--no-dsq", args)  # Wave 10: --no-dsq is no longer open_gate_only
        # 26 default steps - 2 dsq - 1 fx3 - 1 main_ctrl = 22
        self.assertEqual(M.estimate_step_count(plan), 22)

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


class TestWave10StepCountsAndToggles(unittest.TestCase):
    EXPECTED: tuple[tuple[str, dict, int], ...] = (
        ("multi", {}, 35),
        ("multi --pal", {"pal": True}, 35),
        ("multi --hevc30", {"hevc30": True}, 36),
        ("multi --pal --hevc25", {"pal": True, "hevc25": True}, 36),
        ("multi --lab-ff60p", {"lab_ff60p": True}, 36),
        ("multi --lab-ff60p-og32", {"lab_ff60p_og32": True}, 36),
        ("multi --lab-ff60p-baseline", {"lab_ff60p_baseline": True}, 36),
        ("multi --pal --lab-pal50-ff", {"pal": True, "lab_pal50_ff": True}, 36),
        ("4k", {}, 34),
        ("4k --pro-bitrate", {"pro_bitrate": True}, 35),
        ("4k --hevc30 --pro-bitrate", {"hevc30": True, "pro_bitrate": True}, 36),
        ("4k --pal --hevc25 --pro-bitrate", {"pal": True, "hevc25": True, "pro_bitrate": True}, 36),
        ("5.7k", {}, 34),
        ("5.7k --si-hevc", {"si_hevc": True}, 35),
        ("5.7k --pal", {"pal": True}, 34),
        ("6.9k", {}, 34),
        ("6.1k --hevc25", {"hevc25": True}, 35),
        ("6.5k", {}, 34),
        ("5.7k-4x3", {}, 34),
        ("menus-only", {}, 26),
        ("menus-only --pro-bitrate", {"pro_bitrate": True}, 27),
        ("menus-only --hevc30 --pro-bitrate", {"hevc30": True, "pro_bitrate": True}, 28),
        ("menus-only --precap --no-sleepers", {"precap": True, "disabled_modules": frozenset({"sleepers"})}, 27),
        ("menus-only --lab-ff60p", {"lab_ff60p": True}, 27),
        ("menus-only --lab-ff60p-baseline", {"lab_ff60p_baseline": True}, 27),
        ("menus-only --highfps-scope", {"highfps_scope": True}, 30),
        ("menus-only --highfps-scope --no-play2560", {"highfps_scope": True, "disabled_modules": frozenset({"play2560"})}, 28),
        ("shutter-only", {}, 1),
    )
    FULL_MODES = ("multi", "4k", "5.7k", "6.9k", "6.1k", "6.5k", "5.7k-4x3", "menus-only")

    def test_selftest_summary_step_counts_exact(self) -> None:
        for label, kwargs, expected in self.EXPECTED:
            mode = label.split()[0]
            plan = M.SuitePlan(mode=mode, **kwargs)
            self.assertEqual(M.validate_plan(plan), [], msg=label)
            self.assertEqual(M.estimate_step_count(plan), expected, msg=label)

    def test_new_toggle_specs(self) -> None:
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
        }
        for key, (flag, weight) in expect.items():
            spec = M.MODULES_BY_KEY[key]
            self.assertEqual(spec.cli_flag, flag)
            self.assertEqual(spec.step_weight, weight)
            self.assertFalse(spec.open_gate_only, msg=key)
        self.assertEqual(
            M.MODULES_BY_KEY["dsq"].label,
            "Universal EVF/LCD/HDMI Anamorphic De-Squeeze (Off, 1.33x..2.0x, V)",
        )
        self.assertIn("4K 2.4:1", M.MODES_BY_ID["multi"].raster)
        summary = M.MODES_BY_ID["multi"].summary
        for token in ("200M L5.2 / 280M / 150M", "300M", "190M", "16M 10-bit HEVC L4.1 Proxy"):
            self.assertIn(token, summary)
        self.assertEqual(M.MODULES_BY_KEY["sleepers"].label, "14 Non-Licensed Sleepers")
        self.assertIn("9-Mode", M.MODULES_BY_KEY["scopes"].label)
        flags = [m.cli_flag for m in M.MODULE_TOGGLES]
        self.assertEqual(len(flags), len(set(flags)))

    def test_wave15_lab_conflict_guards(self) -> None:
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

    def test_each_new_flag_subtracts_its_weight_in_every_full_mode(self) -> None:
        for mode in self.FULL_MODES:
            base = M.estimate_step_count(M.SuitePlan(mode=mode))
            for key, delta in (("film_rolls", 1), ("stills_fx", 1), ("xpan", 2), ("dsq", 2), ("focusmap_og", 1), ("markers_og", 1)):
                plan = M.SuitePlan(mode=mode, disabled_modules=frozenset({key}))
                self.assertEqual(M.validate_plan(plan), [], msg=f"{mode} {key}")
                self.assertEqual(M.estimate_step_count(plan), base - delta, msg=f"{mode} {key}")
                args = M.build_cli_args(plan, "selftest")
                self.assertIn(M.MODULES_BY_KEY[key].cli_flag, args, msg=f"{mode} {key}")
            all_off = M.SuitePlan(mode=mode, disabled_modules=frozenset({"film_rolls", "stills_fx", "xpan", "dsq", "focusmap_og", "markers_og"}))
            self.assertEqual(M.estimate_step_count(all_off), base - 8, msg=mode)

    def test_build_cli_args_new_flags_order_and_shutter_only_drop(self) -> None:
        plan = M.SuitePlan(mode="menus-only", disabled_modules=frozenset({"dsq", "film_rolls", "xpan", "stills_fx"}))
        self.assertEqual(
            M.build_cli_args(plan, "go"),
            ["--mode", "menus-only", "--no-dsq", "--no-film-rolls", "--no-xpan", "--no-stills-fx", "--go"],
        )
        plan_multi = M.SuitePlan(mode="multi", disabled_modules=frozenset({"xpan"}))
        self.assertEqual(M.build_cli_args(plan_multi, "selftest"), ["--mode", "multi", "--no-xpan", "--selftest"])
        plan_so = M.SuitePlan(mode="shutter-only", disabled_modules=frozenset({"dsq", "film_rolls", "xpan", "stills_fx"}))
        self.assertEqual(M.build_cli_args(plan_so, "selftest"), ["--mode", "shutter-only", "--selftest"])
        self.assertEqual(M.estimate_step_count(plan_so), 1)

    def test_plan_from_dict_accepts_new_module_keys(self) -> None:
        plan, action, errs = M.plan_from_dict(
            {"mode": "6.9k", "disabled_modules": ["film_rolls", "xpan", "stills_fx", "dsq"], "action": "selftest"}
        )
        self.assertEqual(errs, [])
        assert plan is not None
        self.assertEqual(
            M.build_cli_args(plan, action or "selftest"),
            ["--mode", "6.9k", "--no-dsq", "--no-film-rolls", "--no-xpan", "--no-stills-fx", "--selftest"],
        )
        self.assertEqual(M.estimate_step_count(plan), 28)
        plan_bad, _, errs_bad = M.plan_from_dict({"mode": "4k", "disabled_modules": ["xpan_cp"]})
        self.assertIsNone(plan_bad)
        self.assertTrue(any("Unknown module" in e for e in errs_bad))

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
    def test_resolves_via_env_frozen_exe_and_cwd(self) -> None:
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

            # 2. PyInstaller frozen executable placed beside repo checkout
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

            # 3. Direct repo checkout via cwd when start_dir is unrelated
            direct_repo = root / "direct_checkout"
            direct_script = direct_repo / "tools" / "apply_a7cii_suite.py"
            direct_script.parent.mkdir(parents=True)
            direct_script.write_text("# stub\n", encoding="utf-8")

            found_cwd = M.resolve_suite_script(
                start_dir=fake_meipass,
                env={},
                cwd=direct_repo,
            )
            self.assertEqual(found_cwd, direct_script.resolve())


if __name__ == "__main__":
    unittest.main()
