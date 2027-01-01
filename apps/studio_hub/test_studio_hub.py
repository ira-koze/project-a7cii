#!/usr/bin/env python3
"""Automated unit, HTTP REST/SSE API, conflict-guard, and clean-room 0-leak test suite
for Project a7C II — Cinema Lab Studio Hub.

Run with:
    python -B test_studio_hub.py
"""
from __future__ import annotations

import hashlib
import http.client
import json
import os
import re
from pathlib import Path
import plistlib
import struct
import sys
import tempfile
import threading
import time
import unittest
from unittest.mock import patch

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
        self.assertEqual(M.APP_VERSION, "47.0")
        cfg_on = M.SuiteConfig(mode="multi", pal=False, ff60_engine="gate2g", wake_heal=True)
        self.assertEqual(M.validate_config(cfg_on), [])
        steps_on = M.build_plan_steps(cfg_on)
        designs_on = [s.design for s in steps_on]
        self.assertEqual(len(steps_on), 73)
        self.assertIn("cp_wake_heal_c2_v1", designs_on)
        self.assertIn("pixel_shift_c2_v1", designs_on)
        self.assertIn("ff60p_2f_8lane_c2_v1", designs_on)
        for w24_31 in (
            "auto_eshutter_c2_v1",
            "sd_speed_unlock_c2_v1",
            "digital_slate_c2_v1",
            "lcd_d65_cal_c2_v1",
            "precap_timeshift_c2_v1",
            "evf_auto_debounce_cave_c2_v1",
            "evf_auto_debounce_c2_v1",
            "proxy_autogate_c2_v1",
            "cinema_textures_c2_v1",
            "astro_macro_lab_c2_v1",
            "film_fx_live_c2_v1",
            "motion_lab_c2_v1",
            "raw_stack_c2_v1",
            "ghost_overlay_c2_v1",
            "pro_audio_lab_c2_v1",
            "cinema_vitals_c2_v1",
            "cine_fiz_cue_c2_v1",
            "session_snap_c2_v1",
            "swipe_clean_ui_c2_v1",
            "hw_cinema_ctrl_c2_v1",
            "shutter_sound_c2_v1",
            "vertical_ntsc_c2_v1",
            "ddx_badpixel_c2_v1",
            "auto_recog_c2_v1",
            "focus_hold_c2_v1",
            "ultra_hdr_c2_v1",
            "ibis_assist_c2_v1",
            "menu_icons_ux_c2_v1",
            "rec_mag_c2_v1",
            "tkhd_dsq_c2_v1",
            "flagship_sleepers_c2_v1",
        ):
            self.assertIn(w24_31, designs_on)
        argv_on = M.build_cli_args(cfg_on, action="go")
        self.assertNotIn("--wake-heal", argv_on)
        self.assertNotIn("--no-wake-heal", argv_on)
        self.assertNotIn("--no-ghost-overlay", argv_on)
        self.assertNotIn("--no-pro-audio", argv_on)
        self.assertNotIn("--no-cinema-vitals", argv_on)
        self.assertNotIn("--no-cine-fiz", argv_on)
        self.assertNotIn("--no-session-snap", argv_on)
        self.assertNotIn("--no-hw-ctrl", argv_on)
        self.assertNotIn("--no-vertical-ntsc", argv_on)
        self.assertNotIn("--no-auto-eshutter", argv_on)
        self.assertIn("--lab-ff60p-2f", argv_on)

        # Wave 31 + 45.3: disabling default-ON modules drops 1 step each (71 -> 70)
        for mod_k, design_k, flag_k in (
            ("auto_eshutter", "auto_eshutter_c2_v1", "--no-auto-eshutter"),
            ("pro_audio_lab", "pro_audio_lab_c2_v1", "--no-pro-audio"),
            ("cinema_vitals", "cinema_vitals_c2_v1", "--no-cinema-vitals"),
            ("cine_fiz", "cine_fiz_cue_c2_v1", "--no-cine-fiz"),
            ("session_snap", "session_snap_c2_v1", "--no-session-snap"),
            ("hw_ctrl", "hw_cinema_ctrl_c2_v1", "--no-hw-ctrl"),
            ("vertical_ntsc", "vertical_ntsc_c2_v1", "--no-vertical-ntsc"),
            ("proxy_autogate", "proxy_autogate_c2_v1", "--no-proxy-autogate"),
            ("swipe_clean_ui", "swipe_clean_ui_c2_v1", "--no-swipe-clean-ui"),
            ("shutter_sound", "shutter_sound_c2_v1", "--no-shutter-sound"),
            ("ddx_badpixel", "ddx_badpixel_c2_v1", "--no-ddx"),
            ("auto_recog", "auto_recog_c2_v1", "--no-auto-recog"),
            ("focus_hold", "focus_hold_c2_v1", "--no-focus-hold"),
            ("ultra_hdr", "ultra_hdr_c2_v1", "--no-ultra-hdr"),
            ("ibis_assist", "ibis_assist_c2_v1", "--no-ibis-assist"),
            ("menu_icons_ux", "menu_icons_ux_c2_v1", "--no-menu-icons"),
            ("rec_mag", "rec_mag_c2_v1", "--no-rec-mag"),
            ("tkhd_dsq", "tkhd_dsq_c2_v1", "--no-tkhd-dsq"),
            ("flagship_sleepers", "flagship_sleepers_c2_v1", "--no-flagship-sleepers"),
        ):
            cfg_no_w31 = M.SuiteConfig(
                mode="multi", pal=False, ff60_engine="gate2g", wake_heal=True,
                disabled_modules=frozenset({mod_k}),
            )
            self.assertEqual(M.validate_config(cfg_no_w31), [], msg=mod_k)
            self.assertEqual(len(M.build_plan_steps(cfg_no_w31)), 72, msg=mod_k)
            self.assertNotIn(design_k, [s.design for s in M.build_plan_steps(cfg_no_w31)], msg=mod_k)
            self.assertIn(flag_k, M.build_cli_args(cfg_no_w31, action="go"), msg=mod_k)

        # Wave 30: disabling ghost_overlay emits --no-ghost-overlay and drops 1 step
        cfg_no_gh = M.SuiteConfig(
            mode="multi", pal=False, ff60_engine="gate2g", wake_heal=True,
            disabled_modules=frozenset({"ghost_overlay"}),
        )
        self.assertEqual(M.validate_config(cfg_no_gh), [])
        self.assertEqual(len(M.build_plan_steps(cfg_no_gh)), 72)
        self.assertNotIn("ghost_overlay_c2_v1", [s.design for s in M.build_plan_steps(cfg_no_gh)])
        self.assertIn("--no-ghost-overlay", M.build_cli_args(cfg_no_gh, action="go"))

        # Wave 28: disabling raw_stack emits --no-raw-stack and drops 1 step
        cfg_no_rs = M.SuiteConfig(
            mode="multi", pal=False, ff60_engine="gate2g", wake_heal=True,
            disabled_modules=frozenset({"raw_stack"}),
        )
        self.assertEqual(M.validate_config(cfg_no_rs), [])
        self.assertEqual(len(M.build_plan_steps(cfg_no_rs)), 72)
        self.assertNotIn("raw_stack_c2_v1", [s.design for s in M.build_plan_steps(cfg_no_rs)])
        self.assertIn("--no-raw-stack", M.build_cli_args(cfg_no_rs, action="go"))

        # Wave 27: disabling motion_lab emits --no-motion-lab and drops 1 step
        cfg_no_ml = M.SuiteConfig(
            mode="multi", pal=False, ff60_engine="gate2g", wake_heal=True,
            disabled_modules=frozenset({"motion_lab"}),
        )
        self.assertEqual(M.validate_config(cfg_no_ml), [])
        self.assertEqual(len(M.build_plan_steps(cfg_no_ml)), 72)
        self.assertNotIn("motion_lab_c2_v1", [s.design for s in M.build_plan_steps(cfg_no_ml)])
        self.assertIn("--no-motion-lab", M.build_cli_args(cfg_no_ml, action="go"))

        # Wave 26: disabling film_fx_live emits --no-film-fx-live and drops 1 step
        cfg_no_live_fx = M.SuiteConfig(
            mode="multi", pal=False, ff60_engine="gate2g", wake_heal=True,
            disabled_modules=frozenset({"film_fx_live"}),
        )
        self.assertEqual(M.validate_config(cfg_no_live_fx), [])
        self.assertEqual(len(M.build_plan_steps(cfg_no_live_fx)), 72)
        self.assertNotIn("film_fx_live_c2_v1", [s.design for s in M.build_plan_steps(cfg_no_live_fx)])
        self.assertIn("--no-film-fx-live", M.build_cli_args(cfg_no_live_fx, action="go"))

        # Opt-in --imola-master + --bt-mic stays 100% Wake-Heal compatible (74 steps)
        cfg_w31 = M.SuiteConfig(
            mode="multi", pal=False, ff60_engine="gate2g", wake_heal=True,
            imola_master=True, bt_mic=True,
        )
        self.assertEqual(M.validate_config(cfg_w31), [])
        steps_w31 = M.build_plan_steps(cfg_w31)
        designs_w31 = [s.design for s in steps_w31]
        self.assertEqual(len(steps_w31), 76)
        self.assertIn("imola_cinema_master_c2_v1", designs_w31)
        self.assertIn("avcam_bt_audio_c2_v1", designs_w31)
        self.assertIn("bt_mic_c2_v1", designs_w31)
        self.assertIn("cp_wake_heal_c2_v1", designs_w31)
        self.assertIn("ghost_overlay_c2_v1", designs_w31)
        self.assertIn("pro_audio_lab_c2_v1", designs_w31)
        self.assertIn("cinema_vitals_c2_v1", designs_w31)
        argv_w31 = M.build_cli_args(cfg_w31, action="go")
        self.assertIn("--imola-master", argv_w31)
        self.assertIn("--bt-mic", argv_w31)

        # Legacy opt-in --tune-grain stays 100% Wake-Heal compatible (72 steps)
        cfg_tg = M.SuiteConfig(mode="multi", pal=False, ff60_engine="gate2g", wake_heal=True, tune_grain=True)
        self.assertEqual(M.validate_config(cfg_tg), [])
        steps_tg = M.build_plan_steps(cfg_tg)
        self.assertEqual(len(steps_tg), 74)
        self.assertIn("imola_tune_grain_c2_v1", [s.design for s in steps_tg])
        self.assertIn("cp_wake_heal_c2_v1", [s.design for s in steps_tg])
        self.assertIn("--tune-grain", M.build_cli_args(cfg_tg, action="go"))

        cfg_off = M.SuiteConfig(mode="multi", pal=False, ff60_engine="gate2g", wake_heal=False)
        self.assertEqual(M.validate_config(cfg_off), [])
        steps_off = M.build_plan_steps(cfg_off)
        designs_off = [s.design for s in steps_off]
        self.assertEqual(len(steps_off), 72)
        self.assertNotIn("cp_wake_heal_c2_v1", designs_off)
        argv_off = M.build_cli_args(cfg_off, action="go")
        self.assertIn("--no-wake-heal", argv_off)

        # Flagship NTSC + opt-in --af-spot + --no-wake-heal = 73 steps
        cfg_af = M.SuiteConfig(mode="multi", pal=False, ff60_engine="gate2g", wake_heal=False, af_spot=True)
        self.assertEqual(M.validate_config(cfg_af), [])
        steps_af = M.build_plan_steps(cfg_af)
        designs_af = [s.design for s in steps_af]
        self.assertEqual(len(steps_af), 75)
        self.assertIn("af_spot_custom_cp_c2_v1", designs_af)
        self.assertIn("af_spot_custom_reticle_c2_v1", designs_af)
        self.assertIn("af_spot_custom_c2_v1", designs_af)
        argv_af = M.build_cli_args(cfg_af, action="go")
        self.assertIn("--af-spot", argv_af)
        self.assertIn("--no-wake-heal", argv_af)

        # Wave 33.0 strictly opt-in --unfilter-lens & --arcade (71 -> 73 steps; default OFF!)
        self.assertNotIn("lens_burst_unfilter_c2_v1", designs_on)
        self.assertNotIn("arcade_optin_c2_v1", designs_on)
        cfg_opt = M.SuiteConfig(mode="multi", pal=False, ff60_engine="gate2g", wake_heal=True, unfilter_lens=True, arcade=True)
        self.assertEqual(M.validate_config(cfg_opt), [])
        steps_opt = M.build_plan_steps(cfg_opt)
        self.assertEqual(len(steps_opt), 75)
        self.assertIn("lens_burst_unfilter_c2_v1", [s.design for s in steps_opt])
        self.assertIn("arcade_optin_c2_v1", [s.design for s in steps_opt])
        argv_opt = M.build_cli_args(cfg_opt, action="go")
        self.assertIn("--unfilter-lens", argv_opt)
        self.assertIn("--arcade", argv_opt)

    def test_pal_flagship_and_wake_heal_pool(self) -> None:
        cfg_pal_on = M.SuiteConfig(mode="multi", pal=True, ff60_engine="gate1", wake_heal=True)
        self.assertEqual(M.validate_config(cfg_pal_on), [])
        steps = M.build_plan_steps(cfg_pal_on)
        designs = [s.design for s in steps]
        self.assertEqual(len(steps), 73)
        self.assertIn("auto_eshutter_c2_v1", designs)
        self.assertIn("cp_wake_heal_pal_c2_v1", designs)
        self.assertIn("og_multi_cp_pal_w15_c2_v1", designs)
        self.assertIn("og_menu_pal_c2_v1", designs)
        self.assertIn("ff60p_base_c2_v1", designs)
        self.assertIn("film_fx_live_c2_v1", designs)
        self.assertIn("motion_lab_c2_v1", designs)
        self.assertIn("raw_stack_c2_v1", designs)
        self.assertIn("ghost_overlay_c2_v1", designs)
        self.assertIn("pro_audio_lab_c2_v1", designs)
        self.assertIn("cinema_vitals_c2_v1", designs)
        argv = M.build_cli_args(cfg_pal_on, action="go")
        self.assertIn("--pal", argv)
        self.assertNotIn("--wake-heal", argv)
        self.assertNotIn("--no-wake-heal", argv)

        cfg_pal_tg = M.SuiteConfig(mode="multi", pal=True, ff60_engine="gate1", wake_heal=True, imola_master=True, bt_mic=True)
        self.assertEqual(M.validate_config(cfg_pal_tg), [])
        self.assertEqual(len(M.build_plan_steps(cfg_pal_tg)), 76)

        cfg_pal_off = M.SuiteConfig(mode="multi", pal=True, ff60_engine="gate1", wake_heal=False)
        self.assertEqual(len(M.build_plan_steps(cfg_pal_off)), 72)
        self.assertIn("--no-wake-heal", M.build_cli_args(cfg_pal_off, action="go"))

    def test_wave30_allfps_lab_wake_heal_and_step_counts(self) -> None:
        # Wave 31: --lab-6k30p-scope (NTSC 29.97p, incl. play57proxy_c2_v2: 65 steps no WH / 66 steps with Lab WH)
        cfg_6k_off = M.SuiteConfig(mode="menus-only", pal=False, ff60_engine="og6k30p_scope", wake_heal=False)
        self.assertEqual(M.validate_config(cfg_6k_off), [])
        steps_6k_off = M.build_plan_steps(cfg_6k_off)
        designs_6k_off = [s.design for s in steps_6k_off]
        self.assertEqual(len(steps_6k_off), 67)
        self.assertIn("dmmwb4688_c2_v1", designs_6k_off)
        self.assertIn("og6k30p_scope_cp_c2_v1", designs_6k_off)
        self.assertIn("og6k30p_scope_file_c2_v1", designs_6k_off)
        self.assertIn("play57proxy_c2_v2", designs_6k_off)
        self.assertIn("pro_audio_lab_c2_v1", designs_6k_off)
        self.assertIn("cinema_vitals_c2_v1", designs_6k_off)
        self.assertIn("cine_fiz_cue_c2_v1", designs_6k_off)
        self.assertIn("session_snap_c2_v1", designs_6k_off)
        self.assertNotIn("cp_wake_heal_lab_c2_v1", designs_6k_off)
        argv_6k_off = M.build_cli_args(cfg_6k_off, action="go")
        self.assertIn("--lab-6k30p-scope", argv_6k_off)
        self.assertIn("--no-wake-heal", argv_6k_off)
        self.assertTrue(any("Smart Proxy Auto-Gate active" in w for w in M.plan_warnings(cfg_6k_off)))
        self.assertTrue(any("Proxy Recording = Off" in w for w in M.plan_warnings(M.SuiteConfig(mode="menus-only", pal=False, ff60_engine="og6k30p_scope", wake_heal=False, disabled_modules=frozenset({"proxy_autogate"})))))

        cfg_6k_wh = M.SuiteConfig(mode="menus-only", pal=False, ff60_engine="og6k30p_scope", wake_heal=True)
        self.assertEqual(M.validate_config(cfg_6k_wh), [])
        steps_6k_wh = M.build_plan_steps(cfg_6k_wh)
        self.assertEqual(len(steps_6k_wh), 68)
        self.assertIn("cp_wake_heal_lab_c2_v1", [s.design for s in steps_6k_wh])
        argv_6k_wh = M.build_cli_args(cfg_6k_wh, action="go")
        self.assertIn("--lab-6k30p-scope", argv_6k_wh)
        self.assertNotIn("--no-wake-heal", argv_6k_wh)

        # Wave 30 Unified All-FPS Open Gate (NTSC & PAL, default-ON Lab Wake-Heal + --no-wake-heal opt-out)
        cfg_allfps_off = M.SuiteConfig(mode="menus-only", pal=False, ff60_engine="allfps", wake_heal=False)
        self.assertEqual(M.validate_config(cfg_allfps_off), [])
        steps_af_off = M.build_plan_steps(cfg_allfps_off)
        designs_af_off = [s.design for s in steps_af_off]
        self.assertEqual(len(steps_af_off), 66)
        self.assertIn("dmmwb4688_c2_v1", designs_af_off)
        self.assertIn("og_allfps_cp_c2_v1", designs_af_off)
        self.assertIn("og_allfps_file_c2_v1", designs_af_off)
        self.assertIn("ghost_overlay_c2_v1", designs_af_off)
        self.assertIn("pro_audio_lab_c2_v1", designs_af_off)
        self.assertIn("cinema_vitals_c2_v1", designs_af_off)
        self.assertNotIn("cp_wake_heal_lab_c2_v1", designs_af_off)
        argv_af_off = M.build_cli_args(cfg_allfps_off, action="go")
        self.assertIn("--lab-allfps", argv_af_off)
        self.assertIn("--no-wake-heal", argv_af_off)
        self.assertNotIn("--lab-wake-heal", argv_af_off)
        self.assertTrue(any("Smart Proxy Auto-Gate active" in w for w in M.plan_warnings(cfg_allfps_off)))

        # With Universal Lab Wake-Heal enabled (default ON) -> 65 steps, no --no-wake-heal
        cfg_allfps_wh = M.SuiteConfig(mode="menus-only", pal=False, ff60_engine="allfps", wake_heal=True)
        self.assertEqual(M.validate_config(cfg_allfps_wh), [])
        steps_af_wh = M.build_plan_steps(cfg_allfps_wh)
        designs_af_wh = [s.design for s in steps_af_wh]
        self.assertEqual(len(steps_af_wh), 67)
        self.assertIn("dmmwb4688_c2_v1", designs_af_wh)
        self.assertIn("cp_wake_heal_lab_c2_v1", designs_af_wh)
        argv_af_wh = M.build_cli_args(cfg_allfps_wh, action="go")
        self.assertIn("--lab-allfps", argv_af_wh)
        self.assertNotIn("--no-wake-heal", argv_af_wh)
        self.assertNotIn("--lab-wake-heal", argv_af_wh)

        # PAL + --lab-allfps + Lab Wake-Heal is also valid (65 steps)!
        cfg_allfps_pal = M.SuiteConfig(mode="menus-only", pal=True, ff60_engine="allfps", wake_heal=True)
        self.assertEqual(M.validate_config(cfg_allfps_pal), [])
        self.assertEqual(len(M.build_plan_steps(cfg_allfps_pal)), 67)
        self.assertIn("cp_wake_heal_lab_c2_v1", [s.design for s in M.build_plan_steps(cfg_allfps_pal)])

        # Existing Lab modes (63 steps with --no-wake-heal, 64 with default-ON Lab Wake-Heal)
        cfg_og120 = M.SuiteConfig(mode="menus-only", pal=False, ff60_engine="og1080_120p", wake_heal=False)
        self.assertEqual(M.validate_config(cfg_og120), [])
        steps_og120 = M.build_plan_steps(cfg_og120)
        self.assertEqual(len(steps_og120), 65)
        self.assertIn("og1080_120p_cp_c2_v1", [s.design for s in steps_og120])
        self.assertIn("og1080_120p_file_c2_v1", [s.design for s in steps_og120])
        argv_og120 = M.build_cli_args(cfg_og120, action="go")
        self.assertIn("--lab-og1080-120p", argv_og120)
        self.assertIn("--no-wake-heal", argv_og120)
        self.assertTrue(any("Smart Proxy Auto-Gate active" in w for w in M.plan_warnings(cfg_og120)))

        cfg_og120_pal = M.SuiteConfig(mode="menus-only", pal=True, ff60_engine="og1080_120p", wake_heal=False)
        self.assertEqual(M.validate_config(cfg_og120_pal), [])
        self.assertEqual(len(M.build_plan_steps(cfg_og120_pal)), 65)

        cfg_og30 = M.SuiteConfig(mode="menus-only", pal=False, ff60_engine="og30p_4k", wake_heal=False)
        self.assertEqual(M.validate_config(cfg_og30), [])
        steps_og30 = M.build_plan_steps(cfg_og30)
        self.assertEqual(len(steps_og30), 65)
        self.assertIn("og30p_4k_cp_c2_v1", [s.design for s in steps_og30])
        self.assertIn("og30p_4k_file_c2_v1", [s.design for s in steps_og30])
        self.assertIn("--lab-og30p-4k", M.build_cli_args(cfg_og30, action="go"))
        self.assertIn("--no-wake-heal", M.build_cli_args(cfg_og30, action="go"))

        cfg_og30_wh = M.SuiteConfig(mode="menus-only", pal=False, ff60_engine="og30p_4k", wake_heal=True)
        self.assertEqual(M.validate_config(cfg_og30_wh), [])
        self.assertEqual(len(M.build_plan_steps(cfg_og30_wh)), 66)
        self.assertIn("cp_wake_heal_lab_c2_v1", [s.design for s in M.build_plan_steps(cfg_og30_wh)])
        self.assertNotIn("--no-wake-heal", M.build_cli_args(cfg_og30_wh, action="go"))

        cfg_sc30 = M.SuiteConfig(mode="menus-only", pal=False, ff60_engine="scope30p_12b", wake_heal=False)
        self.assertEqual(M.validate_config(cfg_sc30), [])
        steps_sc30 = M.build_plan_steps(cfg_sc30)
        self.assertEqual(len(steps_sc30), 65)
        self.assertIn("scope30p_12b_cp_c2_v1", [s.design for s in steps_sc30])
        self.assertIn("scope30p_12b_file_c2_v1", [s.design for s in steps_sc30])
        self.assertIn("--lab-scope30p-12b", M.build_cli_args(cfg_sc30, action="go"))

        cfg_og = M.SuiteConfig(mode="menus-only", pal=False, ff60_engine="og1080_hfr", wake_heal=False)
        self.assertEqual(M.validate_config(cfg_og), [])
        steps_og = M.build_plan_steps(cfg_og)
        self.assertEqual(len(steps_og), 65)
        self.assertIn("og1080_hfr_cp_c2_v1", [s.design for s in steps_og])
        self.assertIn("og1080_hfr_file_c2_v1", [s.design for s in steps_og])
        self.assertNotIn("ff60p_menu_c2_v1", [s.design for s in steps_og])
        self.assertIn("--lab-og1080-hfr", M.build_cli_args(cfg_og, action="go"))
        self.assertTrue(any("Smart Proxy Auto-Gate active" in w for w in M.plan_warnings(cfg_og)))

        cfg_g3 = M.SuiteConfig(mode="menus-only", pal=True, ff60_engine="gate3_pal50", wake_heal=False)
        self.assertEqual(M.validate_config(cfg_g3), [])
        steps_g3 = M.build_plan_steps(cfg_g3)
        self.assertEqual(len(steps_g3), 65)
        self.assertIn("gate3_pal50_12b_cp_c2_v1", [s.design for s in steps_g3])
        self.assertIn("gate3_pal50_12b_file_c2_v1", [s.design for s in steps_g3])
        self.assertIn("--lab-gate3-pal50", M.build_cli_args(cfg_g3, action="go"))

        cfg_120 = M.SuiteConfig(mode="menus-only", pal=False, ff60_engine="scope120p", wake_heal=False)
        self.assertEqual(M.validate_config(cfg_120), [])
        self.assertEqual(len(M.build_plan_steps(cfg_120)), 65)

        # Base menus-only (default Gate 1 FF60p): 59 steps (60 with --imola-master)
        cfg_menus = M.SuiteConfig(mode="menus-only", pal=False, ff60_engine="gate1", wake_heal=False)
        self.assertEqual(M.validate_config(cfg_menus), [])
        self.assertEqual(len(M.build_plan_steps(cfg_menus)), 61)
        cfg_menus_im = M.SuiteConfig(mode="menus-only", pal=False, ff60_engine="gate1", wake_heal=False, imola_master=True)
        self.assertEqual(len(M.build_plan_steps(cfg_menus_im)), 62)

        # Single-res Open Gate modes: 67 steps
        for single_mode in ("4k", "5.7k", "6.9k", "6.1k", "6.5k", "5.7k-4x3"):
            cfg_single = M.SuiteConfig(mode=single_mode, ff60_engine="stock_s35", wake_heal=False)
            self.assertEqual(M.validate_config(cfg_single), [], msg=single_mode)
            self.assertEqual(len(M.build_plan_steps(cfg_single)), 69, msg=single_mode)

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
            ("allfps on multi", M.SuiteConfig(mode="multi", ff60_engine="allfps", wake_heal=False)),
            ("allfps + af_spot + lab wake_heal", M.SuiteConfig(mode="menus-only", ff60_engine="allfps", wake_heal=True, af_spot=True)),
            ("allfps + no-xpan + lab wake_heal", M.SuiteConfig(mode="menus-only", ff60_engine="allfps", wake_heal=True, disabled_modules=frozenset({"xpan"}))),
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
            ("unfilter_lens on shutter-only", M.SuiteConfig(mode="shutter-only", ff60_engine="stock_s35", wake_heal=False, unfilter_lens=True)),
            ("arcade on shutter-only", M.SuiteConfig(mode="shutter-only", ff60_engine="stock_s35", wake_heal=False, arcade=True)),
            ("og30p_4k on multi", M.SuiteConfig(mode="multi", ff60_engine="og30p_4k", wake_heal=False)),
            ("og30p_4k on pal", M.SuiteConfig(mode="menus-only", pal=True, ff60_engine="og30p_4k", wake_heal=False)),
            ("scope30p_12b on multi", M.SuiteConfig(mode="multi", ff60_engine="scope30p_12b", wake_heal=False)),
            ("scope30p_12b on pal", M.SuiteConfig(mode="menus-only", pal=True, ff60_engine="scope30p_12b", wake_heal=False)),
            ("og6k30p_scope on multi", M.SuiteConfig(mode="multi", ff60_engine="og6k30p_scope", wake_heal=False)),
            ("og6k30p_scope on pal", M.SuiteConfig(mode="menus-only", pal=True, ff60_engine="og6k30p_scope", wake_heal=False)),
            ("og6k30p_scope + af_spot + lab wh", M.SuiteConfig(mode="menus-only", pal=False, ff60_engine="og6k30p_scope", wake_heal=True, af_spot=True)),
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

    def test_wave32_film_stills_quick_mode_config_and_roll_banks(self) -> None:
        cfg = M.build_film_stills_config(pal=False)
        self.assertEqual(M.validate_config(cfg), [])
        self.assertEqual(cfg.mode, "menus-only")
        self.assertEqual(cfg.ff60_engine, "stock_s35")
        self.assertFalse(cfg.wake_heal)
        steps = M.build_plan_steps(cfg)
        self.assertEqual(len(steps), 31)
        designs = [s.design for s in steps]
        for expected in (
            "auto_eshutter_c2_v1",
            "film_rolls_c2_v1",
            "film_recipes_c2_v1",
            "film_fx_live_c2_v1",
            "stills_fx_c2_v1",
            "mlut_ram_c2_v1",
            "pixel_shift_c2_v1",
            "raw_stack_c2_v1",
            "swipe_clean_ui_c2_v1",
            "hw_cinema_ctrl_c2_v1",
            "shutter_sound_c2_v1",
            "vertical_ntsc_c2_v1",
        ):
            self.assertIn(expected, designs)
        self.assertNotIn("og_multi_cp_w15_c2_v1", designs)
        self.assertNotIn("pro_audio_lab_c2_v1", designs)

        # Disabling auto_eshutter excludes auto_eshutter_c2_v1 and emits --no-auto-eshutter
        cfg_no_aes = M.SuiteConfig(
            mode=cfg.mode,
            pal=cfg.pal,
            ff60_engine=cfg.ff60_engine,
            wake_heal=cfg.wake_heal,
            pro_bitrate=cfg.pro_bitrate,
            disabled_modules=cfg.disabled_modules | frozenset({"auto_eshutter"}),
        )
        self.assertEqual(M.validate_config(cfg_no_aes), [])
        steps_no_aes = M.build_plan_steps(cfg_no_aes)
        self.assertEqual(len(steps_no_aes), 30)
        self.assertNotIn("auto_eshutter_c2_v1", [s.design for s in steps_no_aes])
        self.assertIn("--no-auto-eshutter", M.build_cli_args(cfg_no_aes, action="go"))

        # Verify 3 curated 6-slot Creative Look banks
        self.assertEqual(set(M.FILM_ROLL_BANKS.keys()), {"stock_sony", "fuji_ricoh", "kodak_cine"})
        expected_slots = ["VV2", "FL", "FL2", "FL3", "IN", "SH"]
        for bank_id, entries in M.FILM_ROLL_BANKS.items():
            self.assertEqual([e["slot"] for e in entries], expected_slots, msg=bank_id)


class TestStudioHubHttpApi(unittest.TestCase, _HttpMixin):
    def setUp(self) -> None:
        self.detected_cams: list[M.DetectedCamera] = []
        self.block_gate = threading.Event()
        self.hold_job = False

        self.watch_exec_calls: list[list[str]] = []
        self.watch_exec_rc = 0

        def fake_detector():
            return list(self.detected_cams), None

        def fake_watch_executor(argv: list[str]) -> tuple[int, str]:
            self.watch_exec_calls.append(list(argv))
            return self.watch_exec_rc, "OK simulated watch exec"

        def fake_runner(kind: str, argv: list[str], job: S.JobState) -> int:
            if kind == "workspace":
                job.emit_line("Building profile 'all': 2 builders (2 designs)")
                job.emit_line("  [ 1/ 2] PASS build_cp_safe_v3.py                  (  0.1s)")
                job.emit_line("  [ 2/ 2] PASS build_shutter_dial_v22.py            (  0.1s)")
                job.emit_line("BUILD COMPLETE (all) in 0.2s")
                return 0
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
            watch_poll_interval=0.04,
            watch_suite_executor=fake_watch_executor,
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
        self.assertIn("Wake-Heal (911 ms)", html)
        self.assertIn("Auto-Restore (4 s)", html)
        self.assertIn("SESSION_STATE.BIN", html)
        self.assertIn("JP / KR / CN → English (34 Languages)", html)
        self.assertIn("Director's Monitor", html)
        self.assertIn("v47.0", html)
        self.assertIn("Thermal Black-Box", html)
        self.assertIn('id="thermal-svg-chart"', html)
        self.assertIn("0 NAND", html)
        self.assertIn("Use At Your Own Risk", html)
        self.assertIn("entirely your own choice", html)
        self.assertIn("not responsible", html)
        self.assertIn("hub-footer", html)
        for view_id in ("view-install", "view-custom", "view-luts", "view-post-bridge", "view-diagnostics", "view-safety", "view-pilot", "tool-finder", "btn-ws-browse", "guide-title", "customize-drawer"):
            self.assertIn(f'id="{view_id}"', html)
        self.assertIn('id="customize-drawer" class="customize-drawer" hidden', html)

        # Cross-check every $("id") in static/app.js exists in static/index.html
        import re as _re
        js_text = (HERE / "static" / "app.js").read_text(encoding="utf-8")
        html_ids = set(_re.findall(r'\bid="([^"]+)"', html))
        for ref_id in sorted(set(_re.findall(r'\$\("([^"]+)"\)', js_text))):
            self.assertIn(ref_id, html_ids, f"static/app.js references missing HTML id='{ref_id}'")

        # Verify Director's Monitor, Cinema Look Forge, FCPXML & CinemaDNG UI hooks exist in static JS
        lut_js = (HERE / "static" / "lut_lab_panel.js").read_text(encoding="utf-8")
        for tok in (
            "getUserMedia", "track.stop()", "renderLumaWaveform", "renderRgbParade",
            "renderVectorscope", "renderElZoneFalseColor", "Grab Ref Frame",
            "Cinema Look Forge", "/api/luts/forge-compile", "/api/luts/forge-push", "/api/still-to-lut",
        ):
            self.assertIn(tok, lut_js)
        pb_js = (HERE / "static" / "post_bridge_panel.js").read_text(encoding="utf-8")
        for tok in ("/api/post-bridge/cdng-validate", "/api/post-bridge/cdng-package", "/api/post/production-report", "/api/post/vfx-export", "CinemaDNG 1.4", 'data-fmt="fcpxml"'):
            self.assertIn(tok, pb_js)

        for path, ctype in (
            ("/styles.css", "text/css"),
            ("/studio.ico", "image/x-icon"),
            ("/geist.woff2", "font/woff2"),
            ("/ridge.webp", "image/webp"),
            ("/alpenglow.webp", "image/webp"),
            ("/wave.webp", "image/webp"),
            ("/valley.webp", "image/webp"),
            ("/app.js", "application/javascript"),
            ("/lut_lab_panel.js", "application/javascript"),
            ("/post_bridge_panel.js", "application/javascript"),
        ):
            st2, hdrs2, data2 = self._request("GET", path)
            self.assertEqual(st2, 200)
            self.assertIn(ctype, hdrs2.get("content-type", ""))
            self.assertGreater(len(data2), 1000)

        # Wave 32 Editorial Craft & Film & Stills Quick Mode static contracts
        css_text = (HERE / "static" / "styles.css").read_text(encoding="utf-8")
        for tok in (
            "--ease-out-expo:",
            "--ease-out-quart:",
            "--ease-spring:",
            ".glide-pill",
            ".glide-underline",
            "tabular-nums",
            "@media (hover: hover) and (pointer: fine)",
            "@media (prefers-reduced-motion: reduce)",
            "@media (forced-colors: active)",
            ".fs-workbench",
        ):
            self.assertIn(tok, css_text)
        self.assertNotIn("transition: all", css_text)
        self.assertNotIn("scale(0)", css_text)
        for id_tok in (
            "film-stills-workbench",
            "fs-bank-group",
            "fs-look-grid",
            "fs-aspect-group",
            "fs-cube-drop",
            "fs-open-look-forge",
        ):
            self.assertIn(f'id="{id_tok}"', html)
        for js_tok in ("attachGlidingIndicator", "film_stills", "renderFilmStillsWorkbench", "setSmoothDrawerVisible"):
            self.assertIn(js_tok, js_text)

        # Studio Hub Technical Details, Wave 35 Director's Monitor Collapsed Drawers, SOOC Studio & Clean Media Organizer
        self.assertIn('data-tech-details="false"', html)
        self.assertNotIn("ko-fi", html.lower())
        # Director's Monitor secondary drawers MUST start collapsed (zero `open` attributes)
        self.assertIn('<details class="monitor-drawer monitor-drawer-outer" id="drawer-sooc-recipes">', html)
        self.assertIn('<details class="monitor-drawer monitor-drawer-outer" id="drawer-mlut-tools">', html)
        self.assertIn('scopeMode: "off"', lut_js)
        self.assertIn('class="monitor-bar"', lut_js)
        self.assertIn('id="lab-scope-select"', lut_js)
        for drawer_id in ("lab-overlays-drawer", "lab-forge-deck", "lab-still-cloner-deck", "drawer-sooc-recipes"):
            self.assertIn(f'data-drawer-toggle="{drawer_id}"', lut_js)
        self.assertIn('<details class="monitor-drawer" id="lab-overlays-drawer">', lut_js)
        self.assertIn('<details class="monitor-drawer lutlab-forge-deck" id="lab-forge-deck">', lut_js)
        self.assertIn('<details class="monitor-drawer lutlab-forge-deck" id="lab-still-cloner-deck">', lut_js)
        self.assertNotIn('id="lab-forge-deck" open', lut_js)
        self.assertNotIn('id="lab-overlays-drawer" open', lut_js)
        self.assertNotIn('id="lab-still-cloner-deck" open', lut_js)
        self.assertNotIn('id="drawer-sooc-recipes" open', html)
        self.assertNotIn('id="drawer-mlut-tools" open', html)
        # Purge meta/AI UX buzzwords from all user-facing Studio Hub surfaces
        for check_path in (
            HERE / "static" / "index.html",
            HERE / "static" / "app.js",
            HERE / "static" / "lut_lab_panel.js",
            HERE / "static" / "styles.css",
            HERE / "hub_model.py",
            HERE / "README.md",
        ):
            low = check_path.read_text(encoding="utf-8").lower()
            for banned in ("progressive disclosure", "progressive-disclosure", "human-readable", "read like a human", "calm leica-grade"):
                self.assertNotIn(banned, low, f"Banned buzzword '{banned}' found in {check_path.name}")
        for w34_id in (
            "tech-details-toggle",
            "custom-tech-toggle",
            "custom-pick-bar",
            "custom-pick-grid",
            "camera-gains-strip",
            "sooc-studio-card",
            "sooc-recipe-grid",
            "sooc-push-btn",
            "sooc-dl-cube-btn",
            "sooc-dl-ipsx-btn",
            "media-organizer-card",
            "org-source-path",
            "org-dest-path",
            "org-preview-btn",
            "org-run-btn",
        ):
            self.assertIn(f'id="{w34_id}"', html)
        for w34_js in (
            "/api/lut-lab/sooc-recipes",
            "/api/lut-lab/sooc-recipes/compile",
            "/api/lut-lab/sooc-recipes/push",
            "/api/post-bridge/media-organizer/preview",
            "/api/post-bridge/media-organizer/organize",
            "setTechDetails",
            "applyQuickPick",
        ):
            self.assertIn(w34_js, js_text)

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
        self.assertEqual(presets["app_version"], "47.0")
        ids = [p["id"] for p in presets["presets"]]
        self.assertEqual(ids, ["flagship", "gate1_baseline", "menus_only", "custom"])
        mod_map = {m["key"]: m for m in presets["modules"]}
        self.assertEqual(len(presets["modules"]), 56)
        self.assertIn("tkhd_dsq", mod_map)
        self.assertIn("flagship_sleepers", mod_map)
        self.assertIn("auto_eshutter", mod_map)
        self.assertEqual(mod_map["auto_eshutter"]["cli_flag"], "--no-auto-eshutter")
        self.assertIn("rec_mag", mod_map)
        self.assertIn("pixel_shift", mod_map)
        self.assertIn("scopes", mod_map)
        self.assertIn("scope_dmm_yield", mod_map["scopes"]["description"])
        self.assertIn("61 KB", mod_map["film_rolls"]["description"])
        self.assertIn("mlut_ram", mod_map)
        for w24_31_key in (
            "sd_speed_unlock", "digital_slate", "lcd_d65_cal", "precap_timeshift", "evf_auto_debounce",
            "cinema_textures", "astro_macro_lab", "film_fx_live", "motion_lab", "raw_stack",
            "ghost_overlay", "pro_audio_lab", "cinema_vitals", "cine_fiz", "session_snap",
        ):
            self.assertIn(w24_31_key, mod_map)
        self.assertEqual(mod_map["ghost_overlay"]["cli_flag"], "--no-ghost-overlay")
        self.assertIn("G02 #15", mod_map["ghost_overlay"]["description"])
        self.assertEqual(mod_map["pro_audio_lab"]["cli_flag"], "--no-pro-audio")
        self.assertIn("G02 #16", mod_map["pro_audio_lab"]["description"])
        self.assertEqual(mod_map["cinema_vitals"]["cli_flag"], "--no-cinema-vitals")
        self.assertIn("G02 #17", mod_map["cinema_vitals"]["description"])
        self.assertEqual(mod_map["cine_fiz"]["cli_flag"], "--no-cine-fiz")
        self.assertIn("G01 #16", mod_map["cine_fiz"]["description"])
        self.assertEqual(mod_map["shutter_sound"]["cli_flag"], "--no-shutter-sound")
        self.assertIn("G02 #18", mod_map["shutter_sound"]["description"])
        self.assertEqual(mod_map["swipe_clean_ui"]["cli_flag"], "--no-swipe-clean-ui")
        self.assertEqual(mod_map["session_snap"]["cli_flag"], "--no-session-snap")
        self.assertIn("G01 #14", mod_map["session_snap"]["description"])
        self.assertEqual(mod_map["raw_stack"]["cli_flag"], "--no-raw-stack")
        self.assertEqual(mod_map["motion_lab"]["cli_flag"], "--no-motion-lab")
        self.assertEqual(mod_map["film_fx_live"]["cli_flag"], "--no-film-fx-live")
        self.assertFalse(mod_map["film_fx_live"]["open_gate_only"])
        self.assertEqual(mod_map["film_fx_live"]["step_weight"], 1)
        eng_map = {e["id"]: e for e in presets["ff60_engines"]}
        self.assertIn("allfps", eng_map)
        self.assertEqual(eng_map["allfps"]["cli_flag"], "--lab-allfps")
        self.assertIn("og6k30p_scope", eng_map)
        self.assertEqual(eng_map["og6k30p_scope"]["cli_flag"], "--lab-6k30p-scope")
        self.assertIn("sq240p", eng_map)
        self.assertEqual(eng_map["sq240p"]["cli_flag"], "--lab-sq240p")
        self.assertIn("hw_ctrl", mod_map)
        self.assertIn("vertical_ntsc", mod_map)

        st2, safety = self._json("GET", "/api/safety")
        self.assertEqual(st2, 200)
        self.assertIn("disclaimer", safety)
        self.assertIn("not responsible", safety["disclaimer"]["text"].lower())
        self.assertIn("your own choice", safety["disclaimer"]["text"].lower())
        g_ids = {g["id"] for g in safety["guarantees"]}
        self.assertNotIn("100% factory stock", json.dumps(safety["guarantees"]))
        reset = next(g for g in safety["guarantees"] if g["id"] == "instant_recovery")
        self.assertIn("Pilot", reset["detail"])
        self.assertTrue({"zero_nand", "zero_nvram", "zero_paid_licenses", "sd_session_snapshot", "optional_wake_heal"} <= g_ids)

    def test_api_plan_and_command_ntsc_pal_and_wake_heal(self) -> None:
        # GET /api/plan default flagship
        st, default_plan = self._json("GET", "/api/plan")
        self.assertEqual(st, 200)
        self.assertEqual(default_plan["total_steps"], 73)
        self.assertIn("auto_eshutter_c2_v1", [s["design"] for s in default_plan["steps"]])
        self.assertNotIn("--no-auto-eshutter", default_plan["command"]["argv"])
        self.assertTrue(default_plan["wake_heal"]["active"])
        self.assertEqual(default_plan["nand_bytes"], 0)
        self.assertIn("preflight_hints", default_plan)
        self.assertTrue(any("Mass Storage" in h["title"] for h in default_plan["preflight_hints"]))
        self.assertTrue(any(h["id"] == "proxy_autogate_active" and h["severity"] == "info" for h in default_plan["preflight_hints"]))
        self.assertNotIn("--wake-heal", default_plan["command"]["argv"])
        self.assertNotIn("--no-wake-heal", default_plan["command"]["argv"])

        auth = {"X-Hub-Token": self.token}
        # POST /api/plan disabling auto_eshutter emits --no-auto-eshutter & removes auto_eshutter_c2_v1 (71 -> 70)
        st_no_aes, p_no_aes = self._json(
            "POST",
            "/api/plan",
            {"mode": "multi", "pal": False, "ff60_engine": "gate2g", "wake_heal": True, "disabled_modules": ["auto_eshutter"]},
            headers=auth,
        )
        self.assertEqual(st_no_aes, 200)
        self.assertEqual(p_no_aes["total_steps"], 72)
        self.assertNotIn("auto_eshutter_c2_v1", [s["design"] for s in p_no_aes["steps"]])
        self.assertIn("--no-auto-eshutter", p_no_aes["command"]["argv"])

        # POST /api/plan Wave 30 --lab-allfps + Lab Wake-Heal (65 steps, default-ON)
        st_af, p_af = self._json(
            "POST",
            "/api/plan",
            {"mode": "menus-only", "pal": False, "ff60_engine": "allfps", "wake_heal": True},
            headers=auth,
        )
        self.assertEqual(st_af, 200)
        self.assertEqual(p_af["total_steps"], 67)
        self.assertTrue(p_af["wake_heal"]["active"])
        self.assertEqual(p_af["wake_heal"]["pool_design"], "cp_wake_heal_lab_c2_v1")
        self.assertIn("--lab-allfps", p_af["command"]["argv"])
        self.assertNotIn("--no-wake-heal", p_af["command"]["argv"])
        self.assertTrue(any(h["id"] == "proxy_autogate_active" and h["severity"] == "info" for h in p_af["preflight_hints"]))

        # POST /api/plan Wave 31 --lab-6k30p-scope + Lab Wake-Heal (66 steps, default-ON)
        st_6k, p_6k = self._json(
            "POST",
            "/api/plan",
            {"mode": "menus-only", "pal": False, "ff60_engine": "og6k30p_scope", "wake_heal": True},
            headers=auth,
        )
        self.assertEqual(st_6k, 200)
        self.assertEqual(p_6k["total_steps"], 68)
        self.assertTrue(p_6k["wake_heal"]["active"])
        self.assertEqual(p_6k["wake_heal"]["pool_design"], "cp_wake_heal_lab_c2_v1")
        self.assertIn("--lab-6k30p-scope", p_6k["command"]["argv"])
        self.assertNotIn("--no-wake-heal", p_6k["command"]["argv"])

        # POST /api/plan og1080_120p explicitly warns Set Movie -> Proxy Recording = Off & totals 63 steps
        st_120og, p_120og = self._json(
            "POST",
            "/api/plan",
            {"mode": "menus-only", "pal": False, "ff60_engine": "og1080_120p", "wake_heal": False},
            headers=auth,
        )
        self.assertEqual(st_120og, 200)
        self.assertEqual(p_120og["total_steps"], 65)
        self.assertTrue(any(h["id"] == "proxy_autogate_active" for h in p_120og["preflight_hints"]))

        # POST /api/plan scope120p explicitly warns Set Movie -> Proxy Recording = Off & totals 63 steps
        st_120, p_120 = self._json(
            "POST",
            "/api/plan",
            {"mode": "menus-only", "pal": False, "ff60_engine": "scope120p", "wake_heal": False},
            headers=auth,
        )
        self.assertEqual(st_120, 200)
        self.assertEqual(p_120["total_steps"], 65)
        self.assertTrue(any(h["id"] == "proxy_autogate_active" for h in p_120["preflight_hints"]))
        # Disabling proxy_autogate restores explicit warning
        st_120_off, p_120_off = self._json(
            "POST", "/api/plan",
            {"mode": "menus-only", "pal": False, "ff60_engine": "scope120p", "wake_heal": False, "disabled_modules": ["proxy_autogate"]},
            headers=auth,
        )
        self.assertEqual(st_120_off, 200)
        self.assertEqual(p_120_off["total_steps"], 64)
        self.assertIn("--no-proxy-autogate", p_120_off["command"]["argv"])
        self.assertTrue(any(h["severity"] == "warning" and "Proxy Recording = Off" in h["title"] for h in p_120_off["preflight_hints"]))

        # POST /api/plan og1080_hfr explicitly warns Set Movie -> Proxy Recording = Off & totals 63 steps
        st_hfr, p_hfr = self._json(
            "POST",
            "/api/plan",
            {"mode": "menus-only", "pal": False, "ff60_engine": "og1080_hfr", "wake_heal": False},
            headers=auth,
        )
        self.assertEqual(st_hfr, 200)
        self.assertEqual(p_hfr["total_steps"], 65)
        self.assertTrue(any(h["id"] == "proxy_autogate_active" for h in p_hfr["preflight_hints"]))

        # POST /api/plan gate3_pal50 explicitly warns Set Movie -> Proxy Recording = Off & totals 63 steps
        st_g3, p_g3 = self._json(
            "POST",
            "/api/plan",
            {"mode": "menus-only", "pal": True, "ff60_engine": "gate3_pal50", "wake_heal": False},
            headers=auth,
        )
        self.assertEqual(st_g3, 200)
        self.assertEqual(p_g3["total_steps"], 65)
        self.assertTrue(any(h["id"] == "proxy_autogate_active" for h in p_g3["preflight_hints"]))

        # POST /api/plan highfps_scope also warns Proxy Recording = Off & totals 63 steps
        st_hf, p_hf = self._json(
            "POST",
            "/api/plan",
            {"mode": "menus-only", "pal": False, "ff60_engine": "highfps_scope", "wake_heal": False},
            headers=auth,
        )
        self.assertEqual(st_hf, 200)
        self.assertEqual(p_hf["total_steps"], 65)
        self.assertTrue(any(h["id"] == "proxy_autogate_active" for h in p_hf["preflight_hints"]))

        # POST /api/plan NTSC wake_heal OFF emits --no-wake-heal (70 steps)
        st, p_off = self._json(
            "POST",
            "/api/plan",
            {"mode": "multi", "pal": False, "ff60_engine": "gate2g", "wake_heal": False},
            headers=auth,
        )
        self.assertEqual(st, 200)
        self.assertEqual(p_off["total_steps"], 72)
        self.assertFalse(p_off["wake_heal"]["active"])
        self.assertIn("--no-wake-heal", p_off["command"]["argv"])

        # POST /api/command PAL wake_heal ON (default ON, no --no-wake-heal)
        st, cmd_pal = self._json(
            "POST",
            "/api/command",
            {"mode": "multi", "pal": True, "ff60_engine": "gate1", "wake_heal": True, "action": "go"},
            headers=auth,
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
            headers=auth,
        )
        self.assertEqual(st, 400)
        self.assertFalse(bad["valid"])
        self.assertTrue(bad["errors"])

    def test_mlut_inspect_demo_and_push(self) -> None:
        st, demo = self._json("GET", "/api/mlut/demo-cube")
        self.assertEqual(st, 200)
        self.assertTrue(demo["inspection"]["valid"])

        st2_u, _ = self._json(
            "POST",
            "/api/mlut/inspect",
            {"cube_text": demo["cube_text"], "filename": "Cinema2383.cube"},
        )
        self.assertEqual(st2_u, 401)
        st2, insp = self._json(
            "POST",
            "/api/mlut/inspect",
            {"cube_text": demo["cube_text"], "filename": "Cinema2383.cube"},
            headers={"X-Hub-Token": self.token},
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

        # Verify telemetry job initializes with 24 L36 checks
        self.block_gate.clear()
        self.hold_job = True
        st_tele, j_tele = self._json(
            "POST",
            "/api/jobs",
            {"kind": "telemetry_selftest", "config": {"mode": "multi", "ff60_engine": "gate2g", "wake_heal": True}},
            headers={"X-Hub-Token": self.token},
        )
        self.assertEqual(st_tele, 202)
        self.assertEqual(j_tele["total_steps"], S._dynamic_telemetry_total_steps("NTSC"))
        self.assertGreaterEqual(j_tele["total_steps"], 61)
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
            self.assertEqual(data["app_version"], "47.0")
            self.assertIsInstance(data.get("needs_setup"), bool)
            ws = data.get("workspace")
            self.assertIsInstance(ws, dict)
            for k in (
                "ready", "needs_setup", "upstream_present", "firmware_unpacked",
                "helpers_built", "helpers_expected", "expected_bodydata_sha256", "cli_bootstrap",
            ):
                self.assertIn(k, ws)
            self.assertEqual(ws["helpers_expected"], 431)
            self.assertEqual(
                ws["expected_bodydata_sha256"],
                "eb4943e6099754d64deaef5047942e9bfe258f232d0b7bc39fa23b3cd10e1e31",
            )
            self.assertEqual(data["needs_setup"], ws["needs_setup"])
            raw = json.dumps(data)
            self.assertNotIn("C:\\" + "Users\\", raw)
            self.assertNotIn("/Users" + "/", raw)

    @patch.object(S, "_choose_update_file")
    def test_update_file_chooser_keeps_selection_local(self, choose) -> None:
        endpoint = "/api/setup/choose-bodydata"
        auth = {"X-Hub-Token": self.token}
        self.assertEqual(self._json("POST", endpoint, {})[0], 401)
        self.assertEqual(self._json("POST", endpoint, {}, headers={**auth, "Origin": "https://example.org"})[0], 403)
        self.assertEqual(self._json("POST", endpoint, {"path": "not-an-option"}, headers=auth)[0], 400)
        choose.assert_not_called()
        choose.return_value = ""
        self.assertEqual(self._json("POST", endpoint, {}, headers=auth), (200, {"cancelled": True}))
        sample = Path(self._tmpdir.name) / "BODYDATA.DAT"
        sample.write_bytes(b"wrong file")
        choose.return_value = str(sample)
        status, picked = self._json("POST", endpoint, {}, headers=auth)
        self.assertEqual(status, 200)
        self.assertEqual(picked["filename"], sample.name)
        self.assertNotIn(self._tmpdir.name, json.dumps(picked))
        ref = {"file_ref": picked["file_ref"]}
        status, check = self._json("POST", "/api/setup/check-bodydata", {**ref, "verify_sha256": True}, headers=auth)
        self.assertEqual(status, 200)
        self.assertFalse(check["ready_to_build"])
        self.assertNotIn(self._tmpdir.name, json.dumps(check))
        self.assertNotIn(picked["file_ref"], json.dumps(self._json("GET", "/api/status")))
        # Choosing a different file invalidates a stale tab's reference.
        self.assertEqual(self._json("POST", endpoint, {}, headers=auth)[0], 200)
        for target in ("/api/setup/check-bodydata", "/api/setup/run"):
            self.assertEqual(self._json("POST", target, ref, headers=auth)[0], 400)
        choose.side_effect = OSError(str(sample))
        status, problem = self._json("POST", endpoint, {}, headers=auth)
        self.assertEqual(status, 400)
        self.assertNotIn(self._tmpdir.name, json.dumps(problem))

    def test_win32_native_file_chooser_success_cancel_and_error(self) -> None:
        import ctypes

        class _FakeComdlg:
            def __init__(self, picked: str | None, err: int = 0) -> None:
                self._picked = picked
                self._err = err

            def GetOpenFileNameW(self, ofn_ptr) -> int:
                if self._picked is None:
                    return 0
                ofn = ofn_ptr._obj
                # Verify OFN_HIDEREADONLY | OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_EXPLORER | OFN_NODEREFERENCELINKS | OFN_DONTADDTORECENT
                assert ofn.Flags == 0x0218180C
                raw = ctypes.create_unicode_buffer(self._picked)
                ctypes.memmove(ofn.lpstrFile, ctypes.addressof(raw), ctypes.sizeof(raw))
                return 1

            def CommDlgExtendedError(self) -> int:
                return self._err

        self.assertEqual(
            S._choose_update_file_win32(comdlg32=_FakeComdlg("BODYDATA.DAT")),
            "BODYDATA.DAT",
        )
        self.assertEqual(S._choose_update_file_win32(comdlg32=_FakeComdlg(None, err=0)), "")
        with self.assertRaises(OSError):
            S._choose_update_file_win32(comdlg32=_FakeComdlg(None, err=0x3003))

    def test_setup_check_bodydata_and_run_wizard_endpoints(self) -> None:
        # Auth & origin enforcement
        st_unauth, _ = self._json("POST", "/api/setup/check-bodydata", {"path": "BODYDATA.DAT"})
        self.assertEqual(st_unauth, 401)
        st_origin, _ = self._json(
            "POST",
            "/api/setup/check-bodydata",
            {"path": "BODYDATA.DAT"},
            headers={"X-Hub-Token": self.token, "Origin": "https://evil.example"},
        )
        self.assertEqual(st_origin, 403)

        # Path traversal & NUL rejection
        for bad_path in ("../BODYDATA.DAT", "foo/../../etc/passwd", "C:\\tmp\\..\\secret.dat", "bad\x00.dat"):
            st_bad, err_d = self._json(
                "POST",
                "/api/setup/check-bodydata",
                {"path": bad_path},
                headers={"X-Hub-Token": self.token},
            )
            self.assertEqual(st_bad, 400, msg=bad_path)
            self.assertFalse(err_d["valid"])

            st_run_bad, _ = self._json(
                "POST",
                "/api/setup/run",
                {"path": bad_path, "profile": "all"},
                headers={"X-Hub-Token": self.token},
            )
            self.assertEqual(st_run_bad, 400, msg=bad_path)

        # Real file check (size mismatch + SHA-256 verification without hanging, 0 host path leaked)
        dummy_bd = Path(self._tmpdir.name) / "BODYDATA.DAT"
        dummy_bytes = b"SONY_TEST_PAYLOAD_V201"
        dummy_bd.write_bytes(dummy_bytes)
        expected_hash = hashlib.sha256(dummy_bytes).hexdigest()

        st_chk, chk = self._json(
            "POST",
            "/api/setup/check-bodydata",
            {"path": str(dummy_bd), "verify_sha256": True},
            headers={"X-Hub-Token": self.token},
        )
        self.assertEqual(st_chk, 200)
        self.assertTrue(chk["valid"])
        self.assertEqual(chk["filename"], "BODYDATA.DAT")
        self.assertEqual(chk["size_bytes"], len(dummy_bytes))
        self.assertFalse(chk["size_match"])
        self.assertTrue(chk["sha256_checked"])
        self.assertEqual(chk["sha256"], expected_hash)
        self.assertFalse(chk["sha256_match"])
        self.assertFalse(chk["ready_to_build"])
        self.assertNotIn(self._tmpdir.name, json.dumps(chk))

        # Symlink rejection (when OS permits creating symlinks)
        sym_bd = Path(self._tmpdir.name) / "link_bodydata.dat"
        try:
            os.symlink(dummy_bd, sym_bd)
        except OSError:
            sym_bd = None
        if sym_bd is not None:
            st_sym, _ = self._json(
                "POST",
                "/api/setup/check-bodydata",
                {"path": str(sym_bd)},
                headers={"X-Hub-Token": self.token},
            )
            self.assertEqual(st_sym, 400)

        # POST /api/setup/run requires token, runs via SSE job runner, hides full host path in cli_preview
        st_r_unauth, _ = self._json("POST", "/api/setup/run", {"path": str(dummy_bd), "profile": "all"})
        self.assertEqual(st_r_unauth, 401)
        st_r_badprof, _ = self._json(
            "POST",
            "/api/setup/run",
            {"path": str(dummy_bd), "profile": "bad_profile"},
            headers={"X-Hub-Token": self.token},
        )
        self.assertEqual(st_r_badprof, 400)

        st_run, job = self._json(
            "POST",
            "/api/setup/run",
            {"path": str(dummy_bd), "profile": "all"},
            headers={"X-Hub-Token": self.token},
        )
        self.assertEqual(st_run, 202)
        self.assertEqual(job["kind"], "workspace_setup_run")
        self.assertNotIn(self._tmpdir.name, json.dumps(job["cli_preview"]))
        self.assertIn("BODYDATA.DAT", job["cli_preview"])
        snap = self._wait_job(job["job_id"])
        self.assertEqual(snap["status"], "succeeded")
        self.assertEqual(snap["step"], 2)
        self.assertEqual(snap["total_steps"], 2)

    def test_live_auto_restore_watch_daemon_lifecycle_and_guards(self) -> None:
        # Initial stopped status
        st0, w0 = self._json("GET", "/api/profile/watch/status")
        self.assertEqual(st0, 200)
        self.assertFalse(w0["watching"])
        self.assertTrue(w0["volatile_ram_only"])
        self.assertEqual(w0["nand_writes"], 0)
        self.assertEqual(w0["restores_count"], 0)
        self.assertIn("saved_profile_summary", w0)

        # Auth checks on start/stop
        st_u1, _ = self._json("POST", "/api/profile/watch/start", {})
        self.assertEqual(st_u1, 401)
        st_u2, _ = self._json("POST", "/api/profile/watch/stop", {})
        self.assertEqual(st_u2, 401)

        # Start live watch daemon with fast settle/debounce for deterministic test
        st_start, ws = self._json(
            "POST",
            "/api/profile/watch/start",
            {"preset": "flagship", "cooldown_sec": 60, "settle_sec": 0.0, "disconnect_debounce_sec": 0.05},
            headers={"X-Hub-Token": self.token},
        )
        self.assertEqual(st_start, 200)
        self.assertTrue(ws["watching"])
        self.assertTrue(ws["saved_profile_summary"]["present"])
        self.assertEqual(ws["nand_writes"], 0)

        # 1. Plug in Sony 054C:0E8A -> daemon runs offline --selftest preflight then --go restore ONCE
        self.detected_cams = [
            M.DetectedCamera(0x054C, 0x0E8A, "mass_storage", "Sony a7C II · Mass Storage (054C:0E8A)", "libusb0")
        ]
        deadline = time.time() + 3.0
        restored = None
        while time.time() < deadline:
            _, wcur = self._json("GET", "/api/profile/watch/status")
            if wcur["restores_count"] >= 1:
                restored = wcur
                break
            time.sleep(0.05)
        self.assertIsNotNone(restored, "Auto-Restore watch daemon did not trigger restore on 054C:0E8A plug-in")
        assert restored is not None
        self.assertEqual(restored["restores_count"], 1)
        self.assertEqual(restored["last_event"]["action"], "restored")
        self.assertGreaterEqual(len(self.watch_exec_calls), 2)
        self.assertIn("--selftest", self.watch_exec_calls[0])
        self.assertIn("--go", self.watch_exec_calls[1])

        # Anti-loop check: staying connected must NEVER re-trigger a second restore
        time.sleep(0.18)
        _, wafter = self._json("GET", "/api/profile/watch/status")
        self.assertEqual(wafter["restores_count"], 1)

        # Disconnect + stuck-PID 054C:096F guard skips safely without invoking suite executor
        self.detected_cams = []
        time.sleep(0.15)
        calls_before_stuck = len(self.watch_exec_calls)
        self.detected_cams = [
            M.DetectedCamera(0x054C, 0x096F, "stuck_service", "Sony Stuck Service (054C:096F)", "libusb0")
        ]
        time.sleep(0.15)
        self.assertEqual(len(self.watch_exec_calls), calls_before_stuck)
        _, wstuck = self._json("GET", "/api/profile/watch/status")
        self.assertEqual(wstuck["last_event"]["reason"], "stuck_service_pid_096f")

        # Stop cleanly
        st_stop, wstop = self._json(
            "POST",
            "/api/profile/watch/stop",
            {},
            headers={"X-Hub-Token": self.token},
        )
        self.assertEqual(st_stop, 200)
        self.assertFalse(wstop["watching"])
        self.assertEqual(wstop["state"], "stopped")

    def _write_synthetic_uncompressed_arw(self, path: Path, width: int = 64, height: int = 48, seed: int = 1) -> None:
        """Create a minimal valid 14-bit uncompressed Sony RGGB Bayer TIFF (.ARW) for packager tests."""
        pixels = bytearray(width * height * 2)
        for y in range(height):
            for x in range(width):
                val = (512 + ((x * 73 + y * 41 + seed * 127) % 12000)) & 0x3FFF
                struct.pack_into("<H", pixels, (y * width + x) * 2, val)
        # IFD0 with 11 strictly ascending TIFF tags starting at offset 8
        ifd_off = 8
        entries: list[tuple[int, int, int, int]] = []
        # Pixel data aligned right after IFD + next_ifd(4) + 2 extra values (Make/Model not needed for parse)
        nent = 11
        pix_off = ((ifd_off + 2 + nent * 12 + 4 + 15) // 16) * 16
        entries.extend([
            (256, 4, 1, width),                    # ImageWidth
            (257, 4, 1, height),                   # ImageLength
            (258, 3, 1, 16),                       # BitsPerSample
            (259, 3, 1, 1),                        # Compression = Uncompressed
            (262, 3, 1, 32803),                    # PhotometricInterpretation = CFA
            (273, 4, 1, pix_off),                  # StripOffsets
            (277, 3, 1, 1),                        # SamplesPerPixel
            (278, 4, 1, height),                   # RowsPerStrip
            (279, 4, 1, len(pixels)),              # StripByteCounts
            (33421, 3, 2, (2 << 16) | 2),          # CFARepeatPatternDim = [2, 2]
            (33422, 1, 4, 0x02010100),             # CFAPattern = [0, 1, 1, 2] (RGGB)
        ])
        hdr = bytearray()
        hdr.extend(struct.pack("<2sHI", b"II", 42, ifd_off))
        hdr.extend(struct.pack("<H", len(entries)))
        for tag, typ, cnt, val in entries:
            hdr.extend(struct.pack("<HHII", tag, typ, cnt, val))
        hdr.extend(struct.pack("<I", 0))
        if len(hdr) < pix_off:
            hdr.extend(b"\x00" * (pix_off - len(hdr)))
        path.write_bytes(bytes(hdr) + bytes(pixels))

    def test_post_bridge_cdng_package_and_validate_roundtrip_and_security(self) -> None:
        # Auth enforcement
        st_u1, _ = self._json("POST", "/api/post-bridge/cdng-validate", {"seq_dir": "C0001"})
        self.assertEqual(st_u1, 401)
        st_u2, _ = self._json("POST", "/api/post-bridge/cdng-package", {"input_dir": "a", "output_dir": "b"})
        self.assertEqual(st_u2, 401)

        # Path traversal rejection on both endpoints
        st_t1, d_t1 = self._json(
            "POST",
            "/api/post-bridge/cdng-validate",
            {"seq_dir": "../etc/passwd"},
            headers={"X-Hub-Token": self.token},
        )
        self.assertEqual(st_t1, 400)
        self.assertFalse(d_t1["ok"])

        st_t2, d_t2 = self._json(
            "POST",
            "/api/post-bridge/cdng-package",
            {"input_dir": "../arw", "output_dir": "../out"},
            headers={"X-Hub-Token": self.token},
        )
        self.assertEqual(st_t2, 400)
        self.assertFalse(d_t2["ok"])

        # Real 3-frame 14-bit .ARW burst + SLATE.JSON (with serialNo PII) -> CinemaDNG 1.4 -> Validate
        arw_dir = Path(self._tmpdir.name) / "arw_burst"
        out_dir = Path(self._tmpdir.name) / "cdng_out"
        arw_dir.mkdir()
        for i in range(1, 4):
            self._write_synthetic_uncompressed_arw(arw_dir / f"DSC0000{i}.ARW", 64, 48, seed=i)
        slate_p = Path(self._tmpdir.name) / "C0001_SLATE.JSON"
        slate_p.write_text(
            json.dumps({
                "clip": "C0001",
                "reel": "A001",
                "scene": "12A",
                "take": "3",
                "tc": "01:00:00:00",
                "serialNo": "SECRET999888",
                "BodySerialNumber": "BODYSECRET777",
                "lens_model": "FE 35mm F1.4 GM",
                "iso": 800,
                "wb_k": 5600,
            }),
            encoding="utf-8",
        )

        st_pkg, pkg = self._json(
            "POST",
            "/api/post-bridge/cdng-package",
            {
                "input_dir": str(arw_dir),
                "output_dir": str(out_dir),
                "clip_id": "C0001",
                "fps": "23.976",
                "start_tc": "01:00:00:00",
                "slate_path": str(slate_p),
            },
            headers={"X-Hub-Token": self.token},
        )
        self.assertEqual(st_pkg, 200, msg=pkg)
        self.assertTrue(pkg["ok"])
        self.assertEqual(pkg["frame_count"], 3)
        self.assertEqual(pkg["resolution"], "64x48")
        self.assertEqual(pkg["start_tc"], "01:00:00:00")
        self.assertEqual(pkg["end_tc"], "01:00:00:02")
        self.assertEqual(pkg["outputs"]["edl"], "C0001.edl")
        self.assertEqual(pkg["outputs"]["resolve_manifest_csv"], "C0001_resolve_manifest.csv")
        pkg_raw = json.dumps(pkg)
        self.assertNotIn("SECRET999888", pkg_raw)
        self.assertNotIn("BODYSECRET777", pkg_raw)
        self.assertNotIn(self._tmpdir.name, pkg_raw)

        clip_dir = out_dir / "C0001"
        self.assertTrue((clip_dir / "C0001_000001.DNG").is_file())
        self.assertTrue((clip_dir / "C0001_CDNG.JSON").is_file())
        self.assertTrue((clip_dir / "C0001.edl").is_file())
        self.assertTrue((clip_dir / "C0001_resolve_manifest.csv").is_file())
        self.assertNotIn("SECRET999888", (clip_dir / "C0001_CDNG.JSON").read_text(encoding="utf-8"))

        # Validate the newly packaged CinemaDNG 1.4 sequence
        st_val, val = self._json(
            "POST",
            "/api/post-bridge/cdng-validate",
            {"seq_dir": str(clip_dir), "expected_frames": 3, "check_pixels": True},
            headers={"X-Hub-Token": self.token},
        )
        self.assertEqual(st_val, 200, msg=val)
        self.assertTrue(val["ok"])
        self.assertEqual(val["frame_count"], 3)
        self.assertEqual(val["resolution"], "64x48")
        self.assertTrue(val["tc_continuous"])
        self.assertTrue(val["sidecar_valid"])
        self.assertEqual(val["errors"], [])
        self.assertNotIn(self._tmpdir.name, json.dumps(val))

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
            self.assertEqual(data["version"], "v32.0")
            self.assertEqual(len(data["recipes"]), 17)

        auth = {"X-Hub-Token": self.token}
        for ep in ("/api/lut-lab/generate", "/api/luts/generate"):
            st_u, _ = self._json("POST", ep, {"recipe": "open_filmic_rolloff", "size": 17})
            self.assertEqual(st_u, 401, msg=ep)
            st, gen = self._json(
                "POST",
                ep,
                {"recipe": "open_filmic_rolloff", "size": 17, "contrast": 0.1, "saturation": 1.05, "pivot": 0.05},
                headers=auth,
            )
            self.assertEqual(st, 200)
            self.assertTrue(gen["valid"])
            self.assertEqual(gen["inspection"]["grid_size"], 17)
            self.assertIn("LUT_3D_SIZE 17", gen["cube_text"])

        # Wave 28: 65^3 mastering cube + 17^3 preview-grid
        st65, gen65 = self._json("POST", "/api/luts/generate", {"recipe": "slog3_to_rec709_cst", "size": 65}, headers=auth)
        self.assertEqual(st65, 200)
        self.assertEqual(gen65["inspection"]["grid_size"], 65)
        self.assertFalse(gen65["inspection"]["ipsx_compatible"])

        st_pg, pg = self._json("POST", "/api/luts/preview-grid", {"recipe": "kodak_2383_neutral_print"}, headers=auth)
        self.assertEqual(st_pg, 200)
        self.assertTrue(pg["valid"])
        self.assertEqual(len(pg["grid_q16"]), 17 * 17 * 17 * 3)

        st_bad, bad = self._json("POST", "/api/luts/generate", {"recipe": "kodak_2383_d65", "size": 99}, headers=auth)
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
            self.assertEqual(pdata["app_version"], "47.0")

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

    def test_wave31_look_forge_fcpxml_and_thermal_chart_endpoints(self) -> None:
        import xml.etree.ElementTree as ET

        # 1. Cinema Look Forge compile (33^3 .cube + SHA-256 + 48,128 B IPSX)
        st_org, _ = self._json(
            "POST",
            "/api/luts/forge-compile",
            {"base_recipe": "kodak_2383_d65"},
            headers={"Origin": "https://evil.example"},
        )
        self.assertEqual(st_org, 403)

        st_fc_u, _ = self._json("POST", "/api/luts/forge-compile", {"base_recipe": "open_filmic_rolloff"})
        self.assertEqual(st_fc_u, 401)
        st_fc, fc = self._json(
            "POST",
            "/api/luts/forge-compile",
            {
                "base_recipe": "open_filmic_rolloff",
                "title": "W31 Studio Warm",
                "exposure_ev": 0.25,
                "contrast": 1.15,
                "saturation": 1.10,
                "warmth": 15,
                "tint": -4,
                "filmic_rolloff": 50,
                "print_density": 45,
            },
            headers={"X-Hub-Token": self.token},
        )
        self.assertEqual(st_fc, 200)
        self.assertTrue(fc["valid"])
        self.assertEqual(fc["version"], "v31.0")
        self.assertEqual(fc["size"], 33)
        self.assertEqual(fc["ipsx_bytes"], 48128)
        self.assertEqual(len(fc["sha256"]), 64)
        self.assertIn("LUT_3D_SIZE 33", fc["cube_text"])

        # 2. Cinema Look Forge push (strict CSRF + loopback Origin + slot 1..16)
        st_fp_unauth, _ = self._json("POST", "/api/luts/forge-push", {"slot": 3})
        self.assertEqual(st_fp_unauth, 401)
        st_fp_org, _ = self._json(
            "POST",
            "/api/luts/forge-push",
            {"slot": 3},
            headers={"X-Hub-Token": self.token, "Origin": "https://evil.example"},
        )
        self.assertEqual(st_fp_org, 403)
        for bad_slot in (0, 17, -1, True, "3"):
            st_bs, _ = self._json(
                "POST",
                "/api/luts/forge-push",
                {"base_recipe": "slog3_to_rec709_cst", "slot": bad_slot},
                headers={"X-Hub-Token": self.token},
            )
            self.assertEqual(st_bs, 400)

        st_fp_ok, fp_job = self._json(
            "POST",
            "/api/luts/forge-push",
            {
                "base_recipe": "kodak_2383_neutral_print",
                "title": "ForgePushSlot05",
                "slot": 5,
                "contrast": 1.12,
                "warmth": 12,
                "print_density": 50,
                "usb_send": False,
            },
            headers={"X-Hub-Token": self.token},
        )
        self.assertEqual(st_fp_ok, 202)
        self.assertEqual(fp_job["slot"], 5)
        self.assertEqual(fp_job["ipsx_bytes"], 48128)
        self.assertEqual(fp_job["nand_writes"], 0)
        self.assertEqual(len(fp_job["forge_sha256"]), 64)
        snap = self._wait_job(fp_job["job_id"])
        self.assertEqual(snap["status"], "succeeded")

        # 3. Post Bridge Apple .fcpxml v1.10 export via demo & POST export
        st_fcp, fcp_demo = self._json("GET", "/api/post-bridge/demo?format=fcpxml")
        self.assertEqual(st_fcp, 200)
        self.assertTrue(fcp_demo["valid"])
        self.assertTrue(fcp_demo["filename"].endswith(".fcpxml"))
        root = ET.fromstring(fcp_demo["content"])
        self.assertEqual(root.tag, "fcpxml")
        self.assertEqual(root.attrib.get("version"), "1.10")
        self.assertGreaterEqual(len(root.findall(".//asset-clip")), 2)
        self.assertGreaterEqual(len(root.findall(".//marker")), 2)

        # 4. Doctor Thermal Black-Box SVG Chart API (demo + CSV + SD path + traversal/symlink rejection)
        st_td, td = self._json("GET", "/api/doctor/thermal-demo")
        self.assertEqual(st_td, 200)
        self.assertTrue(td["valid"])
        self.assertGreater(td["summary"]["peak_temp_c"], 48.0)
        self.assertGreaterEqual(td["summary"]["shield_triggers"], 1)
        self.assertGreater(td["summary"]["battery_drop_mv"], 100)
        self.assertGreater(td["summary"]["duration_min"], 10.0)
        self.assertGreaterEqual(len(td["series"]), 10)

        # POST /api/doctor/thermal-chart requires CSRF & loopback Origin
        st_tc_unauth, _ = self._json("POST", "/api/doctor/thermal-chart", {"csv_text": "elapsed_s,temp_c\n0,38.0\n"})
        self.assertEqual(st_tc_unauth, 401)
        st_tc_org, _ = self._json(
            "POST",
            "/api/doctor/thermal-chart",
            {"csv_text": "elapsed_s,temp_c\n0,38.0\n"},
            headers={"X-Hub-Token": self.token, "Origin": "https://evil.example"},
        )
        self.assertEqual(st_tc_org, 403)

        # Path traversal rejected with 400
        st_trav, _ = self._json(
            "POST",
            "/api/doctor/thermal-chart",
            {"sd_path": "../../etc/passwd"},
            headers={"X-Hub-Token": self.token},
        )
        self.assertEqual(st_trav, 400)

        # Valid SD root /PRIVATE/CINEMALAB/THERMAL_LOG.CSV parsed cleanly with 0 PII
        sd_root = Path(self._tmpdir.name) / "thermal_sd"
        cl_dir = sd_root / "PRIVATE" / "CINEMALAB"
        cl_dir.mkdir(parents=True)
        sample_csv = (
            "elapsed_s,temp_c,trend_dc_min,batt_mv,batt_pct,sd_free_mb,est_rec_min,roll_deg10,pitch_deg10,shield_active\n"
            "0,38.0,1,8100,95,120000,90.0,0,-5,0\n"
            "60,44.2,62,7980,90,118000,88.0,2,-4,0\n"
            "120,48.5,43,7850,84,116000,86.0,1,-3,1\n"
            "180,45.0,-35,7760,80,114000,84.0,0,-2,0\n"
        )
        (cl_dir / "THERMAL_LOG.CSV").write_text(sample_csv, encoding="utf-8")
        st_sd, sd_res = self._json(
            "POST",
            "/api/doctor/thermal-chart",
            {"sd_path": str(sd_root)},
            headers={"X-Hub-Token": self.token},
        )
        self.assertEqual(st_sd, 200)
        self.assertTrue(sd_res["valid"])
        self.assertEqual(sd_res["source"], "THERMAL_LOG.CSV")
        self.assertAlmostEqual(sd_res["summary"]["peak_temp_c"], 48.5, places=1)
        self.assertEqual(sd_res["summary"]["shield_triggers"], 1)
        self.assertEqual(sd_res["summary"]["battery_drop_mv"], 340)
        self.assertAlmostEqual(sd_res["summary"]["duration_min"], 3.0, places=2)
        dumped_sd = json.dumps(sd_res)
        self.assertNotIn(str(sd_root), dumped_sd)
        self.assertNotIn("C:\\" + "Users\\", dumped_sd)
        self.assertNotIn("/Users" + "/", dumped_sd)

        # Symlinked THERMAL_LOG.CSV rejected if OS permits creating symlinks
        outside_csv = Path(self._tmpdir.name) / "outside.csv"
        outside_csv.write_text(sample_csv, encoding="utf-8")
        sym_sd = Path(self._tmpdir.name) / "sym_sd"
        (sym_sd / "PRIVATE" / "CINEMALAB").mkdir(parents=True)
        sym_target = sym_sd / "PRIVATE" / "CINEMALAB" / "THERMAL_LOG.CSV"
        try:
            sym_target.symlink_to(outside_csv)
            symlink_created = True
        except OSError:
            symlink_created = False
        if symlink_created:
            st_sym, _ = self._json(
                "POST",
                "/api/doctor/thermal-chart",
                {"sd_path": str(sym_sd)},
                headers={"X-Hub-Token": self.token},
            )
            self.assertEqual(st_sym, 400)

        # 5. Wave 31 Track 5 Language Unlock (--unlock-lang & --force-english) conflict & CLI validation
        st_fe, fe_plan = self._json(
            "POST",
            "/api/plan",
            {"mode": "multi", "ff60_engine": "gate2g", "wake_heal": True, "force_english": True},
            headers={"X-Hub-Token": self.token},
        )
        self.assertEqual(st_fe, 200)
        self.assertTrue(fe_plan["valid"])
        self.assertEqual(fe_plan["total_steps"], 74)
        self.assertIn("--force-english", fe_plan["command"]["argv"])
        self.assertIn("lang_force_en_c2_v1", [s["design"] for s in fe_plan["steps"]])

        st_ul, ul_plan = self._json(
            "POST",
            "/api/plan",
            {"mode": "menus-only", "ff60_engine": "stock_s35", "wake_heal": False, "unlock_lang": True},
            headers={"X-Hub-Token": self.token},
        )
        self.assertEqual(st_ul, 200)
        self.assertTrue(ul_plan["valid"])
        self.assertIn("--unlock-lang", ul_plan["command"]["argv"])
        self.assertIn("lang_unlock_c2_v1", [s["design"] for s in ul_plan["steps"]])

        # Mutual exclusivity guard: --unlock-lang + --force-english together rejected
        st_both, both_plan = self._json(
            "POST",
            "/api/plan",
            {"mode": "multi", "ff60_engine": "gate2g", "wake_heal": True, "unlock_lang": True, "force_english": True},
            headers={"X-Hub-Token": self.token},
        )
        self.assertEqual(st_both, 400)
        self.assertFalse(both_plan["valid"])


    def test_wave32_sq240p_still_to_lut_wratten_and_prod_vfx_endpoints(self) -> None:
        import ast
        import base64

        # 1. Wave 32 --lab-sq240p plan (NTSC & PAL + Lab Wake-Heal + Proxy=Off warning)
        for is_pal in (False, True):
            st_sq, p_sq = self._json(
                "POST",
                "/api/plan",
                {"mode": "menus-only", "pal": is_pal, "ff60_engine": "sq240p", "wake_heal": True},
                headers={"X-Hub-Token": self.token},
            )
            self.assertEqual(st_sq, 200)
            self.assertEqual(p_sq["total_steps"], 67)
            designs = [s["design"] for s in p_sq["steps"]]
            self.assertIn("sq240p_cp_c2_v1", designs)
            self.assertIn("sq240p_file_c2_v1", designs)
            self.assertIn("sq240p_menu_c2_v1", designs)
            self.assertLess(designs.index("sq240p_menu_c2_v1"), designs.index("cinema_lab_label_c2_v1"))
            self.assertIn("cp_wake_heal_lab_c2_v1", designs)
            self.assertIn("hw_cinema_ctrl_c2_v1", designs)
            self.assertIn("vertical_ntsc_c2_v1", designs)
            self.assertIn("proxy_autogate_c2_v1", designs)
            # Guardrail #5: vertical_ntsc strictly after sleeper_pack & big6_pro
            self.assertGreater(designs.index("vertical_ntsc_c2_v1"), designs.index("sleeper_pack_c2_v1"))
            self.assertGreater(designs.index("vertical_ntsc_c2_v1"), designs.index("big6_pro_c2_v1"))
            self.assertIn("--lab-sq240p", p_sq["command"]["argv"])
            self.assertTrue(any(h["id"] == "proxy_autogate_active" for h in p_sq["preflight_hints"]))

        # 2. Wave 32 6 Wratten B&W / Zone System / RAW Headroom presets
        for rid in ("mono_25a_red", "mono_21_orange", "mono_8_yellow", "mono_11_green", "zone_system_ix", "raw_headroom"):
            st_w, w_gen = self._json("POST", "/api/lut-lab/generate", {"recipe": rid, "size": 17}, headers={"X-Hub-Token": self.token})
            self.assertEqual(st_w, 200, msg=rid)
            self.assertTrue(w_gen["valid"], msg=rid)
            self.assertIn("LUT_3D_SIZE 17", w_gen["cube_text"])

        # 3. Wave 32 POST /api/still-to-lut (auth + origin + real PNG -> 33^3 .cube + 48,128 B IPSX)
        demo_png = M.render_simulated_osd_png(64, 48)
        img_b64 = base64.b64encode(demo_png).decode("ascii")
        st_u, _ = self._json("POST", "/api/still-to-lut", {"image_b64": img_b64})
        self.assertEqual(st_u, 401)
        st_o, _ = self._json(
            "POST",
            "/api/still-to-lut",
            {"image_b64": img_b64},
            headers={"X-Hub-Token": self.token, "Origin": "https://evil.example"},
        )
        self.assertEqual(st_o, 403)

        st_cl, cl = self._json(
            "POST",
            "/api/still-to-lut",
            {"image_b64": img_b64, "title": "BladeNight33", "size": 33, "strength": 0.80, "skin_protect": 0.90},
            headers={"X-Hub-Token": self.token},
        )
        self.assertEqual(st_cl, 200, msg=cl)
        self.assertTrue(cl["valid"])
        self.assertEqual(cl["ipsx_bytes"], 48128)
        self.assertTrue(cl["ipsx_verified"])
        self.assertEqual(len(base64.b64decode(cl["ipsx_b64"])), 48128)
        self.assertEqual(len(cl["palette"]["hex"]), 6)
        self.assertIn("LUT_3D_SIZE 33", cl["cube_text"])

        # 4. Wave 32 POST /api/post/production-report (auth + traversal + HTML/ALE/CSV 0-CDN 0-PII)
        st_ru, _ = self._json("POST", "/api/post/production-report", {"demo": True})
        self.assertEqual(st_ru, 401)
        st_rt, _ = self._json(
            "POST",
            "/api/post/production-report",
            {"sd_path": "../../etc/passwd"},
            headers={"X-Hub-Token": self.token},
        )
        self.assertEqual(st_rt, 400)
        st_rep, rep = self._json(
            "POST",
            "/api/post/production-report",
            {"demo": True, "format": "all", "title": "W32_TEST_SHOOT"},
            headers={"X-Hub-Token": self.token},
        )
        self.assertEqual(st_rep, 200, msg=rep)
        self.assertTrue(rep["valid"])
        self.assertTrue(rep["privacy_redacted"])
        html_rep = rep["exports"]["html"]["content"]
        self.assertIn("<svg", html_rep)
        self.assertNotIn("https://", html_rep)
        self.assertIn("FIELD_DELIM", rep["exports"]["ale"]["content"])
        self.assertIn("Clip", rep["exports"]["csv"]["content"])

        # 5. Wave 32 POST /api/post/vfx-export (auth + Nuke .chan + ast.parse-valid Blender 4.x .py)
        st_vu, _ = self._json("POST", "/api/post/vfx-export", {"demo": True})
        self.assertEqual(st_vu, 401)
        st_vfx, vfx = self._json(
            "POST",
            "/api/post/vfx-export",
            {"demo": True, "format": "all"},
            headers={"X-Hub-Token": self.token},
        )
        self.assertEqual(st_vfx, 200, msg=vfx)
        self.assertTrue(vfx["valid"])
        self.assertGreaterEqual(vfx["track_count"], 2)
        c1 = vfx["tracks"]["C0001"]
        self.assertAlmostEqual(c1["sensor_width_mm"], 35.6, places=1)
        self.assertAlmostEqual(c1["sensor_height_mm"], 23.8, places=1)
        self.assertIn("\t", c1["chan_content"])
        ast.parse(c1["blender_content"])
        self.assertIn("35.6000", c1["blender_content"])

    def test_wave34_catalog_highlights_and_quick_picks(self) -> None:
        st, presets = self._json("GET", "/api/presets")
        self.assertEqual(st, 200)
        self.assertEqual(presets["app_version"], "47.0")

        # Plain-English experience highlights (zero hex VAs or register codes)
        highlights = presets.get("experience_highlights")
        self.assertIsInstance(highlights, list)
        self.assertEqual(len(highlights), 4)
        for h in highlights:
            combined = f"{h['title']} {h['detail']}"
            self.assertNotIn("0x", combined)
            self.assertNotIn("L19", combined)
            self.assertNotIn("L37", combined)

        # Every module provides a clean plain_summary free of hex VAs & cave jargon
        self.assertEqual(len(presets["modules"]), 56)
        for mod in presets["modules"]:
            ps = mod.get("plain_summary", "")
            self.assertTrue(ps, msg=mod["key"])
            self.assertIsNone(re.search(r"\b0x[0-9a-fA-F]+\b", ps), msg=mod["key"])
            self.assertNotIn("cave", ps.lower(), msg=mod["key"])

        # All 4 modular 2-click quick picks validate cleanly in BOTH NTSC & PAL using existing flags
        qps = presets.get("custom_quick_picks")
        self.assertIsInstance(qps, list)
        self.assertEqual([q["id"] for q in qps], ["ff60p_minimal", "ff60p_wake_heal", "allfps_og", "menus_tools_only"])
        for qp in qps:
            for pal in (False, True):
                body = dict(qp["config"])
                body["pal"] = pal
                if pal and body.get("mode") == "multi" and body.get("wake_heal"):
                    body["ff60_engine"] = "gate1"
                st_p, plan = self._json("POST", "/api/plan", body, headers={"X-Hub-Token": self.token})
                self.assertEqual(st_p, 200, msg=f"{qp['id']} pal={pal}: {plan}")
                self.assertTrue(plan["valid"])
                self.assertEqual(plan["nand_bytes"], 0)
                self.assertNotIn("ff60p-only", plan["command"]["argv"])
                if qp["id"] == "ff60p_minimal":
                    self.assertEqual(plan["total_steps"], 7)
                    designs = [s["design"] for s in plan["steps"]]
                    self.assertIn("ff60p_2f_8lane_c2_v1", designs)
                    self.assertIn("ff60p_menu_c2_v1", designs)
                    self.assertIn("proxy_autogate_c2_v1", designs)
                elif qp["id"] == "ff60p_wake_heal":
                    self.assertTrue(plan["wake_heal"]["active"])
                    self.assertEqual(plan["total_steps"], 26)

    def test_wave35_optin_bt_a2dp_and_58k_50p_plans_and_guards(self) -> None:
        auth = {"X-Hub-Token": self.token}
        # Default Flagship is 71 steps (Gate 2G + Wake-Heal + Wave 43 rec_mag + Wave 45.3 auto_eshutter) with Frontier opt-ins OFF
        st_base, base = self._json("POST", "/api/plan", {"mode": "multi", "ff60_engine": "gate2g", "wake_heal": True}, headers=auth)
        self.assertEqual(st_base, 200)
        base_designs = [s["design"] for s in base["steps"]]
        self.assertEqual(base["total_steps"], 73)
        self.assertIn("auto_eshutter_c2_v1", base_designs)
        self.assertIn("rec_mag_c2_v1", base_designs)
        self.assertNotIn("bt_a2dp_mon_c2_v1", base_designs)
        self.assertNotIn("og58k_50p_cp_c2_v1", base_designs)

        # Opt-in --bt-a2dp (+2 standalone: shared avcam_bt_audio_c2_v1 + bt_a2dp_mon_c2_v1, Wake-Heal safe)
        st_bt, plan_bt = self._json(
            "POST",
            "/api/plan",
            {"mode": "multi", "ff60_engine": "gate2g", "wake_heal": True, "bt_a2dp": True},
            headers=auth,
        )
        self.assertEqual(st_bt, 200, msg=plan_bt)
        self.assertTrue(plan_bt["wake_heal"]["active"])
        self.assertEqual(plan_bt["total_steps"], 75)
        bt_designs = [s["design"] for s in plan_bt["steps"]]
        self.assertEqual(bt_designs.count("avcam_bt_audio_c2_v1"), 1)
        self.assertIn("bt_a2dp_mon_c2_v1", bt_designs)
        self.assertIn("--bt-a2dp", plan_bt["command"]["argv"])

        # Shared avcam_bt_audio_c2_v1 deduplicates ONCE across --bt-mic + --bt-earbud-mic + --bt-a2dp (71 + 4 = 75)
        st_bt3, plan_bt3 = self._json(
            "POST",
            "/api/plan",
            {"mode": "multi", "ff60_engine": "gate2g", "wake_heal": True, "bt_mic": True, "bt_earbud_mic": True, "bt_a2dp": True},
            headers=auth,
        )
        self.assertEqual(st_bt3, 200, msg=plan_bt3)
        self.assertEqual(plan_bt3["total_steps"], 77)
        bt3_designs = [s["design"] for s in plan_bt3["steps"]]
        self.assertEqual(bt3_designs.count("avcam_bt_audio_c2_v1"), 1)
        self.assertIn("bt_mic_c2_v1", bt3_designs)
        self.assertIn("bt_earbud_mic_c2_v1", bt3_designs)
        self.assertIn("bt_a2dp_mon_c2_v1", bt3_designs)

        st_bt_bad, _ = self._json("POST", "/api/plan", {"mode": "shutter-only", "bt_a2dp": True}, headers=auth)
        self.assertEqual(st_bt_bad, 400)

        # Opt-in --lab-58k-50p (PAL + menus-only + DMM + play57proxy + Universal Lab Wake-Heal = 66 steps; refused in NTSC or multi)
        st_58k_ntsc, err_58k_ntsc = self._json(
            "POST",
            "/api/plan",
            {"mode": "menus-only", "pal": False, "ff60_engine": "og58k_50p", "wake_heal": False},
            headers=auth,
        )
        self.assertEqual(st_58k_ntsc, 400, msg=err_58k_ntsc)

        st_58k, plan_58k = self._json(
            "POST",
            "/api/plan",
            {"mode": "menus-only", "pal": True, "ff60_engine": "og58k_50p", "wake_heal": True},
            headers=auth,
        )
        self.assertEqual(st_58k, 200, msg=plan_58k)
        self.assertTrue(plan_58k["wake_heal"]["active"])
        self.assertTrue(plan_58k["wake_heal"]["is_lab_wake_heal"])
        self.assertEqual(plan_58k["total_steps"], 68)
        designs_58k = [s["design"] for s in plan_58k["steps"]]
        self.assertIn("dmmwb4688_c2_v1", designs_58k)
        self.assertIn("og58k_50p_cp_c2_v1", designs_58k)
        self.assertIn("og58k_50p_file_c2_v1", designs_58k)
        self.assertIn("play57proxy_c2_v2", designs_58k)
        self.assertIn("cp_wake_heal_lab_c2_v1", designs_58k)
        self.assertIn("--lab-58k-50p", plan_58k["command"]["argv"])
        self.assertIn("--pal", plan_58k["command"]["argv"])

        st_58k_bad, _ = self._json("POST", "/api/plan", {"mode": "multi", "pal": True, "ff60_engine": "og58k_50p", "wake_heal": False}, headers=auth)
        self.assertEqual(st_58k_bad, 400)

        # Wave 36-43 frontier opt-ins: MAX Frontier Opt-In = 88 steps (Wake-Heal ON) & all rejected in shutter-only
        frontier_flags = [
            ("bt_earbud_mic", "--bt-earbud-mic", "bt_earbud_mic_c2_v1"),
            ("field_triggers", "--field-triggers", "field_triggers_c2_v1"),
            ("vintage_lens", "--vintage-lens", "vintage_lens_c2_v1"),
            ("wifi_gallery", "--wifi-gallery", "wifi_gallery_c2_v1"),
            ("apple_live_photo", "--apple-live-photo", "apple_live_photo_c2_v1"),
            ("face_af_burst", "--face-af-burst", "face_af_burst_c2_v1"),
            ("melanin_lab", "--melanin-lab", "melanin_tone_c2_v1"),
            ("af_pro", "--af-pro", "af_pro_tune_c2_v1"),
            ("usb_mic", "--usb-mic", "usb_audio_mic_c2_v1"),
            ("qr_labs", "--qr-labs", "qr_labs_c2_v1"),
            ("srt_monitor", "--srt-monitor", "srt_stream_c2_v1"),
            ("anamorphic_ibis", "--anamorphic-ibis", "anamorphic_ibis_c2_v1"),
            ("tc_jamsync", "--tc-jamsync", "tc_jamsync_c2_v1"),
            ("freed_vp", "--freed-vp", "freed_vp_c2_v1"),
            ("midi_fiz", "--midi-fiz", "midi_fiz_c2_v1"),
            ("instax_print", "--instax-print", "instax_print_c2_v1"),
        ]
        for key, _flag, design in frontier_flags:
            self.assertNotIn(design, base_designs)
            st_sh, _ = self._json("POST", "/api/plan", {"mode": "shutter-only", key: True}, headers=auth)
            self.assertEqual(st_sh, 400, msg=key)

        # Opt-in --usb-mic or --tc-jamsync alone queues shared avcam_bt_audio_c2_v1 once (+2 -> 73 steps w/ Wake-Heal)
        for audio_key, audio_design in (("usb_mic", "usb_audio_mic_c2_v1"), ("tc_jamsync", "tc_jamsync_c2_v1")):
            st_umic, plan_umic = self._json(
                "POST",
                "/api/plan",
                {"mode": "multi", "ff60_engine": "gate2g", "wake_heal": True, audio_key: True},
                headers=auth,
            )
            self.assertEqual(st_umic, 200, msg=plan_umic)
            self.assertEqual(plan_umic["total_steps"], 75, msg=audio_key)
            umic_designs = [s["design"] for s in plan_umic["steps"]]
            self.assertEqual(umic_designs.count("avcam_bt_audio_c2_v1"), 1, msg=audio_key)
            self.assertIn(audio_design, umic_designs, msg=audio_key)

        # Opt-in --freed-vp and --midi-fiz add +1 step each standalone (71 -> 72)
        for w43_key, w43_design in (("freed_vp", "freed_vp_c2_v1"), ("midi_fiz", "midi_fiz_c2_v1"), ("instax_print", "instax_print_c2_v1")):
            st_w43, plan_w43 = self._json(
                "POST",
                "/api/plan",
                {"mode": "multi", "ff60_engine": "gate2g", "wake_heal": True, w43_key: True},
                headers=auth,
            )
            self.assertEqual(st_w43, 200, msg=plan_w43)
            self.assertEqual(plan_w43["total_steps"], 74, msg=w43_key)
            self.assertIn(w43_design, [s["design"] for s in plan_w43["steps"]], msg=w43_key)

        st_max, plan_max = self._json(
            "POST",
            "/api/plan",
            {
                "mode": "multi",
                "ff60_engine": "gate2g",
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
            },
            headers=auth,
        )
        self.assertEqual(st_max, 200, msg=plan_max)
        self.assertEqual(plan_max["total_steps"], 92)
        max_designs = [s["design"] for s in plan_max["steps"]]
        self.assertEqual(max_designs.count("avcam_bt_audio_c2_v1"), 1)
        for _key, flag, design in frontier_flags:
            self.assertIn(design, max_designs)
            self.assertIn(flag, plan_max["command"]["argv"])

        # Wave 46 Rolling Shutter Suite: --lab-lowrs, --rs-gyro, and stacked --lab-lowrs --rs-gyro
        # 1. --lab-lowrs on menus-only (NTSC & PAL) with Lab Wake-Heal (60 steps) and without (59 steps); refused on multi
        for is_pal in (False, True):
            st_lrs, plan_lrs = self._json(
                "POST",
                "/api/plan",
                {"mode": "menus-only", "pal": is_pal, "ff60_engine": "lowrs", "wake_heal": True},
                headers=auth,
            )
            self.assertEqual(st_lrs, 200, msg=plan_lrs)
            self.assertTrue(plan_lrs["wake_heal"]["active"])
            self.assertTrue(plan_lrs["wake_heal"]["is_lab_wake_heal"])
            self.assertEqual(plan_lrs["total_steps"], 62)
            lrs_designs = [s["design"] for s in plan_lrs["steps"]]
            self.assertIn("low_rs_cp_c2_v1", lrs_designs)
            self.assertEqual(lrs_designs.count("rs_lab_menu_c2_v1"), 1)
            self.assertIn("cp_wake_heal_lab_c2_v1", lrs_designs)
            self.assertNotIn("dmmwb4688_c2_v1", lrs_designs)
            self.assertNotIn("ff60p_menu_c2_v1", lrs_designs)
            self.assertNotIn("ff60p_base_c2_v1", lrs_designs)
            self.assertIn("--lab-lowrs", plan_lrs["command"]["argv"])

        st_lrs_nowh, plan_lrs_nowh = self._json(
            "POST",
            "/api/plan",
            {"mode": "menus-only", "pal": False, "ff60_engine": "lowrs", "wake_heal": False},
            headers=auth,
        )
        self.assertEqual(st_lrs_nowh, 200, msg=plan_lrs_nowh)
        self.assertEqual(plan_lrs_nowh["total_steps"], 61)
        self.assertIn("--no-wake-heal", plan_lrs_nowh["command"]["argv"])

        st_lrs_bad, _ = self._json(
            "POST",
            "/api/plan",
            {"mode": "multi", "pal": False, "ff60_engine": "lowrs", "wake_heal": False},
            headers=auth,
        )
        self.assertEqual(st_lrs_bad, 400)

        # 2. --rs-gyro on Flagship NTSC (71 -> 73 steps) and PAL, and refused on shutter-only
        st_rsg, plan_rsg = self._json(
            "POST",
            "/api/plan",
            {"mode": "multi", "pal": False, "ff60_engine": "gate2g", "wake_heal": True, "rs_gyro": True},
            headers=auth,
        )
        self.assertEqual(st_rsg, 200, msg=plan_rsg)
        self.assertEqual(plan_rsg["total_steps"], 75)
        rsg_designs = [s["design"] for s in plan_rsg["steps"]]
        self.assertIn("rs_gyro_rtmd_cp_c2_v1", rsg_designs)
        self.assertEqual(rsg_designs.count("rs_lab_menu_c2_v1"), 1)
        self.assertIn("cp_wake_heal_c2_v1", rsg_designs)
        self.assertIn("--rs-gyro", plan_rsg["command"]["argv"])

        st_rsg_pal, plan_rsg_pal = self._json(
            "POST",
            "/api/plan",
            {"mode": "multi", "pal": True, "ff60_engine": "gate1", "wake_heal": True, "rs_gyro": True},
            headers=auth,
        )
        self.assertEqual(st_rsg_pal, 200, msg=plan_rsg_pal)
        rsg_pal_designs = [s["design"] for s in plan_rsg_pal["steps"]]
        self.assertIn("rs_gyro_rtmd_cp_c2_v1", rsg_pal_designs)
        self.assertEqual(rsg_pal_designs.count("rs_lab_menu_c2_v1"), 1)
        self.assertIn("cp_wake_heal_pal_c2_v1", rsg_pal_designs)

        st_rsg_sh, _ = self._json("POST", "/api/plan", {"mode": "shutter-only", "rs_gyro": True}, headers=auth)
        self.assertEqual(st_rsg_sh, 400)

        # 3. Stacked --lab-lowrs + --rs-gyro on menus-only (61 steps; rs_lab_menu_c2_v1 deduplicated ONCE)
        st_stack, plan_stack = self._json(
            "POST",
            "/api/plan",
            {"mode": "menus-only", "pal": False, "ff60_engine": "lowrs", "wake_heal": True, "rs_gyro": True},
            headers=auth,
        )
        self.assertEqual(st_stack, 200, msg=plan_stack)
        self.assertEqual(plan_stack["total_steps"], 63)
        stack_designs = [s["design"] for s in plan_stack["steps"]]
        self.assertIn("low_rs_cp_c2_v1", stack_designs)
        self.assertIn("rs_gyro_rtmd_cp_c2_v1", stack_designs)
        self.assertEqual(stack_designs.count("rs_lab_menu_c2_v1"), 1)
        self.assertIn("cp_wake_heal_lab_c2_v1", stack_designs)
        self.assertNotIn("ff60p_menu_c2_v1", stack_designs)
        self.assertIn("--lab-lowrs", plan_stack["command"]["argv"])
        self.assertIn("--rs-gyro", plan_stack["command"]["argv"])

        # Wave 47 Direct External USB-C SSD Movie Recording (--usb-ssd): standalone, Flagship NTSC/PAL, stacked w/ Low-RS + RS-Gyro, refused on shutter-only
        st_ssd_ntsc, plan_ssd_ntsc = self._json(
            "POST",
            "/api/plan",
            {"mode": "multi", "pal": False, "ff60_engine": "gate2g", "wake_heal": True, "usb_ssd": True},
            headers=auth,
        )
        self.assertEqual(st_ssd_ntsc, 200, msg=plan_ssd_ntsc)
        self.assertEqual(plan_ssd_ntsc["total_steps"], 74)
        ssd_ntsc_designs = [s["design"] for s in plan_ssd_ntsc["steps"]]
        self.assertEqual(ssd_ntsc_designs.count("usb_ssd_rec_c2_v1"), 1)
        self.assertIn("cp_wake_heal_c2_v1", ssd_ntsc_designs)
        self.assertIn("--usb-ssd", plan_ssd_ntsc["command"]["argv"])

        st_ssd_pal, plan_ssd_pal = self._json(
            "POST",
            "/api/plan",
            {"mode": "multi", "pal": True, "ff60_engine": "gate1", "wake_heal": True, "usb_ssd": True},
            headers=auth,
        )
        self.assertEqual(st_ssd_pal, 200, msg=plan_ssd_pal)
        self.assertEqual(plan_ssd_pal["total_steps"], 74)
        ssd_pal_designs = [s["design"] for s in plan_ssd_pal["steps"]]
        self.assertEqual(ssd_pal_designs.count("usb_ssd_rec_c2_v1"), 1)
        self.assertIn("cp_wake_heal_pal_c2_v1", ssd_pal_designs)
        self.assertIn("--usb-ssd", plan_ssd_pal["command"]["argv"])

        st_ssd_fg_stack, plan_ssd_fg_stack = self._json(
            "POST",
            "/api/plan",
            {"mode": "multi", "pal": False, "ff60_engine": "gate2g", "wake_heal": True, "rs_gyro": True, "usb_ssd": True},
            headers=auth,
        )
        self.assertEqual(st_ssd_fg_stack, 200, msg=plan_ssd_fg_stack)
        self.assertEqual(plan_ssd_fg_stack["total_steps"], 76)
        ssd_fg_designs = [s["design"] for s in plan_ssd_fg_stack["steps"]]
        self.assertIn("rs_gyro_rtmd_cp_c2_v1", ssd_fg_designs)
        self.assertEqual(ssd_fg_designs.count("rs_lab_menu_c2_v1"), 1)
        self.assertEqual(ssd_fg_designs.count("usb_ssd_rec_c2_v1"), 1)
        self.assertIn("--rs-gyro", plan_ssd_fg_stack["command"]["argv"])
        self.assertIn("--usb-ssd", plan_ssd_fg_stack["command"]["argv"])

        st_ssd_lrs_stack, plan_ssd_lrs_stack = self._json(
            "POST",
            "/api/plan",
            {"mode": "menus-only", "pal": False, "ff60_engine": "lowrs", "wake_heal": True, "rs_gyro": True, "usb_ssd": True},
            headers=auth,
        )
        self.assertEqual(st_ssd_lrs_stack, 200, msg=plan_ssd_lrs_stack)
        self.assertEqual(plan_ssd_lrs_stack["total_steps"], 64)
        ssd_lrs_designs = [s["design"] for s in plan_ssd_lrs_stack["steps"]]
        self.assertIn("low_rs_cp_c2_v1", ssd_lrs_designs)
        self.assertIn("rs_gyro_rtmd_cp_c2_v1", ssd_lrs_designs)
        self.assertEqual(ssd_lrs_designs.count("rs_lab_menu_c2_v1"), 1)
        self.assertEqual(ssd_lrs_designs.count("usb_ssd_rec_c2_v1"), 1)
        self.assertIn("cp_wake_heal_lab_c2_v1", ssd_lrs_designs)
        self.assertIn("--lab-lowrs", plan_ssd_lrs_stack["command"]["argv"])
        self.assertIn("--rs-gyro", plan_ssd_lrs_stack["command"]["argv"])
        self.assertIn("--usb-ssd", plan_ssd_lrs_stack["command"]["argv"])

        st_ssd_sh, _ = self._json("POST", "/api/plan", {"mode": "shutter-only", "usb_ssd": True}, headers=auth)
        self.assertEqual(st_ssd_sh, 400)

        # Wave 48/49: Opt-In --split-lut (Flagship NTSC/PAL, Low-RS+RS-Gyro+USB-SSD stack, refused on shutter-only) + tkhd_dsq ordering
        st_sl_ntsc, plan_sl_ntsc = self._json(
            "POST",
            "/api/plan",
            {"mode": "multi", "pal": False, "ff60_engine": "gate2g", "wake_heal": True, "rs_gyro": True, "usb_ssd": True, "split_lut": True},
            headers=auth,
        )
        self.assertEqual(st_sl_ntsc, 200, msg=plan_sl_ntsc)
        self.assertEqual(plan_sl_ntsc["total_steps"], 77)
        sl_designs = [s["design"] for s in plan_sl_ntsc["steps"]]
        self.assertEqual(sl_designs.count("split_lut_c2_v1"), 1)
        self.assertIn("tkhd_dsq_c2_v1", sl_designs)
        self.assertIn("flagship_sleepers_c2_v1", sl_designs)
        self.assertGreater(sl_designs.index("tkhd_dsq_c2_v1"), sl_designs.index("dsqmenu_c2_v2"))
        self.assertIn("--split-lut", plan_sl_ntsc["command"]["argv"])

        st_sl_sh, _ = self._json("POST", "/api/plan", {"mode": "shutter-only", "split_lut": True}, headers=auth)
        self.assertEqual(st_sl_sh, 400)

        # Wave 50: Opt-In --cache-rec & --step-crop (stacked with Flagship+RS-Gyro+USB-SSD+Split-LUT, refused on shutter-only)
        st_w50, plan_w50 = self._json(
            "POST",
            "/api/plan",
            {
                "mode": "multi",
                "pal": False,
                "ff60_engine": "gate2g",
                "wake_heal": True,
                "rs_gyro": True,
                "usb_ssd": True,
                "split_lut": True,
                "cache_rec": True,
                "step_crop": True,
            },
            headers=auth,
        )
        self.assertEqual(st_w50, 200, msg=plan_w50)
        self.assertEqual(plan_w50["total_steps"], 79)
        w50_designs = [s["design"] for s in plan_w50["steps"]]
        self.assertEqual(w50_designs.count("cache_rec_c2_v1"), 1)
        self.assertEqual(w50_designs.count("step_crop_c2_v1"), 1)
        self.assertIn("--cache-rec", plan_w50["command"]["argv"])
        self.assertIn("--step-crop", plan_w50["command"]["argv"])
        st_cr_sh, _ = self._json("POST", "/api/plan", {"mode": "shutter-only", "cache_rec": True}, headers=auth)
        self.assertEqual(st_cr_sh, 400)
        st_sc_sh, _ = self._json("POST", "/api/plan", {"mode": "shutter-only", "step_crop": True}, headers=auth)
        self.assertEqual(st_sc_sh, 400)

        # Ver. 2.01 5760x2400 12-bit PAL 50p silicon truth (zero pre-research 5760x3240 claims)
        for p in (HERE / "hub_model.py", HERE / "README.md", HERE / "static" / "index.html", HERE / "static" / "app.js"):
            txt = p.read_text(encoding="utf-8")
            self.assertNotIn("5760x3240", txt, msg=p.name)
            self.assertNotIn("5760×3240", txt, msg=p.name)

    def test_wave34_clean_media_organizer_endpoints_readonly_and_security(self) -> None:
        from unittest import mock

        # 1. Auth & cross-origin enforcement across primary and alias routes
        for ep in (
            "/api/post-bridge/media-organizer/preview",
            "/api/post/media-organizer/preview",
            "/api/post-bridge/media-organizer/organize",
            "/api/post/media-organizer/organize",
        ):
            st_u, _ = self._json("POST", ep, {"source_path": "SD"})
            self.assertEqual(st_u, 401, msg=ep)
            st_o, _ = self._json(
                "POST",
                ep,
                {"source_path": "SD"},
                headers={"X-Hub-Token": self.token, "Origin": "https://evil.example"},
            )
            self.assertEqual(st_o, 403, msg=ep)

        # 2. Path traversal, NUL, Windows UNC shares, and device prefix rejection (400 BEFORE any syscall)
        unc_and_bad_paths = (
            "../etc",
            "foo/../../bar",
            r"C:\tmp\..\secret",
            "bad\x00dir",
            r"\\127.0.0.1\c$\Windows",
            "//attacker.example/share",
            r"\\?\C:\Windows",
            r"\\.\PhysicalDrive0",
            r"\/attacker/share",
            r"/\attacker\share",
        )
        for bad_path in unc_and_bad_paths:
            st_b, d_b = self._json(
                "POST",
                "/api/post-bridge/media-organizer/preview",
                {"source_path": bad_path},
                headers={"X-Hub-Token": self.token},
            )
            self.assertEqual(st_b, 400, msg=f"source_path={bad_path!r}")
            self.assertFalse(d_b["ok"])

            st_bd, d_bd = self._json(
                "POST",
                "/api/post-bridge/media-organizer/organize",
                {"source_path": str(Path(self._tmpdir.name)), "dest_path": bad_path},
                headers={"X-Hub-Token": self.token},
            )
            self.assertEqual(st_bd, 400, msg=f"dest_path={bad_path!r}")
            self.assertFalse(d_bd["ok"])

        # Build synthetic Sony SD card tree
        sd_root = Path(self._tmpdir.name) / "SONY_SD"
        (sd_root / "DCIM" / "100MSDCF").mkdir(parents=True)
        (sd_root / "PRIVATE" / "M4ROOT" / "CLIP").mkdir(parents=True)
        (sd_root / "PRIVATE" / "M4ROOT" / "SUB").mkdir(parents=True)
        (sd_root / "PRIVATE" / "CINEMALAB").mkdir(parents=True)
        (sd_root / "AVF_INFO").mkdir(parents=True)

        src_files = {
            sd_root / "DCIM" / "100MSDCF" / "DSC00001.JPG": b"\xff\xd8\xff\xe0FAKE_JPEG_DATA_001",
            sd_root / "DCIM" / "100MSDCF" / "DSC00001.ARW": b"II*\x00FAKE_ARW_DATA_001",
            sd_root / "PRIVATE" / "M4ROOT" / "CLIP" / "C0001.MP4": b"\x00\x00\x00\x18ftypmp42VIDEO",
            sd_root / "PRIVATE" / "M4ROOT" / "CLIP" / "C0001M01.XML": b"<NonRealTimeMeta><Gyro/></NonRealTimeMeta>",
            sd_root / "PRIVATE" / "M4ROOT" / "SUB" / "C0001S03.MP4": b"\x00\x00\x00\x18ftypmp42PROXY",
            sd_root / "PRIVATE" / "CINEMALAB" / "C0001_SLATE.JSON": b'{"clip":"C0001","roll":1}',
            sd_root / "AVF_INFO" / "AVIN0001.INP": b"SONY_INDEX_IGNORED",
        }
        for fp, data in src_files.items():
            fp.write_bytes(data)

        def snapshot_tree(root: Path) -> dict[str, str]:
            out: dict[str, str] = {}
            for p in sorted(root.rglob("*")):
                if p.is_file():
                    out[p.relative_to(root).as_posix()] = hashlib.sha256(p.read_bytes()).hexdigest()
            return out

        before_snap = snapshot_tree(sd_root)

        # Reject unsafe modes ('move', 'symlink') and dest-inside-source / dest==source
        for bad_mode in ("move", "symlink", "delete"):
            st_m, _ = self._json(
                "POST",
                "/api/post-bridge/media-organizer/organize",
                {"source_path": str(sd_root), "dest_path": str(Path(self._tmpdir.name) / "OUT_BAD"), "mode": bad_mode},
                headers={"X-Hub-Token": self.token},
            )
            self.assertEqual(st_m, 400, msg=bad_mode)

        for overlap_dst in (sd_root, sd_root / "Organized", sd_root.parent):
            st_ov, d_ov = self._json(
                "POST",
                "/api/post-bridge/media-organizer/organize",
                {"source_path": str(sd_root), "dest_path": str(overlap_dst)},
                headers={"X-Hub-Token": self.token},
            )
            self.assertEqual(st_ov, 400, msg=str(overlap_dst))
            self.assertFalse(d_ov["ok"])
            self.assertNotIn(self._tmpdir.name, json.dumps(d_ov))

        # Symlink rejection guards (source AND existing destination subtree write-through escape)
        with mock.patch.object(Path, "is_symlink", return_value=True):
            st_sym, d_sym = self._json(
                "POST",
                "/api/post-bridge/media-organizer/preview",
                {"source_path": str(sd_root)},
                headers={"X-Hub-Token": self.token},
            )
            self.assertEqual(st_sym, 400)
            self.assertFalse(d_sym["ok"])

        # Existing destination containing a symlinked Photos/ or Videos/ subtree MUST be rejected (400)
        trap_dest = Path(self._tmpdir.name) / "TRAP_DEST"
        (trap_dest / "Photos" / "JPEG").mkdir(parents=True)
        (trap_dest / "Videos").mkdir(parents=True)
        trap_target = trap_dest / "Photos" / "JPEG"
        orig_is_symlink = Path.is_symlink

        trap_target_resolved = trap_target.resolve()

        def _fake_dest_subtree_symlink(self_path: Path) -> bool:
            if self_path == trap_target or self_path == trap_target_resolved:
                return True
            return orig_is_symlink(self_path)

        with mock.patch.object(Path, "is_symlink", _fake_dest_subtree_symlink):
            st_dtrap, d_dtrap = self._json(
                "POST",
                "/api/post-bridge/media-organizer/organize",
                {"source_path": str(sd_root), "dest_path": str(trap_dest)},
                headers={"X-Hub-Token": self.token},
            )
            self.assertEqual(st_dtrap, 400)
            self.assertFalse(d_dtrap["ok"])
            self.assertIn("symlink", d_dtrap.get("error", "").lower())

        # 3. Preview (strictly read-only, no dest_path needed, zero host paths leaked)
        st_prev, prev = self._json(
            "POST",
            "/api/post-bridge/media-organizer/preview",
            {"source_path": str(sd_root), "group_by_date": False, "verify_sha256": True},
            headers={"X-Hub-Token": self.token},
        )
        self.assertEqual(st_prev, 200, msg=prev)
        self.assertTrue(prev["valid"])
        self.assertTrue(prev["dry_run"])
        self.assertTrue(prev["source_read_only"])
        self.assertEqual(prev["source_label"], "SONY_SD")
        self.assertEqual(prev["scanned_files"], 6)
        self.assertEqual(prev["paired_xml_sidecars"], 1)
        self.assertEqual(prev["copied_files"], 0)
        prev_raw = json.dumps(prev)
        self.assertNotIn(self._tmpdir.name, prev_raw)
        self.assertNotIn("C:\\" + "Users\\", prev_raw)
        self.assertNotIn("/Users" + "/", prev_raw)

        # 4. Real Organize copy with SHA-256 verification + idempotency + source read-only invariance
        out_dir = Path(self._tmpdir.name) / "CLEAN_OUT"
        st_org, org = self._json(
            "POST",
            "/api/post-bridge/media-organizer/organize",
            {"source_path": str(sd_root), "dest_path": str(out_dir), "verify_sha256": True},
            headers={"X-Hub-Token": self.token},
        )
        self.assertEqual(st_org, 200, msg=org)
        self.assertTrue(org["valid"])
        self.assertTrue(org["ok"])
        self.assertFalse(org["dry_run"])
        self.assertTrue(org["source_read_only"])
        self.assertEqual(org["copied_files"], 6)
        self.assertEqual(org["skipped_duplicates"], 0)
        self.assertEqual(org["paired_xml_sidecars"], 1)
        self.assertNotIn(self._tmpdir.name, json.dumps(org))

        for rel_out in (
            "Photos/JPEG/DSC00001.JPG",
            "Photos/RAW/DSC00001.ARW",
            "Videos/C0001.MP4",
            "Videos/C0001M01.XML",
            "Videos/Proxies/C0001S03.MP4",
            "Slate_Logs/C0001_SLATE.JSON",
        ):
            self.assertTrue((out_dir / rel_out).is_file(), msg=f"Missing organized output {rel_out}")

        # Re-run organize: idempotent duplicate skip
        st_org2, org2 = self._json(
            "POST",
            "/api/post-bridge/media-organizer/organize",
            {"source_path": str(sd_root), "dest_path": str(out_dir), "verify_sha256": True},
            headers={"X-Hub-Token": self.token},
        )
        self.assertEqual(st_org2, 200)
        self.assertEqual(org2["copied_files"], 0)
        self.assertEqual(org2["skipped_duplicates"], 6)

        # Verify source SD card stayed 100% untouched byte-for-byte
        self.assertEqual(snapshot_tree(sd_root), before_snap)

    def test_wave34_sooc_recipe_studio_endpoints_and_security(self) -> None:
        import base64

        # 1. GET catalog returns all 12 Beat-Fuji + Melanin SOOC recipes with swatches & 0 NAND/NVRAM
        for ep in ("/api/lut-lab/sooc-recipes", "/api/luts/sooc-recipes"):
            st, cat = self._json("GET", ep)
            self.assertEqual(st, 200, msg=ep)
            self.assertTrue(cat["valid"])
            self.assertEqual(cat["recipe_count"], 12)
            self.assertEqual(len(cat["recipes"]), 12)
            self.assertEqual(cat["nand_writes"], 0)
            self.assertEqual(cat["nvram_writes"], 0)
            for rec in cat["recipes"]:
                self.assertEqual(len(rec["swatches"]), 4)
                self.assertIn("optical_mist", rec)
                self.assertIn("color_chrome", rec)

        # 2. Auth & origin enforcement on compile and push
        for ep in (
            "/api/lut-lab/sooc-recipes/compile",
            "/api/luts/sooc-recipes/compile",
            "/api/lut-lab/sooc-recipes/push",
            "/api/luts/sooc-recipes/push",
        ):
            st_u, _ = self._json("POST", ep, {"recipe_id": "classic_cuban_neg"})
            self.assertEqual(st_u, 401, msg=ep)
            st_o, _ = self._json(
                "POST",
                ep,
                {"recipe_id": "classic_cuban_neg"},
                headers={"X-Hub-Token": self.token, "Origin": "https://evil.example"},
            )
            self.assertEqual(st_o, 403, msg=ep)

        # 3. Validation guards on compile (unknown recipe, bad size, bad override bounds)
        for bad_body in (
            {"recipe_id": "../etc/passwd"},
            {"recipe_id": "unknown_recipe"},
            {"recipe_id": "classic_cuban_neg", "size": 65},
            {"recipe_id": "classic_cuban_neg", "size": True},
            {"recipe_id": "classic_cuban_neg", "overrides": {"stock_grain_level": 99}},
        ):
            st_bad, d_bad = self._json(
                "POST",
                "/api/lut-lab/sooc-recipes/compile",
                bad_body,
                headers={"X-Hub-Token": self.token},
            )
            self.assertEqual(st_bad, 400, msg=str(bad_body))
            self.assertFalse(d_bad["valid"])

        # 4. Valid 33^3 .cube + 48,128 B IPSX compile
        st_c, comp = self._json(
            "POST",
            "/api/lut-lab/sooc-recipes/compile",
            {"recipe_id": "classic_cuban_neg", "size": 33, "emit_ipsx": True},
            headers={"X-Hub-Token": self.token},
        )
        self.assertEqual(st_c, 200, msg=comp)
        self.assertTrue(comp["valid"])
        self.assertEqual(comp["filename"], "CLASSIC_CUBAN_NEG.cube")
        self.assertEqual(comp["ipsx_filename"], "CLASSIC_CUBAN_NEG.bin")
        self.assertEqual(comp["ipsx_bytes"], 48128)
        self.assertEqual(len(base64.b64decode(comp["ipsx_b64"])), 48128)
        self.assertEqual(len(comp["cube_sha256"]), 64)
        self.assertEqual(len(comp["ipsx_sha256"]), 64)
        self.assertIn("LUT_3D_SIZE 33", comp["cube_text"])
        self.assertEqual(comp["nand_writes"], 0)
        self.assertEqual(comp["nvram_writes"], 0)

        # 5. Push slot bounds (400) + valid dry-run RAM push (202 -> succeeded)
        for bad_slot in (0, 17, -1, True, "4"):
            st_bs, _ = self._json(
                "POST",
                "/api/lut-lab/sooc-recipes/push",
                {"recipe_id": "cinestill_night_mist", "slot": bad_slot},
                headers={"X-Hub-Token": self.token},
            )
            self.assertEqual(st_bs, 400, msg=f"slot={bad_slot!r}")

        st_p, pjob = self._json(
            "POST",
            "/api/lut-lab/sooc-recipes/push",
            {"recipe_id": "cinestill_night_mist", "slot": 4, "usb_send": False},
            headers={"X-Hub-Token": self.token},
        )
        self.assertEqual(st_p, 202, msg=pjob)
        self.assertEqual(pjob["slot"], 4)
        self.assertEqual(pjob["recipe_id"], "cinestill_night_mist")
        self.assertEqual(pjob["ipsx_bytes"], 48128)
        self.assertEqual(pjob["nand_writes"], 0)
        self.assertEqual(pjob["nvram_writes"], 0)
        snap = self._wait_job(pjob["job_id"])
        self.assertEqual(snap["status"], "succeeded")

    def test_wave39_diagnostics_zip_exporter_and_privacy_scrubbing(self) -> None:
        import io
        import zipfile

        # 1. Cross-origin Origin header rejected with 403
        st_org, _, _ = self._request(
            "GET",
            "/api/doctor/export-zip",
            headers={"Origin": "https://evil.example"},
        )
        self.assertEqual(st_org, 403)

        # 2. Seed Forensics Doctor + Thermal Telemetry + fake detected camera with PII strings
        fake_user1 = "alice" + "_shooter"
        fake_user2 = "bob" + "_colorist"
        fake_win = "C:\\" + "Users\\" + fake_user1 + "\\Documents\\dump.txt"
        fake_mac_path = "/Users" + "/" + fake_user1 + "/Desktop/a7cii.log"
        fake_linux_path = "/home/" + fake_user2 + "/camera.log"
        fake_usb_ser = "000000DEADBEEF9988"
        fake_kv_ser = "SN99887766"
        fake_mac1 = "A4:83:E7:1B:2C:3D"
        fake_mac2 = "00-11-22-33-44-55"
        fake_ssid1 = "MyHomeWiFi_5G"
        fake_ssid2 = "Studio Guest Net"
        fake_direct = "DIRECT-Ab12:ILCE-7CM2"
        fake_ip = "192.168.42.19"

        pii_log = (
            f"path={fake_win}\n"
            f"mac_path={fake_mac_path}\n"
            f"linux_path={fake_linux_path}\n"
            f"USB\\VID_054C&PID_0E8A\\{fake_usb_ser}\n"
            f"serial_number={fake_kv_ser}\n"
            f"bt_mac={fake_mac1} wlan_mac={fake_mac2}\n"
            f'ssid="{fake_ssid1}"\n'
            f"SSID: {fake_ssid2}\n"
            f"ap={fake_direct}\n"
            f"username={fake_user2}\n"
            f"lan_ip={fake_ip} loopback=127.0.0.1\n"
            f"X-Hub-Token: {self.token}\n"
            "XAVC_PROXY_AVC opened\nVIDEO_ENC_OPEN error\n"
        )
        st_an, _ = self._json(
            "POST",
            "/api/doctor/analyze",
            {"pasted_text": pii_log},
            headers={"X-Hub-Token": self.token},
        )
        self.assertEqual(st_an, 200)

        st_th, _ = self._json(
            "POST",
            "/api/doctor/thermal-chart",
            {"csv_text": S.build_demo_thermal_csv(), "filename": "SHOOT_THERMAL.CSV"},
            headers={"X-Hub-Token": self.token},
        )
        self.assertEqual(st_th, 200)

        self.detected_cams = [
            M.DetectedCamera(
                vid=0x054C,
                pid=0x0E8A,
                state="mass_storage",
                label="Sony a7C II · Mass Storage (054C:0E8A)",
                driver="libusb0",
                masked_id="USB\\VID_054C&PID_0E8A\\REDACTED",
            )
        ]

        # 2b. Missing or wrong X-Hub-Token rejected with 401
        st_no_tok, _, _ = self._request("GET", "/api/doctor/export-zip")
        self.assertEqual(st_no_tok, 401)
        st_bad_tok, _, _ = self._request("GET", "/api/doctor/export-zip", headers={"X-Hub-Token": "wrong-token"})
        self.assertEqual(st_bad_tok, 401)

        # 3. Export scrubbed diagnostics ZIP with valid X-Hub-Token
        st_zip, hdrs, raw_zip = self._request("GET", "/api/doctor/export-zip", headers={"X-Hub-Token": self.token})
        self.assertEqual(st_zip, 200)
        self.assertIn("application/zip", hdrs.get("content-type", ""))
        self.assertEqual(hdrs.get("content-disposition"), 'attachment; filename="a7cii-diagnostics.zip"')
        self.assertEqual(hdrs.get("x-content-type-options"), "nosniff")
        self.assertEqual(hdrs.get("x-frame-options"), "DENY")

        with zipfile.ZipFile(io.BytesIO(raw_zip), "r") as zf:
            self.assertIsNone(zf.testzip())
            names = set(zf.namelist())
            self.assertEqual(
                names,
                {
                    "manifest.json",
                    "environment_summary.json",
                    "doctor_report.json",
                    "thermal_summary.json",
                    "README.txt",
                },
            )
            manifest = json.loads(zf.read("manifest.json").decode("utf-8"))
            env_sum = json.loads(zf.read("environment_summary.json").decode("utf-8"))
            doc_rep = json.loads(zf.read("doctor_report.json").decode("utf-8"))
            th_sum = json.loads(zf.read("thermal_summary.json").decode("utf-8"))

            self.assertTrue(manifest["privacy_scrubbed"])
            self.assertEqual(manifest["app_version"], "47.0")
            self.assertEqual(manifest["nand_writes"], 0)
            self.assertEqual(manifest["nvram_writes"], 0)

            self.assertEqual(env_sum["app_version"], "47.0")
            self.assertTrue(env_sum["os"]["system"])
            self.assertTrue(env_sum["python"]["version"])
            self.assertEqual(env_sum["usb_driver_summary"]["connection_mode"], "mass_storage")
            self.assertEqual(env_sum["usb_driver_summary"]["detected_cameras"][0]["driver"], "libusb0")

            self.assertTrue(doc_rep["has_report"])
            self.assertGreaterEqual(len(doc_rep["report"]["findings"]), 1)
            self.assertTrue(th_sum["has_thermal"])
            self.assertGreater(th_sum["summary"]["peak_temp_c"], 48.0)

            # Assert ZERO personal data survives anywhere across all ZIP members
            all_zip_text = "\n".join(zf.read(n).decode("utf-8", errors="ignore") for n in sorted(names))
            for secret in (
                fake_user1,
                fake_user2,
                fake_usb_ser,
                fake_kv_ser,
                fake_mac1,
                fake_mac2,
                fake_ssid1,
                fake_ssid2,
                fake_direct,
                fake_ip,
                self.token,
                "C:\\" + "Users\\",
                "/Users" + "/",
                "/home/" + fake_user2,
            ):
                self.assertNotIn(secret, all_zip_text, f"PII leaked into diagnostics ZIP: {secret!r}")

    def test_wave39_diagnostics_zip_quoted_json_integrity_and_auth_token_scrubbing(self) -> None:
        import io
        import zipfile

        # Adversarial repro cases: quoted KVs inside JSON strings MUST stay valid JSON,
        # and quoted/JSON auth tokens MUST be scrubbed with 0 leaks.
        repro_cases = [
            ({"log": 'psk="MySecretPass"'}, ["MySecretPass"]),
            ({"log": 'ssid="HomeNet"'}, ["HomeNet"]),
            ({"log": 'serial="SN123456"'}, ["SN123456"]),
            ({"log": 'username="alice"'}, ["alice"]),
            ({"session_token": "tok_supersecret_999999"}, ["tok_supersecret_999999"]),
            ({"Authorization": "Bearer secret_bearer_token_12345"}, ["secret_bearer_token_12345"]),
            ({"log": 'Authorization: "Bearer secret_quoted_token_12345"'}, ["secret_quoted_token_12345"]),
            ({"log": 'X-Hub-Token="quoted_hub_token_999999"'}, ["quoted_hub_token_999999"]),
        ]

        for idx, (doc_obj, secrets_list) in enumerate(repro_cases):
            with self.subTest(case=idx, payload=doc_obj):
                with self.runtime._lock:
                    self.runtime._latest_doctor_report = dict(doc_obj)
                st, _, raw_zip = self._request("GET", "/api/doctor/export-zip", headers={"X-Hub-Token": self.token})
                self.assertEqual(st, 200)
                with zipfile.ZipFile(io.BytesIO(raw_zip), "r") as zf:
                    self.assertIsNone(zf.testzip())
                    # Every JSON member MUST parse cleanly with json.loads()
                    for jname in ("manifest.json", "environment_summary.json", "doctor_report.json", "thermal_summary.json"):
                        parsed = json.loads(zf.read(jname).decode("utf-8"))
                        self.assertIsInstance(parsed, dict, msg=jname)
                    doc_raw = zf.read("doctor_report.json").decode("utf-8")
                    for secret in secrets_list:
                        self.assertNotIn(secret, doc_raw, f"Leaked {secret!r} in case {idx}: {doc_raw}")

        # Also test all 8 cases combined in a single nested report + dict key scrubbing
        combined = {
            "log": (
                'psk="MySecretPass" ssid="HomeNet" serial="SN123456" username="alice" '
                'Authorization: "Bearer secret_quoted_token_12345" X-Hub-Token="quoted_hub_token_999999"'
            ),
            "session_token": "tok_supersecret_999999",
            "Authorization": "Bearer secret_bearer_token_12345",
            "nested": {
                "psk": "NestedPskSecret88",
                "serial_number": "NESTEDSN7766",
                "username": "nested_operator",
                "bt_mac": "DE:AD:BE:EF:01:02",
            },
        }
        with self.runtime._lock:
            self.runtime._latest_doctor_report = combined
        st_c, _, raw_zip_c = self._request("GET", "/api/doctor/export-zip", headers={"X-Hub-Token": self.token})
        self.assertEqual(st_c, 200)
        with zipfile.ZipFile(io.BytesIO(raw_zip_c), "r") as zf:
            doc_text = zf.read("doctor_report.json").decode("utf-8")
            parsed_doc = json.loads(doc_text)
            self.assertTrue(parsed_doc["has_report"])
            for secret in (
                "MySecretPass",
                "HomeNet",
                "SN123456",
                "alice",
                "tok_supersecret_999999",
                "secret_bearer_token_12345",
                "secret_quoted_token_12345",
                "quoted_hub_token_999999",
                "NestedPskSecret88",
                "NESTEDSN7766",
                "nested_operator",
                "DE:AD:BE:EF:01:02",
            ):
                self.assertNotIn(secret, doc_text, f"Leaked {secret!r} in combined report")

    def test_wave39_optical_qr_sync_generator_rs_and_svg(self) -> None:
        import xml.etree.ElementTree as ET

        # 1. Auth & cross-origin enforcement
        st_u, _ = self._json("POST", "/api/qr/generate", {"mode": "timecode"})
        self.assertEqual(st_u, 401)
        st_o, _ = self._json(
            "POST",
            "/api/qr/generate",
            {"mode": "timecode"},
            headers={"X-Hub-Token": self.token, "Origin": "https://evil.example"},
        )
        self.assertEqual(st_o, 403)

        # 2. Validation guards
        for bad_body in (
            {"mode": "unknown"},
            {"mode": "timecode", "ecc": "Q"},
            {"mode": "timecode", "unix_ms": True},
            {"mode": "timecode", "unix_ms": -1},
            {"mode": "slate", "roll": "../bad", "scene": "1A", "take": "01"},
            {"mode": "custom", "tag": "<script>alert(1)</script>"},
            {"mode": "custom", "tag": ""},
            {"mode": "raw", "payload": "A" * 70, "ecc": "M"},
        ):
            st_b, d_b = self._json(
                "POST",
                "/api/qr/generate",
                bad_body,
                headers={"X-Hub-Token": self.token},
            )
            self.assertEqual(st_b, 400, msg=str(bad_body))
            self.assertFalse(d_b["valid"])

        def verify_iso_qr_matrix(mat: list[list[int]], version: int, ecc: str, expected_payload: str) -> None:
            size, total_data_cw, ec_per_block, num_blocks, data_per_block, align_center, _ = S._QR_VERSION_SPECS[(version, ecc)]
            self.assertEqual(len(mat), size)
            for row in mat:
                self.assertEqual(len(row), size)

            # Verify both format info copies match and pass BCH(15, 5) ^ 0x5412
            fmt1 = 0
            for c in (0, 1, 2, 3, 4, 5, 7, 8):
                fmt1 = (fmt1 << 1) | mat[8][c]
            for r in (7, 5, 4, 3, 2, 1, 0):
                fmt1 = (fmt1 << 1) | mat[r][8]
            fmt2 = 0
            for idx in range(7):
                fmt2 = (fmt2 << 1) | mat[size - 1 - idx][8]
            for idx in range(8):
                fmt2 = (fmt2 << 1) | mat[8][size - 8 + idx]
            self.assertEqual(fmt1, fmt2)
            unmasked = fmt1 ^ 0x5412
            data5 = unmasked >> 10
            mask_id = data5 & 7
            self.assertEqual(data5 >> 3, S._QR_ECC_FORMAT_BITS[ecc])
            rem = data5 << 10
            for sh in range(14, 9, -1):
                if rem & (1 << sh):
                    rem ^= 0x537 << (sh - 10)
            self.assertEqual(unmasked & 0x3FF, rem)

            # Fixed dark module & alternating timing patterns
            self.assertEqual(mat[4 * version + 9][8], 1)
            for i in range(8, size - 8):
                self.assertEqual(mat[6][i], 1 if i % 2 == 0 else 0)
                self.assertEqual(mat[i][6], 1 if i % 2 == 0 else 0)

            # Unmask and read zig-zag codewords, verify GF(256) RS syndromes == 0, decode exact payload
            reserved = [[False] * size for _ in range(size)]
            for r0, c0 in ((0, 0), (0, size - 7), (size - 7, 0)):
                for dr in range(-1, 8):
                    for dc in range(-1, 8):
                        rr, cc = r0 + dr, c0 + dc
                        if 0 <= rr < size and 0 <= cc < size:
                            reserved[rr][cc] = True
            if align_center is not None:
                for dr in range(-2, 3):
                    for dc in range(-2, 3):
                        reserved[align_center + dr][align_center + dc] = True
            for i in range(size):
                reserved[6][i] = True
                reserved[i][6] = True
            reserved[4 * version + 9][8] = True
            for c in (0, 1, 2, 3, 4, 5, 7, 8):
                reserved[8][c] = True
            for r in (0, 1, 2, 3, 4, 5, 7):
                reserved[r][8] = True
            for idx in range(7):
                reserved[size - 1 - idx][8] = True
            for idx in range(8):
                reserved[8][size - 8 + idx] = True

            bits: list[int] = []
            col = size - 1
            upward = True
            while col > 0:
                if col == 6:
                    col -= 1
                row_iter = range(size - 1, -1, -1) if upward else range(size)
                for row in row_iter:
                    for dc in (0, -1):
                        cc = col + dc
                        if not reserved[row][cc]:
                            bits.append(mat[row][cc] ^ (1 if S._qr_mask_bit(mask_id, row, cc) else 0))
                upward = not upward
                col -= 2

            total_cws = total_data_cw + ec_per_block * num_blocks
            cws = []
            for i in range(total_cws):
                val = 0
                for j in range(8):
                    val = (val << 1) | bits[i * 8 + j]
                cws.append(val)

            d_blocks: list[list[int]] = [[] for _ in range(num_blocks)]
            e_blocks: list[list[int]] = [[] for _ in range(num_blocks)]
            idx = 0
            for _ in range(data_per_block):
                for b in range(num_blocks):
                    d_blocks[b].append(cws[idx])
                    idx += 1
            for _ in range(ec_per_block):
                for b in range(num_blocks):
                    e_blocks[b].append(cws[idx])
                    idx += 1

            all_data: list[int] = []
            for db, eb in zip(d_blocks, e_blocks):
                self.assertEqual(S.qr_rs_syndromes(db + eb, ec_per_block), [0] * ec_per_block)
                all_data.extend(db)

            dbits = [(cw >> sh) & 1 for cw in all_data for sh in range(7, -1, -1)]
            mode_nibble = (dbits[0] << 3) | (dbits[1] << 2) | (dbits[2] << 1) | dbits[3]
            self.assertEqual(mode_nibble, 0b0100)
            nbytes = 0
            for b in dbits[4:12]:
                nbytes = (nbytes << 1) | b
            raw_out = bytes(
                sum(dbits[12 + i * 8 + j] << (7 - j) for j in range(8))
                for i in range(nbytes)
            )
            self.assertEqual(raw_out.decode("utf-8"), expected_payload)

        # 3. Verify Timecode, Slate, and Custom V1..V4 QR codes + valid high-contrast SVG XML
        test_cases = [
            ({"mode": "slate", "roll": "A001", "scene": "12A", "take": "04"}, "!SA001/12A/04", 1, "M"),
            ({"mode": "timecode", "unix_ms": 1735123456789}, "!T1735123456789", 2, "M"),
            ({"mode": "custom", "tag": "MELANIN_500T_CINEMA_LAB_V39_SYNC"}, "!CMELANIN_500T_CINEMA_LAB_V39_SYNC", 3, "M"),
            ({"mode": "custom", "tag": "P" * 52}, "!C" + "P" * 52, 4, "M"),
        ]
        for body, exp_payload, exp_ver, exp_ecc in test_cases:
            st, res = self._json("POST", "/api/qr/generate", body, headers={"X-Hub-Token": self.token})
            self.assertEqual(st, 200, msg=res)
            self.assertTrue(res["valid"])
            self.assertEqual(res["payload"], exp_payload)
            self.assertEqual(res["version"], exp_ver)
            self.assertEqual(res["ecc"], exp_ecc)
            self.assertEqual(res["nand_writes"], 0)
            self.assertEqual(len(res["svg_sha256"]), 64)

            svg_str = res["svg"]
            self.assertNotIn("<script", svg_str.lower())
            self.assertNotIn("onload", svg_str.lower())
            svg_root = ET.fromstring(svg_str)
            self.assertTrue(svg_root.tag.endswith("svg"))
            expected_vb = res["size"] + 8
            self.assertEqual(svg_root.attrib.get("viewBox"), f"0 0 {expected_vb} {expected_vb}")
            verify_iso_qr_matrix(res["modules"], exp_ver, exp_ecc, exp_payload)

    def test_wave39_ui_hygiene_melanin_qr_context_hints_and_shortcuts(self) -> None:
        html = (HERE / "static" / "index.html").read_text(encoding="utf-8")
        css = (HERE / "static" / "styles.css").read_text(encoding="utf-8")
        app_js = (HERE / "static" / "app.js").read_text(encoding="utf-8")
        lut_js = (HERE / "static" / "lut_lab_panel.js").read_text(encoding="utf-8")
        srv_py = (HERE / "server.py").read_text(encoding="utf-8")

        # 1. Zero Ko-fi links, zero external CDNs, zero banned meta-UX buzzwords
        banned_buzzwords = (
            "progressive disclosure",
            "progressive-disclosure",
            "human-readable",
            "read like a human",
            "calm leica-grade",
            "streamlined ux",
        )
        for fname, content in (
            ("index.html", html),
            ("styles.css", css),
            ("app.js", app_js),
            ("lut_lab_panel.js", lut_js),
            ("server.py", srv_py),
        ):
            low = content.lower()
            self.assertNotIn("ko-fi", low, msg=fname)
            for bw in banned_buzzwords:
                self.assertNotIn(bw, low, msg=f"{fname} contains banned buzzword {bw!r}")

        # Zero external URLs / CDNs in static UI assets
        for fname, content in (("index.html", html), ("styles.css", css), ("lut_lab_panel.js", lut_js)):
            self.assertNotIn("https://", content, msg=fname)
            self.assertNotIn("http://", content, msg=fname)
        self.assertNotIn("https://", app_js)

        # 2. All Director's Monitor & Post Bridge secondary <details> drawers MUST be collapsed (0 open attrs)
        for drawer_id in (
            "lab-overlays-drawer",
            "lab-forge-deck",
            "lab-still-cloner-deck",
            "lab-melanin-drawer",
            "drawer-sooc-recipes",
            "drawer-mlut-tools",
            "drawer-qr-sync",
        ):
            combined = html + "\n" + lut_js
            self.assertIn(f'id="{drawer_id}"', combined, msg=drawer_id)
            self.assertIsNone(
                re.search(rf'<details\b[^>]*\bid="{re.escape(drawer_id)}"[^>]*\bopen\b', combined),
                msg=f"Drawer {drawer_id} must start collapsed",
            )
            self.assertIsNone(
                re.search(rf'<details\b[^>]*\bopen\b[^>]*\bid="{re.escape(drawer_id)}"', combined),
                msg=f"Drawer {drawer_id} must start collapsed",
            )

        # 3. Verify all Wave 39 UI features, IDs, Melanin MST 1-10 looks, contextual hints & keyboard shortcuts
        for html_id in (
            "btn-copy-exact-cmd",
            "context-preflight-strip",
            "context-preflight-list",
            "doctor-export-zip-btn",
            "doctor-results-zip-btn",
            "drawer-qr-sync",
            "qr-mode-group",
            "qr-svg-stage",
            "qr-payload-code",
            "qr-generate-btn",
        ):
            self.assertIn(f'id="{html_id}"', html, msg=html_id)

        for tok in (
            "Real-Tone Melanin (MST 1–10) Exposure &amp; Look Preview",
            "MELANIN_MST_SCALE",
            "Mixed Two-Shot",
            "Melanin Luminous 500T",
            "Deep Umber Portra",
            "Mixed-Tone Balanced",
            "Studio Velvet No-Ash",
            "MST 1–10 False Color",
            "lab-melanin-canvas",
            "lab-melanin-kpi-target",
            "lab-melanin-kpi-floor",
            "lab-melanin-kpi-sheen",
        ):
            self.assertIn(tok, lut_js, msg=tok)

        for tok in (
            "/api/doctor/export-zip",
            "/api/qr/generate",
            "createElementNS",
            "flashCopiedButton",
            "Pixel Shift requires Stills P/A/S/M · E-Shutter/Silent · RAW · Single · Flash Off",
            "Set Proxy Recording = Off",
            "Run Row 1 Probe BCM4339 SCO (5s) first",
            'e.key >= "1" && e.key <= "5"',
            "isContentEditable",
        ):
            self.assertIn(tok, app_js, msg=tok)

        self.assertIn("tabular-nums", css)
        self.assertIn("@media (prefers-reduced-motion: reduce)", css)
        self.assertNotIn("transition: all", css)
        self.assertNotIn("scale(0)", css)

    def test_security_dns_rebinding_host_origin_headers_and_json_errors(self) -> None:
        import socket

        # 1. Host header DNS rebinding guard on GET & POST (rejects evil, wrong-port, missing Host -> 403 + Connection: close)
        for bad_host in (
            "evil.example",
            f"evil.example:{self.port}",
            f"127.0.0.1.evil.example:{self.port}",
            "127.0.0.1:1",
            "127.0.0.1",
            f"[::1].evil.example:{self.port}",
        ):
            st, hdrs, raw = self._request("GET", "/", headers={"Host": bad_host})
            self.assertEqual(st, 403, msg=bad_host)
            self.assertEqual(hdrs.get("connection"), "close", msg=bad_host)
            self.assertNotIn(self.token, raw.decode("utf-8", errors="ignore"), msg=bad_host)
            self.assertEqual(hdrs.get("server"), "StudioHub", msg=bad_host)

            st_p, hdrs_p, _ = self._request(
                "POST",
                "/api/plan",
                {"mode": "multi"},
                headers={"Host": bad_host, "X-Hub-Token": self.token},
            )
            self.assertEqual(st_p, 403, msg=f"POST {bad_host}")
            self.assertEqual(hdrs_p.get("connection"), "close")

        # HTTP/1.0 request with missing Host header -> 403 JSON + zero token leak
        with socket.create_connection(("127.0.0.1", self.port), timeout=5) as sock:
            sock.sendall(b"GET / HTTP/1.0\r\n\r\n")
            resp_raw = b""
            while True:
                chunk = sock.recv(4096)
                if not chunk:
                    break
                resp_raw += chunk
        resp_txt = resp_raw.decode("utf-8", errors="replace")
        self.assertTrue(resp_txt.startswith("HTTP/1.1 403"), msg=resp_txt[:120])
        self.assertNotIn(self.token, resp_txt)

        # Valid loopback Host variants (127.0.0.1, localhost, [::1]) pass
        for good_host in (f"127.0.0.1:{self.port}", f"localhost:{self.port}", f"[::1]:{self.port}"):
            st_ok, hdrs_ok, _ = self._request("GET", "/api/safety", headers={"Host": good_host})
            self.assertEqual(st_ok, 200, msg=good_host)
            self.assertEqual(hdrs_ok.get("server"), "StudioHub")
            self.assertEqual(hdrs_ok.get("cross-origin-resource-policy"), "same-origin")
            csp = hdrs_ok.get("content-security-policy", "")
            self.assertIn("object-src 'none'", csp)
            self.assertIn("base-uri 'none'", csp)
            self.assertIn("form-action 'self'", csp)

        # 2. Tighten _is_loopback_origin (userinfo, path/query/fragment, wrong port rejected)
        self.assertTrue(S._is_loopback_origin(f"http://127.0.0.1:{self.port}", self.port))
        self.assertTrue(S._is_loopback_origin(f"http://localhost:{self.port}", self.port))
        self.assertTrue(S._is_loopback_origin(f"http://[::1]:{self.port}", self.port))
        for bad_origin in (
            "null",
            "https://127.0.0.1:8765",
            f"http://user@127.0.0.1:{self.port}",
            f"http://user:pass@localhost:{self.port}",
            f"http://127.0.0.1:{self.port}/path",
            f"http://127.0.0.1:{self.port}?q=1",
            f"http://127.0.0.1:{self.port}#frag",
            f"http://127.0.0.1:{self.port + 1}",
            "http://127.0.0.1",
            "http://127.0.0.1:",
        ):
            self.assertFalse(S._is_loopback_origin(bad_origin, self.port), msg=bad_origin)

        # Wrong-port loopback Origin rejected on POST and GET /api/doctor/export-zip
        st_wp, _ = self._json(
            "POST",
            "/api/plan",
            {"mode": "multi"},
            headers={"X-Hub-Token": self.token, "Origin": f"http://127.0.0.1:{self.port + 1}"},
        )
        self.assertEqual(st_wp, 403)
        st_zip_wp, _, _ = self._request(
            "GET",
            "/api/doctor/export-zip",
            headers={"Origin": f"http://127.0.0.1:{self.port + 1}", "X-Hub-Token": self.token},
        )
        self.assertEqual(st_zip_wp, 403)
        st_zip_unauth, _, _ = self._request("GET", "/api/doctor/export-zip")
        self.assertEqual(st_zip_unauth, 401)

        # 3. Unsupported method -> JSON via send_error (NOT HTML), Server: StudioHub
        st_put, hdrs_put, raw_put = self._request("PUT", "/api/safety")
        self.assertEqual(st_put, 501)
        self.assertEqual(hdrs_put.get("server"), "StudioHub")
        self.assertIn("application/json", hdrs_put.get("content-type", ""))
        self.assertEqual(hdrs_put.get("connection"), "close")
        parsed_put = json.loads(raw_put.decode("utf-8"))
        self.assertIn("error", parsed_put)

        # 4. SSE stream emits full security headers + Connection: close
        st_j, job = self._json(
            "POST",
            "/api/jobs",
            {"kind": "selftest", "config": {"mode": "shutter-only", "ff60_engine": "stock_s35", "wake_heal": False}},
            headers={"X-Hub-Token": self.token},
        )
        self.assertEqual(st_j, 202)
        self._wait_job(job["job_id"])
        # Cross-origin and wrong-port loopback Origin rejected on GET /api/jobs/<id> & /stream
        for bad_org in ("https://other.example", f"http://127.0.0.1:{self.port + 1}"):
            st_j_bad, _, _ = self._request("GET", f"/api/jobs/{job['job_id']}", headers={"Origin": bad_org})
            self.assertEqual(st_j_bad, 403, msg=f"job snap {bad_org}")
            st_s_bad, _, _ = self._request("GET", f"/api/jobs/{job['job_id']}/stream", headers={"Origin": bad_org})
            self.assertEqual(st_s_bad, 403, msg=f"job sse {bad_org}")

        st_j_ok, _, _ = self._request(
            "GET",
            f"/api/jobs/{job['job_id']}",
            headers={"Origin": f"http://127.0.0.1:{self.port}"},
        )
        self.assertEqual(st_j_ok, 200)

        st_sse, hdrs_sse, _ = self._request(
            "GET",
            f"/api/jobs/{job['job_id']}/stream",
            headers={"Origin": f"http://127.0.0.1:{self.port}"},
        )
        self.assertEqual(st_sse, 200)
        self.assertEqual(hdrs_sse.get("connection"), "close")
        self.assertEqual(hdrs_sse.get("x-frame-options"), "DENY")
        self.assertEqual(hdrs_sse.get("referrer-policy"), "no-referrer")
        self.assertEqual(hdrs_sse.get("cross-origin-resource-policy"), "same-origin")
        self.assertIn("object-src 'none'", hdrs_sse.get("content-security-policy", ""))

    def test_security_unc_device_reserved_names_and_symlink_junction_hardening(self) -> None:
        from unittest import mock

        auth = {"X-Hub-Token": self.token}
        unsafe_paths = (
            r"\\127.0.0.1\c$\Windows\win.ini",
            "//attacker.example/share/BODYDATA.DAT",
            r"\/attacker/share",
            r"/\attacker\share",
            r"\\?\C:\Windows\win.ini",
            r"\\.\PhysicalDrive0",
            "C:relative.dat",
            "C:",
            "CON",
            "PRN.dat",
            "AUX.csv",
            "NUL",
            r"C:\tmp\COM1\BODYDATA.DAT",
            r"C:\tmp\LPT9.txt",
            "bad\x00path",
            "bad\npath",
            "../escape",
            "NUL:stream",
            r"C:\tmp\BODYDATA.DAT:$DATA",
            "clip:altstream.csv",
        )
        for bad in unsafe_paths:
            with self.assertRaises(ValueError, msg=bad):
                M.reject_unsafe_local_path(bad)

        # Verify ALL local-path endpoints reject UNC / device / reserved names with 400 BEFORE any FS call
        nonexistent_out = Path(self._tmpdir.name) / "must_not_be_created_cdng_out"
        for ep, payload_fn in (
            ("/api/setup/check-bodydata", lambda p: {"path": p}),
            ("/api/setup/run", lambda p: {"path": p, "profile": "all"}),
            ("/api/doctor/thermal-chart", lambda p: {"sd_path": p}),
            ("/api/profile/sync-sd", lambda p: {"sd_root": p}),
            ("/api/post-bridge/scan", lambda p: {"sd_path": p}),
            ("/api/post-bridge/export", lambda p: {"sd_path": p, "format": "csv"}),
            ("/api/post-bridge/cdng-validate", lambda p: {"seq_dir": p}),
            ("/api/post-bridge/cdng-package", lambda p: {"input_dir": p, "output_dir": str(nonexistent_out)}),
            ("/api/post/production-report", lambda p: {"sd_path": p}),
            ("/api/post/vfx-export", lambda p: {"sd_path": p}),
        ):
            for probe in (r"\\127.0.0.1\c$\Windows", r"\\?\C:\Windows\win.ini", "NUL", "C:rel"):
                st, data = self._json("POST", ep, payload_fn(probe), headers=auth)
                self.assertEqual(st, 400, msg=f"{ep} {probe!r} -> {data}")
        self.assertFalse(nonexistent_out.exists(), "cdng-package must NOT mkdir output_dir on rejected input!")

        # Also verify empty input_dir in cdng-package does NOT create output_dir
        empty_in = Path(self._tmpdir.name) / "empty_arw_in"
        empty_in.mkdir()
        st_empty, _ = self._json(
            "POST",
            "/api/post-bridge/cdng-package",
            {"input_dir": str(empty_in), "output_dir": str(nonexistent_out)},
            headers=auth,
        )
        self.assertEqual(st_empty, 400)
        self.assertFalse(nonexistent_out.exists(), "cdng-package must NOT mkdir output_dir when input has 0 .ARW files!")

        # Grandparent symlink & NTFS junction rejection in resolve_safe_bodydata_path & sync-sd
        gp = Path(self._tmpdir.name) / "gp_dir"
        child = gp / "mid_dir"
        child.mkdir(parents=True)
        bd = child / "BODYDATA.DAT"
        bd.write_bytes(b"DATA")

        orig_is_symlink = Path.is_symlink

        def _fake_gp_symlink(self_p: Path) -> bool:
            if self_p == gp or self_p == gp.resolve():
                return True
            return orig_is_symlink(self_p)

        with mock.patch.object(Path, "is_symlink", _fake_gp_symlink):
            with self.assertRaises(ValueError):
                M.resolve_safe_bodydata_path(str(bd))
            st_sync_sym, _ = self._json("POST", "/api/profile/sync-sd", {"sd_root": str(child)}, headers=auth)
            self.assertEqual(st_sync_sym, 400)

        # Mocked NTFS junction on grandparent must ALSO be rejected
        def _fake_gp_junction(p: Path) -> bool:
            return Path(p) == gp or Path(p) == gp.resolve()

        with mock.patch.object(os.path, "isjunction", _fake_gp_junction, create=True):
            with self.assertRaises(ValueError):
                M.resolve_safe_bodydata_path(str(bd))
            st_sync_junc, _ = self._json("POST", "/api/profile/sync-sd", {"sd_root": str(child)}, headers=auth)
            self.assertEqual(st_sync_junc, 400)

        # Windows Python 3.10/3.11 fallback: FILE_ATTRIBUTE_REPARSE_POINT via lstat() when os.path.isjunction is absent
        import stat as _stat

        orig_lstat = Path.lstat
        reparse_bit = getattr(_stat, "FILE_ATTRIBUTE_REPARSE_POINT", 0x400)

        class _FakeReparseStat:
            st_mode = _stat.S_IFDIR | 0o755
            st_file_attributes = reparse_bit

        def _fake_gp_reparse_lstat(self_p: Path):
            if self_p == gp or self_p == gp.resolve():
                return _FakeReparseStat()
            return orig_lstat(self_p)

        with mock.patch.object(os.path, "isjunction", None, create=True), mock.patch.object(Path, "lstat", _fake_gp_reparse_lstat):
            self.assertTrue(M._os_isjunction(gp))
            self.assertTrue(M.is_symlink_or_junction(gp))
            with self.assertRaises(ValueError):
                M.resolve_safe_bodydata_path(str(bd))

        # macOS /private/ alias exemption must NOT allow arbitrary paths outside literal /tmp, /var, /etc
        self.assertFalse(M._is_allowed_macos_system_alias(Path("/private/tmp")))
        self.assertFalse(M._is_allowed_macos_system_alias(Path("/Users_fake/tmp")))

    def test_security_anti_cwd_planting_and_posix_elevation_permissions(self) -> None:
        with tempfile.TemporaryDirectory(prefix="a7cii_plant_") as td_s:
            planted = Path(td_s)
            (planted / "tools").mkdir()
            (planted / "tools" / "apply_a7cii_suite.py").write_text("# planted\n", encoding="utf-8")
            (planted / "apply_a7cii_suite.py").write_text("# bare planted\n", encoding="utf-8")
            # Plant a fake .venv in CWD
            vdir = planted / ".venv"
            vpy = (vdir / "Scripts" / "python.exe") if os.name == "nt" else (vdir / "bin" / "python")
            vpy.parent.mkdir(parents=True)
            vpy.write_text("", encoding="utf-8")
            (vdir / "pyvenv.cfg").write_text("home = /tmp\n", encoding="utf-8")
            sp = (vdir / "Lib" / "site-packages") if os.name == "nt" else (vdir / "lib" / "python3.12" / "site-packages")
            for mod in ("usb", "ziglang", "capstone", "Cryptodome"):
                (sp / mod).mkdir(parents=True, exist_ok=True)

            isolated_start = planted / "isolated_empty"
            isolated_start.mkdir()
            old_cwd = Path.cwd()
            try:
                os.chdir(planted)
                # Neither planted CWD/tools nor bare planted script is resolved when start_dir is isolated & env empty
                found = M.resolve_tool_paths(start_dir=isolated_start, env={})
                self.assertIsNone(found["suite_script"])
                # Bare root apply_a7cii_suite.py (not under tools/) is rejected even inside start_dir
                bare_only = planted / "bare_only"
                bare_only.mkdir()
                (bare_only / "apply_a7cii_suite.py").write_text("# bare\n", encoding="utf-8")
                self.assertIsNone(M.resolve_tool_paths(start_dir=bare_only, env={})["suite_script"])

                # resolve_tool_python must NOT pick up planted CWD .venv
                old_py_env = os.environ.pop("A7CII_PYTHON", None)
                try:
                    chosen = S.resolve_tool_python(tools={})
                    self.assertNotIn(str(planted), chosen)
                finally:
                    if old_py_env is not None:
                        os.environ["A7CII_PYTHON"] = old_py_env
            finally:
                os.chdir(old_cwd)

            # POSIX group-/world-writable script rejection before macOS elevation
            dummy = planted / "tools" / "apply_a7cii_suite.py"
            S._check_posix_script_permissions(dummy, mode_override=0o100644)
            with self.assertRaises(ValueError):
                S._check_posix_script_permissions(dummy, mode_override=0o100664)
            with self.assertRaises(ValueError):
                S._check_posix_script_permissions(dummy, mode_override=0o100666)

    def test_security_auto_restore_usb_mutex_and_path_ipv6_sse_scrubbing(self) -> None:
        # 1. AutoRestoreWatcher atomic USB mutex blocks concurrent HTTP jobs with 409 Conflict
        started_ev = threading.Event()
        release_ev = threading.Event()

        def blocking_watch_exec(argv: list[str]) -> tuple[int, str]:
            started_ev.set()
            release_ev.wait(timeout=3.0)
            return 0, "OK"

        rt_race = S.StudioHubRuntime(
            token=self.token,
            require_token=True,
            tool_paths={"suite_script": None, "mlut_pusher": None, "screen_grabber": None},
            custom_runner=lambda _k, _a, _j: 0,
            watch_suite_executor=blocking_watch_exec,
        )
        SPS = S._load_profile_sync_module()
        assert SPS is not None
        guarded = rt_race._make_watch_suite_executor(SPS)
        watch_res: list[tuple[int, str]] = []
        th = threading.Thread(target=lambda: watch_res.append(guarded(["--mode", "multi", "--go"])), daemon=True)
        th.start()
        self.assertTrue(started_ev.wait(timeout=2.0))
        code_conflict, conflict_resp = rt_race.start_suite_job({
            "kind": "selftest",
            "config": {"mode": "shutter-only", "ff60_engine": "stock_s35", "wake_heal": False},
        })
        self.assertEqual(code_conflict, 409)
        self.assertIn("Auto-Restore", conflict_resp["error"])
        release_ev.set()
        th.join(timeout=3.0)
        self.assertEqual(watch_res[0][0], 0)
        code_ok, _ = rt_race.start_suite_job({
            "kind": "selftest",
            "config": {"mode": "shutter-only", "ff60_engine": "stock_s35", "wake_heal": False},
        })
        self.assertEqual(code_ok, 202)

        # 2. Path redaction handles spaces in usernames & arbitrary drive roots while keeping camera SD paths
        spaced_win = "C:\\" + "Users\\Jane Doe\\Desktop\\BODYDATA.DAT"
        spaced_posix = "/Users" + "/Jane Doe/Documents/log.csv"
        alt_drive = r"D:\Client Secret\Raw Shoot\clip.csv"
        for sample in (spaced_win, spaced_posix, alt_drive):
            red = M.redact_error_paths(f"Failed reading {sample} due to error")
            self.assertNotIn("Jane Doe", red)
            self.assertNotIn("Client Secret", red)
            self.assertIn("<redacted-path>", red)
            self.assertIn("due to error", red)
        cam_msg = M.redact_error_paths("Missing /PRIVATE/CINEMALAB/THERMAL_LOG.CSV on card")
        self.assertIn("/PRIVATE/CINEMALAB/THERMAL_LOG.CSV", cam_msg)

        # 3. IPv6 redaction in scrub_diagnostics_text (preserves ::1, ::, timecodes, VID:PID)
        scrubbed, counts = S.scrub_diagnostics_text(
            "peer=2001:db8:85a3::8a2e:370:7334 ll=fe80::1ff:fe23:4567:890a%eth0 "
            "mapped=::ffff:192.168.1.5 local=::1 unspec=:: tc=01:00:12:08 usb=054C:0E8A"
        )
        self.assertNotIn("2001:db8", scrubbed)
        self.assertNotIn("fe80::", scrubbed)
        self.assertNotIn("192.168.1.5", scrubbed)
        self.assertIn("::1", scrubbed)
        self.assertIn("01:00:12:08", scrubbed)
        self.assertIn("054C:0E8A", scrubbed)
        self.assertGreaterEqual(counts.get("ipv6", 0), 3)

        # 4. JobState.emit_line scrubs host paths & session tokens before snapshot/SSE fanout
        job = S.JobState(
            job_id="abcdef0123456789",
            kind="selftest",
            title="Test",
            mode="multi",
            family="NTSC",
            cli_preview=[],
            _extra_secrets=(self.token,),
        )
        job.emit_line(f"FAIL  Could not open {spaced_win} with token {self.token}")
        snap = job.snapshot()
        joined = "\n".join(snap["lines"])
        self.assertNotIn("Jane Doe", joined)
        self.assertNotIn(self.token, joined)

        # 5. /api/profile/sync-sd relative nonexistent path does NOT leak host CWD or username
        st_rel, rel_err = self._json(
            "POST",
            "/api/profile/sync-sd",
            {"sd_root": "definitely_nonexistent_sd_dir_qa"},
            headers={"X-Hub-Token": self.token},
        )
        self.assertEqual(st_rel, 400)
        self.assertNotIn("C:\\" + "Users\\", json.dumps(rel_err))
        self.assertNotIn("/Users" + "/", json.dumps(rel_err))
        self.assertNotIn(str(Path.cwd()), json.dumps(rel_err))

        # 6. post_bridge_api scan/export catch OSError & redact host paths
        from unittest import mock
        PBA = S._load_post_bridge_module()
        assert PBA is not None
        with mock.patch.object(PBA, "_resolve_clips", side_effect=OSError(f"Permission denied: {spaced_win}")):
            st_sc, d_sc = PBA.scan_payload({"files": []})
            st_ex, d_ex = PBA.export_payload({"files": [], "format": "csv"})
        self.assertEqual(st_sc, 400)
        self.assertEqual(st_ex, 400)
        self.assertNotIn("Jane Doe", d_sc["error"])
        self.assertNotIn("Jane Doe", d_ex["error"])

    def test_security_framing_keepalive_desync_timeouts_and_jobstate_queue(self) -> None:
        import socket

        # 1. Keep-alive desync check on /api/pilot-ap/lock, /api/jobs/<id>/cancel, /api/profile/watch/stop
        smuggled = f"GET /api/safety HTTP/1.1\r\nHost: 127.0.0.1:{self.port}\r\n\r\n".encode("ascii")
        for ep in ("/api/pilot-ap/lock", "/api/jobs/0123456789abcdef/cancel", "/api/profile/watch/stop"):
            req = (
                f"POST {ep} HTTP/1.1\r\n"
                f"Host: 127.0.0.1:{self.port}\r\n"
                f"X-Hub-Token: {self.token}\r\n"
                f"Content-Length: {len(smuggled)}\r\n"
                f"\r\n"
            ).encode("ascii") + smuggled
            with socket.create_connection(("127.0.0.1", self.port), timeout=5) as sock:
                sock.sendall(req)
                out = b""
                while True:
                    chunk = sock.recv(4096)
                    if not chunk:
                        break
                    out += chunk
            txt = out.decode("utf-8", errors="replace")
            self.assertEqual(txt.count("HTTP/1.1 "), 1, msg=f"Desync on {ep}: {txt!r}")
            self.assertTrue(txt.startswith("HTTP/1.1 400"), msg=f"{ep}: {txt[:120]}")

        # 2. Transfer-Encoding -> 501 (on BOTH GET and POST), duplicate Content-Length -> 400, negative Content-Length -> 400 (NOT 413)
        raw_cases = [
            (
                f"GET /api/status HTTP/1.1\r\nHost: 127.0.0.1:{self.port}\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n",
                501,
            ),
            (
                f"POST /api/plan HTTP/1.1\r\nHost: 127.0.0.1:{self.port}\r\nX-Hub-Token: {self.token}\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n",
                501,
            ),
            (
                f"POST /api/plan HTTP/1.1\r\nHost: 127.0.0.1:{self.port}\r\nX-Hub-Token: {self.token}\r\nContent-Length: 2\r\nContent-Length: 2\r\n\r\n{{}}",
                400,
            ),
            (
                f"POST /api/plan HTTP/1.1\r\nHost: 127.0.0.1:{self.port}\r\nX-Hub-Token: {self.token}\r\nContent-Length: -1\r\n\r\n",
                400,
            ),
        ]
        for raw_req, expected_code in raw_cases:
            with socket.create_connection(("127.0.0.1", self.port), timeout=5) as sock:
                sock.sendall(raw_req.encode("ascii"))
                out = b""
                while True:
                    chunk = sock.recv(4096)
                    if not chunk:
                        break
                    out += chunk
            txt = out.decode("utf-8", errors="replace")
            self.assertTrue(txt.startswith(f"HTTP/1.1 {expected_code}"), msg=f"expected {expected_code}, got {txt[:120]}")

        # 3. Handler timeout & server allow_reuse_address
        handler_cls = S.make_handler(self.runtime)
        self.assertEqual(handler_cls.timeout, 30.0)
        self.assertEqual(S.StudioHubHTTPServer.allow_reuse_address, os.name != "nt")

        # 4. JobState.finish() guarantees done + None delivery even on a 100%-full subscriber queue
        job = S.JobState(
            job_id="1234567890abcdef",
            kind="selftest",
            title="QueueFullTest",
            mode="multi",
            family="NTSC",
            cli_preview=[],
        )
        _, sub_q = job.subscribe()
        assert sub_q is not None
        for i in range(600):
            job.emit_line(f"[{i + 1}/600] mod_{i}_c2_v1 -> verdict APPLIED")
        # telemetry_rows must be capped at 512
        self.assertEqual(len(job.snapshot()["telemetry_rows"]), 512)
        self.assertTrue(sub_q.full())
        job.finish(0)
        drained = []
        while not sub_q.empty():
            drained.append(sub_q.get_nowait())
        self.assertIsNone(drained[-1], "None sentinel must never be dropped on full queue")
        self.assertTrue(any(isinstance(ev, tuple) and ev[0] == "done" for ev in drained))

    def test_security_readonly_thermal_demo_nan_types_lut_dedup_and_mlut_dash_name(self) -> None:
        import io
        import zipfile
        from unittest import mock

        auth = {"X-Hub-Token": self.token}

        # 1. GET /api/doctor/thermal-demo MUST stay strictly read-only (never overwrite real shoot CSV)
        real_csv = "elapsed_s,temp_c,batt_mv\n0,35.5,8100\n60,39.2,8050\n"
        st_up, _ = self._json(
            "POST",
            "/api/doctor/thermal-chart",
            {"csv_text": real_csv, "filename": "REAL_SHOOT.CSV"},
            headers=auth,
        )
        self.assertEqual(st_up, 200)
        st_demo, demo_th = self._json("GET", "/api/doctor/thermal-demo")
        self.assertEqual(st_demo, 200)
        self.assertTrue(demo_th["demo"])
        st_zip, _, raw_zip = self._request("GET", "/api/doctor/export-zip", headers=auth)
        self.assertEqual(st_zip, 200)
        with zipfile.ZipFile(io.BytesIO(raw_zip), "r") as zf:
            th_sum = json.loads(zf.read("thermal_summary.json").decode("utf-8"))
        self.assertTrue(th_sum["has_thermal"])
        self.assertFalse(th_sum["demo"])
        self.assertEqual(th_sum["source"], "REAL_SHOOT.CSV")

        # 2. NaN / Infinity rejected in JSON bodies (400) and in .cube files (400)
        for bad_json in (b'{"mode":"multi","x":NaN}', b'{"mode":"multi","x":Infinity}', b'{"mode":"multi","x":-Infinity}'):
            conn = http.client.HTTPConnection("127.0.0.1", self.port, timeout=10)
            try:
                conn.request(
                    "POST",
                    "/api/plan",
                    body=bad_json,
                    headers={"Content-Type": "application/json", "Content-Length": str(len(bad_json)), "X-Hub-Token": self.token},
                )
                r = conn.getresponse()
                r.read()
                self.assertEqual(r.status, 400, msg=bad_json)
            finally:
                conn.close()

        nan_cube = "LUT_3D_SIZE 17\n" + ("NaN 0.0 0.0\n" * (17 ** 3))
        st_nc, nc = self._json("POST", "/api/mlut/inspect", {"cube_text": nan_cube}, headers=auth)
        self.assertEqual(st_nc, 400)
        self.assertFalse(nc["valid"])
        inf_domain_cube = "LUT_3D_SIZE 17\nDOMAIN_MAX Infinity 1.0 1.0\n" + ("0.0 0.0 0.0\n" * (17 ** 3))
        self.assertFalse(M.inspect_cube_text(inf_domain_cube)["valid"])

        # 3. Type confusion guards: non-dict config, non-bool usb_send/go/disp_lut/elevate_macos_usb -> 400
        st_badcfg, _ = self._json("POST", "/api/jobs", {"kind": "selftest", "config": "not-a-dict"}, headers=auth)
        self.assertEqual(st_badcfg, 400)
        st_badelev, _ = self._json("POST", "/api/jobs", {"kind": "selftest", "elevate_macos_usb": "yes"}, headers=auth)
        self.assertEqual(st_badelev, 400)
        demo_cube = M.make_demo_cube_text("T", size=17)
        for bkey in ("usb_send", "go", "disp_lut", "elevate_macos_usb"):
            st_tb, _ = self._json(
                "POST",
                "/api/mlut/push",
                {"cube_text": demo_cube, "slot": 1, bkey: "yes"},
                headers=auth,
            )
            self.assertEqual(st_tb, 400, msg=bkey)

        # 4. Top-level do_GET / do_POST exception handler returns clean 500 JSON (zero traceback leak)
        with mock.patch.object(self.runtime, "status_payload", side_effect=RuntimeError("boom secret_trace")):
            st_500, hdrs_500, raw_500 = self._request("GET", "/api/status")
        self.assertEqual(st_500, 500)
        self.assertIn("application/json", hdrs_500.get("content-type", ""))
        self.assertNotIn("secret_trace", raw_500.decode("utf-8", errors="ignore"))

        # 5. lut_lab_api eliminates duplicate generate_cube_table call & rejects Inf/NaN size cleanly
        LLA = S._load_lut_lab_module()
        assert LLA is not None
        with mock.patch.object(LLA.LG, "generate_cube_table", wraps=LLA.LG.generate_cube_table) as spy_gen:
            st_g, gen_d = LLA.generate_lut_payload({"recipe": "open_filmic_rolloff", "size": 17})
            self.assertEqual(st_g, 200)
            self.assertTrue(gen_d["valid"])
            self.assertEqual(spy_gen.call_count, 1, "generate_cube_table must only be invoked ONCE per generate request")
        for bad_sz in (float("inf"), float("-inf"), float("nan"), 17.5, True):
            st_sz1, _ = LLA.generate_lut_payload({"recipe": "open_filmic_rolloff", "size": bad_sz})
            st_sz2, _ = LLA.forge_compile_payload({"base_recipe": "open_filmic_rolloff", "size": bad_sz})
            self.assertEqual(st_sz1, 400, msg=f"generate size={bad_sz!r}")
            self.assertEqual(st_sz2, 400, msg=f"forge size={bad_sz!r}")

        # 6. start_mlut_push_job passes --name=<safe_name> (safe against leading dashes)
        st_dash, dash_job = self._json(
            "POST",
            "/api/mlut/push",
            {"cube_text": demo_cube, "slot": 2, "name": "--evil-flag", "usb_send": False},
            headers=auth,
        )
        self.assertEqual(st_dash, 202)
        self.assertIn("--name=--evil-flag", dash_job["cli_preview"])
        self.assertNotIn("--name", dash_job["cli_preview"])
        self._wait_job(dash_job["job_id"])

        # 7. _picked_update stores resolved Path and rejects non-string file_ref cleanly
        st_badref, _ = self._json("POST", "/api/setup/check-bodydata", {"file_ref": 12345}, headers=auth)
        self.assertEqual(st_badref, 400)

    def test_camera_wiring_parity_putback_last_pilot_ap_lab_order_ibis_conflict_and_dynamic_steps(self) -> None:
        # 1. Wave 54 relocation (0x00C2FD00..0x00C2FD3F): anamorphic_ibis is now COMPATIBLE with af_spot & highfps_scope,
        #    and conflicts with the 4 menus-only lab engines extending into 0x00C2FD00..0x00C2FD3F.
        self.assertEqual(M.validate_config(M.SuiteConfig(mode="multi", ff60_engine="gate2g", wake_heal=False, anamorphic_ibis=True, af_spot=True)), [])
        self.assertEqual(M.validate_config(M.SuiteConfig(mode="menus-only", ff60_engine="highfps_scope", wake_heal=False, anamorphic_ibis=True)), [])
        for bad_eng, need_pal in (("allfps", False), ("og58k_50p", True), ("og1080_hfr", False), ("lowrs", False)):
            errs_ibis = M.validate_config(M.SuiteConfig(mode="menus-only", pal=need_pal, ff60_engine=bad_eng, wake_heal=False, anamorphic_ibis=True))
            self.assertTrue(any("0x00C2FD00" in e for e in errs_ibis), msg=(bad_eng, errs_ibis))

        # 1b. PAL-only guard rejects og58k_50p on NTSC (matching apply_a7cii_suite.py)
        og58k_spec = M.FF60_ENGINES_BY_ID["og58k_50p"]
        self.assertTrue(og58k_spec.pal_only)
        self.assertFalse(og58k_spec.ntsc_wake_heal_compatible)
        self.assertTrue(og58k_spec.pal_wake_heal_compatible)
        errs_58k_ntsc = M.validate_config(M.SuiteConfig(mode="menus-only", ff60_engine="og58k_50p", pal=False))
        self.assertTrue(any("PAL" in e for e in errs_58k_ntsc), msg=errs_58k_ntsc)
        self.assertFalse(M.wake_heal_eligibility(M.SuiteConfig(mode="menus-only", ff60_engine="og58k_50p", pal=False, wake_heal=True))["eligible"])
        self.assertEqual(M.validate_config(M.SuiteConfig(mode="menus-only", ff60_engine="og58k_50p", pal=True, wake_heal=True)), [])

        # 2. Lab step-order parity: dmmwb4688_c2_v1 MUST come before evffill_c2_v1 & focusmap_og_c2_v1
        for eng in ("allfps", "og6k30p_scope", "og58k_50p"):
            steps = M.build_plan_steps(M.SuiteConfig(mode="menus-only", pal=(eng == "og58k_50p"), ff60_engine=eng, wake_heal=True))
            designs = [s.design for s in steps]
            self.assertEqual(designs[0], "dmmwb4688_c2_v1", msg=eng)
            self.assertLess(designs.index("dmmwb4688_c2_v1"), designs.index("evffill_c2_v1"), msg=eng)
            self.assertLess(designs.index("dmmwb4688_c2_v1"), designs.index("focusmap_og_c2_v1"), msg=eng)

        # 3. Pilot-AP readiness checks sd_card_root/pilot/modules/project_a7cii_bridge.so & includes cinema-lab-core
        self.assertIn("cinema-lab-core", M.PILOT_AP_PROFILES)
        with tempfile.TemporaryDirectory(prefix="a7cii_pilot_ready_") as td_s:
            pilot_root = Path(td_s) / "pilot-ap"
            build_s = pilot_root / "tools" / "build_ap_package.py"
            build_s.parent.mkdir(parents=True)
            build_s.write_text("# stub\n", encoding="utf-8")
            pkg = pilot_root / "dist" / "a7c2-pilot-ap-pkg"
            pkg.mkdir(parents=True)
            (pkg / "pilot_a7c2.so").write_bytes(b"a")
            (pkg / "pilot_ap_flash_a7c2.so").write_bytes(b"b")
            # Stale old path alone must NOT report built
            (pkg / "project_a7cii_bridge.so").write_bytes(b"old")
            r_old = M.inspect_pilot_ap_readiness({"pilot_build_script": build_s})
            self.assertFalse(r_old["package_built"])
            # Real sd_card_root layout reports package_built=True
            real_bridge = pkg / "sd_card_root" / "pilot" / "modules" / "project_a7cii_bridge.so"
            real_bridge.parent.mkdir(parents=True)
            real_bridge.write_bytes(b"real")
            r_new = M.inspect_pilot_ap_readiness({"pilot_build_script": build_s})
            self.assertTrue(r_new["package_built"])
            self.assertIn("cinema-lab-core", r_new["profiles"])

        # 4. Safe Put-Back preserves full build_cli_args when no last_applied_suite.json, and defaults to --putback-last --go when present
        cfg_rich = M.SuiteConfig(
            mode="multi",
            pal=False,
            ff60_engine="gate2g",
            wake_heal=False,
            bt_a2dp=True,
            disabled_modules=frozenset({"scopes"}),
        )
        pb_full = M.format_cli_commands(cfg_rich, action="putback", use_putback_last=False)["argv"]
        self.assertIn("--lab-ff60p-2f", pb_full)
        self.assertIn("--no-wake-heal", pb_full)
        self.assertIn("--bt-a2dp", pb_full)
        self.assertIn("--no-scopes", pb_full)
        self.assertIn("--putback", pb_full)
        self.assertIn("--go", pb_full)
        pb_last = M.format_cli_commands(cfg_rich, action="putback", use_putback_last=True)["argv"]
        self.assertEqual(pb_last, ["--putback-last", "--go"])

        # Live runtime putback switches automatically to --putback-last --go when last_applied_suite.json exists
        with tempfile.TemporaryDirectory(prefix="a7cii_pblast_") as td_s:
            ws_root = Path(td_s)
            suite_stub = ws_root / "tools" / "apply_a7cii_suite.py"
            suite_stub.parent.mkdir(parents=True)
            suite_stub.write_text("# '--putback' '--putback-last'\n", encoding="utf-8")
            seen_argv: list[list[str]] = []

            def _capture_runner(_kind, argv, job):
                seen_argv.append(list(argv))
                self.assertIn("--recovery-nonce", argv)
                self.assertIn(job.recovery_nonce, argv)
                job.emit_line(f"{S.RECOVERY_TOKEN_RESTORED} [nonce={job.recovery_nonce}]")
                return 0

            rt_pb = S.StudioHubRuntime(
                require_token=False,
                tool_paths={"suite_script": suite_stub},
                custom_runner=_capture_runner,
            )
            # Without manifest -> preserves full flags
            c1, j1 = rt_pb.start_suite_job({"kind": "putback", "config": {"mode": "multi", "ff60_engine": "gate2g", "wake_heal": False, "bt_a2dp": True}})
            self.assertEqual(c1, 202)
            self.assertIn("--lab-ff60p-2f", j1["cli_preview"])
            self.assertIn("--bt-a2dp", j1["cli_preview"])
            # Wait for job finish
            deadline = time.time() + 3.0
            while time.time() < deadline and rt_pb.get_job(j1["job_id"]).snapshot()["status"] == "running":
                time.sleep(0.02)

            # With valid last_applied_suite.json -> defaults to --putback-last --go & exact saved step count
            manifest = ws_root / "a7cii-open-gate-test" / "windows" / "camera_private" / "last_applied_suite.json"
            manifest.parent.mkdir(parents=True)
            manifest.write_text(json.dumps({
                "mode": "multi",
                "family": "NTSC",
                "steps": [[19, "shutter_dial_c2_v22", "0" * 64], [37, "scope_osd_c2_v1", "1" * 64]],
            }), encoding="utf-8")
            c2, j2 = rt_pb.start_suite_job({"kind": "putback", "config": {"mode": "multi", "ff60_engine": "gate2g", "wake_heal": True}})
            self.assertEqual(c2, 202)
            self.assertEqual(j2["cli_preview"], ["--putback-last", "--go"])
            self.assertEqual(j2["total_steps"], 2)

        # 5. Dynamic setup_workspace PROFILES total_steps denominators (not hardcoded 101/62)
        dummy_bd = Path(self._tmpdir.name) / "BODYDATA_DYN.DAT"
        dummy_bd.write_bytes(b"TEST")
        expected_setup_min = {'all': 124, 'flagship': 74, 'menus-only': 64, 'shutter-only': 1}
        for prof, min_n in expected_setup_min.items():
            self.assertGreaterEqual(S._dynamic_setup_total_steps(prof), min_n, msg=prof)
        ntsc_tele = S._dynamic_telemetry_total_steps("NTSC")
        pal_tele = S._dynamic_telemetry_total_steps("PAL")
        self.assertEqual(ntsc_tele, pal_tele)
        self.assertGreaterEqual(ntsc_tele, 61)

    def test_wave54_magic_lut_clip_flags_multicam_provenance_and_model(self) -> None:
        """Wave 54 end-to-end tests: Magic LUT push, CLIP_FLAGS selects_only, Multi-Cam Sync REC, Ed25519 Provenance & model toggles."""
        import base64
        import hashlib
        from types import SimpleNamespace
        from unittest import mock

        auth = {"X-Hub-Token": self.token}
        bad_origin = {**auth, "Origin": "https://evil.example"}

        # ── 1. Wave 54 Studio Hub Model Toggles (--xhalf, --provenance) ─────
        self.assertEqual(M.EXPECTED_HELPERS_TOTAL, 431)
        st_w54, plan_w54 = self._json(
            "POST",
            "/api/plan",
            {
                "mode": "multi",
                "pal": False,
                "ff60_engine": "gate2g",
                "wake_heal": True,
                "step_crop": True,
                "xhalf": True,
                "provenance": True,
            },
            headers=auth,
        )
        self.assertEqual(st_w54, 200, msg=plan_w54)
        self.assertTrue(plan_w54["wake_heal"]["active"])
        designs_w54 = [s["design"] for s in plan_w54["steps"]]
        self.assertEqual(designs_w54.count("xhalf_diptych_c2_v1"), 1)
        self.assertEqual(designs_w54.count("provenance_sign_c2_v1"), 1)
        self.assertLess(designs_w54.index("step_crop_c2_v1"), designs_w54.index("xhalf_diptych_c2_v1"))
        self.assertLess(designs_w54.index("xhalf_diptych_c2_v1"), designs_w54.index("provenance_sign_c2_v1"))
        self.assertLess(designs_w54.index("provenance_sign_c2_v1"), designs_w54.index("cinema_lab_label_c2_v1"))
        self.assertIn("--xhalf", plan_w54["command"]["argv"])
        self.assertIn("--provenance", plan_w54["command"]["argv"])

        for bad_opt in ("xhalf", "provenance"):
            st_sh, _ = self._json("POST", "/api/plan", {"mode": "shutter-only", bad_opt: True}, headers=auth)
            self.assertEqual(st_sh, 400, msg=bad_opt)

        # ── 2. Lumix Magic LUT 1-Click Reference Photo -> Live EVF Push ─────
        # Build a tiny deterministic 16x16 P6 PPM reference image (warm amber highlights + cool shadows)
        ppm_hdr = b"P6\n16 16\n255\n"
        ppm_px = bytearray()
        for y in range(16):
            for x in range(16):
                ppm_px.extend((min(255, 40 + x * 13), min(255, 30 + y * 12), min(255, 160 - x * 6)))
        ref_ppm = ppm_hdr + bytes(ppm_px)
        ref_b64 = base64.b64encode(ref_ppm).decode("ascii")

        # Auth & origin checks
        self.assertEqual(self._json("POST", "/api/luts/magic-push", {"image_b64": ref_b64})[0], 401)
        self.assertEqual(self._json("POST", "/api/luts/magic-push", {"image_b64": ref_b64}, headers=bad_origin)[0], 403)

        # Validation & path-traversal / UNC security checks
        for bad_body in (
            {},
            {"image_b64": ref_b64, "slot": 0},
            {"image_b64": ref_b64, "slot": 17},
            {"image_b64": ref_b64, "slot": True},
            {"image_b64": ref_b64, "push_live": "yes"},
            {"image_path": "../secret.ppm", "slot": 1},
            {"image_path": r"\\server\share\ref.ppm", "slot": 1},
            {"image_path": str(Path(self._tmpdir.name) / "missing_ref.ppm"), "slot": 1},
        ):
            st_b, b_res = self._json("POST", "/api/luts/magic-push", bad_body, headers=auth)
            self.assertEqual(st_b, 400, msg=(bad_body, b_res))
            self.assertNotIn("C:\\" + "Users\\", json.dumps(b_res))

        # Preview mode (push_live=False) via base64
        st_mp, mp = self._json(
            "POST",
            "/api/luts/magic-push",
            {"image_b64": ref_b64, "lut_name": "Sunset_Gold", "slot": 4, "push_live": False},
            headers=auth,
        )
        self.assertEqual(st_mp, 200, msg=mp)
        self.assertTrue(mp["valid"])
        self.assertFalse(mp["push_live"])
        self.assertFalse(mp["pushed"])
        self.assertEqual(mp["slot"], 4)
        self.assertEqual(mp["ipsx_bytes"], 48128)
        self.assertTrue(mp["ipsx_verified"])
        self.assertIn("LUT_3D_SIZE 33", mp["cube_text"])
        self.assertEqual(len(base64.b64decode(mp["ipsx_b64"])), 48128)
        self.assertEqual(mp["nand_writes"], 0)
        self.assertIsInstance(mp.get("palette"), dict)

        # Local image_path mode (push_live=False)
        local_ref = Path(self._tmpdir.name) / "magic_ref.ppm"
        local_ref.write_bytes(ref_ppm)
        st_mp_p, mp_p = self._json(
            "POST",
            "/api/lut-lab/magic-push",
            {"image_path": str(local_ref), "lut_name": "Path_Clone", "slot": 2, "push_live": False},
            headers=auth,
        )
        self.assertEqual(st_mp_p, 200, msg=mp_p)
        self.assertEqual(mp_p["ipsx_bytes"], 48128)
        self.assertNotIn(str(self._tmpdir.name), json.dumps(mp_p))

        # Live push mode (push_live=True) launches push_mlut_cube.py job + returns preview metrics
        st_live, live_res = self._json(
            "POST",
            "/api/luts/magic-push",
            {
                "image_b64": ref_b64,
                "lut_name": "EVF_Live_Clone",
                "slot": 7,
                "push_live": True,
                "usb_send": True,
            },
            headers=auth,
        )
        self.assertEqual(st_live, 202, msg=live_res)
        self.assertTrue(live_res["valid"])
        self.assertTrue(live_res["push_live"])
        self.assertTrue(live_res["pushed"])
        self.assertEqual(live_res["slot"], 7)
        self.assertEqual(live_res["ipsx_bytes"], 48128)
        self.assertIn("push_mlut_cube.py", live_res["cli_preview"])
        self.assertIn("--usb-send", live_res["cli_preview"])
        self.assertIn("--slot", live_res["cli_preview"])
        self.assertIn("7", live_res["cli_preview"])
        snap_mlut = self._wait_job(live_res["job_id"])
        self.assertEqual(snap_mlut["status"], "succeeded")

        # ── 3. Sony A1 II Clip Flagging (KEEP / OK / NG) & Selects-Only ─────
        st_d_all, d_all = self._json("GET", "/api/post-bridge/demo")
        self.assertEqual(st_d_all, 200)
        self.assertEqual(d_all["summary"]["total_clips"], 3)
        self.assertEqual(d_all["summary"]["rating_counts"], {"KEEP": 1, "OK": 1, "NG": 1, "UNRATED": 0})
        self.assertEqual({c["clip_stem"]: c["rating"] for c in d_all["clips"]}, {"C0001": "KEEP", "C0002": "OK", "C0003": "NG"})

        st_d_sel, d_sel = self._json("GET", "/api/post-bridge/demo?selects_only=true")
        self.assertEqual(st_d_sel, 200)
        self.assertTrue(d_sel["selects_only"])
        self.assertEqual(d_sel["summary"]["total_clips"], 2)
        self.assertEqual([c["clip_stem"] for c in d_sel["clips"]], ["C0001", "C0002"])

        for fmt in ("csv", "ale", "edl", "fcpxml"):
            st_fe, fe = self._json("GET", f"/api/post-bridge/demo?format={fmt}&selects_only=true")
            self.assertEqual(st_fe, 200, msg=fmt)
            self.assertTrue(fe["selects_only"])
            self.assertIn("C0001", fe["content"])
            self.assertIn("C0002", fe["content"])
            self.assertNotIn("C0003", fe["content"])

        flags_csv = (
            "clip_name,rating,smpte_tc,scene,take,utc_epoch\n"
            "C0101,KEEP,01:00:00:00,1A,1,1767225600\n"
            "C0102,NG,01:01:00:00,1A,2,1767225660\n"
        )
        pb_files = [
            {"name": "C0101_SLATE.JSON", "content": json.dumps({"clip": "C0101", "roll": 1, "scene": "1A", "take": 1, "tc": "01:00:00:00"})},
            {"name": "C0102_SLATE.JSON", "content": json.dumps({"clip": "C0102", "roll": 1, "scene": "1A", "take": 2, "tc": "01:01:00:00"})},
            {"name": "CLIP_FLAGS.CSV", "content": flags_csv},
        ]
        st_pe, pe = self._json(
            "POST",
            "/api/post-bridge/export",
            {"files": pb_files, "format": "csv", "selects_only": True},
            headers=auth,
        )
        self.assertEqual(st_pe, 200, msg=pe)
        self.assertIn("C0101", pe["content"])
        self.assertIn("KEEP", pe["content"])
        self.assertNotIn("C0102", pe["content"])

        # ── 4. RED / Multi-Cam LAN Sync REC (RFC1918 Fence + Auth) ──────────
        valid_mc = {"target": "192.168.1.255", "action": "start", "pin": 7201, "seq": 1, "fps": "23.976"}
        self.assertEqual(self._json("POST", "/api/multicam/sync-rec", valid_mc)[0], 401)
        self.assertEqual(self._json("POST", "/api/multicam/sync-rec", valid_mc, headers=bad_origin)[0], 403)

        # RFC1918 LAN fence rejects public / multicast / unspecified / hostname targets
        for bad_ip in ("8.8.8.8", "1.1.1.1", "172.32.0.1", "0.0.0.0", "224.0.0.1", "example.com", "192.168.1.50,8.8.8.8"):
            st_ip, ip_res = self._json("POST", "/api/multicam/sync-rec", {**valid_mc, "target": bad_ip}, headers=auth)
            self.assertEqual(st_ip, 400, msg=(bad_ip, ip_res))

        # Input validation (bad action, pin, seq, fps)
        for bad_mc in (
            {**valid_mc, "action": "pause"},
            {**valid_mc, "pin": 0},
            {**valid_mc, "pin": "notdigits"},
            {**valid_mc, "pin": True},
            {**valid_mc, "seq": 0},
            {**valid_mc, "seq": True},
            {**valid_mc, "fps": "120"},
            {"action": "start", "pin": 7201, "seq": 1},
        ):
            self.assertEqual(self._json("POST", "/api/multicam/sync-rec", bad_mc, headers=auth)[0], 400, msg=bad_mc)

        # Graceful 503 if send_sync_rec is absent
        with mock.patch.object(S, "_load_tc_beacon_sender_module", return_value=SimpleNamespace()):
            st_503, res_503 = self._json("POST", "/api/multicam/sync-rec", valid_mc, headers=auth)
            self.assertEqual(st_503, 503, msg=res_503)

        # Success 200 on RFC1918 target (start + stop); PIN MUST NOT be echoed in response
        sent_calls: list[dict] = []

        def fake_send_sync_rec(targets, action, pin, seq, **kwargs):
            sent_calls.append({"targets": list(targets), "action": action, "pin": pin, "seq": seq, **kwargs})
            return {
                "ok": True,
                "action": action,
                "cmd": 1 if action == "start" else 2,
                "seq": seq,
                "tc": "12:34:56:00",
                "fps": "23.976",
                "targets": list(targets),
                "port": kwargs.get("port", 9042),
                "packets_sent": len(targets) * kwargs.get("repeat", 1),
                "packet_bytes": 36,
                "pin_tag_hex": "deadbeef",
                "sender_id": 0x5443,
            }

        with mock.patch.object(S, "_load_tc_beacon_sender_module", return_value=SimpleNamespace(send_sync_rec=fake_send_sync_rec)):
            st_s1, s1 = self._json(
                "POST",
                "/api/multicam/sync-rec",
                {"targets": ["192.168.1.50", "10.0.0.12"], "action": "start", "pin": "849201", "seq": 11, "fps": "23.976"},
                headers=auth,
            )
            self.assertEqual(st_s1, 200, msg=s1)
            self.assertTrue(s1["valid"])
            self.assertEqual(s1["action"], "start")
            self.assertEqual(s1["packets_sent"], 2)
            self.assertNotIn("849201", json.dumps(s1))
            self.assertNotIn("pin", s1)

            st_s2, s2 = self._json(
                "POST",
                "/api/multicam/sync-rec",
                {"target": "172.16.4.25", "action": "stop", "pin": 849201, "seq": 12, "fps": "29.97df"},
                headers=auth,
            )
            self.assertEqual(st_s2, 200, msg=s2)
            self.assertEqual(s2["action"], "stop")
            self.assertEqual(sent_calls[-1]["fps_code"], 4)

        # ── 5. Local Ed25519 Capture Provenance Verifier ────────────────────
        self.assertEqual(self._json("POST", "/api/provenance/verify", {})[0], 401)
        self.assertEqual(self._json("POST", "/api/provenance/verify", {}, headers=bad_origin)[0], 403)

        # Graceful 503 when verify_provenance.py is absent
        with mock.patch.object(S, "_load_verify_provenance_module", return_value=None):
            st_pv503, pv503 = self._json("POST", "/api/provenance/verify", {"media_b64": "AAAA", "sidecar_text": "{}"}, headers=auth)
            self.assertEqual(st_pv503, 503, msg=pv503)
            self.assertFalse(pv503["verified"])

        # Deterministic fake Ed25519 verifier matching @provenance-sign contract
        test_media = b"FAKE_JPEG_CAPTURE_BYTES_WAVE54"
        test_sha = hashlib.sha256(test_media).hexdigest()
        test_pub = "a" * 64
        test_sig = "b" * 128
        valid_sidecar = json.dumps({
            "claim": {
                "schema": "a7cii-prov-v1",
                "camera": "ILCE-7CM2",
                "fw": "2.01",
                "file": "DSC00001.JPG",
                "size": len(test_media),
                "sha256": test_sha,
                "utc": 1767225600,
                "pubkey": test_pub,
            },
            "sig": test_sig,
        })

        def _fake_verify_bytes(data: bytes, sc_text: str, pubkey_hex=None):
            sc = json.loads(sc_text)
            cl = sc["claim"]
            actual = hashlib.sha256(data).hexdigest()
            sha_ok = actual == cl["sha256"]
            sz_ok = len(data) == cl["size"]
            pk_ok = (pubkey_hex is None) or (pubkey_hex.lower() == cl["pubkey"].lower())
            sig_ok = sc.get("sig") == test_sig
            ok = sha_ok and sz_ok and pk_ok and sig_ok
            return {
                "verified": ok,
                "status": "VERIFIED AUTHENTIC" if ok else "TAMPERED",
                "reason": "All checks passed." if ok else "SHA-256 mismatch.",
                "claim": cl,
                "sha256_match": sha_ok,
                "size_match": sz_ok,
                "sig_valid": sig_ok,
                "pubkey_match": pk_ok,
                "actual_sha256": actual,
                "actual_size": len(data),
                "claimed_sha256": cl["sha256"],
                "pubkey": cl["pubkey"],
                "sig": sc.get("sig"),
            }

        def _fake_verify_path(mp_s, sp_s, pubkey_hex=None):
            return _fake_verify_bytes(Path(mp_s).read_bytes(), Path(sp_s).read_text(encoding="utf-8"), pubkey_hex=pubkey_hex)

        fake_vp = SimpleNamespace(verify_media_provenance=_fake_verify_path, verify_bytes_provenance=_fake_verify_bytes)
        with mock.patch.object(S, "_load_verify_provenance_module", return_value=fake_vp):
            # Path security & pubkey validation
            for bad_pv in (
                {},
                {"media_path": "../escape.jpg"},
                {"media_path": r"\\srv\share\a.jpg"},
                {"media_b64": base64.b64encode(test_media).decode("ascii"), "sidecar_text": valid_sidecar, "pubkey_hex": "not-64-hex"},
                {"media_path": str(Path(self._tmpdir.name) / "nonexistent.jpg")},
            ):
                st_bp, bp = self._json("POST", "/api/provenance/verify", bad_pv, headers=auth)
                self.assertEqual(st_bp, 400, msg=(bad_pv, bp))
                self.assertNotIn("C:\\" + "Users\\", json.dumps(bp))

            # Local path verification (auto-discovers <media>.prov.json) -> VERIFIED AUTHENTIC
            m_file = Path(self._tmpdir.name) / "DSC00001.JPG"
            s_file = Path(self._tmpdir.name) / "DSC00001.JPG.prov.json"
            m_file.write_bytes(test_media)
            s_file.write_text(valid_sidecar, encoding="utf-8")
            st_ok1, ok1 = self._json("POST", "/api/provenance/verify", {"media_path": str(m_file), "pubkey_hex": test_pub}, headers=auth)
            self.assertEqual(st_ok1, 200, msg=ok1)
            self.assertTrue(ok1["verified"])
            self.assertEqual(ok1["status"], "VERIFIED AUTHENTIC")
            self.assertNotIn(str(self._tmpdir.name), json.dumps(ok1))

            # Browser upload verification -> VERIFIED AUTHENTIC
            st_ok2, ok2 = self._json(
                "POST",
                "/api/provenance/verify",
                {"media_b64": base64.b64encode(test_media).decode("ascii"), "sidecar_text": valid_sidecar, "media_name": "DSC00001.JPG"},
                headers=auth,
            )
            self.assertEqual(st_ok2, 200, msg=ok2)
            self.assertTrue(ok2["verified"])
            self.assertEqual(ok2["status"], "VERIFIED AUTHENTIC")

            # Tampered bytes -> TAMPERED
            tampered_b64 = base64.b64encode(test_media + b"!").decode("ascii")
            st_tm, tm = self._json(
                "POST",
                "/api/provenance/verify",
                {"media_b64": tampered_b64, "sidecar_text": valid_sidecar},
                headers=auth,
            )
            self.assertEqual(st_tm, 200, msg=tm)
            self.assertFalse(tm["verified"])
            self.assertEqual(tm["status"], "TAMPERED")
            self.assertFalse(tm["sha256_match"])

        # ── 6. Wave 54 Static UI Contract ───────────────────────────────────
        html_txt = (HERE / "static" / "index.html").read_text(encoding="utf-8")
        app_txt = (HERE / "static" / "app.js").read_text(encoding="utf-8")
        pb_txt = (HERE / "static" / "post_bridge_panel.js").read_text(encoding="utf-8")
        for eid in ("opt-xhalf", "opt-provenance", "magic-lut-card", "multicam-sync-card", "provenance-verify-card"):
            self.assertIn(f'id="{eid}"', html_txt)
        for ep in ("/api/luts/magic-push", "/api/multicam/sync-rec", "/api/provenance/verify"):
            self.assertIn(ep, app_txt)
        self.assertIn("pb-selects-only", pb_txt)
        self.assertIn("CLIP_FLAGS.CSV", pb_txt)

    def _wait_job(self, job_id: str, timeout: float = 5.0) -> dict:
        deadline = time.time() + timeout
        while time.time() < deadline:
            st, snap = self._json("GET", f"/api/jobs/{job_id}")
            self.assertEqual(st, 200)
            if snap["status"] != "running":
                return snap
            time.sleep(0.04)
        self.fail(f"Job {job_id} did not finish within {timeout}s")


class TestMacosLeastPrivilegeUsbAndVenv(unittest.TestCase):
    def test_platform_driver_notice_and_cli_posix_sudo(self) -> None:
        notice = M.platform_driver_notice("darwin")
        self.assertIn("Least-Privilege", notice["title"])
        joined = " ".join(notice["steps"]).lower()
        self.assertIn("never start the web server with sudo", joined)
        self.assertIn("054c:0e8a", joined)

        cfg = M.SuiteConfig(mode="multi", pal=False, ff60_engine="gate2g", wake_heal=True)
        go_cmd = M.format_cli_commands(cfg, action="go")
        self.assertTrue(str(go_cmd["posix_sudo"]).startswith("sudo python3 -B tools/apply_a7cii_suite.py "))
        st_cmd = M.format_cli_commands(cfg, action="selftest")
        self.assertIsNone(st_cmd["posix_sudo"])

    def test_macos_usb_needs_admin_and_error_detection(self) -> None:
        self.assertTrue(S.macos_usb_needs_admin(platform_name="darwin", euid=501))
        self.assertFalse(S.macos_usb_needs_admin(platform_name="darwin", euid=0))
        self.assertFalse(S.macos_usb_needs_admin(platform_name="win32", euid=501))
        self.assertFalse(S.macos_usb_needs_admin(platform_name="linux", euid=1000))

        self.assertTrue(S.is_macos_usb_permission_error([
            "StopTest: macOS holds the camera with its own mass-storage driver, and taking it over needs admin rights."
        ]))
        self.assertFalse(S.is_macos_usb_permission_error(["ALL 68 STEPS PASSED ONE-SESSION SELFTEST"]))

    def test_build_macos_privileged_usb_command_strict_allowlist(self) -> None:
        with tempfile.TemporaryDirectory(prefix="a7cii_mac_priv_test_") as td_s:
            td = Path(td_s)
            suite = td / "apply_a7cii_suite.py"
            suite.write_text("# stub\n", encoding="utf-8")
            if os.name == "posix":
                os.chmod(suite, 0o644)
            other = td / "evil.py"
            other.write_text("# stub\n", encoding="utf-8")
            log_p = td / "session.log"
            py_p = td / "python3"
            py_p.write_text("", encoding="utf-8")

            cmd = S.build_macos_privileged_usb_command(
                py_exe=py_p,
                script_path=suite,
                argv=["--mode", "multi", "--go"],
                cwd=td,
                log_file=log_p,
                allowed_scripts=[suite],
            )
            self.assertEqual(cmd[0], "/usr/bin/osascript")
            self.assertIn("on run argv", cmd)
            self.assertIn("--", cmd)
            shell_cmd = cmd[-1]
            self.assertIn("PYTHONDONTWRITEBYTECODE=1 PYTHONUNBUFFERED=1", shell_cmd)
            self.assertIn("--go", shell_cmd)
            self.assertNotIn("apply_a7cii_suite.py", cmd[4])  # Zero AppleScript interpolation

            # Reject non-allowlisted script
            with self.assertRaises(ValueError):
                S.build_macos_privileged_usb_command(
                    py_exe=py_p,
                    script_path=other,
                    argv=["--go"],
                    cwd=td,
                    log_file=log_p,
                    allowed_scripts=[suite, other],
                )

            # Reject offline (non-live-USB) command
            with self.assertRaises(ValueError):
                S.build_macos_privileged_usb_command(
                    py_exe=py_p,
                    script_path=suite,
                    argv=["--mode", "multi", "--selftest"],
                    cwd=td,
                    log_file=log_p,
                    allowed_scripts=[suite],
                )

            # Reject newline injection in token
            with self.assertRaises(ValueError):
                S.build_macos_privileged_usb_command(
                    py_exe=py_p,
                    script_path=suite,
                    argv=["--go", "foo\nid"],
                    cwd=td,
                    log_file=log_p,
                    allowed_scripts=[suite],
                )

    def test_jobstate_marks_needs_macos_admin_on_driver_refusal(self) -> None:
        job = S.JobState(
            job_id="0123456789abcdef",
            kind="apply",
            title="Apply",
            mode="multi",
            family="NTSC",
            cli_preview=["--mode", "multi", "--go"],
        )
        job.emit_line("Stage one_session: stopped (macOS holds the camera with its own mass-storage driver, and taking it over needs admin rights)")
        job.finish(1)
        snap = job.snapshot()
        self.assertTrue(snap["needs_macos_admin"])
        self.assertEqual(snap["macos_usb_error_kind"], "needs_driver_detach_admin")
        self.assertIn("Authorize macOS USB driver detach", snap["error"])

    def test_macos_tty_detection_and_elevation_mode_resolution(self) -> None:
        self.assertFalse(S.macos_has_controlling_tty(platform_name="win32"))
        self.assertFalse(S.macos_has_controlling_tty(platform_name="linux"))
        self.assertTrue(S.macos_has_controlling_tty(platform_name="darwin", tty_open_fn=lambda: -1))
        def _deny() -> int:
            raise OSError("Device not configured")
        self.assertFalse(S.macos_has_controlling_tty(platform_name="darwin", tty_open_fn=_deny))

        self.assertEqual(S.resolve_macos_usb_elevation_mode("auto", has_tty=True), "tty_sudo")
        self.assertEqual(S.resolve_macos_usb_elevation_mode("auto", has_tty=False), "osascript")
        self.assertEqual(S.resolve_macos_usb_elevation_mode("tty_sudo", has_tty=False), "tty_sudo")
        self.assertEqual(S.resolve_macos_usb_elevation_mode("osascript", has_tty=True), "osascript")
        with self.assertRaises(ValueError):
            S.resolve_macos_usb_elevation_mode("root_shell", has_tty=True)

    def test_build_macos_tty_sudo_usb_command_strict_allowlist(self) -> None:
        with tempfile.TemporaryDirectory(prefix="a7cii_mac_tty_sudo_") as td_s:
            td = Path(td_s)
            suite = td / "apply_a7cii_suite.py"
            suite.write_text("# stub\n", encoding="utf-8")
            if os.name == "posix":
                os.chmod(suite, 0o644)
            other = td / "evil.py"
            other.write_text("# stub\n", encoding="utf-8")
            py_p = td / "python3"
            py_p.write_text("", encoding="utf-8")

            cmd = S.build_macos_tty_sudo_usb_command(
                py_exe=py_p,
                script_path=suite,
                argv=["--mode", "multi", "--go"],
                cwd=td,
                allowed_scripts=[suite],
            )
            self.assertEqual(cmd[:3], ["/usr/bin/sudo", "-k", "-H"])
            self.assertIn("--", cmd)
            self.assertIn("/usr/bin/env", cmd)
            self.assertIn("PYTHONDONTWRITEBYTECODE=1", cmd)
            self.assertIn("PYTHONUNBUFFERED=1", cmd)
            self.assertIn("--go", cmd)

            # Reject non-allowlisted script
            with self.assertRaises(ValueError):
                S.build_macos_tty_sudo_usb_command(
                    py_exe=py_p, script_path=other, argv=["--go"], cwd=td, allowed_scripts=[suite, other]
                )
            # Reject offline selftest (must require --go or --usb-send)
            with self.assertRaises(ValueError):
                S.build_macos_tty_sudo_usb_command(
                    py_exe=py_p, script_path=suite, argv=["--selftest"], cwd=td, allowed_scripts=[suite]
                )
            # Reject control-char injection
            with self.assertRaises(ValueError):
                S.build_macos_tty_sudo_usb_command(
                    py_exe=py_p, script_path=suite, argv=["--go", "x\nid"], cwd=td, allowed_scripts=[suite]
                )

    def test_classify_macos_usb_errors_and_preserve_raw_usb_error(self) -> None:
        # 1. Issue #13 post-detach TCC denial under osascript must NOT be masked as "macOS authorization error"
        job_tcc = S.JobState(
            job_id="1111111111111111",
            kind="apply",
            title="Apply",
            mode="multi",
            family="NTSC",
            cli_preview=["--mode", "multi", "--go"],
        )
        job_tcc.macos_usb_elevation_used = "osascript"
        job_tcc.emit_line("Sony DSC is a camera in mass storage mode (054c:0e8a)")
        job_tcc.emit_line("Switching to service mode")
        job_tcc.emit_line("Stage one_session_69steps: failed (GenericUsbException: Access denied)")
        job_tcc.finish(1)
        snap_tcc = job_tcc.snapshot()
        self.assertEqual(snap_tcc["macos_usb_error_kind"], "tcc_interface_denied")
        self.assertFalse(snap_tcc["needs_macos_admin"])
        self.assertIn("GenericUsbException", snap_tcc["error"])
        self.assertIn("sudo -k -H", snap_tcc["error"])
        self.assertNotIn("macOS authorization error", snap_tcc["error"])

        # 2. Explicit IOKit/TCC denial string
        kind, raw_err, friendly = S.classify_macos_usb_error([
            "tccd: kTCCServiceSystemPolicyRemovableVolumes denied iokit-open-service IOUSBHostInterface"
        ])
        self.assertEqual(kind, "tcc_interface_denied")
        self.assertIsNotNone(raw_err)
        self.assertIn("IOUSBHostInterface", friendly or "")

        # 3. User cancelled admin prompt
        kind_c, _, msg_c = S.classify_macos_usb_error([
            "execution error: User canceled. (-128)"
        ], elevation_method="osascript")
        self.assertEqual(kind_c, "admin_cancelled")
        self.assertIn("cancelled", (msg_c or "").lower())

        # 4. USB timeout / no answer
        kind_t, raw_t, msg_t = S.classify_macos_usb_error([
            "Stage one_session_69steps: stopped (StopTest: the write got no answer; the result is not read)"
        ], elevation_method="tty_sudo")
        self.assertEqual(kind_t, "usb_timeout")
        self.assertIn("no answer", (raw_t or "").lower())
        self.assertIn("timed out", (msg_t or "").lower())

    def test_status_exposes_macos_tty_and_jobs_validates_elevation_mode(self) -> None:
        rt = S.StudioHubRuntime(require_token=False, custom_runner=lambda _k, _a, _j: 0)
        st = rt.status_payload()
        self.assertIn("macos_has_tty", st)
        self.assertIn("macos_usb_elevation_mode", st)
        self.assertIn(st["macos_usb_elevation_mode"], ("tty_sudo", "osascript", "none"))

        code_bad, resp_bad = rt.start_suite_job({
            "kind": "selftest",
            "config": {"mode": "multi", "ff60_engine": "gate2g", "wake_heal": True},
            "macos_elevation_mode": "invalid_mode",
        })
        self.assertEqual(code_bad, 400)
        self.assertIn("Invalid macos_elevation_mode", resp_bad["error"])

        code_ok, resp_ok = rt.start_suite_job({
            "kind": "selftest",
            "config": {"mode": "multi", "ff60_engine": "gate2g", "wake_heal": True},
            "macos_elevation_mode": "tty_sudo",
        })
        self.assertEqual(code_ok, 202)
        self.assertIn("job_id", resp_ok)

    def test_windows_no_window_kwargs_and_hidden_powershell_flag(self) -> None:
        seen_cmds: list[list[str]] = []

        def fake_runner(cmd: list[str], **_kw: Any) -> Any:
            seen_cmds.append(list(cmd))
            class _R:
                stdout = "[]"
            return _R()

        cams, err = M.detect_usb_cameras(platform_name="win32", runner=fake_runner)
        self.assertIsNone(err)
        self.assertEqual(cams, [])
        self.assertEqual(len(seen_cmds), 1)
        self.assertIn("-WindowStyle", seen_cmds[0])
        self.assertIn("Hidden", seen_cmds[0])

        # POSIX always returns empty dict; Windows returns CREATE_NO_WINDOW + SW_HIDE
        self.assertEqual(M.win_no_window_subprocess_kwargs("darwin"), {})
        self.assertEqual(M.win_no_window_subprocess_kwargs("linux"), {})
        if os.name == "nt":
            import subprocess as _sp
            kw = M.win_no_window_subprocess_kwargs("win32")
            self.assertEqual(kw.get("creationflags"), getattr(_sp, "CREATE_NO_WINDOW", 0))
            self.assertIn("startupinfo", kw)

            # Native Win32 SetupAPI poll must NEVER spawn powershell.exe / subprocess.run
            orig_run = _sp.run
            def _forbid_subprocess(*_a: Any, **_k: Any) -> Any:
                raise AssertionError("Windows USB polling must use native setupapi.dll (0 subprocesses)!")
            _sp.run = _forbid_subprocess  # type: ignore[assignment]
            try:
                live_cams, live_err = M.detect_usb_cameras(platform_name="win32")
            finally:
                _sp.run = orig_run  # type: ignore[assignment]
            self.assertIsNone(live_err)
            self.assertIsInstance(live_cams, list)

    def test_pilot_ap_server_enforced_two_step_double_confirmation_gate(self) -> None:
        rt = S.StudioHubRuntime(require_token=False, custom_runner=lambda _k, _a, _j: 0)
        st0 = rt.pilot_ap_status_payload()
        self.assertFalse(st0["unlocked"])
        self.assertEqual(st0["readiness"]["cp_nand_writes"], 0)

        # Locked -> action strictly rejected with 403
        code_locked, resp_locked = rt.start_pilot_ap_action_job({"action": "build_package"})
        self.assertEqual(code_locked, 403)
        self.assertIn("locked", resp_locked["error"].lower())

        # Missing Step 2 -> rejected with 400, remains locked
        c1, _ = rt.unlock_pilot_ap_payload({"confirm_step_1": True, "confirm_step_2": False, "ack_phrase": M.PILOT_AP_ACK_PHRASE})
        self.assertEqual(c1, 400)
        self.assertFalse(rt.pilot_ap_status_payload()["unlocked"])

        # Wrong phrase -> rejected with 400, remains locked
        c2, _ = rt.unlock_pilot_ap_payload({"confirm_step_1": True, "confirm_step_2": True, "ack_phrase": "sure"})
        self.assertEqual(c2, 400)
        self.assertFalse(rt.pilot_ap_status_payload()["unlocked"])

        # Both confirmations + exact phrase -> unlocked for session
        c3, st3 = rt.unlock_pilot_ap_payload({"confirm_step_1": True, "confirm_step_2": True, "ack_phrase": M.PILOT_AP_ACK_PHRASE})
        self.assertEqual(c3, 200)
        self.assertTrue(st3["unlocked"])

        # Reject non-offline live install action even when unlocked
        c_bad, _ = rt.start_pilot_ap_action_job({"action": "install"})
        self.assertEqual(c_bad, 400)

        # Allow offline allowlisted action when unlocked
        c_ok, job_ok = rt.start_pilot_ap_action_job({"action": "stage_sd", "profile": "flagship-ntsc"})
        self.assertEqual(c_ok, 202)
        self.assertIn("job_id", job_ok)

        # Re-locking immediately blocks actions again
        c_lock, st_lock = rt.lock_pilot_ap_payload()
        self.assertEqual(c_lock, 200)
        self.assertFalse(st_lock["unlocked"])
        c_after, _ = rt.start_pilot_ap_action_job({"action": "run_tests"})
        self.assertEqual(c_after, 403)

    def test_resolve_tool_python_preserves_venv_path(self) -> None:
        with tempfile.TemporaryDirectory(prefix="a7cii_venv_test_") as td_s:
            td = Path(td_s)
            vdir = td / ".venv"
            if os.name == "nt":
                py_p = vdir / "Scripts" / "python.exe"
                sp = vdir / "Lib" / "site-packages"
            else:
                py_p = vdir / "bin" / "python"
                sp = vdir / "lib" / "python3.14" / "site-packages"
            py_p.parent.mkdir(parents=True, exist_ok=True)
            py_p.write_text("", encoding="utf-8")
            (vdir / "pyvenv.cfg").write_text("home = /tmp\n", encoding="utf-8")
            for mod in ("usb", "ziglang", "capstone", "Cryptodome"):
                (sp / mod).mkdir(parents=True, exist_ok=True)
            suite_stub = td / "tools" / "apply_a7cii_suite.py"
            suite_stub.parent.mkdir(parents=True, exist_ok=True)
            suite_stub.write_text("", encoding="utf-8")
            old_env = os.environ.pop("A7CII_PYTHON", None)
            try:
                chosen = S.resolve_tool_python({"suite_script": suite_stub})
                self.assertTrue(Path(chosen).is_file())
            finally:
                if old_env is not None:
                    os.environ["A7CII_PYTHON"] = old_env


class TestLauncherAndCleanRoomAudit(unittest.TestCase):
    def test_launcher_arg_parser(self) -> None:
        args = L.build_parser().parse_args(["--port", "0", "--browser", "--no-open"])
        self.assertEqual(args.port, 0)
        self.assertTrue(args.browser)
        self.assertTrue(args.no_open)

        args_alias = L.build_parser().parse_args(["--port", "18766", "--no-browser"])
        self.assertEqual(args_alias.port, 18766)
        self.assertTrue(args_alias.no_open)

    def test_putback_recovery_unverified_vs_restored_gates(self) -> None:
        """Nelson private safety report Finding #1: live putback MUST stay 'Recovery unverified'
        whenever suite_script is missing, lacks --putback, or a runner exits 0 without verified
        two-pass stock readback + helper absence + applied-session match; 'Restored' is reserved
        strictly for verified recovery proofs."""
        import http.client
        import json as _json

        def _run_putback_http(tools_override: dict, custom_runner=None) -> tuple[dict, str]:
            state = S.StudioHubRuntime(
                usb_detector=lambda: [],
                custom_runner=custom_runner,
            )
            state.tools.update(tools_override)
            srv, _ = S.create_server("127.0.0.1", 0, runtime=state)
            port = srv.server_address[1]
            th = threading.Thread(target=srv.serve_forever, daemon=True)
            th.start()
            try:
                conn = http.client.HTTPConnection("127.0.0.1", port, timeout=5)
                payload = _json.dumps({
                    "kind": "putback",
                    "config": {"mode": "shutter-only", "pal": False},
                }).encode("utf-8")
                conn.request(
                    "POST", "/api/jobs", body=payload,
                    headers={
                        "Content-Type": "application/json",
                        "X-Hub-Token": state.token,
                        "Origin": f"http://127.0.0.1:{port}",
                    },
                )
                resp = conn.getresponse()
                body = _json.loads(resp.read().decode("utf-8"))
                self.assertEqual(resp.status, 202, body)
                jid = body["job_id"]
                deadline = time.time() + 5.0
                snap = body
                while time.time() < deadline:
                    conn.request("GET", f"/api/jobs/{jid}")
                    r2 = conn.getresponse()
                    snap = _json.loads(r2.read().decode("utf-8"))
                    if snap["status"] != "running":
                        break
                    time.sleep(0.03)
                # Read SSE backlog (now finished) to inspect done event payload
                conn.request("GET", f"/api/jobs/{jid}/stream")
                r_sse = conn.getresponse()
                sse_raw = r_sse.read().decode("utf-8", "replace")
                conn.close()
                return snap, sse_raw
            finally:
                srv.shutdown()
                srv.server_close()

        # Case A: No suite_script -> MUST NOT return 0 / "succeeded" / "Passed"!
        snap_a, sse_a = _run_putback_http({"suite_script": None})
        self.assertEqual(snap_a["status"], "failed")
        self.assertNotEqual(snap_a["exit_code"], 0)
        self.assertEqual(snap_a["recovery_status"], "unverified")
        self.assertEqual(snap_a["recovery_label"], "Recovery unverified")
        self.assertIn("RECOVERY_STATUS: UNVERIFIED", "\n".join(snap_a["lines"]))
        self.assertIn('"recovery_label":"Recovery unverified"', sse_a)

        # Case B: Stub suite_script WITHOUT --putback support -> MUST stay "Recovery unverified"
        with tempfile.TemporaryDirectory(prefix="a7cii_nopb_script_") as td_s:
            stub_script = Path(td_s) / "apply_a7cii_suite.py"
            stub_script.write_text("# legacy script without putback flag\nprint('ok')\n", encoding="utf-8")
            snap_b, _ = _run_putback_http({"suite_script": stub_script})
            self.assertEqual(snap_b["status"], "failed")
            self.assertEqual(snap_b["exit_code"], 2)
            self.assertEqual(snap_b["recovery_status"], "unverified")
            self.assertEqual(snap_b["recovery_label"], "Recovery unverified")

        # Case C: Stubbed custom_runner returning 0 WITHOUT RECOVERY_VERIFIED proof -> MUST stay "Recovery unverified"
        def _unverified_stub(_kind, _argv, job):
            job.emit_line("INFO  Printed reset guidance and reverse plan only.")
            return 0

        snap_c, _ = _run_putback_http({"suite_script": None}, custom_runner=_unverified_stub)
        self.assertEqual(snap_c["status"], "failed")
        self.assertEqual(snap_c["exit_code"], 2)
        self.assertEqual(snap_c["recovery_status"], "unverified")
        self.assertEqual(snap_c["recovery_label"], "Recovery unverified")

        # Case D: Contradictory tokens (both RESTORED and UNVERIFIED) -> fail-closed "Recovery unverified"
        def _mixed_stub(_kind, _argv, job):
            job.emit_line(S.RECOVERY_TOKEN_RESTORED)
            job.emit_line(S.RECOVERY_TOKEN_UNVERIFIED + " (drift)")
            return 0

        snap_d, _ = _run_putback_http({"suite_script": None}, custom_runner=_mixed_stub)
        self.assertEqual(snap_d["status"], "failed")
        self.assertEqual(snap_d["recovery_status"], "unverified")

        # Case E: Verified live put-back emitting exact nonce-bound RECOVERY_VERIFIED: RESTORED [nonce=<hex>] + exit 0 -> "Restored"
        def _verified_stub(_kind, argv, job):
            self.assertIn("--recovery-nonce", argv)
            self.assertIsNotNone(job.recovery_nonce)
            self.assertIn(job.recovery_nonce, argv)
            job.emit_line("Put-Back Step  1/1: shutter_dial_c2_v22 -> done")
            job.emit_line(f"{S.RECOVERY_TOKEN_RESTORED} [nonce={job.recovery_nonce}]")
            return 0

        snap_e, sse_e = _run_putback_http({"suite_script": None}, custom_runner=_verified_stub)
        self.assertEqual(snap_e["status"], "succeeded")
        self.assertEqual(snap_e["exit_code"], 0)
        self.assertEqual(snap_e["recovery_status"], "restored")
        self.assertEqual(snap_e["recovery_label"], "Restored")
        self.assertIn('"recovery_label":"Restored"', sse_e)
        self.assertIn('"kind":"putback"', sse_e)
        self.assertIn('"action":"putback"', sse_e)

        # Case F: Frontend app.js explicitly gates live putback UI label on recovery_status === "restored"
        app_js = (HERE / "static" / "app.js").read_text(encoding="utf-8")
        self.assertIn('if (finishedKind === "putback")', app_js)
        self.assertIn('d.recovery_status === "restored"', app_js)
        self.assertIn('"Recovery unverified"', app_js)
        self.assertIn('"Restored"', app_js)


    def test_beat_nelson_sh1_to_sh6_fail_closed_regressions(self) -> None:
        """Beat-Nelson Cross-Stack Regression Suite proving SH_1..SH_6 all fail closed."""
        import io
        from unittest import mock

        # ── SH_1: Proof spoofing (substring / un-nonced / wrong-nonce / trailing text) -> FAIL CLOSED
        spoof_lines = [
            "DEBUG: expected RECOVERY_VERIFIED: RESTORED but readback failed with drift!",
            S.RECOVERY_TOKEN_RESTORED,
            S.RECOVERY_TOKEN_RESTORED + " (fresh_two_pass_stock_readback=ok)",
            S.RECOVERY_TOKEN_RESTORED + " [nonce=" + ("0" * 32) + "]",
            "INFO  " + S.RECOVERY_TOKEN_RESTORED + " [nonce={nonce}]",
            S.RECOVERY_TOKEN_RESTORED + " [nonce={nonce}] extra",
        ]
        for idx, tmpl in enumerate(spoof_lines):
            j = S.JobState(
                job_id=f"{idx:016x}",
                kind="putback",
                title="Put-Back",
                mode="multi",
                family="NTSC",
                cli_preview=["--putback-last", "--go"],
            )
            assert j.recovery_nonce is not None
            j.emit_line(tmpl.format(nonce=j.recovery_nonce))
            j.finish(0)
            snap = j.snapshot()
            self.assertEqual(snap["status"], "failed", msg=f"SH_1 spoof #{idx} bypassed!")
            self.assertEqual(snap["exit_code"], 2)
            self.assertEqual(snap["recovery_status"], "unverified")
            self.assertEqual(snap["recovery_label"], "Recovery unverified")

        # ── SH_2a: 800-line ring buffer eviction of UNVERIFIED poison -> MUST STAY UNVERIFIED
        j_2a = S.JobState(
            job_id="2a2a2a2a2a2a2a2a",
            kind="putback",
            title="Put-Back",
            mode="multi",
            family="NTSC",
            cli_preview=["--putback-last", "--go"],
        )
        assert j_2a.recovery_nonce is not None
        j_2a.emit_line("WARN  RECOVERY_STATUS: UNVERIFIED: CP readback mismatch on L13")
        for n in range(S.MAX_LOG_LINES + 25):
            j_2a.emit_line(f"filler line {n}")
        j_2a.emit_line(f"{S.RECOVERY_TOKEN_RESTORED} [nonce={j_2a.recovery_nonce}]")
        # Confirm poison line was evicted from ring buffer yet sticky flag still fails closed!
        self.assertFalse(any(S.RECOVERY_TOKEN_UNVERIFIED in ln for ln in j_2a.snapshot()["lines"]))
        j_2a.finish(0)
        s_2a = j_2a.snapshot()
        self.assertEqual(s_2a["status"], "failed")
        self.assertEqual(s_2a["exit_code"], 2)
        self.assertEqual(s_2a["recovery_status"], "unverified")
        self.assertEqual(s_2a["recovery_label"], "Recovery unverified")

        # ── SH_2b: 800-line ring buffer eviction of genuine nonce-bound proof -> MUST STAY RESTORED
        j_2b = S.JobState(
            job_id="2b2b2b2b2b2b2b2b",
            kind="putback",
            title="Put-Back",
            mode="multi",
            family="NTSC",
            cli_preview=["--putback-last", "--go"],
        )
        assert j_2b.recovery_nonce is not None
        j_2b.emit_line(f"{S.RECOVERY_TOKEN_RESTORED} [nonce={j_2b.recovery_nonce}]")
        for n in range(S.MAX_LOG_LINES + 25):
            j_2b.emit_line(f"post-proof info line {n}")
        self.assertFalse(any(S.RECOVERY_TOKEN_RESTORED in ln for ln in j_2b.snapshot()["lines"]))
        j_2b.finish(0)
        s_2b = j_2b.snapshot()
        self.assertEqual(s_2b["status"], "succeeded")
        self.assertEqual(s_2b["exit_code"], 0)
        self.assertEqual(s_2b["recovery_status"], "restored")
        self.assertEqual(s_2b["recovery_label"], "Restored")

        # ── SH_3: Direct mutation of recovery_status="restored" or job.lines without emit_line -> FAIL CLOSED
        j_3 = S.JobState(
            job_id="3333333333333333",
            kind="putback",
            title="Put-Back",
            mode="multi",
            family="NTSC",
            cli_preview=["--putback-last", "--go"],
        )
        j_3.recovery_status = "restored"
        j_3.lines.append(f"{S.RECOVERY_TOKEN_RESTORED} [nonce={j_3.recovery_nonce}]")
        j_3.finish(0)
        s_3 = j_3.snapshot()
        self.assertEqual(s_3["status"], "failed")
        self.assertEqual(s_3["exit_code"], 2)
        self.assertEqual(s_3["recovery_status"], "unverified")
        self.assertEqual(s_3["recovery_label"], "Recovery unverified")

        # Non-zero exit or cancelled job even with genuine nonce-bound proof -> FAIL CLOSED
        j_3nz = S.JobState(
            job_id="3434343434343434",
            kind="putback",
            title="Put-Back",
            mode="multi",
            family="NTSC",
            cli_preview=["--putback-last", "--go"],
        )
        j_3nz.emit_line(f"{S.RECOVERY_TOKEN_RESTORED} [nonce={j_3nz.recovery_nonce}]")
        j_3nz.finish(1)
        self.assertEqual(j_3nz.snapshot()["recovery_status"], "unverified")
        self.assertEqual(j_3nz.snapshot()["recovery_label"], "Recovery unverified")

        j_3c = S.JobState(
            job_id="3535353535353535",
            kind="putback",
            title="Put-Back",
            mode="multi",
            family="NTSC",
            cli_preview=["--putback-last", "--go"],
        )
        j_3c.emit_line(f"{S.RECOVERY_TOKEN_RESTORED} [nonce={j_3c.recovery_nonce}]")
        self.assertTrue(j_3c.request_cancel())
        j_3c.finish(0)
        self.assertEqual(j_3c.snapshot()["status"], "cancelled")
        self.assertEqual(j_3c.snapshot()["recovery_status"], "unverified")
        self.assertEqual(j_3c.snapshot()["recovery_label"], "Recovery unverified")

        # ── SH_4: Deprecated PID 0x02A9 rejected, putback CLI has --go, real putback_selftest subprocess, SSE frames carry kind/action/recovery_*
        self.assertEqual(M.SONY_SERVICE_PIDS, (0x0336,))
        st_02a9, _ = M.classify_sony_pid(0x02A9)
        self.assertEqual(st_02a9, "other_sony")
        conn_02a9 = M.summarize_connection([
            M.DetectedCamera(0x054C, 0x02A9, st_02a9, "Sony USB Device 054C:02A9", "libusb0")
        ])
        self.assertFalse(conn_02a9["ready_for_usb"])

        cfg_pb = M.SuiteConfig(mode="multi", pal=True, ff60_engine="gate1", wake_heal=False)
        pb_cmd = M.format_cli_commands(cfg_pb, action="putback", use_putback_last=False)
        self.assertIn("--putback", pb_cmd["argv"])
        self.assertIn("--go", pb_cmd["argv"])
        self.assertIn("--pal", pb_cmd["argv"])
        self.assertIn("--go", pb_cmd["powershell"])
        self.assertIn("--go", pb_cmd["posix"])

        # Real putback_selftest invokes suite_script subprocess with --putback --selftest (NOT fake loop)
        with tempfile.TemporaryDirectory(prefix="a7cii_real_pbst_") as td_s:
            td = Path(td_s)
            marker = td / "invoked_argv.json"
            stub_suite = td / "apply_a7cii_suite.py"
            stub_suite.write_text(
                "# supports '--putback' '--putback-last' '--no-wake-heal' '--lab-wake-heal'\n"
                "import json, pathlib, sys\n"
                f"pathlib.Path({str(marker)!r}).write_text(json.dumps(sys.argv[1:]), encoding='utf-8')\n"
                "print('ALL 1 STEPS PASSED ONE-SESSION SELFTEST (no USB touched).')\n",
                encoding="utf-8",
            )
            rt_st = S.StudioHubRuntime(
                require_token=False,
                tool_paths={"suite_script": stub_suite, "mlut_pusher": None, "screen_grabber": None},
            )
            c_st, j_st = rt_st.start_suite_job({
                "kind": "putback_selftest",
                "config": {"mode": "shutter-only", "pal": False, "ff60_engine": "stock_s35", "wake_heal": False},
            })
            self.assertEqual(c_st, 202)
            deadline = time.time() + 5.0
            while time.time() < deadline and rt_st.get_job(j_st["job_id"]).snapshot()["status"] == "running":
                time.sleep(0.03)
            job_obj = rt_st.get_job(j_st["job_id"])
            assert job_obj is not None
            snap_st = job_obj.snapshot()
            self.assertEqual(snap_st["status"], "succeeded")
            self.assertEqual(snap_st["kind"], "putback_selftest")
            self.assertEqual(snap_st["action"], "putback_selftest")
            self.assertIsNone(snap_st["recovery_status"])
            self.assertTrue(marker.is_file(), "putback_selftest did not run real suite_script subprocess!")
            got_argv = json.loads(marker.read_text(encoding="utf-8"))
            self.assertIn("--putback", got_argv)
            self.assertIn("--selftest", got_argv)
            self.assertNotIn("--go", got_argv)

            # Verify EVERY SSE progress & done frame carries kind, action, recovery_status, recovery_label
            backlog, _ = job_obj.subscribe()
            prog_events = [pl for ev, pl in backlog if ev == "progress"]
            done_events = [pl for ev, pl in backlog if ev == "done"]
            self.assertTrue(prog_events and done_events)
            for pl in (*prog_events, *done_events):
                for req_key in ("kind", "action", "recovery_status", "recovery_label"):
                    self.assertIn(req_key, pl, msg=f"Missing {req_key} in SSE payload {pl}")
                self.assertEqual(pl["kind"], "putback_selftest")
                self.assertEqual(pl["action"], "putback_selftest")

            # Missing suite_script -> putback_selftest MUST fail closed (never fake green pass)
            rt_no_st = S.StudioHubRuntime(
                require_token=False,
                tool_paths={"suite_script": None, "mlut_pusher": None, "screen_grabber": None},
            )
            c_ns, j_ns = rt_no_st.start_suite_job({
                "kind": "putback_selftest",
                "config": {"mode": "shutter-only", "pal": False, "ff60_engine": "stock_s35", "wake_heal": False},
            })
            self.assertEqual(c_ns, 202)
            deadline = time.time() + 5.0
            while time.time() < deadline and rt_no_st.get_job(j_ns["job_id"]).snapshot()["status"] == "running":
                time.sleep(0.03)
            self.assertEqual(rt_no_st.get_job(j_ns["job_id"]).snapshot()["status"], "failed")

        # ── SH_5: macOS osascript & tty_sudo hazards (split UTF-8, sidecar exit code 2, env propagation, timeout, EPERM cancel/mutex)
        with tempfile.TemporaryDirectory(prefix="a7cii_sh5_") as td_s:
            td = Path(td_s)
            # 5a. Incremental binary UTF-8 tailer: split 3-byte em-dash across two reads -> zero U+FFFD!
            split_log = td / "split_utf8.log"
            tailer = S._IncrementalUtf8LogTailer(split_log)
            emitted: list[str] = []
            split_log.write_bytes(b"PASS step 1 \xe2\x80")
            tailer.drain(emitted.append, final=False)
            with split_log.open("ab") as fh:
                fh.write(b"\x94 ok\n")
            tailer.drain(emitted.append, final=True)
            self.assertEqual(emitted, ["PASS step 1 \u2014 ok"])
            self.assertNotIn("\ufffd", emitted[0])

            # 5b. Sidecar exit code + allowlisted env propagation in osascript & tty_sudo builders
            suite_p = td / "apply_a7cii_suite.py"
            suite_p.write_text("# stub\n", encoding="utf-8")
            if os.name == "posix":
                os.chmod(suite_p, 0o644)
            py_p = td / "python3"
            py_p.write_text("", encoding="utf-8")
            rc_p = td / "session.rc"
            nonce_v = "a" * 32
            extra_env = {
                "A7CII_UPSTREAM_DIR": str(td / "upstream"),
                "A7CII_MOD_ROOT": str(td),
                "A7CII_RECOVERY_NONCE": nonce_v,
            }
            osa_cmd = S.build_macos_privileged_usb_command(
                py_exe=py_p,
                script_path=suite_p,
                argv=["--putback-last", "--go", "--recovery-nonce", nonce_v],
                cwd=td,
                log_file=split_log,
                exit_code_file=rc_p,
                extra_env=extra_env,
                allowed_scripts=[suite_p],
            )
            shell_str = osa_cmd[-1]
            self.assertIn("A7CII_UPSTREAM_DIR=", shell_str)
            self.assertIn("A7CII_MOD_ROOT=", shell_str)
            self.assertIn(f"A7CII_RECOVERY_NONCE=", shell_str)
            self.assertIn(str(rc_p.resolve()), shell_str)
            self.assertIn('exit "$rc"', shell_str)

            sudo_cmd = S.build_macos_tty_sudo_usb_command(
                py_exe=py_p,
                script_path=suite_p,
                argv=["--putback-last", "--go", "--recovery-nonce", nonce_v],
                cwd=td,
                extra_env=extra_env,
                allowed_scripts=[suite_p],
            )
            self.assertIn(f"A7CII_RECOVERY_NONCE={nonce_v}", sudo_cmd)
            self.assertIn(f"A7CII_MOD_ROOT={td}", sudo_cmd)
            with self.assertRaises(ValueError):
                S.build_macos_tty_sudo_usb_command(
                    py_exe=py_p,
                    script_path=suite_p,
                    argv=["--go"],
                    cwd=td,
                    extra_env={"LD_PRELOAD": "/tmp/evil.so"},
                    allowed_scripts=[suite_p],
                )

            # 5c. _run_macos_privileged_subprocess preserves child exit code 2 from sidecar & redirects stdout=DEVNULL
            rt_mac = S.StudioHubRuntime(
                require_token=False,
                tool_paths={"suite_script": suite_p, "mlut_pusher": None, "screen_grabber": None},
            )
            mac_job = S.JobState(
                job_id="5c5c5c5c5c5c5c5c",
                kind="putback",
                title="Put-Back",
                mode="multi",
                family="NTSC",
                cli_preview=["--putback-last", "--go"],
            )
            popen_kwargs_seen: list[dict] = []
            created_dirs: list[Path] = []
            orig_mkdtemp = S.tempfile.mkdtemp

            def _track_mkdtemp(*a, **kw):
                d = orig_mkdtemp(*a, **kw)
                created_dirs.append(Path(d))
                return d

            class _FakeOsaProc:
                def __init__(self, log_f: Path, rc_f: Path) -> None:
                    self._log_f = log_f
                    self._rc_f = rc_f
                    self._ticks = 0
                    self.stderr = io.StringIO("execution error: command exited non-zero (1)")

                def poll(self):
                    self._ticks += 1
                    if self._ticks == 1:
                        self._log_f.write_bytes(b"PASS step 1 \xe2\x80")
                        return None
                    if self._ticks == 2:
                        with self._log_f.open("ab") as fh:
                            fh.write(b"\x94 ok\nRECOVERY_STATUS: UNVERIFIED (drift)\n")
                        self._rc_f.write_text("2\n", encoding="ascii")
                        return 1  # osascript collapses exit 2 -> 1!
                    return 1

                def wait(self, timeout=None):
                    return 1

            def _fake_popen(_cmd, **kwargs):
                popen_kwargs_seen.append(kwargs)
                newest = created_dirs[-1]
                return _FakeOsaProc(newest / "usb_session.log", newest / "usb_session.rc")

            with mock.patch.object(S.tempfile, "mkdtemp", side_effect=_track_mkdtemp):
                with mock.patch.object(S.subprocess, "Popen", side_effect=_fake_popen):
                    eff_rc = rt_mac._run_macos_privileged_subprocess(
                        py_exe=str(py_p),
                        script_path=suite_p,
                        argv=["--putback-last", "--go", "--recovery-nonce", mac_job.recovery_nonce],
                        cwd=td,
                        job=mac_job,
                        extra_env={"A7CII_RECOVERY_NONCE": mac_job.recovery_nonce},
                    )
            self.assertEqual(eff_rc, 2, "osascript sidecar must preserve child exit code 2!")
            self.assertEqual(popen_kwargs_seen[0].get("stdout"), S.subprocess.DEVNULL)
            joined_mac = "\n".join(mac_job.snapshot()["lines"])
            self.assertIn("PASS step 1 \u2014 ok", joined_mac)
            self.assertNotIn("\ufffd", joined_mac)

            # 5d. Elevated child PermissionError on terminate -> cancel refused & USB mutex stays held while alive!
            class _UnkillableProc:
                def __init__(self) -> None:
                    self.alive = True

                def poll(self):
                    return None if self.alive else 0

                def terminate(self):
                    raise PermissionError("EPERM on setuid root sudo")

                def kill(self):
                    raise PermissionError("EPERM on setuid root sudo")

                def wait(self, timeout=None):
                    raise S.subprocess.TimeoutExpired("sudo", timeout or 1.0)

            fake_elev = _UnkillableProc()
            h_elev = S.SubprocessJobHandle(fake_elev, elevated=True, elevation_method="tty_sudo")
            j_elev = S.JobState(
                job_id="5d5d5d5d5d5d5d5d",
                kind="putback",
                title="Put-Back",
                mode="multi",
                family="NTSC",
                cli_preview=["--putback-last", "--go"],
            )
            j_elev.set_handle(h_elev)
            self.assertFalse(j_elev.request_cancel(), "Cancel MUST fail when elevated child raises PermissionError!")
            self.assertFalse(j_elev._cancelled)
            with rt_mac._lock:
                rt_mac._elevated_handles.append(h_elev)
            self.assertTrue(rt_mac._is_job_busy())
            c_busy, resp_busy = rt_mac.start_suite_job({
                "kind": "selftest",
                "config": {"mode": "shutter-only", "pal": False, "ff60_engine": "stock_s35", "wake_heal": False},
            })
            self.assertEqual(c_busy, 409)
            self.assertIn("elevated USB child", resp_busy["error"])
            # Once elevated child exits, mutex releases cleanly
            fake_elev.alive = False
            self.assertFalse(rt_mac._is_job_busy())

            # 5e. osascript handle also refuses unsafe wrapper kill
            fake_osa_alive = _UnkillableProc()
            h_osa = S.SubprocessJobHandle(fake_osa_alive, elevated=True, elevation_method="osascript")
            self.assertFalse(h_osa.terminate())
            self.assertIsNotNone(h_osa.terminate_error)

            # 5f. Subprocess timeout enforcement returns 124 cleanly
            sleeper = td / "sleep_stub.py"
            sleeper.write_text("import time; time.sleep(30)\n", encoding="utf-8")
            j_to = S.JobState(
                job_id="5f5f5f5f5f5f5f5f",
                kind="selftest",
                title="TimeoutTest",
                mode="shutter-only",
                family="NTSC",
                cli_preview=[],
            )
            rc_to = rt_mac._run_subprocess(
                [sys.executable, "-B", str(sleeper)],
                cwd=td,
                job=j_to,
                timeout_sec=0.25,
            )
            self.assertEqual(rc_to, 124)
            self.assertIn("timed out", "\n".join(j_to.snapshot()["lines"]).lower())

        # ── SH_6: Studio Hub Watch API reports distinct dry_run_session / failed_session / stuck_service_session
        SPS = S._load_profile_sync_module()
        assert SPS is not None
        cam_msc = M.DetectedCamera(0x054C, 0x0E8A, "mass_storage", "Sony a7C II · Mass Storage (054C:0E8A)", "libusb0")
        cam_stuck = M.DetectedCamera(0x054C, 0x096F, "stuck_service", "Sony Stuck Service (054C:096F)", "libusb0")
        for label, cams_val, dry_flag, exec_fn, exp_state, exp_ok, exp_fail in (
            ("dry_run", [cam_msc], True, lambda _a: (0, "OK"), "dry_run_session", 0, 0),
            ("apply_failed", [cam_msc], False, lambda a: (0, "OK") if "--selftest" in a else (1, "FAIL"), "failed_session", 0, 1),
            ("stuck_096f", [cam_stuck], False, lambda _a: (0, "OK"), "stuck_service_session", 0, 0),
        ):
            rt_w = S.StudioHubRuntime(
                require_token=False,
                tool_paths={"suite_script": None, "mlut_pusher": None, "screen_grabber": None},
                usb_detector=lambda c=cams_val: (list(c), None),
                watch_poll_interval=0.02,
                watch_suite_executor=exec_fn,
            )
            try:
                st_w, _ = rt_w.start_watch_payload({
                    "preset": "flagship",
                    "cooldown_sec": 60,
                    "settle_sec": 0.0,
                    "disconnect_debounce_sec": 0.05,
                    "dry_run": dry_flag,
                })
                self.assertEqual(st_w, 200, msg=label)
                deadline = time.time() + 3.0
                got_snap = None
                while time.time() < deadline:
                    _, got_snap = rt_w.watch_status_payload()
                    if got_snap["state"] == exp_state:
                        break
                    time.sleep(0.03)
                assert got_snap is not None
                self.assertEqual(got_snap["state"], exp_state, msg=label)
                self.assertEqual(got_snap["restores_count"], exp_ok, msg=label)
                self.assertEqual(got_snap["restores_failed"], exp_fail, msg=label)
                self.assertIsNone(got_snap["last_restore_utc"], msg=label)
            finally:
                rt_w.shutdown()

        # ── SH_6 + Frontend app.js fail-closed & watch-badge static audit
        app_js = (HERE / "static" / "app.js").read_text(encoding="utf-8")
        for required_snippet in (
            'w.state === "dry_run_session"',
            '"Watching · Dry run"',
            'w.state === "failed_session"',
            '"Watching · Apply failed"',
            'w.state === "stuck_service_session"',
            '"Watching · Battery pull needed"',
            'finishedKind === "putback_selftest"',
            '"Simulation passed"',
            'setJobStateUi("failed", "Recovery unverified")',
            'apiPost("/api/command", cloneConfigForApi("putback"), true)',
        ):
            self.assertIn(required_snippet, app_js, msg=f"Missing frontend safeguard: {required_snippet}")
        self.assertNotIn('setJobStateUi("neutral", "Done")', app_js)

    def test_beat_nelson_phase2_new4_new5a_regressions(self) -> None:
        """Beat-Nelson Phase 2 regressions for NEW-4 (manifest/symlink/no-fallback) & NEW-5a (osascript rc/split-CRLF/case-insensitive poison)."""
        import io
        from unittest import mock

        # 1. NEW-4: Strict validate_last_applied_suite_data & load_last_applied_suite_manifest
        valid_manifest = {
            "mode": "multi",
            "family": "NTSC",
            "steps": [
                [19, "shutter_dial_c2_v22", "a" * 64],
                [37, "scope_osd_c2_v1", "b" * 64],
            ],
        }
        self.assertIsNotNone(M.validate_last_applied_suite_data(valid_manifest))

        bad_payloads = [
            {"mode": "multi", "family": "NTSC", "steps": []},
            {"mode": "multi", "family": "SECAM", "steps": [[19, "shutter_dial_c2_v22"]]},
            {"mode": "", "family": "NTSC", "steps": [[19, "shutter_dial_c2_v22"]]},
            {"mode": "multi", "family": "NTSC", "steps": [[999, "../evil", "nothex"]]},
            {"mode": "multi", "family": "NTSC", "steps": [[True, "shutter_dial_c2_v22"]]},
            {"mode": "multi", "family": "NTSC", "steps": [[19, "shutter_dial_c2_v22", "short"]]},
            # Duplicate design across steps
            {"mode": "multi", "family": "NTSC", "steps": [[19, "shutter_dial_c2_v22"], [37, "shutter_dial_c2_v22"]]},
        ]
        for bp in bad_payloads:
            self.assertIsNone(M.validate_last_applied_suite_data(bp), msg=f"Should reject {bp!r}")

        with tempfile.TemporaryDirectory(prefix="a7cii_p2_manifest_") as td_s:
            td = Path(td_s)
            up = td / "a7cii-open-gate-test"
            win_dir = up / "windows"
            priv_dir = win_dir / "camera_private"
            priv_dir.mkdir(parents=True)
            mfile = priv_dir / "last_applied_suite.json"
            suite_p = td / "tools" / "apply_a7cii_suite.py"
            suite_p.parent.mkdir(parents=True)

            # NaN JSON rejected via parse_constant
            mfile.write_text('{"mode":"multi","family":"NTSC","steps":[[19,"shutter_dial_c2_v22"]],"x":NaN}', encoding="utf-8")
            self.assertIsNone(M.load_last_applied_suite_manifest(mfile, root=up))

            # Oversized manifest (> MAX_LAST_APPLIED_BYTES) rejected
            mfile.write_text('{"mode":"multi","family":"NTSC","steps":[[19,"shutter_dial_c2_v22"]],"pad":"' + ("x" * (M.MAX_LAST_APPLIED_BYTES + 16)) + '"}', encoding="utf-8")
            self.assertIsNone(M.load_last_applied_suite_manifest(mfile, root=up))

            # Valid manifest rejected if windows/ or camera_private/ or suite_script is a symlink/junction
            mfile.write_text(json.dumps(valid_manifest), encoding="utf-8")
            self.assertIsNotNone(M.load_last_applied_suite_manifest(mfile, root=up))
            orig_sym = M.is_symlink_or_junction
            for bad_node in (win_dir, priv_dir, mfile, suite_p):
                with mock.patch.object(M, "is_symlink_or_junction", side_effect=lambda p, bn=bad_node: p == bn or orig_sym(p)):
                    self.assertIsNone(
                        M.find_last_applied_suite_manifest({"suite_script": suite_p}),
                        msg=f"Must reject symlinked {bad_node.name}",
                    )

            # Symlinked suite_script refused in _exec_putback (live AND selftest, zero execution!)
            ran_marker = td / "should_not_run.txt"
            suite_p.write_text(
                "# '--putback' '--putback-last'\n"
                f"import pathlib; pathlib.Path({str(ran_marker)!r}).write_text('RAN')\n",
                encoding="utf-8",
            )
            with mock.patch.object(M, "is_symlink_or_junction", side_effect=lambda p: p == suite_p or orig_sym(p)):
                rt_sym = S.StudioHubRuntime(
                    require_token=False,
                    tool_paths={"suite_script": suite_p, "mlut_pusher": None, "screen_grabber": None},
                )
                for kind_t in ("putback", "putback_selftest"):
                    c_s, j_s = rt_sym.start_suite_job({
                        "kind": kind_t,
                        "config": {"mode": "shutter-only", "pal": False, "ff60_engine": "stock_s35", "wake_heal": False},
                    })
                    self.assertEqual(c_s, 202)
                    dl = time.time() + 5.0
                    while time.time() < dl and rt_sym.get_job(j_s["job_id"]).snapshot()["status"] == "running":
                        time.sleep(0.02)
                    sn = rt_sym.get_job(j_s["job_id"]).snapshot()
                    self.assertEqual(sn["status"], "failed", msg=kind_t)
                    if kind_t == "putback":
                        self.assertEqual(sn["exit_code"], 2)
                        self.assertEqual(sn["recovery_status"], "unverified")
                        self.assertEqual(sn["recovery_label"], "Recovery unverified")
            self.assertFalse(ran_marker.exists(), "Symlinked suite_script must NEVER be executed!")

            # Real valid manifest exists while suite_script has --putback ONLY (no --putback-last) -> MUST refuse silent fallback!
            suite_no_last = td / "tools" / "apply_a7cii_suite.py"
            suite_no_last.write_text(
                "# legacy script with '--putback' only (no putback-last)\n"
                f"import pathlib; pathlib.Path({str(ran_marker)!r}).write_text('FALLBACK_RAN')\n",
                encoding="utf-8",
            )
            rt_nolast = S.StudioHubRuntime(
                require_token=False,
                tool_paths={"suite_script": suite_no_last, "mlut_pusher": None, "screen_grabber": None},
            )
            for kind_t in ("putback", "putback_selftest"):
                c_nl, j_nl = rt_nolast.start_suite_job({
                    "kind": kind_t,
                    "config": {"mode": "shutter-only", "pal": False, "ff60_engine": "stock_s35", "wake_heal": False},
                })
                self.assertEqual(c_nl, 202)
                dl = time.time() + 5.0
                while time.time() < dl and rt_nolast.get_job(j_nl["job_id"]).snapshot()["status"] == "running":
                    time.sleep(0.02)
                sn_nl = rt_nolast.get_job(j_nl["job_id"]).snapshot()
                self.assertEqual(sn_nl["status"], "failed", msg=kind_t)
                if kind_t == "putback":
                    self.assertEqual(sn_nl["exit_code"], 2)
                    self.assertEqual(sn_nl["recovery_status"], "unverified")
                    self.assertEqual(sn_nl["recovery_label"], "Recovery unverified")
            self.assertFalse(ran_marker.exists(), "Must NOT silently fall back to --mode <m> --putback --go when manifest exists!")

        # 2. NEW-5a: _run_macos_privileged_subprocess fails closed whenever osascript rc != 0 even if rc_path == "0"
        with tempfile.TemporaryDirectory(prefix="a7cii_p2_osa_") as td_s:
            td = Path(td_s)
            suite_p = td / "apply_a7cii_suite.py"
            suite_p.write_text("# stub\n", encoding="utf-8")
            if os.name == "posix":
                os.chmod(suite_p, 0o644)
            py_p = td / "python3"
            py_p.write_text("", encoding="utf-8")
            rt_osa = S.StudioHubRuntime(
                require_token=False,
                tool_paths={"suite_script": suite_p, "mlut_pusher": None, "screen_grabber": None},
            )
            for osa_rc, sidecar_txt, expected_rc in (
                (1, "0\n", 1),   # osascript failed -> MUST fail closed even if rc_path == "0"!
                (1, "2\n", 2),   # osascript collapsed exit 2 -> preserve real child rc 2!
                (0, "2\n", 2),   # sidecar non-zero -> fail closed!
                (0, "0\n", 0),   # both 0 -> ok
            ):
                created_dirs: list[Path] = []
                orig_mkdtemp = S.tempfile.mkdtemp

                def _track_mkdtemp(*a, **kw):
                    d = orig_mkdtemp(*a, **kw)
                    created_dirs.append(Path(d))
                    return d

                class _FakeProc:
                    def __init__(self, rc_f: Path, r_val: int, sc_txt: str) -> None:
                        self._rc_f = rc_f
                        self._r = r_val
                        self._sc = sc_txt
                        self._done = False
                        self.stderr = io.StringIO("")

                    def poll(self):
                        if not self._done:
                            self._rc_f.write_text(self._sc, encoding="ascii")
                            self._done = True
                            return self._r
                        return self._r

                    def wait(self, timeout=None):
                        return self._r

                j_osa = S.JobState(
                    job_id="5a5a5a5a5a5a5a5a",
                    kind="putback",
                    title="Put-Back",
                    mode="multi",
                    family="NTSC",
                    cli_preview=["--putback-last", "--go"],
                )
                with mock.patch.object(S.tempfile, "mkdtemp", side_effect=_track_mkdtemp):
                    with mock.patch.object(
                        S.subprocess,
                        "Popen",
                        side_effect=lambda _cmd, **_kw: _FakeProc(created_dirs[-1] / "usb_session.rc", osa_rc, sidecar_txt),
                    ):
                        got_rc = rt_osa._run_macos_privileged_subprocess(
                            py_exe=str(py_p),
                            script_path=suite_p,
                            argv=["--putback-last", "--go", "--recovery-nonce", j_osa.recovery_nonce],
                            cwd=td,
                            job=j_osa,
                            extra_env={"A7CII_RECOVERY_NONCE": j_osa.recovery_nonce},
                        )
                self.assertEqual(got_rc, expected_rc, msg=f"osa_rc={osa_rc}, sidecar={sidecar_txt!r}")

            # 3. NEW-5a: _IncrementalUtf8LogTailer buffers trailing \r across split CRLF without spurious "" line
            crlf_log = td / "split_crlf.log"
            tailer = S._IncrementalUtf8LogTailer(crlf_log)
            out_lines: list[str] = []
            crlf_log.write_bytes(b"line1\r")
            tailer.drain(out_lines.append, final=False)
            self.assertEqual(out_lines, [])
            with crlf_log.open("ab") as fh:
                fh.write(b"\nline2\r\nline3\r")
            tailer.drain(out_lines.append, final=False)
            self.assertEqual(out_lines, ["line1", "line2"])
            tailer.drain(out_lines.append, final=True)
            self.assertEqual(out_lines, ["line1", "line2", "line3"])

        # 4. Case-insensitive RECOVERY_STATUS: UNVERIFIED poison
        j_ci = S.JobState(
            job_id="c1c1c1c1c1c1c1c1",
            kind="putback",
            title="Put-Back",
            mode="multi",
            family="NTSC",
            cli_preview=["--putback-last", "--go"],
        )
        assert j_ci.recovery_nonce is not None
        j_ci.emit_line("warn: Recovery_Status: Unverified (drift)")
        j_ci.emit_line(f"{S.RECOVERY_TOKEN_RESTORED} [nonce={j_ci.recovery_nonce}]")
        j_ci.finish(0)
        sn_ci = j_ci.snapshot()
        self.assertEqual(sn_ci["status"], "failed")
        self.assertEqual(sn_ci["exit_code"], 2)
        self.assertEqual(sn_ci["recovery_status"], "unverified")
        self.assertEqual(sn_ci["recovery_label"], "Recovery unverified")
        self.assertFalse(
            S.has_verified_putback_proof(
                ["recovery_status: unverified", f"{S.RECOVERY_TOKEN_RESTORED} [nonce={j_ci.recovery_nonce}]"],
                recovery_nonce=j_ci.recovery_nonce,
            )
        )

    def test_mlut_push_sibling_kit_session_detection_and_live_ram_note(self) -> None:
        """Regression for Director's Monitor live LUT push: sibling-kit CT6 session folder & live-RAM note."""
        tools_dir = HERE.parent.parent / "tools"
        pusher_src = tools_dir / "push_mlut_cube.py"
        if not pusher_src.is_file():
            self.skipTest("tools/push_mlut_cube.py not present in standalone layout")

        import importlib.util as _ilu
        spec = _ilu.spec_from_file_location("push_mlut_cube_under_test", str(pusher_src))
        assert spec is not None and spec.loader is not None
        pmc = _ilu.module_from_spec(spec)
        spec.loader.exec_module(pmc)

        with tempfile.TemporaryDirectory(prefix="a7cii_mlut_sib_") as td_s:
            td = Path(td_s)
            kit0_ct6 = td / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
            kit0_priv = td / "a7cii-open-gate-test" / "windows" / "camera_private"
            kit1_priv = td / "a7cii-open-gate-kit-v1" / "windows" / "camera_private"
            kit0_ct6.mkdir(parents=True)
            kit0_priv.mkdir(parents=True)
            kit1_priv.mkdir(parents=True)

            roots = pmc._candidate_camera_private_roots(kit0_ct6, mod_root=td)
            self.assertIn(kit0_priv.resolve(), roots)
            self.assertIn(kit1_priv.resolve(), roots)
            before = {r: set(r.glob("CT6_*")) for r in roots}

            # Session folder created in sibling kit root (kit1) while ct6_dir is kit0
            sess = kit1_priv / "CT6_20261231T154349Z_level1_run_mlut_usb_push_v1"
            sess.mkdir()
            (sess / "manifest.json").write_text(
                json.dumps({
                    "status": "completed",
                    "results": {"ct6": {"library_on_camera_after": False, "result_found": True, "result": {"sha256": "e" * 64}}},
                }),
                encoding="utf-8",
            )
            (sess / "readcheck_result.txt").write_text(
                "mlut_usb_uploader 1 (Wave 15 Track 3, 100% volatile RAM)\n"
                "DONE: MLUT mode=pooled slot=1 name=Warm Portra go=1 activated=1 valid_mask=0x1 ok=1\n",
                encoding="utf-8",
            )

            stdout_sample = (
                "Library sent: yes. On the camera now: no (confirmed).\n"
                "When this test sequence is over, cold boot the camera (battery out for 10 seconds)...\n"
                f"Session folder: {sess}\n"
                "Stage level1_run_mlut_usb_push_v1: completed\n"
            )
            found_stdout = pmc._find_created_ct6_session(stdout_sample, roots, before)
            self.assertEqual(found_stdout, sess)
            found_scan = pmc._find_created_ct6_session("", roots, before)
            self.assertIsNotNone(found_scan)
            self.assertEqual(found_scan.resolve(), sess.resolve())

            ok_v, detail_v, parsed_v = pmc._verify_mlut_session_result(sess)
            self.assertTrue(ok_v, msg=detail_v)
            self.assertEqual(parsed_v.get("slot"), "1")
            self.assertEqual(parsed_v.get("ok"), "1")
            self.assertIn("NO cold boot", pmc.LIVE_RAM_OK_NOTE)

            # Studio Hub start_mlut_push_job completes at progress 3/3 with live-RAM reassurance
            stub_pusher = td / "push_mlut_cube.py"
            stub_pusher.write_text(
                "import sys\n"
                "print('Verified camera result: DONE: MLUT mode=pooled slot=1 name=Warm Portra go=1 activated=1 ok=1')\n"
                "print('[OK] Live 3D-MLUT pushed directly into active RAM session — NO cold boot or battery pull needed!')\n",
                encoding="utf-8",
                newline="\n",
            )
            rt = S.StudioHubRuntime(
                tool_paths={"suite_script": None, "mlut_pusher": stub_pusher, "screen_grabber": None},
            )
            demo_cube = M.make_demo_cube_text("WarmPortra", size=17)
            st, job_d = rt.start_mlut_push_job({
                "cube_text": demo_cube,
                "filename": "WarmPortra.cube",
                "slot": 1,
                "name": "Warm Portra",
                "go": True,
                "disp_lut": True,
                "usb_send": True,
            })
            self.assertEqual(st, 202)
            jobj = rt.get_job(job_d["job_id"])
            assert jobj is not None
            deadline = time.time() + 15.0
            while time.time() < deadline:
                snap = jobj.snapshot()
                if snap["status"] in ("succeeded", "failed", "cancelled"):
                    break
                time.sleep(0.05)
            snap = jobj.snapshot()
            self.assertEqual(snap["status"], "succeeded", msg=snap.get("lines"))
            self.assertEqual(snap["step"], 3)
            self.assertEqual(snap["total_steps"], 3)
            self.assertIn("completed cleanly", (snap.get("current_label") or "").lower())
            self.assertTrue(any("NO cold boot" in ln for ln in snap.get("lines") or []))

    def test_clean_room_zero_leak_audit(self) -> None:
        """Scan every file in studio_hub/ for forbidden strings, private paths, external CDNs, and binary blobs."""
        forbidden_tokens = [
            "k" + "oze",
            "h" + "rnt",
            "c" + "hronos",
            "he" + "lios",
            "at" + "to",
            "power" + "grade",
            "269b" + "71cd",
            "D115B014" + "FA88",
            "LICENSE_" + "TYPE_",
            "C:\\" + "Users\\",
            "/Users" + "/",
            "/mnt/c/" + "Users",
            "scratch/" + "sony-mod",
            "fonts." + "googleapis.com",
            "cdn." + "jsdelivr.net",
            "un" + "pkg.com",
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
