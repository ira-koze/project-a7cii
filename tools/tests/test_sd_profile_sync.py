#!/usr/bin/env python3
"""Unit tests for Wave 28 100% Volatile SD Session Profile Sync & USB Auto-Restore Watcher.

Run strictly with `python -B -m unittest` so zero `__pycache__` / `.pyc` binaries are created.
"""
from __future__ import annotations

import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

TOOLS_DIR = Path(__file__).resolve().parent.parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import sd_profile_sync as S  # noqa: E402


class FakeClock:
    def __init__(self, t: float = 100.0) -> None:
        self.t = t

    def __call__(self) -> float:
        return self.t

    def advance(self, dt: float) -> None:
        self.t += dt


class TestSdProfileSync(unittest.TestCase):
    def test_presets_and_volatile_invariants(self) -> None:
        for preset_id in ("flagship", "gate1_baseline", "menus_only"):
            prof = S.build_profile(profile_name=f"test_{preset_id}", preset=preset_id)
            validated = S.validate_profile_dict(prof)
            self.assertTrue(validated["volatile_ram_only"])
            self.assertEqual(validated["nand_writes"], 0)
            self.assertEqual(validated["nvram_writes"], 0)
            self.assertEqual(validated["target_model"], "ILCE-7CM2")
            self.assertEqual(validated["target_firmware"], "2.01")
            self.assertEqual(len(validated["integrity_sha256"]), 64)

        flagship = S.build_profile(
            profile_name="cinema_set_a",
            preset="flagship",
            suite_overrides={"imola_master": True, "bt_mic": True, "disabled_modules": ["motion_lab"]},
        )
        argv = flagship["cli_args_preview"]
        self.assertIn("--mode", argv)
        self.assertIn("multi", argv)
        self.assertIn("--lab-ff60p-2f", argv)
        self.assertIn("--imola-master", argv)
        self.assertIn("--bt-mic", argv)
        self.assertIn("--no-motion-lab", argv)
        self.assertIn("--go", argv)
        self.assertNotIn("--no-wake-heal", argv)

    def test_sd_save_load_and_tamper_detection(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            sd_root = Path(td) / "SD_CARD"
            sd_root.mkdir()
            prof = S.build_profile(profile_name="a_cam_rig", preset="flagship")
            sd_file = S.resolve_sd_profile_path(sd_root)
            self.assertEqual(sd_file.relative_to(sd_root.resolve()), S.SD_PROFILE_REL)
            S.save_profile_file(sd_file, prof)

            loaded = S.load_profile_file(sd_file)
            self.assertEqual(loaded["integrity_sha256"], prof["integrity_sha256"])

            # Mutate one field without recomputing integrity_sha256 -> MUST FAIL CLOSED
            raw = json.loads(sd_file.read_text(encoding="utf-8"))
            raw["suite_config"]["bt_mic"] = True
            sd_file.write_text(json.dumps(raw), encoding="utf-8")
            with self.assertRaises(S.ProfileError):
                S.load_profile_file(sd_file)

    def test_bidirectional_sync_and_corrupt_side_safety(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            sd_root = Path(td) / "SD"
            sd_root.mkdir()
            host_store = Path(td) / "host_profile.json"

            p_old = S.build_profile(profile_name="old_rig", preset="menus_only", updated_utc="2026-12-20T10:00:00Z")
            p_new = S.build_profile(profile_name="new_rig", preset="flagship", updated_utc="2026-12-23T12:00:00Z")
            S.save_profile_file(host_store, p_old)
            S.save_profile_file(S.resolve_sd_profile_path(sd_root), p_new)

            res = S.sync_profiles(sd_root, host_store)
            self.assertEqual(res["direction"], "sd_to_host")
            self.assertEqual(S.load_profile_file(host_store)["profile_name"], "new_rig")

            res2 = S.sync_profiles(sd_root, host_store)
            self.assertEqual(res2["direction"], "in_sync")

            # Corrupt SD file -> sync must restore valid host profile onto SD rather than losing data!
            S.resolve_sd_profile_path(sd_root).write_text("{corrupt json", encoding="utf-8")
            res3 = S.sync_profiles(sd_root, host_store)
            self.assertEqual(res3["direction"], "host_to_sd")
            self.assertEqual(S.load_profile_file(S.resolve_sd_profile_path(sd_root))["profile_name"], "new_rig")

    def test_security_rejects_bad_flags_and_path_traversal(self) -> None:
        with self.assertRaises(S.ProfileError):
            S.build_profile(suite_overrides={"unknown_shell_flag": "; rm -rf /"})
        with self.assertRaises(S.ProfileError):
            S.build_profile(suite_overrides={"mode": "multi;whoami"})
        with self.assertRaises(S.ProfileError):
            S.build_profile(suite_overrides={"disabled_modules": ["--evil"]})
        with self.assertRaises(S.ProfileError):
            S.build_profile(suite_overrides={"hevc25": True, "pal": False})
        with self.assertRaises(S.ProfileError):
            S.build_profile(suite_overrides={"imola_master": True, "tune_grain": True})
        with self.assertRaises(S.ProfileError):
            S.resolve_sd_profile_path("../escape_sd")
        with self.assertRaises(S.ProfileError):
            S.resolve_sd_profile_path("bad\x00path")

    def test_usb_auto_restore_debounce_and_anti_loop(self) -> None:
        clk = FakeClock(1000.0)
        connected = [False]
        calls: list[list[str]] = []
        cam_msc = S.UsbCameraDevice(vid=0x054C, pid=0x0E8A, mode="msc_ready", label="ILCE-7CM2", device_key="cam1")

        def probe() -> list[S.UsbCameraDevice]:
            return [cam_msc] if connected[0] else []

        def executor(argv: list[str]) -> tuple[int, str]:
            calls.append(list(argv))
            return 0, "ALL STEPS PASSED"

        prof = S.build_profile(profile_name="field_pi", preset="flagship")
        w = S.AutoRestoreWatcher(
            profile_loader=lambda: prof,
            suite_executor=executor,
            usb_probe=probe,
            clock=clk,
            settle_sec=1.5,
            disconnect_debounce_sec=2.0,
            cooldown_sec=60.0,
        )

        # 1. Idle while disconnected
        self.assertIsNone(w.poll_once())
        self.assertEqual(len(calls), 0)

        # 2. User swaps battery and plugs USB-C: settles for 1.5s before firing
        connected[0] = True
        self.assertIsNone(w.poll_once())  # t=1000.0 -> enters settling
        clk.advance(1.0)
        self.assertIsNone(w.poll_once())  # t=1001.0 -> still settling (<1.5s)
        clk.advance(0.6)
        ev = w.poll_once()                # t=1001.6 -> fires preflight (--selftest) + apply (--go)!
        self.assertIsNotNone(ev)
        assert ev is not None
        self.assertEqual(ev.action, "restored")
        self.assertEqual(len(calls), 2)
        self.assertIn("--selftest", calls[0])
        self.assertIn("--go", calls[1])

        # 3. ANTI-LOOP GUARANTEE: stays plugged in for 15 ticks & >120s -> ZERO extra calls!
        for _ in range(15):
            clk.advance(10.0)
            self.assertIsNone(w.poll_once())
        self.assertEqual(len(calls), 2)

        # 4. Rapid unplug (<2s disconnect debounce) -> does NOT re-arm!
        connected[0] = False
        self.assertIsNone(w.poll_once())
        clk.advance(1.0)
        connected[0] = True
        self.assertIsNone(w.poll_once())
        self.assertEqual(len(calls), 2)

        # 5. Legitimate unplug (>=2s) -> re-arms! Then replug within cooldown (reset clock scenario)
        clk2 = FakeClock(2000.0)
        calls2: list[list[str]] = []
        conn2 = [True]
        w2 = S.AutoRestoreWatcher(
            profile_loader=lambda: prof,
            suite_executor=lambda a: (calls2.append(a), (0, "OK"))[1],
            usb_probe=lambda: [cam_msc] if conn2[0] else [],
            clock=clk2,
            settle_sec=1.0,
            disconnect_debounce_sec=2.0,
            cooldown_sec=60.0,
        )
        w2.poll_once()
        clk2.advance(1.1)
        ev1 = w2.poll_once()
        self.assertIsNotNone(ev1)
        assert ev1 is not None and ev1.action == "restored"
        self.assertEqual(len(calls2), 2)

        # Unplug cleanly for 3s, then replug at t+15s (< 60s cooldown) -> skipped with cooldown_active!
        conn2[0] = False
        w2.poll_once()
        clk2.advance(3.0)
        ev_disc = w2.poll_once()
        self.assertIsNotNone(ev_disc)
        assert ev_disc is not None and ev_disc.action == "disconnected"

        clk2.advance(10.0)
        conn2[0] = True
        w2.poll_once()
        clk2.advance(1.1)
        ev_cd = w2.poll_once()
        self.assertIsNotNone(ev_cd)
        assert ev_cd is not None and ev_cd.action == "skipped" and ev_cd.reason == "cooldown_active"
        self.assertEqual(len(calls2), 2)  # No apply during cooldown!

        # Second battery swap: unplug cleanly, wait > 60s cooldown, replug -> restores #2!
        conn2[0] = False
        w2.poll_once()
        clk2.advance(3.0)
        w2.poll_once()
        clk2.advance(65.0)
        conn2[0] = True
        w2.poll_once()
        clk2.advance(1.1)
        ev2 = w2.poll_once()
        self.assertIsNotNone(ev2)
        assert ev2 is not None and ev2.action == "restored"
        self.assertEqual(len(calls2), 4)
        self.assertEqual(w2.status_snapshot()["restores_ok"], 2)

    def test_preflight_failure_stuck_pid_and_busy_lock(self) -> None:
        clk = FakeClock(500.0)
        cam_msc = S.UsbCameraDevice(vid=0x054C, pid=0x0E8A, mode="msc_ready", label="ILCE-7CM2")
        cam_stuck = S.UsbCameraDevice(vid=0x054C, pid=0x096F, mode="stuck_service", label="Stuck 096F")
        prof = S.build_profile(profile_name="pf_test", preset="flagship")

        # 1. Offline preflight failure must NEVER invoke --go!
        seen: list[list[str]] = []
        w_pf = S.AutoRestoreWatcher(
            profile_loader=lambda: prof,
            suite_executor=lambda a: (seen.append(a), (2, "SELFTEST FAIL"))[1],
            usb_probe=lambda: [cam_msc],
            clock=clk,
            settle_sec=0.0,
        )
        ev = w_pf.poll_once()
        self.assertIsNotNone(ev)
        assert ev is not None
        self.assertEqual(ev.action, "preflight_failed")
        self.assertEqual(len(seen), 1)
        self.assertIn("--selftest", seen[0])

        # 2. Stuck service PID 054C:096F cleanly skipped
        w_st = S.AutoRestoreWatcher(
            profile_loader=lambda: prof,
            suite_executor=lambda a: (0, "OK"),
            usb_probe=lambda: [cam_stuck],
            clock=clk,
            settle_sec=0.0,
        )
        ev_st = w_st.poll_once()
        self.assertIsNotNone(ev_st)
        assert ev_st is not None
        self.assertEqual(ev_st.action, "skipped")
        self.assertEqual(ev_st.reason, "stuck_service_pid_096f")

        # 3. Busy Studio Hub / Bridge job mutual exclusion skips without locking out session
        busy = [True]
        calls_b: list[list[str]] = []
        w_b = S.AutoRestoreWatcher(
            profile_loader=lambda: prof,
            suite_executor=lambda a: (calls_b.append(a), (0, "OK"))[1],
            usb_probe=lambda: [cam_msc],
            busy_check=lambda: busy[0],
            clock=clk,
            settle_sec=0.0,
        )
        ev_b1 = w_b.poll_once()
        self.assertIsNotNone(ev_b1)
        assert ev_b1 is not None and ev_b1.reason == "host_job_busy"
        self.assertEqual(len(calls_b), 0)
        busy[0] = False
        ev_b2 = w_b.poll_once()
        self.assertIsNotNone(ev_b2)
        assert ev_b2 is not None and ev_b2.action == "restored"
        self.assertEqual(len(calls_b), 2)

    def test_cross_platform_usb_parsers_redact_serials(self) -> None:
        win_json = json.dumps([
            {"InstanceId": "USB\\VID_054C&PID_0E8A\\FAKE_SERIAL_998877", "Status": "OK"},
            {"InstanceId": "USB\\VID_1234&PID_5678\\OTHER", "Status": "OK"},
        ])
        w_devs = S.parse_windows_pnp_json(win_json)
        self.assertEqual(len(w_devs), 1)
        self.assertTrue(w_devs[0].is_a7cii_msc)
        self.assertNotIn("FAKE_SERIAL", w_devs[0].device_key)
        self.assertNotIn("FAKE_SERIAL", w_devs[0].label)

        mac_out = '"idVendor" = 1356\n"idProduct" = 3722\n"USB Serial Number" = "SECRET123"\n'
        m_devs = S.parse_macos_ioreg_text(mac_out)
        self.assertEqual(len(m_devs), 1)
        self.assertTrue(m_devs[0].is_a7cii_msc)
        self.assertNotIn("SECRET123", m_devs[0].device_key)

        with tempfile.TemporaryDirectory() as td:
            d = Path(td) / "1-1.2"
            d.mkdir()
            (d / "idVendor").write_text("054c\n", encoding="ascii")
            (d / "idProduct").write_text("0e8a\n", encoding="ascii")
            l_devs = S.parse_linux_sysfs_usb(Path(td))
            self.assertEqual(len(l_devs), 1)
            self.assertTrue(l_devs[0].is_a7cii_msc)

    def test_cli_save_load_sync_roundtrip(self) -> None:
        script = TOOLS_DIR / "sd_profile_sync.py"
        env = dict(os.environ)
        env["PYTHONDONTWRITEBYTECODE"] = "1"
        with tempfile.TemporaryDirectory() as td:
            sd_root = Path(td) / "SD_CARD"
            sd_root.mkdir()
            host_p = Path(td) / "host.json"

            r1 = subprocess.run(
                [sys.executable, "-B", str(script), "--save", "--preset", "flagship",
                 "--name", "cli_test", "--imola-master", "--sd-root", str(sd_root),
                 "--host-store", str(host_p)],
                capture_output=True, text=True, env=env, check=True,
            )
            out1 = json.loads(r1.stdout)
            self.assertEqual(len(out1["saved"]), 2)
            self.assertIn("--imola-master", out1["cli_args"])

            r2 = subprocess.run(
                [sys.executable, "-B", str(script), "--load", "--sd-root", str(sd_root)],
                capture_output=True, text=True, env=env, check=True,
            )
            out2 = json.loads(r2.stdout)
            self.assertEqual(out2["profile_name"], "cli_test")
            self.assertTrue(out2["volatile_ram_only"])

            r3 = subprocess.run(
                [sys.executable, "-B", str(script), "--sync", "--sd-root", str(sd_root),
                 "--host-store", str(host_p)],
                capture_output=True, text=True, env=env, check=True,
            )
            out3 = json.loads(r3.stdout)
            self.assertEqual(out3["direction"], "in_sync")

    def test_watcher_dry_run_and_disabled_pref_and_zero_nand_gate(self) -> None:
        clk = FakeClock(3000.0)
        cam_msc = S.UsbCameraDevice(vid=0x054C, pid=0x0E8A, mode="msc_ready", label="ILCE-7CM2")

        # 1. Dry-run mode runs --selftest then dry-run (no --go!)
        prof = S.build_profile(profile_name="dry_rig", preset="flagship")
        seen_dry: list[list[str]] = []
        w_dry = S.AutoRestoreWatcher(
            profile_loader=lambda: prof,
            suite_executor=lambda a: (seen_dry.append(a), (0, "OK"))[1],
            usb_probe=lambda: [cam_msc],
            clock=clk,
            settle_sec=0.0,
            dry_run=True,
        )
        ev_dry = w_dry.poll_once()
        self.assertIsNotNone(ev_dry)
        assert ev_dry is not None
        self.assertEqual(ev_dry.action, "dry_run")
        self.assertEqual(ev_dry.reason, "dry_run_ok")
        self.assertEqual(w_dry.status_snapshot()["state"], "dry_run_session")
        self.assertEqual(w_dry.status_snapshot()["restores_ok"], 0)
        self.assertEqual(len(seen_dry), 2)
        self.assertIn("--selftest", seen_dry[0])
        self.assertNotIn("--go", seen_dry[1])

        # 2. Profile with auto_restore_on_usb=False skips without calling executor
        prof_off = S.build_profile(
            profile_name="manual_only",
            preset="flagship",
            cinema_lab_preferences={"auto_restore_on_usb": False, "cooldown_sec": 60},
        )
        seen_off: list[list[str]] = []
        w_off = S.AutoRestoreWatcher(
            profile_loader=lambda: prof_off,
            suite_executor=lambda a: (seen_off.append(a), (0, "OK"))[1],
            usb_probe=lambda: [cam_msc],
            clock=clk,
            settle_sec=0.0,
        )
        ev_off = w_off.poll_once()
        self.assertIsNotNone(ev_off)
        assert ev_off is not None
        self.assertEqual(ev_off.action, "skipped")
        self.assertEqual(ev_off.reason, "profile_auto_restore_disabled")
        self.assertEqual(len(seen_off), 0)

        # 3. Any profile attempting nand_writes != 0 or volatile_ram_only=False fails closed even if re-hashed!
        bad_prof = dict(prof)
        bad_prof["nand_writes"] = 1
        bad_prof["integrity_sha256"] = S.compute_profile_integrity(bad_prof)
        with self.assertRaises(S.ProfileError):
            S.validate_profile_dict(bad_prof)

        bad_prof2 = dict(prof)
        bad_prof2["volatile_ram_only"] = False
        bad_prof2["integrity_sha256"] = S.compute_profile_integrity(bad_prof2)
        with self.assertRaises(S.ProfileError):
            S.validate_profile_dict(bad_prof2)

    def test_unc_symlink_basename_errors_lock_release_and_wave44_schema(self) -> None:
        import threading
        import time
        from unittest import mock

        # 1. UNC/device paths and symlinks rejected BEFORE .resolve(), with basename-only errors
        for bad_unc in ("\\\\server\\share\\sd", "//server/share/sd", "\\\\?\\C:\\sd", "/tmp/bad\x00sd"):
            with self.assertRaises(S.ProfileError) as cm:
                S.resolve_sd_profile_path(bad_unc)
            self.assertNotIn("server", str(cm.exception))

        with tempfile.TemporaryDirectory() as td:
            missing = Path(td) / "missing_secret_card"
            with self.assertRaises(S.ProfileError) as cm_miss:
                S.resolve_sd_profile_path(missing)
            self.assertNotIn(str(Path(td)), str(cm_miss.exception))
            self.assertIn("missing_secret_card", str(cm_miss.exception))

            sd = Path(td) / "sd_card"
            (sd / "PRIVATE" / "CINEMALAB").mkdir(parents=True)
            prof_file = sd / "PRIVATE" / "CINEMALAB" / "PROFILE.JSON"
            prof_file.write_text("{}", encoding="utf-8")
            # Symlink PROFILE.JSON MUST be caught BEFORE .resolve()
            orig_check = S._is_symlink_or_junction
            with mock.patch.object(S, "_is_symlink_or_junction", side_effect=lambda p: p == prof_file or orig_check(p)):
                with self.assertRaises(S.ProfileError):
                    S.resolve_sd_profile_path(sd)

        # 2. AutoRestoreWatcher releases self._lock during _suite_executor (zero /api/status deadlock!)
        entered = threading.Event()
        release = threading.Event()
        acquired_log: list[str] = []
        prof = S.build_profile(profile_name="lock_test", preset="flagship")
        cam_msc = S.UsbCameraDevice(vid=0x054C, pid=0x0E8A, mode="msc_ready", label="ILCE-7CM2")

        def _slow_exec(argv: list[str]) -> tuple[int, str]:
            entered.set()
            release.wait(timeout=3.0)
            return 0, "ok"

        w = S.AutoRestoreWatcher(
            profile_loader=lambda: prof,
            suite_executor=_slow_exec,
            usb_probe=lambda: [cam_msc],
            settle_sec=0.0,
            session_acquire=lambda: (acquired_log.append("acq"), True)[1],
            session_release=lambda: acquired_log.append("rel"),
        )
        t = threading.Thread(target=w.poll_once, daemon=True)
        t.start()
        self.assertTrue(entered.wait(timeout=2.0))
        t_snap0 = time.monotonic()
        snap = w.status_snapshot()
        self.assertLess(time.monotonic() - t_snap0, 0.5)
        self.assertEqual(snap["state"], "restoring")
        release.set()
        t.join(timeout=2.0)
        self.assertEqual(acquired_log, ["acq", "rel"])

        # 3. Wave 33-44 config keys & FF60 engines synced + anamorphic_ibis conflict rejection
        self.assertIn("og58k_50p", S.ALLOWED_FF60_ENGINES)
        self.assertIn("lab_raw_video", S.ALLOWED_FF60_ENGINES)
        p44 = S.build_profile(
            profile_name="wave44_rig",
            preset="flagship",
            suite_overrides={
                "anamorphic_ibis": True,
                "freed_vp": True,
                "instax_print": True,
                "disabled_modules": ["rec_mag", "swipe_clean_ui", "shutter_sound"],
            },
        )
        for fl in ("--anamorphic-ibis", "--freed-vp", "--instax-print", "--no-rec-mag", "--no-swipe-clean-ui", "--no-shutter-sound"):
            self.assertIn(fl, p44["cli_args_preview"])
        # Wave 54 (0x00C2FD00..0x00C2FD3F): anamorphic_ibis now coexists with af_spot & highfps_scope, rejects allfps/og58k_50p/og1080_hfr
        S.validate_suite_config({"mode": "menus-only", "anamorphic_ibis": True, "af_spot": True, "wake_heal": False})
        S.validate_suite_config({"mode": "menus-only", "anamorphic_ibis": True, "ff60_engine": "highfps_scope", "wake_heal": False})
        for bad_eng in ("allfps", "og58k_50p", "og1080_hfr"):
            with self.assertRaises(S.ProfileError):
                S.validate_suite_config({"mode": "menus-only", "anamorphic_ibis": True, "ff60_engine": bad_eng, "wake_heal": False})


    def test_nelson_sh6_distinct_session_latch_states(self) -> None:
        """Beat-Nelson SH_6: dry_run, preflight/apply failures, stuck 054C:096F, and skipped
        sessions MUST use distinct anti-loop latch states and NEVER report restored_session or
        increment restores_ok."""
        prof = S.build_profile(profile_name="sh6_rig", preset="flagship")
        cam_msc = S.UsbCameraDevice(vid=0x054C, pid=0x0E8A, mode="msc_ready", label="ILCE-7CM2")
        cam_stuck = S.UsbCameraDevice(vid=0x054C, pid=0x096F, mode="stuck_service", label="Stuck 096F")

        # 1. dry_run -> dry_run_session, action="dry_run", restores_ok=0, latched anti-loop, re-arms on unplug
        clk1 = FakeClock(4000.0)
        conn1 = [True]
        calls1: list[list[str]] = []
        w_dry = S.AutoRestoreWatcher(
            profile_loader=lambda: prof,
            suite_executor=lambda a: (calls1.append(list(a)), (0, "OK"))[1],
            usb_probe=lambda: [cam_msc] if conn1[0] else [],
            clock=clk1,
            settle_sec=0.0,
            disconnect_debounce_sec=1.0,
            dry_run=True,
        )
        ev_d = w_dry.poll_once()
        assert ev_d is not None
        self.assertEqual(ev_d.action, "dry_run")
        snap_d = w_dry.status_snapshot()
        self.assertEqual(snap_d["state"], "dry_run_session")
        self.assertEqual(snap_d["restores_ok"], 0)
        self.assertEqual(snap_d["restores_failed"], 0)
        # Anti-loop while still connected
        self.assertIsNone(w_dry.poll_once())
        self.assertEqual(len(calls1), 2)
        # Disconnect debounce re-arms to disconnected
        conn1[0] = False
        self.assertIsNone(w_dry.poll_once())
        clk1.advance(1.5)
        ev_d_off = w_dry.poll_once()
        assert ev_d_off is not None and ev_d_off.action == "disconnected"
        self.assertEqual(w_dry.status_snapshot()["state"], "disconnected")

        # 2. apply_failed (exit 1 after preflight passes) -> failed_session, restores_ok=0, restores_failed=1
        clk2 = FakeClock(5000.0)
        calls2: list[list[str]] = []

        def _fail_apply(argv: list[str]) -> tuple[int, str]:
            calls2.append(list(argv))
            return (0, "SELFTEST OK") if "--selftest" in argv else (1, "APPLY FAILED")

        w_fail = S.AutoRestoreWatcher(
            profile_loader=lambda: prof,
            suite_executor=_fail_apply,
            usb_probe=lambda: [cam_msc],
            clock=clk2,
            settle_sec=0.0,
        )
        ev_f = w_fail.poll_once()
        assert ev_f is not None
        self.assertEqual(ev_f.action, "apply_failed")
        snap_f = w_fail.status_snapshot()
        self.assertEqual(snap_f["state"], "failed_session")
        self.assertEqual(snap_f["restores_ok"], 0)
        self.assertEqual(snap_f["restores_failed"], 1)
        self.assertIsNone(w_fail.poll_once())
        self.assertEqual(len(calls2), 2)

        # 3. preflight_failed -> failed_session, restores_ok=0, restores_failed=1
        w_pf = S.AutoRestoreWatcher(
            profile_loader=lambda: prof,
            suite_executor=lambda _a: (2, "SELFTEST FAIL"),
            usb_probe=lambda: [cam_msc],
            clock=FakeClock(5100.0),
            settle_sec=0.0,
        )
        ev_pf = w_pf.poll_once()
        assert ev_pf is not None
        self.assertEqual(ev_pf.action, "preflight_failed")
        self.assertEqual(w_pf.status_snapshot()["state"], "failed_session")
        self.assertEqual(w_pf.status_snapshot()["restores_ok"], 0)
        self.assertEqual(w_pf.status_snapshot()["restores_failed"], 1)

        # 4. stuck 054C:096F -> stuck_service_session, restores_ok=0, never loops, recovers on MSC transition
        clk4 = FakeClock(6000.0)
        cur_devs: list[S.UsbCameraDevice] = [cam_stuck]
        calls4: list[list[str]] = []
        w_st = S.AutoRestoreWatcher(
            profile_loader=lambda: prof,
            suite_executor=lambda a: (calls4.append(list(a)), (0, "OK"))[1],
            usb_probe=lambda: list(cur_devs),
            clock=clk4,
            settle_sec=0.0,
            disconnect_debounce_sec=1.0,
        )
        ev_st = w_st.poll_once()
        assert ev_st is not None
        self.assertEqual(ev_st.action, "skipped")
        self.assertEqual(ev_st.reason, "stuck_service_pid_096f")
        self.assertEqual(w_st.status_snapshot()["state"], "stuck_service_session")
        self.assertEqual(w_st.status_snapshot()["restores_ok"], 0)
        self.assertEqual(len(calls4), 0)
        # Still stuck -> no duplicate events
        self.assertIsNone(w_st.poll_once())
        # User battery-pulls and reconnects cleanly in 054C:0E8A MSC -> restores cleanly
        cur_devs[:] = [cam_msc]
        ev_rec = w_st.poll_once()
        assert ev_rec is not None
        self.assertEqual(ev_rec.action, "restored")
        self.assertEqual(w_st.status_snapshot()["state"], "restored_session")
        self.assertEqual(w_st.status_snapshot()["restores_ok"], 1)


if __name__ == "__main__":
    unittest.main()
