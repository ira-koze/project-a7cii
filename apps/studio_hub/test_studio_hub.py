#!/usr/bin/env python3
"""Automated unit, HTTP REST/SSE API, conflict-guard, and clean-room 0-leak test suite
for Project a7C II — Cinema Lab Studio Hub.

Run with:
    python -B test_studio_hub.py
"""
from __future__ import annotations

import http.client
import json
from pathlib import Path
import plistlib
import struct
import sys
import tempfile
import threading
import time
import unittest

HERE = Path(__file__).resolve().parent
if str(HERE) not in sys.path:
    sys.path.insert(0, str(HERE))

import hub_model as M  # noqa: E402
import launcher as L  # noqa: E402
import server as S  # noqa: E402


class _HttpMixin:
    server: S.ThreadingHTTPServer
    port: int
    runtime: S.StudioHubRuntime
    token: str

    def _request(
        self,
        method: str,
        path: str,
        body: dict | None = None,
        headers: dict[str, str] | None = None,
    ) -> tuple[int, dict[str, str], bytes]:
        conn = http.client.HTTPConnection("127.0.0.1", self.port, timeout=10)
        hdrs = dict(headers or {})
        raw_body = None
        if body is not None:
            raw_body = json.dumps(body).encode("utf-8")
            hdrs.setdefault("Content-Type", "application/json")
            hdrs["Content-Length"] = str(len(raw_body))
        try:
            conn.request(method, path, body=raw_body, headers=hdrs)
            resp = conn.getresponse()
            data = resp.read()
            resp_headers = {k.lower(): v for k, v in resp.getheaders()}
            return resp.status, resp_headers, data
        finally:
            conn.close()

    def _json(
        self,
        method: str,
        path: str,
        body: dict | None = None,
        headers: dict[str, str] | None = None,
    ) -> tuple[int, dict]:
        status, _, data = self._request(method, path, body=body, headers=headers)
        return status, json.loads(data.decode("utf-8"))


class TestDomainModelAndConflicts(unittest.TestCase):
    def test_ntsc_flagship_with_and_without_wake_heal(self) -> None:
        self.assertEqual(M.APP_VERSION, "28.0")
        cfg_on = M.SuiteConfig(mode="multi", pal=False, ff60_engine="gate2g", wake_heal=True)
        self.assertEqual(M.validate_config(cfg_on), [])
        steps_on = M.build_plan_steps(cfg_on)
        designs_on = [s.design for s in steps_on]
        self.assertEqual(len(steps_on), 52)
        self.assertIn("cp_wake_heal_c2_v1", designs_on)
        self.assertIn("pixel_shift_c2_v1", designs_on)
        self.assertIn("ff60p_2f_8lane_c2_v1", designs_on)
        for w24_28 in (
            "sd_speed_unlock_c2_v1",
            "digital_slate_c2_v1",
            "lcd_d65_cal_c2_v1",
            "precap_timeshift_c2_v1",
            "evf_auto_debounce_cave_c2_v1",
            "evf_auto_debounce_c2_v1",
            "cinema_textures_c2_v1",
            "astro_macro_lab_c2_v1",
            "film_fx_live_c2_v1",
            "motion_lab_c2_v1",
            "raw_stack_c2_v1",
        ):
            self.assertIn(w24_28, designs_on)
        argv_on = M.build_cli_args(cfg_on, action="go")
        self.assertNotIn("--wake-heal", argv_on)
        self.assertNotIn("--no-wake-heal", argv_on)
        self.assertIn("--lab-ff60p-2f", argv_on)

        # Wave 28: disabling raw_stack emits --no-raw-stack and drops 1 step (51)
        cfg_no_rs = M.SuiteConfig(
            mode="multi", pal=False, ff60_engine="gate2g", wake_heal=True,
            disabled_modules=frozenset({"raw_stack"}),
        )
        self.assertEqual(M.validate_config(cfg_no_rs), [])
        self.assertEqual(len(M.build_plan_steps(cfg_no_rs)), 51)
        self.assertNotIn("raw_stack_c2_v1", [s.design for s in M.build_plan_steps(cfg_no_rs)])
        self.assertIn("--no-raw-stack", M.build_cli_args(cfg_no_rs, action="go"))

        # Wave 27: disabling motion_lab emits --no-motion-lab and drops 1 step (51)
        cfg_no_ml = M.SuiteConfig(
            mode="multi", pal=False, ff60_engine="gate2g", wake_heal=True,
            disabled_modules=frozenset({"motion_lab"}),
        )
        self.assertEqual(M.validate_config(cfg_no_ml), [])
        self.assertEqual(len(M.build_plan_steps(cfg_no_ml)), 51)
        self.assertNotIn("motion_lab_c2_v1", [s.design for s in M.build_plan_steps(cfg_no_ml)])
        self.assertIn("--no-motion-lab", M.build_cli_args(cfg_no_ml, action="go"))

        # Wave 26: disabling film_fx_live emits --no-film-fx-live and drops 1 step (51)
        cfg_no_live_fx = M.SuiteConfig(
            mode="multi", pal=False, ff60_engine="gate2g", wake_heal=True,
            disabled_modules=frozenset({"film_fx_live"}),
        )
        self.assertEqual(M.validate_config(cfg_no_live_fx), [])
        self.assertEqual(len(M.build_plan_steps(cfg_no_live_fx)), 51)
        self.assertNotIn("film_fx_live_c2_v1", [s.design for s in M.build_plan_steps(cfg_no_live_fx)])
        self.assertIn("--no-film-fx-live", M.build_cli_args(cfg_no_live_fx, action="go"))

        # Opt-in --imola-master + --bt-mic stays 100% Wake-Heal compatible (55 steps)
        cfg_w28 = M.SuiteConfig(
            mode="multi", pal=False, ff60_engine="gate2g", wake_heal=True,
            imola_master=True, bt_mic=True,
        )
        self.assertEqual(M.validate_config(cfg_w28), [])
        steps_w28 = M.build_plan_steps(cfg_w28)
        designs_w28 = [s.design for s in steps_w28]
        self.assertEqual(len(steps_w28), 55)
        self.assertIn("imola_cinema_master_c2_v1", designs_w28)
        self.assertIn("avcam_bt_audio_c2_v1", designs_w28)
        self.assertIn("bt_mic_c2_v1", designs_w28)
        self.assertIn("cp_wake_heal_c2_v1", designs_w28)
        argv_w28 = M.build_cli_args(cfg_w28, action="go")
        self.assertIn("--imola-master", argv_w28)
        self.assertIn("--bt-mic", argv_w28)

        # Legacy opt-in --tune-grain stays 100% Wake-Heal compatible (53 steps)
        cfg_tg = M.SuiteConfig(mode="multi", pal=False, ff60_engine="gate2g", wake_heal=True, tune_grain=True)
        self.assertEqual(M.validate_config(cfg_tg), [])
        steps_tg = M.build_plan_steps(cfg_tg)
        self.assertEqual(len(steps_tg), 53)
        self.assertIn("imola_tune_grain_c2_v1", [s.design for s in steps_tg])
        self.assertIn("cp_wake_heal_c2_v1", [s.design for s in steps_tg])
        self.assertIn("--tune-grain", M.build_cli_args(cfg_tg, action="go"))

        cfg_off = M.SuiteConfig(mode="multi", pal=False, ff60_engine="gate2g", wake_heal=False)
        self.assertEqual(M.validate_config(cfg_off), [])
        steps_off = M.build_plan_steps(cfg_off)
        designs_off = [s.design for s in steps_off]
        self.assertEqual(len(steps_off), 51)
        self.assertNotIn("cp_wake_heal_c2_v1", designs_off)
        argv_off = M.build_cli_args(cfg_off, action="go")
        self.assertIn("--no-wake-heal", argv_off)

        # Flagship NTSC + opt-in --af-spot + --no-wake-heal = 54 steps
        cfg_af = M.SuiteConfig(mode="multi", pal=False, ff60_engine="gate2g", wake_heal=False, af_spot=True)
        self.assertEqual(M.validate_config(cfg_af), [])
        steps_af = M.build_plan_steps(cfg_af)
        designs_af = [s.design for s in steps_af]
        self.assertEqual(len(steps_af), 54)
        self.assertIn("af_spot_custom_cp_c2_v1", designs_af)
        self.assertIn("af_spot_custom_reticle_c2_v1", designs_af)
        self.assertIn("af_spot_custom_c2_v1", designs_af)
        argv_af = M.build_cli_args(cfg_af, action="go")
        self.assertIn("--af-spot", argv_af)
        self.assertIn("--no-wake-heal", argv_af)

    def test_pal_flagship_and_wake_heal_pool(self) -> None:
        cfg_pal_on = M.SuiteConfig(mode="multi", pal=True, ff60_engine="gate1", wake_heal=True)
        self.assertEqual(M.validate_config(cfg_pal_on), [])
        steps = M.build_plan_steps(cfg_pal_on)
        designs = [s.design for s in steps]
        self.assertEqual(len(steps), 52)
        self.assertIn("cp_wake_heal_pal_c2_v1", designs)
        self.assertIn("og_multi_cp_pal_w15_c2_v1", designs)
        self.assertIn("og_menu_pal_c2_v1", designs)
        self.assertIn("ff60p_base_c2_v1", designs)
        self.assertIn("film_fx_live_c2_v1", designs)
        self.assertIn("motion_lab_c2_v1", designs)
        self.assertIn("raw_stack_c2_v1", designs)
        argv = M.build_cli_args(cfg_pal_on, action="go")
        self.assertIn("--pal", argv)
        self.assertNotIn("--wake-heal", argv)
        self.assertNotIn("--no-wake-heal", argv)

        cfg_pal_tg = M.SuiteConfig(mode="multi", pal=True, ff60_engine="gate1", wake_heal=True, imola_master=True, bt_mic=True)
        self.assertEqual(M.validate_config(cfg_pal_tg), [])
        self.assertEqual(len(M.build_plan_steps(cfg_pal_tg)), 55)

        cfg_pal_off = M.SuiteConfig(mode="multi", pal=True, ff60_engine="gate1", wake_heal=False)
        self.assertEqual(len(M.build_plan_steps(cfg_pal_off)), 51)
        self.assertIn("--no-wake-heal", M.build_cli_args(cfg_pal_off, action="go"))

    def test_wave28_silicon_base_and_single_res_step_counts(self) -> None:
        cfg_og120 = M.SuiteConfig(mode="menus-only", pal=False, ff60_engine="og1080_120p", wake_heal=False)
        self.assertEqual(M.validate_config(cfg_og120), [])
        steps_og120 = M.build_plan_steps(cfg_og120)
        self.assertEqual(len(steps_og120), 44)
        self.assertIn("og1080_120p_cp_c2_v1", [s.design for s in steps_og120])
        self.assertIn("og1080_120p_file_c2_v1", [s.design for s in steps_og120])
        self.assertIn("--lab-og1080-120p", M.build_cli_args(cfg_og120, action="go"))
        self.assertTrue(any("Proxy Recording = Off" in w for w in M.plan_warnings(cfg_og120)))

        cfg_og120_pal = M.SuiteConfig(mode="menus-only", pal=True, ff60_engine="og1080_120p", wake_heal=False)
        self.assertEqual(M.validate_config(cfg_og120_pal), [])
        self.assertEqual(len(M.build_plan_steps(cfg_og120_pal)), 44)

        cfg_og30 = M.SuiteConfig(mode="menus-only", pal=False, ff60_engine="og30p_4k", wake_heal=False)
        self.assertEqual(M.validate_config(cfg_og30), [])
        steps_og30 = M.build_plan_steps(cfg_og30)
        self.assertEqual(len(steps_og30), 44)
        self.assertIn("og30p_4k_cp_c2_v1", [s.design for s in steps_og30])
        self.assertIn("og30p_4k_file_c2_v1", [s.design for s in steps_og30])
        self.assertIn("--lab-og30p-4k", M.build_cli_args(cfg_og30, action="go"))

        cfg_sc30 = M.SuiteConfig(mode="menus-only", pal=False, ff60_engine="scope30p_12b", wake_heal=False)
        self.assertEqual(M.validate_config(cfg_sc30), [])
        steps_sc30 = M.build_plan_steps(cfg_sc30)
        self.assertEqual(len(steps_sc30), 44)
        self.assertIn("scope30p_12b_cp_c2_v1", [s.design for s in steps_sc30])
        self.assertIn("scope30p_12b_file_c2_v1", [s.design for s in steps_sc30])
        self.assertIn("--lab-scope30p-12b", M.build_cli_args(cfg_sc30, action="go"))

        cfg_og = M.SuiteConfig(mode="menus-only", pal=False, ff60_engine="og1080_hfr", wake_heal=False)
        self.assertEqual(M.validate_config(cfg_og), [])
        steps_og = M.build_plan_steps(cfg_og)
        self.assertEqual(len(steps_og), 44)
        self.assertIn("og1080_hfr_cp_c2_v1", [s.design for s in steps_og])
        self.assertIn("og1080_hfr_file_c2_v1", [s.design for s in steps_og])
        self.assertNotIn("ff60p_menu_c2_v1", [s.design for s in steps_og])
        self.assertIn("--lab-og1080-hfr", M.build_cli_args(cfg_og, action="go"))
        self.assertTrue(any("Proxy Recording = Off" in w for w in M.plan_warnings(cfg_og)))

        cfg_g3 = M.SuiteConfig(mode="menus-only", pal=True, ff60_engine="gate3_pal50", wake_heal=False)
        self.assertEqual(M.validate_config(cfg_g3), [])
        steps_g3 = M.build_plan_steps(cfg_g3)
        self.assertEqual(len(steps_g3), 44)
        self.assertIn("gate3_pal50_12b_cp_c2_v1", [s.design for s in steps_g3])
        self.assertIn("gate3_pal50_12b_file_c2_v1", [s.design for s in steps_g3])
        self.assertIn("--lab-gate3-pal50", M.build_cli_args(cfg_g3, action="go"))

        cfg_120 = M.SuiteConfig(mode="menus-only", pal=False, ff60_engine="scope120p", wake_heal=False)
        self.assertEqual(M.validate_config(cfg_120), [])
        self.assertEqual(len(M.build_plan_steps(cfg_120)), 44)

        # Base menus-only (default Gate 1 FF60p): 40 steps (41 with --imola-master)
        cfg_menus = M.SuiteConfig(mode="menus-only", pal=False, ff60_engine="gate1", wake_heal=False)
        self.assertEqual(M.validate_config(cfg_menus), [])
        self.assertEqual(len(M.build_plan_steps(cfg_menus)), 40)
        cfg_menus_im = M.SuiteConfig(mode="menus-only", pal=False, ff60_engine="gate1", wake_heal=False, imola_master=True)
        self.assertEqual(len(M.build_plan_steps(cfg_menus_im)), 41)

        # Single-res Open Gate modes: 48 steps
        for single_mode in ("4k", "5.7k", "6.9k", "6.1k", "6.5k", "5.7k-4x3"):
            cfg_single = M.SuiteConfig(mode=single_mode, ff60_engine="stock_s35", wake_heal=False)
            self.assertEqual(M.validate_config(cfg_single), [], msg=single_mode)
            self.assertEqual(len(M.build_plan_steps(cfg_single)), 48, msg=single_mode)

        # shutter-only: 1 step
        cfg_shutter = M.SuiteConfig(mode="shutter-only", ff60_engine="stock_s35", wake_heal=False)
        self.assertEqual(len(M.build_plan_steps(cfg_shutter)), 1)

    def test_wake_heal_conflict_guards(self) -> None:
        # Requires mode == multi
        errs = M.validate_config(M.SuiteConfig(mode="menus-only", ff60_engine="stock_s35", wake_heal=True))
        self.assertTrue(any("Wake-Heal" in e for e in errs))
        # Requires xpan enabled
        errs2 = M.validate_config(
            M.SuiteConfig(mode="multi", ff60_engine="gate2g", wake_heal=True, disabled_modules=frozenset({"xpan"}))
        )
        self.assertTrue(any("XPAN" in e for e in errs2))
        # NTSC requires gate2g pool
        errs3 = M.validate_config(M.SuiteConfig(mode="multi", pal=False, ff60_engine="gate1", wake_heal=True))
        self.assertTrue(any("Gate 2G" in e for e in errs3))
        # PAL requires gate1 pool
        errs4 = M.validate_config(M.SuiteConfig(mode="multi", pal=True, ff60_engine="gate2g", wake_heal=True))
        self.assertTrue(any("Gate 1" in e for e in errs4))
        # Incompatible with opt-in --af-spot
        errs5 = M.validate_config(M.SuiteConfig(mode="multi", pal=False, ff60_engine="gate2g", wake_heal=True, af_spot=True))
        self.assertTrue(any("--af-spot" in e for e in errs5))

    def test_all_suite_conflict_guards(self) -> None:
        cases = [
            ("hevc both", M.SuiteConfig(wake_heal=False, hevc25=True, hevc30=True)),
            ("hevc25 on ntsc", M.SuiteConfig(wake_heal=False, pal=False, hevc25=True)),
            ("hevc30 on pal", M.SuiteConfig(wake_heal=False, pal=True, ff60_engine="gate1", hevc30=True)),
            ("pro_bitrate on multi", M.SuiteConfig(mode="multi", wake_heal=False, pro_bitrate=True)),
            ("precap w/ sleepers", M.SuiteConfig(wake_heal=False, precap=True)),
            ("no-big6 w/ big6_pro", M.SuiteConfig(wake_heal=False, disabled_modules=frozenset({"big6"}))),
            ("no-fx3 w/ main_ctrl", M.SuiteConfig(wake_heal=False, disabled_modules=frozenset({"fx3"}))),
            ("highfps_scope on multi", M.SuiteConfig(mode="multi", ff60_engine="highfps_scope", wake_heal=False)),
            ("scope120p on multi", M.SuiteConfig(mode="multi", ff60_engine="scope120p", wake_heal=False)),
            ("og1080_hfr on multi", M.SuiteConfig(mode="multi", ff60_engine="og1080_hfr", wake_heal=False)),
            ("og1080_120p on multi", M.SuiteConfig(mode="multi", ff60_engine="og1080_120p", wake_heal=False)),
            ("gate3_pal50 on ntsc", M.SuiteConfig(mode="menus-only", pal=False, ff60_engine="gate3_pal50", wake_heal=False)),
            ("gate3_pal50 on multi", M.SuiteConfig(mode="multi", pal=True, ff60_engine="gate3_pal50", wake_heal=False)),
            ("af_spot on shutter-only", M.SuiteConfig(mode="shutter-only", ff60_engine="stock_s35", wake_heal=False, af_spot=True)),
            ("tune_grain on shutter-only", M.SuiteConfig(mode="shutter-only", ff60_engine="stock_s35", wake_heal=False, tune_grain=True)),
            ("imola_master on shutter-only", M.SuiteConfig(mode="shutter-only", ff60_engine="stock_s35", wake_heal=False, imola_master=True)),
            ("imola_master + tune_grain", M.SuiteConfig(mode="multi", ff60_engine="gate2g", wake_heal=False, imola_master=True, tune_grain=True)),
            ("bt_mic on shutter-only", M.SuiteConfig(mode="shutter-only", ff60_engine="stock_s35", wake_heal=False, bt_mic=True)),
            ("og30p_4k on multi", M.SuiteConfig(mode="multi", ff60_engine="og30p_4k", wake_heal=False)),
            ("og30p_4k on pal", M.SuiteConfig(mode="menus-only", pal=True, ff60_engine="og30p_4k", wake_heal=False)),
            ("scope30p_12b on multi", M.SuiteConfig(mode="multi", ff60_engine="scope30p_12b", wake_heal=False)),
            ("scope30p_12b on pal", M.SuiteConfig(mode="menus-only", pal=True, ff60_engine="scope30p_12b", wake_heal=False)),
            ("pal50 on ntsc", M.SuiteConfig(mode="multi", pal=False, ff60_engine="pal50_ff", wake_heal=False)),
            ("si + si_hevc", M.SuiteConfig(mode="5.7k", ff60_engine="stock_s35", wake_heal=False, si=True, si_hevc=True)),
            ("bad clear_result", M.SuiteConfig(wake_heal=False, clear_result="not-hex")),
        ]
        for label, cfg in cases:
            with self.subTest(label=label):
                self.assertGreater(len(M.validate_config(cfg)), 0)

    def test_strict_dict_parsing_rejects_smuggled_keys(self) -> None:
        cfg, action, errs = M.config_from_dict({"mode": "multi", "wake_heal": False, "shell_cmd": "whoami"})
        self.assertIsNone(cfg)
        self.assertIsNone(action)
        self.assertTrue(any("Unexpected field" in e for e in errs))

    def test_usb_parsers_and_serial_redaction(self) -> None:
        win_json = json.dumps([
            {
                "PNPDeviceID": r"USB\VID_054C&PID_0E8A\000000SECRET987654",
                "Name": "Sony ILCE-7CM2",
                "Service": "libusb0",
            },
            {
                "PNPDeviceID": r"USB\VID_054C&PID_0336\000000SECRET987654",
                "Name": "Sony Service",
                "Service": "libusb0",
            },
        ])
        cams = M.parse_windows_pnp_json(win_json)
        self.assertEqual(len(cams), 2)
        self.assertEqual(cams[0].state, "mass_storage")
        self.assertEqual(cams[1].state, "service_mode")
        for cam in cams:
            self.assertNotIn("SECRET987654", cam.masked_id)
            self.assertIn("REDACTED", cam.masked_id)

        # macOS plist parsing
        sample_plist = plistlib.dumps([
            {
                "IOObjectClass": "IOUSBHostDevice",
                "idVendor": 0x054C,
                "idProduct": 0x0E8A,
                "USB Product Name": "ILCE-7CM2",
                "IORegistryEntryChildren": [
                    {
                        "IOObjectClass": "IOUSBHostInterface",
                        "IORegistryEntryChildren": [
                            {"IOObjectClass": "IOUSBMassStorageInterfaceNub"},
                            {"IOObjectClass": "IOMedia", "Whole": True, "BSD Name": "disk4"},
                        ],
                    }
                ],
            }
        ])
        mac_cams = M.parse_macos_ioreg_plist(sample_plist)
        self.assertEqual(len(mac_cams), 1)
        self.assertEqual(mac_cams[0].state, "mass_storage")
        self.assertEqual(mac_cams[0].disks, ("disk4",))

    def test_cube_inspector_and_simulated_png(self) -> None:
        cube17 = M.make_demo_cube_text("WarmPrint17", size=17)
        insp = M.inspect_cube_text(cube17, filename="WarmPrint17.cube")
        self.assertTrue(insp["valid"])
        self.assertEqual(insp["grid_size"], 17)
        self.assertEqual(insp["entries"], 17 ** 3)
        self.assertEqual(insp["ipsx_bytes"], 48128)
        self.assertEqual(len(insp["swatches"]), 9)

        bad = M.inspect_cube_text("LUT_3D_SIZE 16\n0 0 0\n", filename="bad.cube")
        self.assertFalse(bad["valid"])

        png = M.render_simulated_osd_png(640, 480)
        self.assertTrue(png.startswith(b"\x89PNG\r\n\x1a\n"))
        w, h = struct.unpack(">II", png[16:24])
        self.assertEqual((w, h), (640, 480))


class TestStudioHubHttpApi(unittest.TestCase, _HttpMixin):
    def setUp(self) -> None:
        self.detected_cams: list[M.DetectedCamera] = []
        self.block_gate = threading.Event()
        self.hold_job = False

        def fake_detector():
            return list(self.detected_cams), None

        def fake_runner(kind: str, argv: list[str], job: S.JobState) -> int:
            job.emit_line(f"Plan ({job.mode}, {job.family}): {job.total_steps} steps in ONE USB session:")
            if self.hold_job:
                self.block_gate.wait(timeout=4.0)
            job.emit_line("Step 1 of 2: simulated step one")
            job.emit_line("[1/2] scope_osd_c2_v1 -> verdict APPLIED")
            job.emit_line("PASS  offline_checks: L37 pixel_shift_c2_v1")
            job.emit_line("ALL 2 STEPS PASSED ONE-SESSION SELFTEST (no USB touched).")
            return 0

        self.token = "test-session-token-0123456789"
        self._tmpdir = tempfile.TemporaryDirectory(prefix="a7cii_hub_test_")
        self.runtime = S.StudioHubRuntime(
            token=self.token,
            require_token=True,
            tool_paths={"suite_script": None, "mlut_pusher": None, "screen_grabber": None},
            usb_detector=fake_detector,
            custom_runner=fake_runner,
            profile_path=Path(self._tmpdir.name) / "profile.json",
        )
        self.server, _ = S.create_server("127.0.0.1", 0, runtime=self.runtime)
        self.port = self.server.server_address[1]
        self._thread = threading.Thread(target=self.server.serve_forever, daemon=True)
        self._thread.start()

    def tearDown(self) -> None:
        self.block_gate.set()
        self.server.shutdown()
        self.server.server_close()
        self._tmpdir.cleanup()

    def test_loopback_enforcement(self) -> None:
        with self.assertRaises(ValueError):
            S.create_server("0.0.0.0", 0)

    def test_static_assets_and_security_headers(self) -> None:
        st, hdrs, body = self._request("GET", "/")
        self.assertEqual(st, 200)
        self.assertEqual(hdrs.get("x-content-type-options"), "nosniff")
        self.assertEqual(hdrs.get("x-frame-options"), "DENY")
        self.assertIn("content-security-policy", hdrs)
        html = body.decode("utf-8")
        self.assertIn(self.token, html)
        self.assertIn("No-Battery-Pull Suspend-to-RAM CP Wake-Heal", html)
        self.assertIn("0 NAND", html)
        self.assertIn("Use At Your Own Risk", html)
        self.assertIn("entirely your own choice", html)
        self.assertIn("not responsible", html)
        self.assertIn("hub-footer", html)
        for view_id in ("view-install", "view-custom", "view-luts", "view-post-bridge", "view-diagnostics", "view-safety", "customize-drawer"):
            self.assertIn(f'id="{view_id}"', html)
        self.assertIn('id="customize-drawer" class="customize-drawer" hidden', html)

        # Cross-check every $("id") in static/app.js exists in static/index.html
        import re as _re
        js_text = (HERE / "static" / "app.js").read_text(encoding="utf-8")
        html_ids = set(_re.findall(r'\bid="([^"]+)"', html))
        for ref_id in sorted(set(_re.findall(r'\$\("([^"]+)"\)', js_text))):
            self.assertIn(ref_id, html_ids, f"static/app.js references missing HTML id='{ref_id}'")

        for path, ctype in (
            ("/styles.css", "text/css"),
            ("/app.js", "application/javascript"),
            ("/lut_lab_panel.js", "application/javascript"),
            ("/post_bridge_panel.js", "application/javascript"),
        ):
            st2, hdrs2, data2 = self._request("GET", path)
            self.assertEqual(st2, 200)
            self.assertIn(ctype, hdrs2.get("content-type", ""))
            self.assertGreater(len(data2), 1000)

    def test_api_status_connection_states(self) -> None:
        # Offline Simulation
        st, data = self._json("GET", "/api/status")
        self.assertEqual(st, 200)
        self.assertEqual(data["connection"]["mode"], "offline_sim")
        self.assertEqual(data["connection"]["led"], "amber")

        # Mass Storage 054C:0E8A
        self.detected_cams = [
            M.DetectedCamera(0x054C, 0x0E8A, "mass_storage", "Sony a7C II · Mass Storage (054C:0E8A)", "libusb0")
        ]
        st, data = self._json("GET", "/api/status")
        self.assertEqual(st, 200)
        self.assertEqual(data["connection"]["mode"], "mass_storage")
        self.assertEqual(data["connection"]["led"], "emerald")
        self.assertTrue(data["connection"]["ready_for_usb"])

        # Service Mode 054C:0336
        self.detected_cams = [
            M.DetectedCamera(0x054C, 0x0336, "service_mode", "Sony Camera · Service Mode (054C:0336)", "libusb0")
        ]
        st, data = self._json("GET", "/api/status")
        self.assertEqual(st, 200)
        self.assertEqual(data["connection"]["mode"], "service_mode")
        self.assertEqual(data["connection"]["led"], "cyan")

    def test_api_presets_and_safety(self) -> None:
        st, presets = self._json("GET", "/api/presets")
        self.assertEqual(st, 200)
        self.assertEqual(presets["app_version"], "28.0")
        ids = [p["id"] for p in presets["presets"]]
        self.assertEqual(ids, ["flagship", "gate1_baseline", "menus_only", "custom"])
        mod_map = {m["key"]: m for m in presets["modules"]}
        self.assertEqual(len(presets["modules"]), 36)
        self.assertIn("pixel_shift", mod_map)
        self.assertIn("scopes", mod_map)
        self.assertIn("scope_dmm_yield", mod_map["scopes"]["description"])
        self.assertIn("61 KB", mod_map["film_rolls"]["description"])
        self.assertIn("mlut_ram", mod_map)
        for w24_28_key in (
            "sd_speed_unlock", "digital_slate", "lcd_d65_cal", "precap_timeshift", "evf_auto_debounce",
            "cinema_textures", "astro_macro_lab", "film_fx_live", "motion_lab", "raw_stack",
        ):
            self.assertIn(w24_28_key, mod_map)
        self.assertEqual(mod_map["raw_stack"]["cli_flag"], "--no-raw-stack")
        self.assertEqual(mod_map["motion_lab"]["cli_flag"], "--no-motion-lab")
        self.assertEqual(mod_map["film_fx_live"]["cli_flag"], "--no-film-fx-live")
        self.assertFalse(mod_map["film_fx_live"]["open_gate_only"])
        self.assertEqual(mod_map["film_fx_live"]["step_weight"], 1)

        st2, safety = self._json("GET", "/api/safety")
        self.assertEqual(st2, 200)
        self.assertIn("disclaimer", safety)
        self.assertIn("not responsible", safety["disclaimer"]["text"].lower())
        self.assertIn("your own choice", safety["disclaimer"]["text"].lower())
        g_ids = {g["id"] for g in safety["guarantees"]}
        self.assertTrue({"zero_nand", "zero_nvram", "zero_paid_licenses", "optional_wake_heal"} <= g_ids)

    def test_api_plan_and_command_ntsc_pal_and_wake_heal(self) -> None:
        # GET /api/plan default flagship
        st, default_plan = self._json("GET", "/api/plan")
        self.assertEqual(st, 200)
        self.assertEqual(default_plan["total_steps"], 52)
        self.assertTrue(default_plan["wake_heal"]["active"])
        self.assertEqual(default_plan["nand_bytes"], 0)
        self.assertIn("preflight_hints", default_plan)
        self.assertTrue(any("Mass Storage" in h["title"] for h in default_plan["preflight_hints"]))
        self.assertTrue(any("Proxy Recording = Off" in h["detail"] for h in default_plan["preflight_hints"]))
        self.assertNotIn("--wake-heal", default_plan["command"]["argv"])
        self.assertNotIn("--no-wake-heal", default_plan["command"]["argv"])

        # POST /api/plan og1080_120p explicitly warns Set Movie -> Proxy Recording = Off & totals 44 steps
        st_120og, p_120og = self._json(
            "POST",
            "/api/plan",
            {"mode": "menus-only", "pal": False, "ff60_engine": "og1080_120p", "wake_heal": False},
        )
        self.assertEqual(st_120og, 200)
        self.assertEqual(p_120og["total_steps"], 44)
        self.assertTrue(any(h["severity"] == "warning" and "Proxy Recording = Off" in h["title"] for h in p_120og["preflight_hints"]))

        # POST /api/plan scope120p explicitly warns Set Movie -> Proxy Recording = Off & totals 44 steps
        st_120, p_120 = self._json(
            "POST",
            "/api/plan",
            {"mode": "menus-only", "pal": False, "ff60_engine": "scope120p", "wake_heal": False},
        )
        self.assertEqual(st_120, 200)
        self.assertEqual(p_120["total_steps"], 44)
        self.assertTrue(
            any(
                h["severity"] == "warning" and "Proxy Recording = Off" in h["title"]
                for h in p_120["preflight_hints"]
            )
        )

        # POST /api/plan og1080_hfr explicitly warns Set Movie -> Proxy Recording = Off & totals 44 steps
        st_hfr, p_hfr = self._json(
            "POST",
            "/api/plan",
            {"mode": "menus-only", "pal": False, "ff60_engine": "og1080_hfr", "wake_heal": False},
        )
        self.assertEqual(st_hfr, 200)
        self.assertEqual(p_hfr["total_steps"], 44)
        self.assertTrue(
            any(
                h["severity"] == "warning" and "Proxy Recording = Off" in h["title"]
                for h in p_hfr["preflight_hints"]
            )
        )

        # POST /api/plan gate3_pal50 explicitly warns Set Movie -> Proxy Recording = Off & totals 44 steps
        st_g3, p_g3 = self._json(
            "POST",
            "/api/plan",
            {"mode": "menus-only", "pal": True, "ff60_engine": "gate3_pal50", "wake_heal": False},
        )
        self.assertEqual(st_g3, 200)
        self.assertEqual(p_g3["total_steps"], 44)
        self.assertTrue(
            any(
                h["severity"] == "warning" and "Proxy Recording = Off" in h["title"]
                for h in p_g3["preflight_hints"]
            )
        )

        # POST /api/plan highfps_scope also warns Proxy Recording = Off & totals 44 steps
        st_hf, p_hf = self._json(
            "POST",
            "/api/plan",
            {"mode": "menus-only", "pal": False, "ff60_engine": "highfps_scope", "wake_heal": False},
        )
        self.assertEqual(st_hf, 200)
        self.assertEqual(p_hf["total_steps"], 44)
        self.assertTrue(
            any(
                h["severity"] == "warning" and "Proxy Recording = Off" in h["title"]
                for h in p_hf["preflight_hints"]
            )
        )

        # POST /api/plan NTSC wake_heal OFF emits --no-wake-heal (51 steps)
        st, p_off = self._json(
            "POST",
            "/api/plan",
            {"mode": "multi", "pal": False, "ff60_engine": "gate2g", "wake_heal": False},
        )
        self.assertEqual(st, 200)
        self.assertEqual(p_off["total_steps"], 51)
        self.assertFalse(p_off["wake_heal"]["active"])
        self.assertIn("--no-wake-heal", p_off["command"]["argv"])

        # POST /api/command PAL wake_heal ON (default ON, no --no-wake-heal)
        st, cmd_pal = self._json(
            "POST",
            "/api/command",
            {"mode": "multi", "pal": True, "ff60_engine": "gate1", "wake_heal": True, "action": "go"},
        )
        self.assertEqual(st, 200)
        self.assertEqual(cmd_pal["family"], "PAL")
        self.assertTrue(cmd_pal["wake_heal"])
        self.assertIn("--pal", cmd_pal["selected"]["powershell"])
        self.assertNotIn("--wake-heal", cmd_pal["selected"]["powershell"])
        self.assertNotIn("--no-wake-heal", cmd_pal["selected"]["powershell"])
        self.assertIn("--selftest", cmd_pal["actions"]["selftest"]["posix"])
        self.assertIn("--telemetry", cmd_pal["actions"]["telemetry"]["posix"])
        self.assertIn("--putback", cmd_pal["actions"]["putback"]["posix"])

        # POST /api/plan invalid conflict -> 400
        st, bad = self._json(
            "POST",
            "/api/plan",
            {"mode": "menus-only", "ff60_engine": "stock_s35", "wake_heal": True},
        )
        self.assertEqual(st, 400)
        self.assertFalse(bad["valid"])
        self.assertTrue(bad["errors"])

    def test_mlut_inspect_demo_and_push(self) -> None:
        st, demo = self._json("GET", "/api/mlut/demo-cube")
        self.assertEqual(st, 200)
        self.assertTrue(demo["inspection"]["valid"])

        st2, insp = self._json(
            "POST",
            "/api/mlut/inspect",
            {"cube_text": demo["cube_text"], "filename": "Cinema2383.cube"},
        )
        self.assertEqual(st2, 200)
        self.assertEqual(insp["grid_size"], 17)
        self.assertEqual(insp["ipsx_bytes"], 48128)

        # Missing token rejected
        st_unauth, _ = self._json(
            "POST",
            "/api/mlut/push",
            {"cube_text": demo["cube_text"], "slot": 2, "name": "Warm2383", "usb_send": False},
        )
        self.assertEqual(st_unauth, 401)

        # Valid token succeeds (both primary /api/mlut/push and /api/push-mlut alias)
        for push_ep in ("/api/mlut/push", "/api/push-mlut"):
            st_push, job = self._json(
                "POST",
                push_ep,
                {"cube_text": demo["cube_text"], "slot": 2, "name": "Warm2383", "usb_send": False},
                headers={"X-Hub-Token": self.token},
            )
            self.assertEqual(st_push, 202)
            self._wait_job(job["job_id"])

    def test_jobs_auth_origin_sse_conflict_and_screen_grab(self) -> None:
        payload = {"kind": "selftest", "config": {"mode": "multi", "ff60_engine": "gate2g", "wake_heal": True}}
        # Missing token -> 401
        st, _ = self._json("POST", "/api/jobs", payload)
        self.assertEqual(st, 401)

        # Bad cross-origin header -> 403
        st_origin, _ = self._json(
            "POST",
            "/api/jobs",
            payload,
            headers={"X-Hub-Token": self.token, "Origin": "https://untrusted.example"},
        )
        self.assertEqual(st_origin, 403)

        # Conflict guard (409 while active job runs)
        self.hold_job = True
        st_run, j1 = self._json("POST", "/api/jobs", payload, headers={"X-Hub-Token": self.token})
        self.assertEqual(st_run, 202)
        st_conflict, _ = self._json("POST", "/api/jobs", payload, headers={"X-Hub-Token": self.token})
        self.assertEqual(st_conflict, 409)
        self.block_gate.set()
        self.hold_job = False

        # Read SSE stream until done
        st_sse, hdrs_sse, raw_sse = self._request("GET", f"/api/jobs/{j1['job_id']}/stream")
        self.assertEqual(st_sse, 200)
        self.assertIn("text/event-stream", hdrs_sse.get("content-type", ""))
        sse_text = raw_sse.decode("utf-8")
        self.assertIn("event: log", sse_text)
        self.assertIn("event: progress", sse_text)
        self.assertIn("event: done", sse_text)

        # Verify telemetry rows parsed into job snapshot
        snap = self._wait_job(j1["job_id"])
        self.assertEqual(snap["status"], "succeeded")
        self.assertTrue(any(r["design"] == "scope_osd_c2_v1" for r in snap["telemetry_rows"]))

        # Verify telemetry job initializes with 23 L36 checks
        self.block_gate.clear()
        self.hold_job = True
        st_tele, j_tele = self._json(
            "POST",
            "/api/jobs",
            {"kind": "telemetry_selftest", "config": {"mode": "multi", "ff60_engine": "gate2g", "wake_heal": True}},
            headers={"X-Hub-Token": self.token},
        )
        self.assertEqual(st_tele, 202)
        self.assertEqual(j_tele["total_steps"], 23)
        self.block_gate.set()
        self.hold_job = False
        self._wait_job(j_tele["job_id"])

        # Screen grab endpoint returns valid 640x480 PNG
        st_png, hdrs_png, png_bytes = self._request("GET", "/api/screen-grab/latest")
        self.assertEqual(st_png, 200)
        self.assertEqual(hdrs_png.get("content-type"), "image/png")
        self.assertTrue(png_bytes.startswith(b"\x89PNG\r\n\x1a\n"))

    def test_status_includes_path_free_workspace_readiness_and_state_alias(self) -> None:
        for ep in ("/api/status", "/api/state"):
            st, data = self._json("GET", ep)
            self.assertEqual(st, 200)
            self.assertEqual(data["app_version"], "28.0")
            ws = data.get("workspace")
            self.assertIsInstance(ws, dict)
            for k in ("ready", "upstream_present", "firmware_unpacked", "helpers_built", "cli_bootstrap"):
                self.assertIn(k, ws)
            raw = json.dumps(data)
            self.assertNotIn("C:\\" + "Users\\", raw)
            self.assertNotIn("/Users" + "/", raw)

    def test_workspace_check_job_requires_token_and_runs_cleanly(self) -> None:
        st_unauth, _ = self._json("POST", "/api/jobs", {"kind": "workspace_check", "profile": "flagship"})
        self.assertEqual(st_unauth, 401)
        st_origin, _ = self._json(
            "POST",
            "/api/jobs",
            {"kind": "workspace_check", "profile": "flagship"},
            headers={"X-Hub-Token": self.token, "Origin": "https://evil.example"},
        )
        self.assertEqual(st_origin, 403)
        st_ok, job = self._json(
            "POST",
            "/api/jobs",
            {"kind": "workspace_check", "profile": "flagship"},
            headers={"X-Hub-Token": self.token},
        )
        self.assertEqual(st_ok, 202)
        snap = self._wait_job(job["job_id"])
        self.assertEqual(snap["status"], "succeeded")

    def test_lut_lab_recipes_and_generate_endpoints(self) -> None:
        for ep in ("/api/lut-lab/recipes", "/api/luts/recipes"):
            st, data = self._json("GET", ep)
            self.assertEqual(st, 200)
            self.assertEqual(data["version"], "v28.0")
            self.assertEqual(len(data["recipes"]), 11)

        for ep in ("/api/lut-lab/generate", "/api/luts/generate"):
            st, gen = self._json(
                "POST",
                ep,
                {"recipe": "open_filmic_rolloff", "size": 17, "contrast": 0.1, "saturation": 1.05, "pivot": 0.05},
            )
            self.assertEqual(st, 200)
            self.assertTrue(gen["valid"])
            self.assertEqual(gen["inspection"]["grid_size"], 17)
            self.assertIn("LUT_3D_SIZE 17", gen["cube_text"])

        # Wave 28: 65^3 mastering cube + 17^3 preview-grid
        st65, gen65 = self._json("POST", "/api/luts/generate", {"recipe": "slog3_to_rec709_cst", "size": 65})
        self.assertEqual(st65, 200)
        self.assertEqual(gen65["inspection"]["grid_size"], 65)
        self.assertFalse(gen65["inspection"]["ipsx_compatible"])

        st_pg, pg = self._json("POST", "/api/luts/preview-grid", {"recipe": "kodak_2383_neutral_print"})
        self.assertEqual(st_pg, 200)
        self.assertTrue(pg["valid"])
        self.assertEqual(len(pg["grid_q16"]), 17 * 17 * 17 * 3)

        st_bad, bad = self._json("POST", "/api/luts/generate", {"recipe": "kodak_2383_d65", "size": 99})
        self.assertEqual(st_bad, 400)
        self.assertFalse(bad["valid"])

    def test_post_bridge_and_profile_endpoints(self) -> None:
        st_demo, demo = self._json("GET", "/api/post-bridge/demo")
        self.assertEqual(st_demo, 200)
        self.assertTrue(demo["valid"])
        self.assertGreaterEqual(demo["summary"]["total_clips"], 2)

        st_csv, csv_exp = self._json("GET", "/api/post-bridge/demo?format=csv")
        self.assertEqual(st_csv, 200)
        self.assertTrue(csv_exp["valid"])
        self.assertIn("File Name", csv_exp["content"])

        # POST /api/post-bridge/scan requires token
        st_unauth, _ = self._json("POST", "/api/post-bridge/scan", {"files": []})
        self.assertEqual(st_unauth, 401)
        st_scan, scan_res = self._json(
            "POST",
            "/api/post-bridge/scan",
            {
                "files": [
                    {"name": "C0009_SLATE.JSON", "content": json.dumps({"clip": "C0009", "roll": 2, "scene": 3, "take": 1, "tc": "02:00:00:00"})}
                ]
            },
            headers={"X-Hub-Token": self.token},
        )
        self.assertEqual(st_scan, 200)
        self.assertEqual(scan_res["summary"]["total_clips"], 1)

        # Profile status & auto-restore + SD sync
        for ep in ("/api/profile/status", "/api/auto-restore"):
            st_p, pdata = self._json("GET", ep)
            self.assertEqual(st_p, 200)
            self.assertTrue(pdata["volatile_ram_only"])
            self.assertEqual(pdata["nand_writes"], 0)
            self.assertEqual(pdata["app_version"], "28.0")

        st_ar_unauth, _ = self._json("POST", "/api/auto-restore", {"enabled": True})
        self.assertEqual(st_ar_unauth, 401)

        st_ar, ar = self._json(
            "POST",
            "/api/auto-restore",
            {"enabled": True, "preset": "flagship", "cooldown_sec": 45},
            headers={"X-Hub-Token": self.token},
        )
        self.assertEqual(st_ar, 200)
        self.assertTrue(ar["enabled"])
        self.assertTrue(ar["profile_present"])

        sd_dir = Path(self._tmpdir.name) / "fake_sd"
        sd_dir.mkdir()
        st_sync, synced = self._json(
            "POST",
            "/api/profile/sync-sd",
            {"sd_root": str(sd_dir)},
            headers={"X-Hub-Token": self.token},
        )
        self.assertEqual(st_sync, 200)
        self.assertEqual(synced["direction"], "host_to_sd")
        self.assertTrue((sd_dir / "PRIVATE" / "CINEMALAB" / "PROFILE.JSON").is_file())

    def test_doctor_analyze_export_auth_and_redaction(self) -> None:
        sample = {"pasted_text": "ENC_PROXY active\nVIDEO_ENC_OPEN failed\nkernel panic reboot\n"}
        st_unauth, _ = self._json("POST", "/api/doctor/analyze", sample)
        self.assertEqual(st_unauth, 401)
        st_origin, _ = self._json(
            "POST",
            "/api/doctor/analyze",
            sample,
            headers={"X-Hub-Token": self.token, "Origin": "https://evil.example"},
        )
        self.assertEqual(st_origin, 403)

        # Oversized body -> 413
        conn = http.client.HTTPConnection("127.0.0.1", self.port, timeout=10)
        try:
            conn.request(
                "POST",
                "/api/doctor/analyze",
                body=b"{}",
                headers={
                    "Content-Type": "application/json",
                    "Content-Length": str(S.MAX_DOCTOR_BODY_BYTES + 100),
                    "X-Hub-Token": self.token,
                },
            )
            resp = conn.getresponse()
            resp.read()
            self.assertEqual(resp.status, 413)
        finally:
            conn.close()

        # Real Proxy-ON crash signature detection
        st_an, rep = self._json(
            "POST",
            "/api/doctor/analyze",
            {
                "files": [
                    {"name": "AVCAM_ULOG", "content": "XAVC_PROXY_AVC opened\nVIDEO_ENC_OPEN error\n"},
                    {"name": "klog.txt", "content": "kernel panic reboot watchdog\n"},
                ]
            },
            headers={"X-Hub-Token": self.token},
        )
        self.assertEqual(st_an, 200)
        self.assertEqual(rep["overall_health"], "critical")
        ids = {f["id"] for f in rep["findings"]}
        self.assertIn("PROXY_ON_ENC_OPEN_CRASH", ids)
        self.assertTrue(any("Proxy Recording = Off" in f["remediation"] for f in rep["findings"]))

        # Job analysis + bad job_id rejection
        st_j, job = self._json(
            "POST",
            "/api/jobs",
            {"kind": "selftest", "config": {"mode": "multi", "ff60_engine": "gate2g", "wake_heal": True}},
            headers={"X-Hub-Token": self.token},
        )
        self.assertEqual(st_j, 202)
        self._wait_job(job["job_id"])
        st_ja, _ = self._json("POST", "/api/doctor/analyze", {"job_id": job["job_id"]}, headers={"X-Hub-Token": self.token})
        self.assertEqual(st_ja, 200)
        st_jbad, _ = self._json("POST", "/api/doctor/analyze", {"job_id": "../etc/passwd"}, headers={"X-Hub-Token": self.token})
        self.assertEqual(st_jbad, 400)

        # Zero-PII export guarantee
        fake_user = "alice" + "tester"
        fake_win = "C:\\" + "Users\\" + fake_user + "\\Desktop\\log.txt"
        fake_ser = "ABCDEF123456"
        st_ex, exp = self._json(
            "POST",
            "/api/doctor/export-bundle",
            {"pasted_text": f"path={fake_win}\nSERIAL={fake_ser}\nALL 51 STEPS PASSED\n"},
            headers={"X-Hub-Token": self.token},
        )
        self.assertEqual(st_ex, 200)
        red = exp["redaction"]
        self.assertGreaterEqual(red.get("total_scrubbed", 0) + red.get("excerpt_scrubbed_total", 0), 2)
        dumped = json.dumps(exp)
        self.assertNotIn(fake_user, dumped)
        self.assertNotIn(fake_ser, dumped)

    def _wait_job(self, job_id: str, timeout: float = 5.0) -> dict:
        deadline = time.time() + timeout
        while time.time() < deadline:
            st, snap = self._json("GET", f"/api/jobs/{job_id}")
            self.assertEqual(st, 200)
            if snap["status"] != "running":
                return snap
            time.sleep(0.04)
        self.fail(f"Job {job_id} did not finish within {timeout}s")


class TestLauncherAndCleanRoomAudit(unittest.TestCase):
    def test_launcher_arg_parser(self) -> None:
        args = L.build_parser().parse_args(["--port", "0", "--browser", "--no-open"])
        self.assertEqual(args.port, 0)
        self.assertTrue(args.browser)
        self.assertTrue(args.no_open)

        args_alias = L.build_parser().parse_args(["--port", "18766", "--no-browser"])
        self.assertEqual(args_alias.port, 18766)
        self.assertTrue(args_alias.no_open)

    def test_clean_room_zero_leak_audit(self) -> None:
        """Scan every file in studio_hub/ for forbidden strings, private paths, and binary blobs."""
        forbidden_tokens = [
            "k" + "oze",
            "h" + "rnt",
            "c" + "hronos",
            "269b" + "71cd",
            "LICENSE_" + "TYPE_",
            "C:\\" + "Users\\",
            "/Users" + "/",
        ]
        forbidden_exts = {".so", ".bin", ".exe", ".dll", ".pyc", ".o"}

        scanned = 0
        for path in sorted(HERE.rglob("*")):
            if not path.is_file():
                continue
            if "__pycache__" in path.parts:
                continue
            scanned += 1
            self.assertNotIn(path.suffix.lower(), forbidden_exts, f"Forbidden binary file: {path.name}")
            self.assertFalse(path.name.startswith("expected_") and path.suffix == ".h", f"Forbidden header: {path.name}")
            self.assertFalse(path.name.endswith("_pool.h"), f"Forbidden pool header: {path.name}")
            text = path.read_text(encoding="utf-8", errors="ignore").lower()
            for tok in forbidden_tokens:
                self.assertNotIn(tok.lower(), text, f"Forbidden token found in {path.relative_to(HERE)}")
        self.assertGreaterEqual(scanned, 8)


if __name__ == "__main__":
    suite = unittest.defaultTestLoader.loadTestsFromModule(sys.modules[__name__])
    result = unittest.TextTestRunner(verbosity=2).run(suite)
    raise SystemExit(0 if result.wasSuccessful() else 1)
