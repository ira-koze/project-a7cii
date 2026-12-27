#!/usr/bin/env python3
"""Offline unit & simulated-camera tests for tools/camera_identity_gate.py.

Covers Nelson's private safety report (Dec 23, 2026) end-to-end with zero camera hardware
and zero Sony binary blobs bundled:
  1. Pre-switch MSC USB VID:PID gate (exact 054C:0E8A ILCE-7CM2 vs wrong Sony models / unreadable).
  2. Pre-staging & pre-cleanup 5-partition Ver. 2.01 read-only identity gate:
     - Matching ILCE-7CM2 Ver. 2.01 passes (0 writes).
     - Byte-identical DeviceInfo.xml with wrong version.txt / chassis / LayoutMaster_Menu.uxc / DmmCfg.bin
       stops BEFORE staging (SET_FILE2 == 0) AND BEFORE cleanup (FILE_DELETE2 == 0).
     - Missing, empty, truncated, or exception-raising reads stop BEFORE staging & cleanup.
  3. Real CT6 SimDriver integration (when local upstream workspace is present):
     - Verifies body_run, body_clear_result, and body_remove_only ALL block before SET_FILE2 / FILE_DELETE2
       on wrong or unreadable identity files, while succeeding and confirming helper removal on matching 2.01.
  4. Two-pass recovery verification (verify_two_pass_recovery):
     - Reserves 'restored' strictly for two passing fresh stock readings with identical pre/post identity
       & helper-absence snapshots, all put-back steps ok, and exact match to last_applied_suite.json.
     - Catches model/firmware drift during Reading #1, drift between Reading #1 and #2, helper reappearance,
       missing session match, partial put-back refusal, and Reading #2 stock failure -> 'unverified'.
"""

from __future__ import annotations

import hashlib
import os
import sys
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
TOOLS_DIR = REPO_ROOT / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import camera_identity_gate as CIG  # noqa: E402


class _FakeStopTest(Exception):
    pass


class _FakeSession:
    def __init__(self) -> None:
        self.results: dict = {}
        self.messages: list[str] = []

    def say(self, msg: str) -> None:
        self.messages.append(msg)


def _make_synthetic_probes() -> tuple[tuple[CIG.IdentityProbe, ...], dict[bytes, bytes]]:
    """Pure clean-room synthetic 5-partition probe set (zero Sony binary blobs)."""
    files: dict[bytes, bytes] = {
        b"../../usr/share/pmbp/DeviceInfo.xml": b"<plist>shared-device-info</plist>",
        b"../../version.txt": b"32014_05.2025101101",
        b"../../root/chassis": b"CXD90057+CXD90058\n",
        b"../../usr/share/app/LayoutMaster_Menu.uxc": b"SYNTH_N15_LAYOUT_201_" * 16,
        b"../../cp/DmmCfg.bin": b"SYNTH_N8_DMMCFG_201__" * 32,
    }
    probes = (
        CIG.IdentityProbe(
            "DeviceInfo.xml",
            b"../../usr/share/pmbp/DeviceInfo.xml",
            len(files[b"../../usr/share/pmbp/DeviceInfo.xml"]),
            hashlib.sha256(files[b"../../usr/share/pmbp/DeviceInfo.xml"]).hexdigest(),
            "nflasha15:/usr",
            "",
        ),
        CIG.IdentityProbe(
            "version.txt",
            b"../../version.txt",
            len(files[b"../../version.txt"]),
            hashlib.sha256(files[b"../../version.txt"]).hexdigest(),
            "nflasha7:/",
            "",
            expected_ascii="32014_05.2025101101",
        ),
        CIG.IdentityProbe(
            "chassis",
            b"../../root/chassis",
            len(files[b"../../root/chassis"]),
            hashlib.sha256(files[b"../../root/chassis"]).hexdigest(),
            "nflasha7:/",
            "",
            expected_ascii="CXD90057+CXD90058",
        ),
        CIG.IdentityProbe(
            "LayoutMaster_Menu.uxc",
            b"../../usr/share/app/LayoutMaster_Menu.uxc",
            len(files[b"../../usr/share/app/LayoutMaster_Menu.uxc"]),
            hashlib.sha256(files[b"../../usr/share/app/LayoutMaster_Menu.uxc"]).hexdigest(),
            "nflasha15:/usr",
            "",
        ),
        CIG.IdentityProbe(
            "DmmCfg.bin",
            b"../../cp/DmmCfg.bin",
            len(files[b"../../cp/DmmCfg.bin"]),
            hashlib.sha256(files[b"../../cp/DmmCfg.bin"]).hexdigest(),
            "nflasha8:/cp",
            "",
        ),
    )
    return probes, files


class _FakeCameraFS:
    def __init__(self, files: dict[bytes, bytes], *, fail_paths: set[bytes] | None = None) -> None:
        self.files = dict(files)
        self.fail_paths = set(fail_paths or ())
        self.reads: list[bytes] = []
        self.writes: list[bytes] = []
        self.deletes: list[bytes] = []

    def read(self, _cam, path: bytes) -> tuple[bool, bytes]:
        self.reads.append(path)
        if path in self.fail_paths:
            raise OSError("simulated USB read timeout")
        if path not in self.files:
            return False, b""
        return True, self.files[path]


class TestCameraIdentityGate(unittest.TestCase):
    def test_msc_and_service_usb_pid_gates(self) -> None:
        # Exact ILCE-7CM2 MSC (054C:0E8A) and Service (054C:0336) pass
        CIG.verify_msc_device_id(0x054C, 0x0E8A, stop_exc=_FakeStopTest)
        CIG.verify_service_device_id(0x054C, 0x0336, stop_exc=_FakeStopTest)

        # Other Sony models MUST stop before START_SENSER
        for wrong_vid, wrong_pid, label in (
            (0x054C, 0x0DF3, "A7 IV"),
            (0x054C, 0x0E8B, "a7CR"),
            (0x054C, 0x0E7B, "a6700"),
            (0x054C, 0x0D9A, "FX3"),
            (0x1234, 0x0E8A, "non-Sony VID"),
            (None, 0x0E8A, "unreadable VID"),
            (0x054C, None, "unreadable PID"),
        ):
            with self.subTest(label=label):
                with self.assertRaises(_FakeStopTest) as ctx:
                    CIG.verify_msc_device_id(wrong_vid, wrong_pid, stop_exc=_FakeStopTest)
                self.assertIn("IDENTITY REFUSED", str(ctx.exception))

        # Legacy service PID 0x02A9 and unreadable service PIDs must stop
        for wrong_vid, wrong_pid in ((0x054C, 0x02A9), (0x054C, 0x096F), (None, 0x0336), (0x054C, None)):
            with self.assertRaises(_FakeStopTest):
                CIG.verify_service_device_id(wrong_vid, wrong_pid, stop_exc=_FakeStopTest)

    def test_matching_identity_passes_all_five_probes(self) -> None:
        probes, files = _make_synthetic_probes()
        cam = _FakeCameraFS(files)
        sess = _FakeSession()
        res = CIG.verify_camera_identity(sess, cam, cam.read, _FakeStopTest, probes=probes, tag="unit_match")
        self.assertTrue(res["verified"])
        self.assertEqual(res["model"], "ILCE-7CM2")
        self.assertEqual(res["firmware"], "2.01")
        self.assertEqual(res["build_id"], "32014_05.2025101101")
        self.assertEqual(res["chassis"], "CXD90057+CXD90058")
        self.assertEqual(len(res["probes"]), 5)
        self.assertEqual(len(cam.writes), 0)
        self.assertEqual(len(cam.deletes), 0)
        self.assertIn("identity_gate", sess.results)

    def test_wrong_build_or_partition_refuses_even_with_matching_deviceinfo(self) -> None:
        probes, base_files = _make_synthetic_probes()
        wrong_cases = [
            ("wrong_version_a7cii_200", b"../../version.txt", b"32014_04.2024090101"),
            ("wrong_version_a7iv_602", b"../../version.txt", b"29010_06.2025010101"),
            ("wrong_chassis", b"../../root/chassis", b"CXD90056+CXD90058\n"),
            ("wrong_nflasha15_layout", b"../../usr/share/app/LayoutMaster_Menu.uxc", b"OTHER_MODEL_LAYOUT" * 8),
            ("wrong_nflasha8_dmmcfg", b"../../cp/DmmCfg.bin", b"A7CR_61MP_DMMCFG__" * 32),
        ]
        for label, path, bad_bytes in wrong_cases:
            with self.subTest(case=label):
                files = dict(base_files)
                files[path] = bad_bytes
                cam = _FakeCameraFS(files)
                sess = _FakeSession()
                with self.assertRaises(_FakeStopTest) as ctx:
                    CIG.verify_camera_identity(sess, cam, cam.read, _FakeStopTest, probes=probes, tag=label)
                self.assertIn("IDENTITY REFUSED", str(ctx.exception))
                self.assertIn("nothing was staged, written, or deleted", str(ctx.exception))
                self.assertEqual(len(cam.writes), 0)
                self.assertEqual(len(cam.deletes), 0)

    def test_unreadable_missing_or_truncated_probes_refuse_fail_closed(self) -> None:
        probes, base_files = _make_synthetic_probes()
        # 1. Missing file
        for p in probes:
            with self.subTest(missing=p.name):
                files = dict(base_files)
                files.pop(p.wire_path)
                cam = _FakeCameraFS(files)
                with self.assertRaises(_FakeStopTest) as ctx:
                    CIG.verify_camera_identity(_FakeSession(), cam, cam.read, _FakeStopTest, probes=probes)
                self.assertIn("missing or unreadable", str(ctx.exception))

        # 2. Empty file
        files = dict(base_files)
        files[b"../../version.txt"] = b""
        cam = _FakeCameraFS(files)
        with self.assertRaises(_FakeStopTest):
            CIG.verify_camera_identity(_FakeSession(), cam, cam.read, _FakeStopTest, probes=probes)

        # 3. USB read exception
        cam_err = _FakeCameraFS(base_files, fail_paths={b"../../version.txt"})
        with self.assertRaises(_FakeStopTest) as ctx:
            CIG.verify_camera_identity(_FakeSession(), cam_err, cam_err.read, _FakeStopTest, probes=probes)
        self.assertIn("unreadable version.txt", str(ctx.exception))

    def test_two_pass_recovery_reserves_restored_for_stable_state_and_session_match(self) -> None:
        probes, base_files = _make_synthetic_probes()
        lib_path = b"/tmp/jiritsu/libJit.so"

        # A. Clean restored case: 2 fresh stock readbacks, helper absent, identity stable pre/post both, session matched
        cam_ok = _FakeCameraFS(base_files)
        sess = _FakeSession()
        seen_passes: list[int] = []

        def ok_rb(pass_idx: int) -> tuple[bool, str]:
            seen_passes.append(pass_idx)
            return True, f"stock readback pass {pass_idx} READY"

        ver = CIG.verify_two_pass_recovery(
            sess, cam_ok, cam_ok.read, lib_path, ok_rb, _FakeStopTest,
            applied_session_matched=True, all_putback_steps_ok=True, probes=probes,
        )
        self.assertEqual(seen_passes, [1, 2])
        self.assertTrue(ver["verified"])
        self.assertEqual(ver["status"], "restored")
        self.assertTrue(ver["helper_absent"])
        self.assertTrue(ver["identity_stable"])
        self.assertTrue(ver["stock_readback_ok"])
        self.assertEqual(len(ver["readings"]), 2)

        # B. Missing original applied-session match -> UNVERIFIED even if readbacks pass!
        ver_nomatch = CIG.verify_two_pass_recovery(
            _FakeSession(), _FakeCameraFS(base_files), lambda c, p: c.read(c, p), lib_path,
            lambda i: (True, "ok"), _FakeStopTest,
            applied_session_matched=False, all_putback_steps_ok=True, probes=probes,
        )
        self.assertFalse(ver_nomatch["verified"])
        self.assertEqual(ver_nomatch["status"], "unverified")

        # C. Partial put-back refusal -> UNVERIFIED
        ver_partial = CIG.verify_two_pass_recovery(
            _FakeSession(), _FakeCameraFS(base_files), lambda c, p: c.read(c, p), lib_path,
            lambda i: (True, "ok"), _FakeStopTest,
            applied_session_matched=True, all_putback_steps_ok=False, probes=probes,
        )
        self.assertFalse(ver_partial["verified"])
        self.assertEqual(ver_partial["status"], "unverified")

        # D. Helper present before reading 1 -> UNVERIFIED
        files_with_lib = dict(base_files)
        files_with_lib[lib_path] = b"\x7fELFhelper"
        cam_lib = _FakeCameraFS(files_with_lib)
        ver_lib = CIG.verify_two_pass_recovery(
            _FakeSession(), cam_lib, cam_lib.read, lib_path,
            lambda i: (True, "ok"), _FakeStopTest,
            applied_session_matched=True, all_putback_steps_ok=True, probes=probes,
        )
        self.assertFalse(ver_lib["verified"])
        self.assertEqual(ver_lib["status"], "unverified")
        self.assertIn("still present", ver_lib["reason"])

        # E. Nelson simulator scenario: clean stock readback report arrives AFTER helper appears mid-reading #1!
        cam_mid_lib = _FakeCameraFS(base_files)

        def rb_drops_helper(pass_idx: int) -> tuple[bool, str]:
            cam_mid_lib.files[lib_path] = b"\x7fELFstray"
            return True, "clean report after helper mutated"

        ver_mid_lib = CIG.verify_two_pass_recovery(
            _FakeSession(), cam_mid_lib, cam_mid_lib.read, lib_path,
            rb_drops_helper, _FakeStopTest,
            applied_session_matched=True, all_putback_steps_ok=True, probes=probes,
        )
        self.assertFalse(ver_mid_lib["verified"])
        self.assertEqual(ver_mid_lib["status"], "unverified")
        self.assertIn("after recovery reading 1", ver_mid_lib["reason"])

        # F. Nelson simulator scenario: firmware/version mutates during Reading #2!
        cam_drift = _FakeCameraFS(base_files)

        def rb_mutates_fw_on_pass2(pass_idx: int) -> tuple[bool, str]:
            if pass_idx == 2:
                cam_drift.files[b"../../version.txt"] = b"32014_04.2024090101"
            return True, "clean report after firmware drift"

        ver_drift = CIG.verify_two_pass_recovery(
            _FakeSession(), cam_drift, cam_drift.read, lib_path,
            rb_mutates_fw_on_pass2, _FakeStopTest,
            applied_session_matched=True, all_putback_steps_ok=True, probes=probes,
        )
        self.assertFalse(ver_drift["verified"])
        self.assertEqual(ver_drift["status"], "unverified")
        self.assertIn("IDENTITY REFUSED", ver_drift["reason"])

        # G. Reading #2 stock readback fails after Reading #1 passes -> UNVERIFIED
        cam_rb2 = _FakeCameraFS(base_files)
        ver_rb2 = CIG.verify_two_pass_recovery(
            _FakeSession(), cam_rb2, cam_rb2.read, lib_path,
            lambda i: (i == 1, "pass 1 ok" if i == 1 else "target bytes remained"), _FakeStopTest,
            applied_session_matched=True, all_putback_steps_ok=True, probes=probes,
        )
        self.assertFalse(ver_rb2["verified"])
        self.assertEqual(ver_rb2["status"], "unverified")
        self.assertIn("readback 2", ver_rb2["reason"])

    def test_real_ct6_sim_blocks_staging_and_cleanup_on_mismatch_or_unreadable(self) -> None:
        """If local upstream CT6 kit + unpacked_201 are present, verify real SimDriver blocks
        SET_FILE2 and FILE_DELETE2 across body_run, body_clear_result, and body_remove_only."""
        cands = [
            REPO_ROOT / "a7cii-open-gate-test/windows/tools/camera_tests/CT6_memory_read_check",
            REPO_ROOT.parent / "a7cii-open-gate-kit-v1/windows/tools/camera_tests/CT6_memory_read_check",
        ]
        ct6_dir = next((p for p in cands if (p / "ct6_level1_run.py").is_file()), None)
        if ct6_dir is None or CIG._find_unpacked_root() is None:
            self.skipTest("Local upstream CT6 kit or unpacked_201 not present (CI clean-room mode)")

        if str(ct6_dir) not in sys.path:
            sys.path.insert(0, str(ct6_dir))
        prev_cwd = os.getcwd()
        try:
            os.chdir(str(ct6_dir.parents[1]))
            import c2_level_run as P  # type: ignore
            P.install()
            R, c = P.R, P.c
            CIG.install_identity_gate(R, c)
            # Use shutter_dial_c2_v22 (pinned L19 helper)
            lib_path = ct6_dir / "helper_c2/libJit_c2_level19_shutter_dial_c2_v22.so"
            if not lib_path.is_file():
                self.skipTest("shutter_dial_c2_v22 helper not built locally")
            lib = lib_path.read_bytes()
            sha = hashlib.sha256(lib).hexdigest()
            R.LEVEL, R.DESIGN, R.LIB, R.LIB_SHA256 = 19, "shutter_dial_c2_v22", lib_path, sha

            # 1. Matching Ver. 2.01: body_run stages, loads, removes, confirms gone
            s_ok, sim_ok, stop_ok = R.simulate(lib, R.body_run)
            self.assertIsNone(stop_ok)
            self.assertEqual(R.sent(s_ok).count("SET_FILE2"), 1)
            self.assertEqual(R.sent(s_ok).count("FILE_DELETE2"), 1)
            self.assertNotIn("/tmp/jiritsu/libJit.so", sim_ok.fs)

            # 2. Wrong /version.txt (DeviceInfo.xml STILL matches!): body_run, body_clear_result, body_remove_only
            #    ALL must refuse BEFORE SET_FILE2 or FILE_DELETE2!
            old_res = b"saved result bytes"
            R.CLEAR_SHA = hashlib.sha256(old_res).hexdigest()
            for label, bad_override in (
                ("wrong_version", {"/version.txt": b"32014_04.2024090101"}),
                ("missing_version", {"/version.txt": None}),
                ("wrong_nflasha15_layout", {"/usr/share/app/LayoutMaster_Menu.uxc": b"A7IV_LAYOUT" * 10}),
                ("missing_dmmcfg", {"/cp/DmmCfg.bin": None}),
            ):
                # 2a. body_run (apply/stage + leftover removal)
                files_stage = dict(bad_override)
                files_stage["/tmp/jiritsu/libJit.so"] = lib  # even a known leftover must NOT be deleted on wrong camera!
                R.KNOWN_LIBS[sha] = "shutter_dial_c2_v22"
                s1, sim1, st1 = R.simulate(lib, R.body_run, files=files_stage)
                self.assertIsNotNone(st1, f"body_run should refuse on {label}")
                self.assertIn("IDENTITY REFUSED", st1)
                self.assertEqual(R.sent(s1).count("SET_FILE2"), 0, f"SET_FILE2 leaked on {label}")
                self.assertEqual(R.sent(s1).count("FILE_DELETE2"), 0, f"FILE_DELETE2 leaked on {label}")
                self.assertIn("/tmp/jiritsu/libJit.so", sim1.fs)

                # 2b. body_clear_result (cleanup)
                files_clr = dict(bad_override)
                files_clr["/tmp_wbshd/readcheck_result.txt"] = old_res
                s2, sim2, st2 = R.simulate(lib, R.body_clear_result, files=files_clr)
                self.assertIsNotNone(st2, f"body_clear_result should refuse on {label}")
                self.assertEqual(R.sent(s2).count("FILE_DELETE2"), 0, f"clear deleted on {label}")
                self.assertIn("/tmp_wbshd/readcheck_result.txt", sim2.fs)

                # 2c. body_remove_only (post-interruption cleanup)
                files_rm = dict(bad_override)
                files_rm["/tmp/jiritsu/libJit.so"] = lib
                s3, sim3, st3 = R.simulate(lib, R.body_remove_only, files=files_rm)
                self.assertIsNotNone(st3, f"body_remove_only should refuse on {label}")
                self.assertEqual(R.sent(s3).count("FILE_DELETE2"), 0, f"remove_only deleted on {label}")
                self.assertIn("/tmp/jiritsu/libJit.so", sim3.fs)

            # 3. Matching camera post-interruption cleanup (body_remove_only) DOES delete and confirm gone
            s_rm_ok, sim_rm_ok, st_rm_ok = R.simulate(lib, R.body_remove_only, files={"/tmp/jiritsu/libJit.so": lib})
            self.assertIsNone(st_rm_ok)
            self.assertEqual(R.sent(s_rm_ok).count("FILE_DELETE2"), 1)
            self.assertNotIn("/tmp/jiritsu/libJit.so", sim_rm_ok.fs)
        finally:
            os.chdir(prev_cwd)


    def test_probe_collect_all_reports_all_five_partitions_on_2025092301_mismatch(self) -> None:
        probes, base_files = _make_synthetic_probes()
        files = dict(base_files)
        files[b"../../version.txt"] = b"32014_05.2025092301"
        cam = _FakeCameraFS(files)
        sess = _FakeSession()
        with self.assertRaises(_FakeStopTest) as ctx:
            CIG.verify_camera_identity(
                sess, cam, cam.read, _FakeStopTest,
                probes=probes, tag="probe_live", collect_all=True,
            )
        self.assertIn("IDENTITY REFUSED", str(ctx.exception))
        self.assertIn("32014_05.2025092301", str(ctx.exception))
        joined = "\n".join(sess.messages)
        self.assertIn("[MISMATCH] version.txt", joined)
        self.assertIn("[MATCH   ] LayoutMaster_Menu.uxc", joined)
        self.assertIn("[MATCH   ] DmmCfg.bin", joined)
        self.assertEqual(len(cam.reads), 5)


if __name__ == "__main__":
    unittest.main(verbosity=2)
