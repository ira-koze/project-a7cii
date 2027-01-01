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

import contextlib
import hashlib
import io
import json
import os
import re
import struct
import sys
import tempfile
import types
import unittest
from pathlib import Path
from unittest import mock

REPO_ROOT = Path(__file__).resolve().parents[2]
TOOLS_DIR = REPO_ROOT / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import camera_identity_gate as CIG  # noqa: E402


class _FakeStopTest(Exception):
    pass


class GuardRefusal(_FakeStopTest):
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
            applied_session_matched=True, all_putback_steps_ok=True, probes=probes, expected_step_count=2,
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
            applied_session_matched=False, all_putback_steps_ok=True, probes=probes, expected_step_count=2,
        )
        self.assertFalse(ver_nomatch["verified"])
        self.assertEqual(ver_nomatch["status"], "unverified")

        # C. Partial put-back refusal -> UNVERIFIED
        ver_partial = CIG.verify_two_pass_recovery(
            _FakeSession(), _FakeCameraFS(base_files), lambda c, p: c.read(c, p), lib_path,
            lambda i: (True, "ok"), _FakeStopTest,
            applied_session_matched=True, all_putback_steps_ok=False, probes=probes, expected_step_count=2,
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
            applied_session_matched=True, all_putback_steps_ok=True, probes=probes, expected_step_count=2,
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
            applied_session_matched=True, all_putback_steps_ok=True, probes=probes, expected_step_count=2,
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
            applied_session_matched=True, all_putback_steps_ok=True, probes=probes, expected_step_count=2,
        )
        self.assertFalse(ver_drift["verified"])
        self.assertEqual(ver_drift["status"], "unverified")
        self.assertIn("IDENTITY REFUSED", ver_drift["reason"])

        # G. Reading #2 stock readback fails after Reading #1 passes -> UNVERIFIED
        cam_rb2 = _FakeCameraFS(base_files)
        ver_rb2 = CIG.verify_two_pass_recovery(
            _FakeSession(), cam_rb2, cam_rb2.read, lib_path,
            lambda i: (i == 1, "pass 1 ok" if i == 1 else "target bytes remained"), _FakeStopTest,
            applied_session_matched=True, all_putback_steps_ok=True, probes=probes, expected_step_count=2,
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
        import importlib.util as _ilu
        if _ilu.find_spec("Cryptodome") is None and _ilu.find_spec("Crypto") is None:
            self.skipTest("pycryptodome not installed in this Python environment (required by upstream sony-pmca-re)")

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

            # 4. Binary fingerprint wire paths are allowlisted for read-only GET_FILE2 (0 SET_FILE2 / 0 FILE_DELETE2)
            for bp in CIG.BINARY_FINGERPRINT_PROBES:
                self.assertIn(bp.wire_path, R.PATHS)
            s_pr, _sim_pr, st_pr = R.simulate(
                lib,
                lambda sess, cam, _l: CIG.verify_camera_identity(
                    sess, cam, R.read, c.StopTest, tag="probe_live", collect_all=True,
                ),
                files={"/version.txt": b"32014_05.2025092301"},
            )
            self.assertIsNotNone(st_pr)
            self.assertIn("32014_05.2025092301", st_pr)
            self.assertEqual(R.sent(s_pr).count("SET_FILE2"), 0)
            self.assertEqual(R.sent(s_pr).count("FILE_DELETE2"), 0)
            self.assertEqual(len(s_pr.results.get("binary_fingerprints", [])), len(CIG.BINARY_FINGERPRINT_PROBES))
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
        err_txt = str(ctx.exception)
        self.assertIn("IDENTITY REFUSED", err_txt)
        self.assertIn("32014_05.2025092301", err_txt)
        self.assertIn("libmpr.so", err_txt)
        self.assertIn("3,524,480 B", err_txt)
        self.assertIn("0x35c140", err_txt)
        self.assertIn("-4,096 B", err_txt)
        self.assertIn("appFw.so", err_txt)
        self.assertIn("Issue #15", err_txt)
        joined = "\n".join(sess.messages)
        self.assertIn("[MISMATCH] version.txt", joined)
        self.assertIn("[MATCH   ] LayoutMaster_Menu.uxc", joined)
        self.assertIn("[MATCH   ] DmmCfg.bin", joined)
        self.assertEqual(len(cam.reads), 5)

    def test_binary_fingerprint_probes_collect_all_stamp_only_vs_code_diff_and_unavail(self) -> None:
        probes, base_files = _make_synthetic_probes()

        # Synthetic ELF64 with e_shoff=0x1234 and synthetic CP binary with two fixed-length stamps
        elf_bytes = bytearray(b"\x7fELF\x02\x01\x01" + b"\x00" * 57 + b"SYNTH_LIBMPR_BODY_" * 256)
        struct.pack_into("<Q", elf_bytes, 40, 0x1234)
        elf_raw = bytes(elf_bytes)

        cp_stock = bytearray(b"CP_CODE_BLOCK_" * 512)
        off1, off2 = 128, 384
        cp_stock[off1 : off1 + 20] = b"Oct 11 2025\x0004:29:17"
        cp_stock[off2 : off2 + 19] = b"32014_05.2025101101"
        cp_masked = bytearray(cp_stock)
        cp_masked[off1 : off1 + 20] = b"\x00" * 20
        cp_masked[off2 : off2 + 19] = b"\x00" * 19
        cp_raw = bytes(cp_stock)
        cp_masked_sha = hashlib.sha256(bytes(cp_masked)).hexdigest()

        appfw_raw = b"\x7fELF\x02\x01\x01" + b"\x00" * 57 + b"SYNTH_APPFW_" * 400

        bin_probes = (
            CIG.BinaryFingerprintProbe(
                name="libmpr.so",
                wire_path=b"../../usr/lib/libmpr.so",
                expected_len=len(elf_raw),
                expected_sha256=hashlib.sha256(elf_raw).hexdigest(),
                expected_head4k_sha256=hashlib.sha256(elf_raw[:4096]).hexdigest()[:16],
                expected_tail4k_sha256=hashlib.sha256(elf_raw[-4096:]).hexdigest()[:16],
                partition="nflasha15:/usr",
                unpacked_rel="",
                expected_elf_shoff=0x1234,
            ),
            CIG.BinaryFingerprintProbe(
                name="cpapp-b.bin",
                wire_path=b"../../cp/cpapp-b.bin",
                expected_len=len(cp_raw),
                expected_sha256=hashlib.sha256(cp_raw).hexdigest(),
                expected_head4k_sha256=hashlib.sha256(cp_raw[:4096]).hexdigest()[:16],
                expected_tail4k_sha256=hashlib.sha256(cp_raw[-4096:]).hexdigest()[:16],
                partition="nflasha8:/cp",
                unpacked_rel="",
                stamp_windows=((off1, 20), (off2, 19)),
                expected_masked_sha256=cp_masked_sha,
            ),
            CIG.BinaryFingerprintProbe(
                name="appFw.so",
                wire_path=b"../../usr/lib/appFw.so",
                expected_len=len(appfw_raw),
                expected_sha256=hashlib.sha256(appfw_raw).hexdigest(),
                expected_head4k_sha256=hashlib.sha256(appfw_raw[:4096]).hexdigest()[:16],
                expected_tail4k_sha256=hashlib.sha256(appfw_raw[-4096:]).hexdigest()[:16],
                partition="nflasha15:/usr",
                unpacked_rel="",
                expected_elf_shoff=0,
            ),
        )

        # Case 1: 2025092301 camera where libmpr matches, cpapp-b differs ONLY in compile stamps,
        # and appFw returns StopTest 0x10000015 (no transfer buffer) -> prints all diagnostics & refuses!
        cp_0923 = bytearray(cp_raw)
        cp_0923[off1 : off1 + 20] = b"Sep 23 2025\x0011:22:33"
        cp_0923[off2 : off2 + 19] = b"32014_05.2025092301"
        files_0923 = dict(base_files)
        files_0923[b"../../version.txt"] = b"32014_05.2025092301"
        files_0923[b"../../usr/lib/libmpr.so"] = elf_raw
        files_0923[b"../../cp/cpapp-b.bin"] = bytes(cp_0923)

        def read_with_no_buf(_cam, path: bytes) -> tuple[bool, bytes]:
            if path == b"../../usr/lib/appFw.so":
                raise _FakeStopTest("reading ../../usr/lib/appFw.so: status 0x10000015 (no transfer buffer)")
            return (True, files_0923[path]) if path in files_0923 else (False, b"")

        sess1 = _FakeSession()
        with self.assertRaises(_FakeStopTest) as ctx1:
            CIG.verify_camera_identity(
                sess1, object(), read_with_no_buf, _FakeStopTest,
                probes=probes, binary_probes=bin_probes, tag="probe_live", collect_all=True,
            )
        self.assertIn("32014_05.2025092301", str(ctx1.exception))
        out1 = "\n".join(sess1.messages)
        self.assertIn("[MATCH   ] libmpr.so", out1)
        self.assertIn("e_shoff=0x1234", out1)
        self.assertIn("[MISMATCH] cpapp-b.bin", out1)
        self.assertIn(f"masked=MATCH({cp_masked_sha[:16]})", out1)
        self.assertIn("Sep 23 2025 11:22:33", out1)
        self.assertIn("32014_05.2025092301", out1)
        self.assertIn("[UNAVAIL ] appFw.so", out1)
        self.assertIn("0x10000015", out1)
        self.assertEqual(len(sess1.results["binary_fingerprints"]), 3)
        self.assertTrue(sess1.results["binary_fingerprints"][1]["masked_match"])

        # Case 2: cpapp-b.bin ALSO has 1 code byte mutated -> masked=DIFF!
        cp_code_diff = bytearray(cp_0923)
        cp_code_diff[0] ^= 0xFF
        files_diff = dict(files_0923)
        files_diff[b"../../cp/cpapp-b.bin"] = bytes(cp_code_diff)
        cam_diff = _FakeCameraFS(files_diff)
        sess2 = _FakeSession()
        with self.assertRaises(_FakeStopTest):
            CIG.verify_camera_identity(
                sess2, cam_diff, cam_diff.read, _FakeStopTest,
                probes=probes, binary_probes=bin_probes, tag="probe_live", collect_all=True,
            )
        out2 = "\n".join(sess2.messages)
        self.assertIn("masked=DIFF(", out2)
        self.assertFalse(sess2.results["binary_fingerprints"][1]["masked_match"])

        # Case 3: Normal pre-stage (collect_all=False) NEVER reads binary_probes and stays strictly fail-closed!
        cam_pre = _FakeCameraFS(files_0923)
        with self.assertRaises(_FakeStopTest):
            CIG.verify_camera_identity(
                _FakeSession(), cam_pre, cam_pre.read, _FakeStopTest,
                probes=probes, binary_probes=bin_probes, tag="pre_stage", collect_all=False,
            )
        self.assertNotIn(b"../../usr/lib/libmpr.so", cam_pre.reads)
        self.assertNotIn(b"../../cp/cpapp-b.bin", cam_pre.reads)

        # Case 4: GuardRefusal is NEVER swallowed even when collect_all=True!
        def read_guard_refusal(_cam, path: bytes) -> tuple[bool, bytes]:
            if path == b"../../usr/lib/libmpr.so":
                raise GuardRefusal("simulated guard refusal")
            return (True, base_files[path]) if path in base_files else (False, b"")

        with self.assertRaises(GuardRefusal):
            CIG.verify_camera_identity(
                _FakeSession(), object(), read_guard_refusal, _FakeStopTest,
                probes=probes, binary_probes=bin_probes, tag="probe_live", collect_all=True,
            )

        # Case 5: Matching 2025101101 core + matching fast/medium binaries + UNAVAIL on appFw.so still PASSES!
        files_ok = dict(base_files)
        files_ok[b"../../usr/lib/libmpr.so"] = elf_raw
        files_ok[b"../../cp/cpapp-b.bin"] = cp_raw
        sess_ok = _FakeSession()

        def read_ok_with_no_buf(_cam, path: bytes) -> tuple[bool, bytes]:
            if path == b"../../usr/lib/appFw.so":
                raise _FakeStopTest("reading ../../usr/lib/appFw.so: status 0x10000015 (no transfer buffer)")
            return (True, files_ok[path]) if path in files_ok else (False, b"")

        res_ok = CIG.verify_camera_identity(
            sess_ok, object(), read_ok_with_no_buf, _FakeStopTest,
            probes=probes, binary_probes=bin_probes, tag="probe_live", collect_all=True,
        )
        self.assertTrue(res_ok["verified"])
        self.assertEqual(len(res_ok["binary_fingerprints"]), 3)
        self.assertTrue(res_ok["binary_fingerprints"][0]["ok"])
        self.assertTrue(res_ok["binary_fingerprints"][1]["ok"])
        self.assertEqual(res_ok["binary_fingerprints"][2]["status"], "unavail")

        # Case 6: Transport error (e.g. OSError / USBTimeoutError) stops remaining binary reads AND fails closed!
        cam_timeout = _FakeCameraFS(files_ok, fail_paths={b"../../cp/cpapp-b.bin"})
        sess_to = _FakeSession()
        with self.assertRaises(_FakeStopTest) as ctx_to:
            CIG.verify_camera_identity(
                sess_to, cam_timeout, cam_timeout.read, _FakeStopTest,
                probes=probes, binary_probes=bin_probes, tag="probe_live", collect_all=True,
            )
        self.assertIn("transport error", str(ctx_to.exception))
        self.assertEqual(len(sess_to.results["binary_fingerprints"]), 2)
        self.assertEqual(sess_to.results["binary_fingerprints"][1]["status"], "unavail")
        self.assertNotIn(b"../../usr/lib/appFw.so", cam_timeout.reads)

        # Case 7: Missing/empty binary probe fails closed (does NOT silently verify=True)
        files_missing_bin = dict(files_ok)
        files_missing_bin.pop(b"../../cp/cpapp-b.bin")
        cam_miss = _FakeCameraFS(files_missing_bin)
        with self.assertRaises(_FakeStopTest) as ctx_miss:
            CIG.verify_camera_identity(
                _FakeSession(), cam_miss, cam_miss.read, _FakeStopTest,
                probes=probes, binary_probes=bin_probes, tag="probe_live", collect_all=True,
            )
        self.assertIn("missing or empty", str(ctx_miss.exception))

    def test_real_unpacked_201_binary_fingerprint_constants_match_firmware(self) -> None:
        """If local unpacked_201 is present, verify every BINARY_FINGERPRINT_PROBES digest & stamp matches."""
        root = CIG._find_unpacked_root()
        if root is None:
            self.skipTest("Local unpacked_201 not present (CI clean-room mode)")
        for bp in CIG.BINARY_FINGERPRINT_PROBES:
            with self.subTest(binary=bp.name):
                fp = root / bp.unpacked_rel
                self.assertTrue(fp.is_file(), f"missing {fp}")
                raw = fp.read_bytes()
                rec = CIG._fingerprint_binary(bp, raw)
                self.assertTrue(rec["ok"], f"{bp.name} digest mismatch: {rec}")
                self.assertEqual(rec["head4k_sha256"], bp.expected_head4k_sha256)
                self.assertEqual(rec["tail4k_sha256"], bp.expected_tail4k_sha256)
                if bp.expected_elf_shoff is not None:
                    self.assertEqual(rec["elf_shoff"], bp.expected_elf_shoff)
                if bp.expected_masked_sha256 is not None:
                    self.assertTrue(rec["masked_match"])
                    self.assertEqual(len(rec["stamps"]), len(bp.stamp_windows))
                    self.assertIn("32014_05.2025101101", rec["stamps"])



    @staticmethod
    def _finalize_raw_readcheck(body: bytes) -> bytes:
        """Append exact CT6 completion trailer matching readcheck.c out_total semantics."""
        prefix = b"== done, bytes written before this line: "
        return body + prefix + str(len(body) + len(prefix)).encode("ascii") + b"\n"

    @staticmethod
    def _pin_l36_row(design: str, sec: str, kind: str, off: str, ln: int, hx: str | None = None) -> list:
        fill = hx if hx is not None else ({"guard": "aa", "label": "bb", "site": "cc"}[kind] * ln)
        return [sec, off, ln, CIG.compute_l36_row_digest(design, sec, kind, int(off, 16), ln, fill)]

    @staticmethod
    def _pin_l18_row(design: str, tag: str, idx: int, kind: str, off: str, ln: int, hx: str | None = None) -> list:
        fill = hx if hx is not None else ({"guard": "aa", "site": "cc"}[kind] * ln)
        return [tag, idx, off, ln, CIG.compute_l18_row_digest(design, tag, idx, kind, int(off, 16), ln, fill)]

    @staticmethod
    def _pin_l36_ptr(design: str, va: str, rel_target: int, *, kind: str = "ptr") -> list:
        return [va, CIG.compute_l36_ptr_digest(design, int(va, 16), rel_target, kind=kind)]

    @staticmethod
    def _pin_libobj_hooks(design: str, *, is_dirty_rel: int = 0x159C28, preswap_rel: int = 0x159D80) -> dict[str, str]:
        return {
            "is_dirty": CIG.compute_l36_libobj_hook_digest(design, "is_dirty", is_dirty_rel),
            "preswap": CIG.compute_l36_libobj_hook_digest(design, "preswap", preswap_rel),
        }

    @staticmethod
    def _pin_libobj_guards(design: str) -> list[list]:
        defs = (
            ("is_dirty", 0x159C28, 24, "11" * 24),
            ("preswap", 0x159D80, 24, "22" * 24),
            ("gperm", 0x1074C8, 32, "33" * 32),
            ("gfxeng", 0x173A50, 16, "44" * 16),
            ("drain_wgt", 0x173D6C, 32, "55" * 32),
        )
        return [
            [nm, f"0x{off:x}", ln, CIG.compute_l36_libobj_guard_digest(design, nm, off, ln, hx)]
            for nm, off, ln, hx in defs
        ]

    @staticmethod
    def _synth_libobj_guard_lines() -> list[str]:
        defs = (
            ("is_dirty", 0x159C28, 24, "11" * 24),
            ("preswap", 0x159D80, 24, "22" * 24),
            ("gperm", 0x1074C8, 32, "33" * 32),
            ("gfxeng", 0x173A50, 16, "44" * 16),
            ("drain_wgt", 0x173D6C, 32, "55" * 32),
        )
        return [f"  libObj guard {nm} 0x{off:x} {ln} SAME {hx}" for nm, off, ln, hx in defs]

    @classmethod
    def _build_raw_l36(
        cls,
        design: str,
        *,
        guards: list[tuple],
        sites: list[tuple],
        labels: list[tuple] | None = None,
        ptrs: list[tuple[str, str, str]] | None = None,
        relptrs: list[tuple[str, str, str]] | None = None,
        trees: list[tuple[str, int, str, int, str]] | None = None,
        verdict: str = "READY",
        block_line: str | None = None,
        extra_lines: list[str] | None = None,
        library: str = "appFw.so",
        map_start: int = 0x7F62CD6000,
        map_end: int = 0x7F67E7D000,
        map_perms: str = "r-xp",
        euid: int = 0,
        pre_lines: list[str] | None = None,
        omit_no_block: bool = False,
        sites_summary_line: str | None = "AUTO",
    ) -> bytes:
        """Synthesize a wire-accurate readcheck_result.txt for Level 36 (clean-room dummy bytes)."""
        primary_lib = library.split(" + ", 1)[0]
        lines = [
            "readcheck 1 level 36",
            f"euid {euid}",
            *(pre_lines or []),
            f"== level 36: check (read-only) the sites of {design} in {library}",
            f"{primary_lib} mapped at 0x{map_start:x}-0x{map_end:x} {map_perms}",
        ]
        for row in guards:
            sec, off, ln, st = row[0], row[1], row[2], row[3]
            hx = row[4] if len(row) > 4 else ("aa" * ln)
            lines.append(f"  {sec} guard {off} {ln} {st} {hx}" if hx is not None else f"  {sec} guard {off} {ln} {st}")
        for row in (labels or []):
            sec, off, ln, st = row[0], row[1], row[2], row[3]
            hx = row[4] if len(row) > 4 else ("bb" * ln)
            lines.append(f"  {sec} label {off} {ln} {st} {hx}" if hx is not None else f"  {sec} label {off} {ln} {st}")
        for row in sites:
            sec, off, ln, st = row[0], row[1], row[2], row[3]
            hx = row[4] if len(row) > 4 else ("cc" * ln)
            lines.append(f"  {sec} site {off} {ln} {st} {hx}" if hx is not None else f"  {sec} site {off} {ln} {st}")
        for va, val, st in (relptrs or []):
            lines.append(f"  relptr {va} {val} {st}")
        for va, val, st in (ptrs or []):
            lines.append(f"  ptr {va} {val} {st}")
        for cont, key, node, val, st in (trees or []):
            lines.append(f"  tree {cont} key {key} node {node} value {val} {st}")
        if block_line:
            lines.append(block_line)
        elif not omit_no_block:
            lines.append("no block in place")
        extras = list(extra_lines or [])
        has_explicit_sum = any(ln.startswith(("sites:", "sites stock=")) for ln in extras)
        for extra in extras:
            lines.append(extra)
        if not has_explicit_sum and sites_summary_line is not None:
            if sites_summary_line == "AUTO":
                auto_stk = (
                    len(sites) + len(ptrs or []) + len(relptrs or []) + len(trees or [])
                    + (2 if "libObj.so" in library else 0)
                )
                auto_lbl = len(labels or [])
                if auto_lbl > 0:
                    lines.append(f"sites: {auto_stk} stock, 0 target; label slots: 0 runtime text, {auto_lbl} the file's")
                else:
                    lines.append(f"sites: {auto_stk} stock, 0 target")
            else:
                lines.append(sites_summary_line)
        if verdict == "READY":
            lines.append("== level 36 verdict: READY: every guard is as in the file and every site holds the stock bytes")
        elif verdict == "APPLIED":
            lines.append("== level 36 verdict: APPLIED: every site holds the design's bytes")
        else:
            lines.append(f"== level 36 verdict: {verdict}: see the lines above")
        return cls._finalize_raw_readcheck(("\n".join(lines) + "\n").encode("ascii"))

    @classmethod
    def _build_raw_l18(
        cls,
        design: str,
        *,
        guards: list[tuple],
        sites: list[tuple],
        verdict: str = "READY",
        has_data_segment: bool = False,
        extra_lines: list[str] | None = None,
        library: str = "appFw.so",
        map_start: int = 0x7F62CD6000,
        map_end: int = 0x7F67E7D000,
        map_perms: str = "r-xp",
        euid: int = 0,
        pre_lines: list[str] | None = None,
        emit_summaries: bool = True,
    ) -> bytes:
        """Synthesize a wire-accurate readcheck_result.txt for Level 18 (clean-room dummy bytes)."""
        av_rows = [r for r in guards if r[0] == "av"] + [r for r in sites if r[0] == "av"]
        lm_rows = [r for r in guards if r[0] == "lm"] + [r for r in sites if r[0] == "lm"]
        ld_rows = [r for r in guards if r[0] == "ld"] + [r for r in sites if r[0] == "ld"]
        lines = [
            "readcheck 1 level 18",
            f"euid {euid}",
            *(pre_lines or []),
            f"== level 18: the encoder-side sites of {design}, read-only",
            f"av-cam.bin at physical 0x401000000, {len(av_rows)} entries",
        ]
        for row in guards:
            tag, idx, off, ln, st = row[0], row[1], row[2], row[3], row[4]
            hx = row[5] if len(row) > 5 else ("aa" * ln)
            if tag == "av":
                lines.append(f"  av {idx} guard {off} {ln} {st} {hx}" if hx is not None else f"  av {idx} guard {off} {ln} {st}")
        for row in sites:
            tag, idx, off, ln, st = row[0], row[1], row[2], row[3], row[4]
            hx = row[5] if len(row) > 5 else ("cc" * ln)
            if tag == "av":
                lines.append(f"  av {idx} site {off} {ln} {st} {hx}" if hx is not None else f"  av {idx} site {off} {ln} {st}")
        lines.append(f"{library} mapped at 0x{map_start:x}-0x{map_end:x} {map_perms}, {len(lm_rows)} entries")
        for row in guards:
            tag, idx, off, ln, st = row[0], row[1], row[2], row[3], row[4]
            hx = row[5] if len(row) > 5 else ("aa" * ln)
            if tag == "lm":
                lines.append(f"  lm {idx} guard {off} {ln} {st} {hx}" if hx is not None else f"  lm {idx} guard {off} {ln} {st}")
        for row in sites:
            tag, idx, off, ln, st = row[0], row[1], row[2], row[3], row[4]
            hx = row[5] if len(row) > 5 else ("cc" * ln)
            if tag == "lm":
                lines.append(f"  lm {idx} site {off} {ln} {st} {hx}" if hx is not None else f"  lm {idx} site {off} {ln} {st}")
        if has_data_segment or ld_rows:
            lines.append(f"appFw.so data segment, at the load base plus the virtual address, {len(ld_rows)} entries")
            for row in guards:
                tag, idx, off, ln, st = row[0], row[1], row[2], row[3], row[4]
                hx = row[5] if len(row) > 5 else ("aa" * ln)
                if tag == "ld":
                    lines.append(f"  ld {idx} guard {off} {ln} {st} {hx}" if hx is not None else f"  ld {idx} guard {off} {ln} {st}")
            for row in sites:
                tag, idx, off, ln, st = row[0], row[1], row[2], row[3], row[4]
                hx = row[5] if len(row) > 5 else ("cc" * ln)
                if tag == "ld":
                    lines.append(f"  ld {idx} site {off} {ln} {st} {hx}" if hx is not None else f"  ld {idx} site {off} {ln} {st}")
        if emit_summaries:
            av_g = sum(1 for r in guards if r[0] == "av")
            av_s = sum(1 for r in sites if r[0] == "av")
            lm_g = sum(1 for r in guards if r[0] == "lm")
            lm_s = sum(1 for r in sites if r[0] == "lm")
            lines.append(f"av-cam.bin: guards {av_g} of {av_g} as in the file; sites: {av_s} stock, 0 target, 0 other")
            lines.append(f"{library}: guards {lm_g} of {lm_g} as in the file; sites: {lm_s} stock, 0 target, 0 other")
            if has_data_segment or ld_rows:
                ld_g = sum(1 for r in guards if r[0] == "ld")
                ld_s = sum(1 for r in sites if r[0] == "ld")
                lines.append(f"{library} data segment: guards {ld_g} of {ld_g} as in the file; sites: {ld_s} stock, 0 target, 0 other")
        for extra in (extra_lines or []):
            lines.append(extra)
        if verdict == "READY":
            lines.append("== level 18 verdict: READY: every guard is as in the file and every site holds the stock bytes")
        elif verdict == "APPLIED":
            lines.append("== level 18 verdict: APPLIED: every site holds the design's bytes")
        else:
            lines.append(f"== level 18 verdict: {verdict}: see the lines above")
        return cls._finalize_raw_readcheck(("\n".join(lines) + "\n").encode("ascii"))

    @staticmethod
    def _parse_readcheck_like_ct6(level: int, data: bytes) -> dict:
        """Clean-room replica of pinned upstream ct6_level1_run.check_result (b526851) for L18 & L36."""
        facts: dict = {"bytes": len(data), "sha256": hashlib.sha256(data).hexdigest()}
        head = re.match(rb"readcheck 1 level %d\neuid (\d+)\n" % level, data)
        done = re.search(rb"== done, bytes written before this line: (\d+)\n\Z", data)
        facts["header_ok"] = bool(head)
        facts["euid"] = int(head.group(1)) if head else None
        facts["complete"] = bool(done) and int(done.group(1)) == done.start(1)
        facts["sections"] = [
            m.group(1).decode() + " " + m.group(2).decode()
            for m in re.finditer(rb"^== (file|dir) (\S+)$", data, re.M)
        ]
        facts["problems"] = len(re.findall(rb"^!! ", data, re.M))
        if level == 18:
            h18 = re.search(rb"^== level 18: the encoder-side sites of (\S+), read-only$", data, re.M)
            part = data[h18.start() :] if h18 else b""
            verdict = re.search(rb"^== level 18 verdict: (READY|APPLIED|NOT READY): ", part, re.M)
            lines = re.findall(
                rb"^  (av|lm|ld) (\d+) (site|guard) (0x[0-9a-f]+) (\d+) (SAME|DIFFERS|STOCK|TARGET|OTHER) ([0-9a-f]*)$",
                part,
                re.M,
            )
            tally = lambda tag: {
                w.lower(): sum(1 for row in lines if row[0] == tag and row[5] == w.encode())
                for w in ("SAME", "DIFFERS", "STOCK", "TARGET", "OTHER")
            }
            where = re.search(
                rb"^(?:libmpr|appFw)\.so mapped at (0x[0-9a-f]+)-(0x[0-9a-f]+) (\S+), (\d+) entries$",
                part,
                re.M,
            )
            facts["level18"] = {
                "design": h18.group(1).decode() if h18 else None,
                "verdict": verdict.group(1).decode() if verdict else None,
                "av_cam": tally(b"av"),
                "libmpr": tally(b"lm"),
                "data_segment": tally(b"ld") if b"\nappFw.so data segment, " in part else None,
                "libmpr_mapping": (
                    {"start": where.group(1).decode(), "end": where.group(2).decode(), "permissions": where.group(3).decode()}
                    if where
                    else None
                ),
                "not_stock": [b" ".join(row).decode() for row in lines if row[5] in (b"DIFFERS", b"TARGET", b"OTHER")],
                "problems": [m.decode().strip() for m in re.findall(rb"^.*!! .*$", part, re.M)],
            }
        elif level == 36:
            h36 = re.search(
                rb"^== level (?:36|37|38): (check \(read-only\)|apply|put back) (?:the sites of )?(\S+)(?: in (.+))?$",
                data,
                re.M,
            )
            part = data[h36.start() :] if h36 else b""
            ents = re.findall(
                rb"^  (seg0|data) (site|guard) (0x[0-9a-f]+) (\d+) (SAME|DIFFERS|STOCK|TARGET|OTHER) ([0-9a-f]*)$",
                part,
                re.M,
            )
            ptrs = re.findall(rb"^  ptr (0x[0-9a-f]+) (0x[0-9a-f]+) (STOCK|TARGET \(the block\)|OTHER)$", part, re.M)
            trees = re.findall(
                rb"^  tree (0x[0-9a-f]+) key (\d+) node (0x[0-9a-f]+) value (-?\d+) (STOCK|TARGET|OTHER)$",
                part,
                re.M,
            )
            labels = re.findall(
                rb"^  (?:seg0|data) label (0x[0-9a-f]+) (\d+) (FILE|RUNTIME|OTHER) ([0-9a-f]*)$",
                part,
                re.M,
            )
            blk = re.search(
                rb"^block (?:in place|made) at (0x[0-9a-f]+)(?:, data (0x[0-9a-f]+): staged (\d+) gets (\d+) commits (\d+) last (\d+)"
                rb"(?: label (\d+) id (0x[0-9a-f]+))?)?",
                part,
                re.M,
            )
            where = re.search(rb"^(\S+) mapped at (0x[0-9a-f]+)-(0x[0-9a-f]+) (\S+)$", part, re.M)
            verdict = re.search(rb"^== level 36 verdict: (READY|APPLIED|PARTLY APPLIED|NOT READY): ", part, re.M)
            tally = lambda kind: {
                w.lower(): sum(1 for e in ents if e[1] == kind and e[4] == w.encode())
                for w in (("STOCK", "TARGET", "OTHER") if kind == b"site" else ("SAME", "DIFFERS"))
            }
            facts["level3638"] = {
                "verb": h36.group(1).decode() if h36 else None,
                "design": h36.group(2).decode() if h36 else None,
                "library": h36.group(3).decode() if (h36 and h36.group(3)) else None,
                "mapping": (
                    {"start": where.group(2).decode(), "end": where.group(3).decode(), "permissions": where.group(4).decode()}
                    if where
                    else None
                ),
                "sites": tally(b"site"),
                "guards": tally(b"guard"),
                "pointers": {
                    w: sum(1 for q in ptrs if q[2].startswith(w.upper().encode()))
                    for w in ("stock", "target", "other")
                },
                "trees": [
                    {"container": cont.decode(), "key": int(k), "node": n.decode(), "value": int(v), "state": s.decode()}
                    for cont, k, n, v, s in trees
                ],
                "labels": {
                    w.lower(): sum(1 for q in labels if q[2] == w.encode())
                    for w in ("FILE", "RUNTIME", "OTHER")
                },
                "block": ({"at": blk.group(1).decode()} if blk else None),
                "verdict": verdict.group(1).decode() if verdict else None,
                "not_stock": [b" ".join(e).decode() for e in ents if e[4] in (b"DIFFERS", b"TARGET", b"OTHER")]
                + [b" ".join(q).decode() for q in ptrs if not q[2].startswith(b"STOCK")]
                + ["label " + b" ".join(q).decode() for q in labels if q[2] != b"FILE"],
                "problems": [m.decode().strip() for m in re.findall(rb"^.*!! .*$", part, re.M)],
            }
        return facts

    def _run_simulated_putback_harness(
        self,
        *,
        pb_steps: list[tuple],
        apply_steps: list[tuple],
        pins: dict[tuple[int, str], str],
        available_libs: dict[tuple[int, str], bytes],
        readback_fn,
        expected_readback_specs: dict[tuple[int, str], dict] | None = None,
    ) -> dict:
        """Clean-room simulated put-back one-session harness exercising ss.save_bytes raw capture."""
        import apply_a7cii_suite as SUITE  # noqa: E402

        synth_probes, synth_files = _make_synthetic_probes()
        lib_path = b"/tmp/jiritsu/libJit.so"
        with tempfile.TemporaryDirectory() as tmpdir:
            tmp_path = Path(tmpdir)
            cam = _FakeCameraFS(synth_files)
            cam.getId = lambda: (0x054C, 0x0336)  # type: ignore[attr-defined]
            fresh_call_log: list[tuple[int, str, str | None]] = []
            saved_files: list[tuple[str, bytes]] = []
            sessions_seen: list[_FakeSession] = []

            class _SessionCtx:
                def __init__(self, _name: str, test: str = "CT6") -> None:
                    self._sess = _FakeSession()
                    sessions_seen.append(self._sess)

                def __enter__(self) -> _FakeSession:
                    return self._sess

                def __exit__(self, _et, _ev, _tb) -> bool:
                    return False

            fake_c = types.SimpleNamespace(
                EXPECTED_FIRMWARE="2.01",
                StopTest=_FakeStopTest,
                Session=_SessionCtx,
                print_pnp=lambda _s, _msg: None,
            )

            fake_R = types.SimpleNamespace(
                PATHS=(),
                LIB_PATH=lib_path,
                KNOWN_LIBS={"preexisting_sha": "preexisting_design"},
                CLEAR_SHA=None,
                LEVEL=0,
                DESIGN="",
                LIB_SHA256="",
                known_answer=lambda _s, _cam: None,
                read=cam.read,
            )

            def _body_run(ss, _cam, _lib) -> None:
                call_idx = len(fresh_call_log) + 1
                fresh_call_log.append((fake_R.LEVEL, fake_R.DESIGN, fake_R.CLEAR_SHA))
                ct6_payload, raw_bytes = readback_fn(fake_R.LEVEL, fake_R.DESIGN, call_idx)
                if raw_bytes is not None:
                    ss.save_bytes("readcheck_result.txt", raw_bytes)
                ss.results["ct6"] = ct6_payload

            def _service_session(_session, inner, body_fn, _first_lib) -> None:
                body_fn(inner)

            fake_R.body_run = _body_run
            fake_R.service_session = _service_session

            class _FakeAdapter:
                def __init__(self, R_mod, c_mod, soft=(), name="putback") -> None:
                    self.R, self.c, self.soft, self.name = R_mod, c_mod, set(soft), name

                def key(self, step) -> str:
                    return step[1]

                def pin(self, step) -> str:
                    return step[2]

                def prepare(self, step) -> bytes:
                    k = (step[0], step[1])
                    if k not in available_libs:
                        raise SystemExit(f"missing helper for {k}")
                    self.R.LEVEL = step[0]
                    self.R.DESIGN = step[1]
                    self.R.LIB_SHA256 = step[2]
                    return available_libs[k]

                def offline_checks(self, _step, _lib) -> None:
                    return None

            class _FakeStepSession:
                def __init__(self, parent, step_name: str) -> None:
                    self.parent = parent
                    self.step = step_name
                    self.results: dict = {}

                def say(self, text: str) -> None:
                    self.parent.say(text)

                def save_bytes(self, name: str, data: bytes) -> None:
                    saved_files.append((f"{self.step}_{name}", bytes(data)))

            def _fake_osn_body(session, _cam, plan, _libs, ad, first_clear=None) -> None:
                rec_steps = []
                last_ct6 = None
                for idx, st in enumerate(plan, 1):
                    ct6 = {"library_on_camera_after": False, "result": {"complete": True, "sha256": f"pb_res_{idx}"}}
                    last_ct6 = ct6
                    rec_steps.append({
                        "step": ad.key(st),
                        "ok": True,
                        "text": "done",
                        "ct6": ct6,
                    })
                session.results["one_session"] = {
                    "plan": [ad.key(s) for s in plan],
                    "steps": rec_steps,
                    "done": len(plan),
                    "soft_refused": [],
                    "stopped_at": None,
                }
                if last_ct6 is not None:
                    session.results["ct6"] = last_ct6

            fake_osn = types.SimpleNamespace(
                DesignAdapter=_FakeAdapter,
                StepSession=_FakeStepSession,
                libraries=lambda plan, ad: {ad.key(s): ad.prepare(s) for s in plan},
                selftest=lambda _plan, _libs, _ad: (["ok"], []),
                known_libs=lambda plan, ad: {ad.pin(s): ad.key(s) for s in plan},
                point_at=lambda _R, _lib, _sim=None: None,
                body=_fake_osn_body,
            )

            fake_OG = types.SimpleNamespace(
                PRIVATE=tmp_path,
                wait_for_drive=lambda first=True: True,
                one_session_modules=lambda: (fake_c, fake_R, fake_osn),
            )
            fake_P = types.SimpleNamespace(
                MODEL="ILCE-7CM2",
                FIRMWARE="2.01",
                PINS=dict(pins),
            )
            fake_service = types.SimpleNamespace(
                SENSER_PIDS=(0x0336,),
                libusb_devices=lambda: ([], [types.SimpleNamespace(idVendor=0x054C, idProduct=0x0336)]),
                connect=lambda _session: cam,
            )

            SUITE._save_last_applied_suite(fake_OG, "test_suite", "NTSC", apply_steps)
            manifest_path = SUITE._last_applied_suite_path(fake_OG)
            self.assertTrue(manifest_path.is_file())

            buf = io.StringIO()
            with (
                mock.patch.object(CIG, "IDENTITY_PROBES", synth_probes),
                mock.patch("time.sleep", lambda _s: None),
                mock.patch.dict(sys.modules, {"ct1_stage2_service": fake_service}),
                contextlib.redirect_stdout(buf),
            ):
                pb_done, pb_refused, pb_recovery = SUITE._run_putback_one_session(
                    pb_steps,
                    "2.01",
                    "NTSC",
                    None,
                    fake_OG,
                    fake_P,
                    applied_session_matched=True,
                    expected_readback_specs=expected_readback_specs,
                )
                rc = SUITE._finalize_putback_decision(
                    fake_OG, pb_steps, pb_done, pb_refused, pb_recovery, CIG,
                )

            self.assertEqual(fake_R.KNOWN_LIBS, {"preexisting_sha": "preexisting_design"})
            return {
                "pb_done": pb_done,
                "pb_refused": pb_refused,
                "recovery": pb_recovery,
                "rc": rc,
                "stdout": buf.getvalue(),
                "manifest_exists": manifest_path.is_file(),
                "fresh_call_log": fresh_call_log,
                "saved_files": saved_files,
                "cam_reads": list(cam.reads),
                "session_results": dict(sessions_seen[-1].results) if sessions_seen else {},
            }

    def test_putback_requires_fresh_stock_readback_for_every_applied_step(self) -> None:
        """Regression suite for Nelson's v44.0 put-back verification findings (CI clean-room safe)."""
        import apply_a7cii_suite as SUITE  # noqa: E402

        lib_path = b"/tmp/jiritsu/libJit.so"

        def _spec_l36(design: str) -> dict:
            return {
                "level": 36,
                "design": design,
                "library": "appFw.so",
                "guards": [
                    self._pin_l36_row(design, "seg0", "guard", "0x0", 16),
                    self._pin_l36_row(design, "data", "guard", "0x5a00000", 4),
                ],
                "sites": [
                    self._pin_l36_row(design, "data", "site", "0x5a00100", 4),
                    self._pin_l36_row(design, "data", "site", "0x5a00110", 4),
                    self._pin_l36_row(design, "data", "site", "0x5a00120", 4),
                ],
                "labels": [self._pin_l36_row(design, "data", "label", "0x5a00080", 4)],
                "pointers": [self._pin_l36_ptr(design, "0x5a00200", 0x7F64000000 - 0x7F62CD6000)],
                "relptrs": [],
                "trees": [["0x7602f70", 1, 0]],
                "pointer_count": 1,
                "tree_count": 1,
            }

        def _spec_l18(design: str) -> dict:
            return {
                "level": 18,
                "design": design,
                "library": "appFw.so",
                "guards": [
                    self._pin_l18_row(design, "av", 0, "guard", "0x38f760", 16),
                    self._pin_l18_row(design, "lm", 0, "guard", "0x0", 16),
                    self._pin_l18_row(design, "lm", 1, "guard", "0x2500000", 8),
                ],
                "sites": [
                    self._pin_l18_row(design, "av", 1, "site", "0x390000", 4),
                    self._pin_l18_row(design, "av", 2, "site", "0x390010", 4),
                    self._pin_l18_row(design, "lm", 2, "site", "0x1655000", 4),
                    self._pin_l18_row(design, "lm", 3, "site", "0x1655010", 4),
                    self._pin_l18_row(design, "lm", 4, "site", "0x1655020", 4),
                ],
                "section_counts": {
                    "av_cam": {"guards": 1, "sites": 2},
                    "libmpr": {"guards": 2, "sites": 3},
                    "data_segment": None,
                },
            }

        def _l36_payload(design: str, *, target_sites: int = 0) -> tuple[dict, bytes]:
            site_rows = [
                ("data", "0x05a00100", 4, "TARGET" if target_sites > 0 else "STOCK"),
                ("data", "0x05a00110", 4, "STOCK"),
                ("data", "0x05a00120", 4, "STOCK"),
            ]
            raw = self._build_raw_l36(
                design,
                guards=[("seg0", "0x00", 16, "SAME"), ("data", "0x05a00000", 4, "SAME")],
                sites=site_rows,
                labels=[("data", "0x05a00080", 4, "FILE")],
                ptrs=[("0x05a00200", "0x7f64000000", "STOCK")],
                trees=[("0x07602f70", 1, "0x6bfc00", 0, "STOCK")],
                verdict="PARTLY APPLIED" if target_sites else "READY",
            )
            facts = self._parse_readcheck_like_ct6(36, raw)
            return {"library_on_camera_after": False, "result": facts}, raw

        def _l18_payload(design: str) -> tuple[dict, bytes]:
            raw = self._build_raw_l18(
                design,
                guards=[("av", 0, "0x38f760", 16, "SAME"), ("lm", 0, "0x00", 16, "SAME"), ("lm", 1, "0x02500000", 8, "SAME")],
                sites=[
                    ("av", 1, "0x390000", 4, "STOCK"),
                    ("av", 2, "0x390010", 4, "STOCK"),
                    ("lm", 2, "0x01655000", 4, "STOCK"),
                    ("lm", 3, "0x01655010", 4, "STOCK"),
                    ("lm", 4, "0x01655020", 4, "STOCK"),
                ],
                verdict="READY",
            )
            facts = self._parse_readcheck_like_ct6(18, raw)
            return {"library_on_camera_after": False, "result": facts}, raw

        specs = {
            (36, "mock_l38_a"): _spec_l36("mock_l38_a"),
            (36, "mock_l38_b"): _spec_l36("mock_l38_b"),
            (18, "mock_l20_with_l18"): _spec_l18("mock_l20_with_l18"),
        }

        sha_l20_no18 = "1" * 64
        sha_l38_no36 = "2" * 64
        sha_l38_a = "3" * 64
        sha_l36_a = "4" * 64
        sha_l38_b = "5" * 64
        sha_l36_b = "6" * 64
        sha_l20_with18 = "7" * 64
        sha_l18_with18 = "8" * 64

        # 1. Nelson Case 1: L20 step (no L18 pin) and no L38 step -> 0 fresh calls, unverified, manifest RETAINED, exit 1
        with self.subTest(case="nelson_case1_l20_no_l18_no_l38"):
            step_l20 = (20, "mock_l20_no_l18", sha_l20_no18, "level1920", "Put back L20")
            res = self._run_simulated_putback_harness(
                pb_steps=[step_l20],
                apply_steps=[(19, "mock_l20_no_l18", sha_l20_no18, "level1920", "Apply L19")],
                pins={(20, "mock_l20_no_l18"): sha_l20_no18},
                available_libs={(20, "mock_l20_no_l18"): b"L20_BYTES"},
                readback_fn=lambda lv, des, idx: _l18_payload(des),
                expected_readback_specs=specs,
            )
            self.assertEqual(res["rc"], 1)
            self.assertEqual(res["recovery"]["fresh_stock_calls"], 0)
            self.assertEqual(len(res["fresh_call_log"]), 0)
            self.assertEqual(res["recovery"]["status"], "unverified")
            self.assertFalse(res["recovery"]["verified"])
            self.assertFalse(res["recovery"]["fresh_readback_covers_all_steps"])
            self.assertEqual(res["recovery"]["uncovered_steps"], ["L20:mock_l20_no_l18"])
            self.assertEqual(res["recovery"]["readings"], [])
            self.assertIn("recovery_verification", res["session_results"])
            self.assertEqual(res["session_results"]["recovery_verification"]["status"], "unverified")
            self.assertTrue(res["manifest_exists"])
            self.assertIn(CIG.RECOVERY_TOKEN_UNVERIFIED, res["stdout"])
            self.assertNotIn(CIG.RECOVERY_TOKEN_RESTORED, res["stdout"])

        # 2. Nelson Case 2: L38 step without matching L36 pin -> 0 fresh calls, unverified, manifest RETAINED, exit 1
        with self.subTest(case="nelson_case2_l38_without_l36_pin"):
            step_l38 = (38, "mock_l38_no_l36", sha_l38_no36, "level3638", "Put back L38")
            res = self._run_simulated_putback_harness(
                pb_steps=[step_l38],
                apply_steps=[(37, "mock_l38_no_l36", sha_l38_no36, "level3638", "Apply L37")],
                pins={(38, "mock_l38_no_l36"): sha_l38_no36},
                available_libs={(38, "mock_l38_no_l36"): b"L38_BYTES"},
                readback_fn=lambda lv, des, idx: _l36_payload(des),
                expected_readback_specs=specs,
            )
            self.assertEqual(res["rc"], 1)
            self.assertEqual(res["recovery"]["fresh_stock_calls"], 0)
            self.assertEqual(len(res["fresh_call_log"]), 0)
            self.assertEqual(res["recovery"]["status"], "unverified")
            self.assertFalse(res["recovery"]["verified"])
            self.assertFalse(res["recovery"]["fresh_readback_covers_all_steps"])
            self.assertEqual(res["recovery"]["uncovered_steps"], ["L38:mock_l38_no_l36"])
            self.assertTrue(res["manifest_exists"])
            self.assertIn(CIG.RECOVERY_TOKEN_UNVERIFIED, res["stdout"])
            self.assertNotIn(CIG.RECOVERY_TOKEN_RESTORED, res["stdout"])

        # 3. Partial coverage: 1 covered L38 + 1 uncovered L20 -> 0 fresh calls, unverified, manifest RETAINED, exit 1
        with self.subTest(case="partial_coverage_l38_plus_uncovered_l20"):
            st_a = (38, "mock_l38_a", sha_l38_a, "level3638", "Put back L38 A")
            st_b = (20, "mock_l20_no_l18", sha_l20_no18, "level1920", "Put back L20")
            res = self._run_simulated_putback_harness(
                pb_steps=[st_a, st_b],
                apply_steps=[(19, "mock_l20_no_l18", sha_l20_no18, "level1920", "A"), (37, "mock_l38_a", sha_l38_a, "level3638", "B")],
                pins={(38, "mock_l38_a"): sha_l38_a, (36, "mock_l38_a"): sha_l36_a, (20, "mock_l20_no_l18"): sha_l20_no18},
                available_libs={(38, "mock_l38_a"): b"L38A", (36, "mock_l38_a"): b"L36A", (20, "mock_l20_no_l18"): b"L20"},
                readback_fn=lambda lv, des, idx: _l36_payload(des),
                expected_readback_specs=specs,
            )
            self.assertEqual(res["rc"], 1)
            self.assertEqual(res["recovery"]["fresh_stock_calls"], 0)
            self.assertEqual(len(res["fresh_call_log"]), 0)
            self.assertEqual(res["recovery"]["covered_steps"], 1)
            self.assertEqual(res["recovery"]["total_steps"], 2)
            self.assertEqual(res["recovery"]["status"], "unverified")
            self.assertFalse(res["recovery"]["verified"])
            self.assertFalse(res["recovery"]["fresh_readback_covers_all_steps"])
            self.assertEqual(res["recovery"]["uncovered_steps"], ["L20:mock_l20_no_l18"])
            self.assertTrue(res["manifest_exists"])
            self.assertIn(CIG.RECOVERY_TOKEN_UNVERIFIED, res["stdout"])
            self.assertNotIn(CIG.RECOVERY_TOKEN_RESTORED, res["stdout"])

        # 4. Positive control: 1 covered L38 step with matching L36 pin + raw readback -> RESTORED, cleared, exit 0
        with self.subTest(case="positive_1x_l38_with_l36"):
            st_a = (38, "mock_l38_a", sha_l38_a, "level3638", "Put back L38 A")
            expected_ct6_a, _raw_a = _l36_payload("mock_l38_a")
            sha_a = expected_ct6_a["result"]["sha256"]
            res = self._run_simulated_putback_harness(
                pb_steps=[st_a],
                apply_steps=[(37, "mock_l38_a", sha_l38_a, "level3638", "Apply L37 A")],
                pins={(38, "mock_l38_a"): sha_l38_a, (36, "mock_l38_a"): sha_l36_a},
                available_libs={(38, "mock_l38_a"): b"L38A", (36, "mock_l38_a"): b"L36A"},
                readback_fn=lambda lv, des, idx: _l36_payload(des),
                expected_readback_specs=specs,
            )
            self.assertEqual(res["rc"], 0)
            self.assertEqual(res["recovery"]["fresh_stock_calls"], 2)
            self.assertEqual(res["fresh_call_log"], [(36, "mock_l38_a", "pb_res_1"), (36, "mock_l38_a", sha_a)])
            self.assertEqual(len(res["saved_files"]), 2)
            self.assertEqual(len(res["recovery"]["readings"]), 2)
            self.assertEqual(res["cam_reads"].count(lib_path), 4)
            self.assertEqual(res["cam_reads"].count(b"../../version.txt"), 4)
            self.assertEqual(res["recovery"]["status"], "restored")
            self.assertTrue(res["recovery"]["verified"])
            self.assertTrue(res["recovery"]["fresh_readback_covers_all_steps"])
            self.assertFalse(res["manifest_exists"])
            self.assertIn(CIG.RECOVERY_TOKEN_RESTORED, res["stdout"])
            self.assertNotIn(CIG.RECOVERY_TOKEN_UNVERIFIED, res["stdout"])

        # 5. Positive control: 2 covered L38 steps with matching L36 pins -> 4 fresh calls, RESTORED, cleared, exit 0
        with self.subTest(case="positive_2x_l38_with_l36"):
            st_a = (38, "mock_l38_a", sha_l38_a, "level3638", "Put back L38 A")
            st_b = (38, "mock_l38_b", sha_l38_b, "level3638", "Put back L38 B")
            sha_a = _l36_payload("mock_l38_a")[0]["result"]["sha256"]
            sha_b = _l36_payload("mock_l38_b")[0]["result"]["sha256"]
            res = self._run_simulated_putback_harness(
                pb_steps=[st_a, st_b],
                apply_steps=[(37, "mock_l38_b", sha_l38_b, "level3638", "B"), (37, "mock_l38_a", sha_l38_a, "level3638", "A")],
                pins={(38, "mock_l38_a"): sha_l38_a, (36, "mock_l38_a"): sha_l36_a, (38, "mock_l38_b"): sha_l38_b, (36, "mock_l38_b"): sha_l36_b},
                available_libs={(38, "mock_l38_a"): b"L38A", (36, "mock_l38_a"): b"L36A", (38, "mock_l38_b"): b"L38B", (36, "mock_l38_b"): b"L36B"},
                readback_fn=lambda lv, des, idx: _l36_payload(des),
                expected_readback_specs=specs,
            )
            self.assertEqual(res["rc"], 0)
            self.assertEqual(res["recovery"]["fresh_stock_calls"], 4)
            self.assertEqual(res["recovery"]["covered_steps"], 2)
            self.assertEqual(res["recovery"]["total_steps"], 2)
            self.assertEqual(
                res["fresh_call_log"],
                [
                    (36, "mock_l38_a", "pb_res_2"),
                    (36, "mock_l38_b", sha_a),
                    (36, "mock_l38_a", sha_b),
                    (36, "mock_l38_b", sha_a),
                ],
            )
            self.assertEqual(res["cam_reads"].count(lib_path), 4)
            self.assertEqual(res["recovery"]["status"], "restored")
            self.assertTrue(res["recovery"]["verified"])
            self.assertTrue(res["recovery"]["fresh_readback_covers_all_steps"])
            self.assertFalse(res["manifest_exists"])
            self.assertIn(CIG.RECOVERY_TOKEN_RESTORED, res["stdout"])

        # 6. Positive control: 1 covered L20 step with matching L18 pin -> 2 fresh calls, RESTORED, cleared, exit 0
        with self.subTest(case="positive_1x_l20_with_l18"):
            st_20 = (20, "mock_l20_with_l18", sha_l20_with18, "level1920", "Put back L20")
            sha_18 = _l18_payload("mock_l20_with_l18")[0]["result"]["sha256"]
            res = self._run_simulated_putback_harness(
                pb_steps=[st_20],
                apply_steps=[(19, "mock_l20_with_l18", sha_l20_with18, "level1920", "Apply L19")],
                pins={(20, "mock_l20_with_l18"): sha_l20_with18, (18, "mock_l20_with_l18"): sha_l18_with18},
                available_libs={(20, "mock_l20_with_l18"): b"L20", (18, "mock_l20_with_l18"): b"L18"},
                readback_fn=lambda lv, des, idx: _l18_payload(des),
                expected_readback_specs=specs,
            )
            self.assertEqual(res["rc"], 0)
            self.assertEqual(res["recovery"]["fresh_stock_calls"], 2)
            self.assertEqual(res["fresh_call_log"], [(18, "mock_l20_with_l18", "pb_res_1"), (18, "mock_l20_with_l18", sha_18)])
            self.assertEqual(res["cam_reads"].count(lib_path), 4)
            self.assertEqual(res["recovery"]["status"], "restored")
            self.assertTrue(res["recovery"]["verified"])
            self.assertTrue(res["recovery"]["fresh_readback_covers_all_steps"])
            self.assertFalse(res["manifest_exists"])
            self.assertIn(CIG.RECOVERY_TOKEN_RESTORED, res["stdout"])

        # 7. Failed second readback: pass 1 READY, pass 2 sites.target == 1 -> 2 fresh calls, unverified, manifest RETAINED, exit 1
        with self.subTest(case="failed_second_readback_sites_target_1"):
            st_a = (38, "mock_l38_a", sha_l38_a, "level3638", "Put back L38 A")
            res = self._run_simulated_putback_harness(
                pb_steps=[st_a],
                apply_steps=[(37, "mock_l38_a", sha_l38_a, "level3638", "Apply L37 A")],
                pins={(38, "mock_l38_a"): sha_l38_a, (36, "mock_l38_a"): sha_l36_a},
                available_libs={(38, "mock_l38_a"): b"L38A", (36, "mock_l38_a"): b"L36A"},
                readback_fn=lambda lv, des, idx: _l36_payload(des, target_sites=0 if idx == 1 else 1),
                expected_readback_specs=specs,
            )
            self.assertEqual(res["rc"], 1)
            self.assertEqual(res["recovery"]["fresh_stock_calls"], 2)
            self.assertEqual(res["recovery"]["status"], "unverified")
            self.assertFalse(res["recovery"]["verified"])
            self.assertEqual(len(res["recovery"]["readings"]), 2)
            self.assertTrue(res["recovery"]["readings"][0]["stock_readback_ok"])
            self.assertFalse(res["recovery"]["readings"][1]["stock_readback_ok"])
            self.assertTrue(res["manifest_exists"])
            self.assertIn(CIG.RECOVERY_TOKEN_UNVERIFIED, res["stdout"])
            self.assertNotIn(CIG.RECOVERY_TOKEN_RESTORED, res["stdout"])

        # Bonus edge checks: missing L36 helper on disk (prepare fails) & strict result validator rejections
        with self.subTest(case="prepare_failure_marks_step_uncovered"):
            st_a = (38, "mock_l38_a", sha_l38_a, "level3638", "Put back L38 A")
            res = self._run_simulated_putback_harness(
                pb_steps=[st_a],
                apply_steps=[(37, "mock_l38_a", sha_l38_a, "level3638", "Apply L37 A")],
                pins={(38, "mock_l38_a"): sha_l38_a, (36, "mock_l38_a"): sha_l36_a},
                available_libs={(38, "mock_l38_a"): b"L38A"},
                readback_fn=lambda lv, des, idx: _l36_payload(des),
                expected_readback_specs=specs,
            )
            self.assertEqual(res["rc"], 1)
            self.assertEqual(res["recovery"]["fresh_stock_calls"], 0)
            self.assertEqual(res["recovery"]["uncovered_steps"], ["L38:mock_l38_a"])
            self.assertTrue(res["manifest_exists"])
            self.assertIn(CIG.RECOVERY_TOKEN_UNVERIFIED, res["stdout"])

        with self.subTest(case="strict_readback_result_rejections"):
            chk36 = (36, "mock_l38_a", sha_l36_a, "level3638", "Fresh L36")
            chk18 = (18, "mock_l20_with_l18", sha_l18_with18, "level18", "Fresh L18")
            good36, raw36 = _l36_payload("mock_l38_a")
            good18, raw18 = _l18_payload("mock_l20_with_l18")
            spec36 = specs[(36, "mock_l38_a")]
            spec18 = specs[(18, "mock_l20_with_l18")]

            self.assertTrue(SUITE._verify_fresh_readback_result(chk36, good36, raw_result=raw36, expected_spec=spec36)[0])
            self.assertTrue(SUITE._verify_fresh_readback_result(chk18, good18, raw_result=raw18, expected_spec=spec18)[0])
            # Missing raw_result or expected_spec -> fail closed
            self.assertFalse(SUITE._verify_fresh_readback_result(chk36, good36, raw_result=None, expected_spec=spec36)[0])
            self.assertFalse(SUITE._verify_fresh_readback_result(chk36, good36, raw_result=raw36, expected_spec=None)[0])
            self.assertFalse(SUITE._verify_fresh_readback_result(chk18, good18, raw_result=None, expected_spec=spec18)[0])
            self.assertFalse(SUITE._verify_fresh_readback_result(chk18, good18, raw_result=raw18, expected_spec=None)[0])

            bad_helper = dict(good36, library_on_camera_after=True)
            self.assertFalse(SUITE._verify_fresh_readback_result(chk36, bad_helper, raw_result=raw36, expected_spec=spec36)[0])

            raw_blk = self._build_raw_l36(
                "mock_l38_a",
                guards=[("seg0", "0x00", 16, "SAME"), ("data", "0x05a00000", 4, "SAME")],
                sites=[("data", "0x05a00100", 4, "STOCK"), ("data", "0x05a00110", 4, "STOCK"), ("data", "0x05a00120", 4, "STOCK")],
                labels=[("data", "0x05a00080", 4, "FILE")],
                ptrs=[("0x05a00200", "0x7f64000000", "STOCK")],
                trees=[("0x07602f70", 1, "0x6bfc00", 0, "STOCK")],
                block_line="block in place at 0x7f70000000",
            )
            self.assertFalse(
                SUITE._verify_fresh_readback_result(
                    chk36,
                    {"library_on_camera_after": False, "result": self._parse_readcheck_like_ct6(36, raw_blk)},
                    raw_result=raw_blk,
                    expected_spec=spec36,
                )[0]
            )

            raw_tree = self._build_raw_l36(
                "mock_l38_a",
                guards=[("seg0", "0x00", 16, "SAME"), ("data", "0x05a00000", 4, "SAME")],
                sites=[("data", "0x05a00100", 4, "STOCK"), ("data", "0x05a00110", 4, "STOCK"), ("data", "0x05a00120", 4, "STOCK")],
                labels=[("data", "0x05a00080", 4, "FILE")],
                ptrs=[("0x05a00200", "0x7f64000000", "STOCK")],
                trees=[("0x07602f70", 1, "0x6bfc00", 1, "TARGET")],
            )
            self.assertFalse(
                SUITE._verify_fresh_readback_result(
                    chk36,
                    {"library_on_camera_after": False, "result": self._parse_readcheck_like_ct6(36, raw_tree)},
                    raw_result=raw_tree,
                    expected_spec=spec36,
                )[0]
            )

            raw_lbl = self._build_raw_l36(
                "mock_l38_a",
                guards=[("seg0", "0x00", 16, "SAME"), ("data", "0x05a00000", 4, "SAME")],
                sites=[("data", "0x05a00100", 4, "STOCK"), ("data", "0x05a00110", 4, "STOCK"), ("data", "0x05a00120", 4, "STOCK")],
                labels=[("data", "0x05a00080", 4, "RUNTIME")],
                ptrs=[("0x05a00200", "0x7f64000000", "STOCK")],
                trees=[("0x07602f70", 1, "0x6bfc00", 0, "STOCK")],
            )
            self.assertFalse(
                SUITE._verify_fresh_readback_result(
                    chk36,
                    {"library_on_camera_after": False, "result": self._parse_readcheck_like_ct6(36, raw_lbl)},
                    raw_result=raw_lbl,
                    expected_spec=spec36,
                )[0]
            )

            raw_l18_ds = self._build_raw_l18(
                "mock_l20_with_l18",
                guards=[("av", 0, "0x38f760", 16, "SAME"), ("lm", 0, "0x00", 16, "SAME"), ("lm", 1, "0x02500000", 8, "SAME")],
                sites=[
                    ("av", 1, "0x390000", 4, "STOCK"),
                    ("av", 2, "0x390010", 4, "STOCK"),
                    ("lm", 2, "0x01655000", 4, "STOCK"),
                    ("lm", 3, "0x01655010", 4, "STOCK"),
                    ("lm", 4, "0x01655020", 4, "STOCK"),
                    ("ld", 0, "0x05a00000", 4, "TARGET"),
                ],
                has_data_segment=True,
            )
            self.assertFalse(
                SUITE._verify_fresh_readback_result(
                    chk18,
                    {"library_on_camera_after": False, "result": self._parse_readcheck_like_ct6(18, raw_l18_ds)},
                    raw_result=raw_l18_ds,
                    expected_spec=spec18,
                )[0]
            )

    def test_putback_rejects_missing_or_mismatched_guards_across_l18_l36_two_pass(self) -> None:
        """Nelson v44.1 missing-guard regression: exact guard identities & counts required on BOTH passes for L18 & L36."""
        des_l18 = "synth_l18_guard_v1"
        des_l36 = "synth_l36_guard_v1"
        sha_20, sha_18 = "a" * 64, "b" * 64
        sha_38, sha_36 = "c" * 64, "d" * 64

        pb_steps = [
            (20, des_l18, sha_20, "level1920", "Put back synthetic L18"),
            (38, des_l36, sha_38, "level3638", "Put back synthetic L36"),
        ]
        apply_steps = [
            (19, des_l18, sha_20, "level1920", "Apply synthetic L19"),
            (37, des_l36, sha_38, "level3638", "Apply synthetic L37"),
        ]
        pins = {
            (20, des_l18): sha_20,
            (18, des_l18): sha_18,
            (38, des_l36): sha_38,
            (36, des_l36): sha_36,
        }
        available_libs = {
            (20, des_l18): b"SYNTH_L20",
            (18, des_l18): b"SYNTH_L18",
            (38, des_l36): b"SYNTH_L38",
            (36, des_l36): b"SYNTH_L36",
        }
        specs_1g = {
            (18, des_l18): {
                "level": 18,
                "design": des_l18,
                "library": "appFw.so",
                "guards": [self._pin_l18_row(des_l18, "lm", 0, "guard", "0x100", 4)],
                "sites": [self._pin_l18_row(des_l18, "lm", 1, "site", "0x200", 4)],
                "section_counts": {
                    "av_cam": {"guards": 0, "sites": 0},
                    "libmpr": {"guards": 1, "sites": 1},
                    "data_segment": None,
                },
            },
            (36, des_l36): {
                "level": 36,
                "design": des_l36,
                "library": "appFw.so",
                "guards": [self._pin_l36_row(des_l36, "seg0", "guard", "0x0", 16)],
                "sites": [self._pin_l36_row(des_l36, "data", "site", "0x5a00100", 4)],
                "labels": [],
                "pointers": [],
                "relptrs": [],
                "trees": [],
                "pointer_count": 0,
                "tree_count": 0,
            },
        }

        def _make_l18_reading(*, omit_guard: bool = False, guard_override=None) -> tuple[dict, bytes]:
            guards = [] if omit_guard else (guard_override if guard_override is not None else [("lm", 0, "0x0100", 4, "SAME")])
            raw = self._build_raw_l18(
                des_l18,
                guards=guards,
                sites=[("lm", 1, "0x0200", 4, "STOCK")],
                verdict="READY",
            )
            facts = self._parse_readcheck_like_ct6(18, raw)
            return {"library_on_camera_after": False, "result": facts}, raw

        def _make_l36_reading(*, omit_guard: bool = False, guard_override=None) -> tuple[dict, bytes]:
            guards = [] if omit_guard else (guard_override if guard_override is not None else [("seg0", "0x00", 16, "SAME")])
            raw = self._build_raw_l36(
                des_l36,
                guards=guards,
                sites=[("data", "0x05a00100", 4, "STOCK")],
                verdict="READY",
            )
            facts = self._parse_readcheck_like_ct6(36, raw)
            return {"library_on_camera_after": False, "result": facts}, raw

        # Cross-check our clean-room parser against real ct6_level1_run.check_result when local kit is present,
        # AND prove the omitted-guard payload really yields complete=True, verdict=READY, same=0, differs=0!
        omitted_l18_ct6, omitted_l18_raw = _make_l18_reading(omit_guard=True)
        omitted_l36_ct6, omitted_l36_raw = _make_l36_reading(omit_guard=True)
        self.assertTrue(omitted_l18_ct6["result"]["complete"])
        self.assertEqual(omitted_l18_ct6["result"]["level18"]["verdict"], "READY")
        self.assertEqual(omitted_l18_ct6["result"]["level18"]["libmpr"]["same"], 0)
        self.assertEqual(omitted_l18_ct6["result"]["level18"]["libmpr"]["differs"], 0)
        self.assertTrue(omitted_l36_ct6["result"]["complete"])
        self.assertEqual(omitted_l36_ct6["result"]["level3638"]["verdict"], "READY")
        self.assertEqual(omitted_l36_ct6["result"]["level3638"]["guards"], {"same": 0, "differs": 0})

        cands = [
            REPO_ROOT / "a7cii-open-gate-test/windows/tools/camera_tests/CT6_memory_read_check",
            REPO_ROOT.parent / "a7cii-open-gate-kit-v1/windows/tools/camera_tests/CT6_memory_read_check",
        ]
        ct6_dir = next((p for p in cands if (p / "ct6_level1_run.py").is_file()), None)
        if ct6_dir is not None:
            if str(ct6_dir) not in sys.path:
                sys.path.insert(0, str(ct6_dir))
            import ct6_level1_run as real_R  # type: ignore

            prev_lv = real_R.LEVEL
            try:
                real_R.LEVEL = 18
                real_f18 = real_R.check_result(omitted_l18_raw)
                self.assertEqual(real_f18["complete"], True)
                self.assertEqual(real_f18["level18"]["verdict"], "READY")
                self.assertEqual(real_f18["level18"]["libmpr"]["same"], 0)
                self.assertEqual(real_f18["level18"]["libmpr"]["differs"], 0)
                real_R.LEVEL = 36
                real_f36 = real_R.check_result(omitted_l36_raw)
                self.assertEqual(real_f36["complete"], True)
                self.assertEqual(real_f36["level3638"]["verdict"], "READY")
                self.assertEqual(real_f36["level3638"]["guards"], {"same": 0, "differs": 0})
            finally:
                real_R.LEVEL = prev_lv

        # 1. All 4 omitted-guard placements (Pass 1 L18, Pass 1 L36, Pass 2 L18, Pass 2 L36):
        #    every single placement MUST fail closed, RETAIN last_applied_suite.json, emit UNVERIFIED, exit 1!
        placements = [
            ("pass1_l18", 1),
            ("pass1_l36", 2),
            ("pass2_l18", 3),
            ("pass2_l36", 4),
        ]
        for label, target_call_idx in placements:
            with self.subTest(omitted_guard_placement=label):
                def _rb_omit(lv: int, _des: str, call_idx: int, _omit_at=target_call_idx):
                    omit = call_idx == _omit_at
                    return _make_l18_reading(omit_guard=omit) if lv == 18 else _make_l36_reading(omit_guard=omit)

                res = self._run_simulated_putback_harness(
                    pb_steps=pb_steps,
                    apply_steps=apply_steps,
                    pins=pins,
                    available_libs=available_libs,
                    readback_fn=_rb_omit,
                    expected_readback_specs=specs_1g,
                )
                self.assertEqual(res["rc"], 1)
                self.assertEqual(res["recovery"]["status"], "unverified")
                self.assertFalse(res["recovery"]["verified"])
                self.assertEqual(res["recovery"]["fresh_stock_calls"], target_call_idx)
                self.assertTrue(res["manifest_exists"], f"manifest MUST be retained when guard omitted at {label}")
                self.assertIn(CIG.RECOVERY_TOKEN_UNVERIFIED, res["stdout"])
                self.assertNotIn(CIG.RECOVERY_TOKEN_RESTORED, res["stdout"])
                self.assertIn("guard", res["recovery"]["reason"].lower())

        # 2. All 4 complete controls (each matching placement with the guard row intact) -> RESTORED, cleared, exit 0!
        for label, _target_call_idx in placements:
            with self.subTest(complete_control=label):
                res = self._run_simulated_putback_harness(
                    pb_steps=pb_steps,
                    apply_steps=apply_steps,
                    pins=pins,
                    available_libs=available_libs,
                    readback_fn=lambda lv, _des, _idx: _make_l18_reading() if lv == 18 else _make_l36_reading(),
                    expected_readback_specs=specs_1g,
                )
                self.assertEqual(res["rc"], 0)
                self.assertEqual(res["recovery"]["status"], "restored")
                self.assertTrue(res["recovery"]["verified"])
                self.assertEqual(res["recovery"]["fresh_stock_calls"], 4)
                self.assertFalse(res["manifest_exists"])
                self.assertIn(CIG.RECOVERY_TOKEN_RESTORED, res["stdout"])
                self.assertNotIn(CIG.RECOVERY_TOKEN_UNVERIFIED, res["stdout"])

        # 3. Substituted/wrong guard identity (wrong offset, wrong section/tag, wrong length, wrong idx; STILL SAME & count==1!)
        subst_cases = [
            ("l18_wrong_offset", 18, [("lm", 0, "0x0104", 4, "SAME")]),
            ("l18_wrong_section_tag", 18, [("av", 0, "0x0100", 4, "SAME")]),
            ("l18_wrong_length", 18, [("lm", 0, "0x0100", 8, "SAME")]),
            ("l18_wrong_index", 18, [("lm", 9, "0x0100", 4, "SAME")]),
            ("l36_wrong_offset", 36, [("seg0", "0x04", 16, "SAME")]),
            ("l36_wrong_section", 36, [("data", "0x00", 16, "SAME")]),
            ("l36_wrong_length", 36, [("seg0", "0x00", 8, "SAME")]),
        ]
        for label, bad_lv, bad_guards in subst_cases:
            with self.subTest(substituted_guard=label):
                def _rb_subst(lv: int, _des: str, _idx: int, _bad_lv=bad_lv, _bg=bad_guards):
                    if lv == 18:
                        return _make_l18_reading(guard_override=_bg if _bad_lv == 18 else None)
                    return _make_l36_reading(guard_override=_bg if _bad_lv == 36 else None)

                res = self._run_simulated_putback_harness(
                    pb_steps=pb_steps,
                    apply_steps=apply_steps,
                    pins=pins,
                    available_libs=available_libs,
                    readback_fn=_rb_subst,
                    expected_readback_specs=specs_1g,
                )
                self.assertEqual(res["rc"], 1)
                self.assertEqual(res["recovery"]["status"], "unverified")
                self.assertFalse(res["recovery"]["verified"])
                self.assertTrue(res["manifest_exists"])
                self.assertIn(CIG.RECOVERY_TOKEN_UNVERIFIED, res["stdout"])
                self.assertNotIn(CIG.RECOVERY_TOKEN_RESTORED, res["stdout"])

        # 4. Duplicate guard row masking a missing second guard (2 identical rows of guard A while guard B is missing -> same==2, differs==0!)
        specs_2g = {
            (18, des_l18): {
                "level": 18,
                "design": des_l18,
                "library": "appFw.so",
                "guards": [
                    self._pin_l18_row(des_l18, "lm", 0, "guard", "0x100", 4),
                    self._pin_l18_row(des_l18, "lm", 1, "guard", "0x108", 4),
                ],
                "sites": [self._pin_l18_row(des_l18, "lm", 2, "site", "0x200", 4)],
                "section_counts": {
                    "av_cam": {"guards": 0, "sites": 0},
                    "libmpr": {"guards": 2, "sites": 1},
                    "data_segment": None,
                },
            },
            (36, des_l36): {
                "level": 36,
                "design": des_l36,
                "library": "appFw.so",
                "guards": [
                    self._pin_l36_row(des_l36, "seg0", "guard", "0x0", 16),
                    self._pin_l36_row(des_l36, "data", "guard", "0x5a00000", 4),
                ],
                "sites": [self._pin_l36_row(des_l36, "data", "site", "0x5a00100", 4)],
                "labels": [],
                "pointers": [],
                "relptrs": [],
                "trees": [],
                "pointer_count": 0,
                "tree_count": 0,
            },
        }
        for bad_lv in (18, 36):
            with self.subTest(duplicate_guard_masking_missing=f"L{bad_lv}"):
                def _rb_dup(lv: int, _des: str, _idx: int, _bad_lv=bad_lv):
                    if lv == 18:
                        g = [("lm", 0, "0x0100", 4, "SAME"), ("lm", 0, "0x0100", 4, "SAME")] if _bad_lv == 18 else [
                            ("lm", 0, "0x0100", 4, "SAME"),
                            ("lm", 1, "0x0108", 4, "SAME"),
                        ]
                        raw = self._build_raw_l18(des_l18, guards=g, sites=[("lm", 2, "0x0200", 4, "STOCK")])
                        facts = self._parse_readcheck_like_ct6(18, raw)
                        if _bad_lv == 18:
                            self.assertEqual(facts["level18"]["libmpr"]["same"], 2)
                            self.assertEqual(facts["level18"]["libmpr"]["differs"], 0)
                        return {"library_on_camera_after": False, "result": facts}, raw
                    g36 = [("seg0", "0x00", 16, "SAME"), ("seg0", "0x00", 16, "SAME")] if _bad_lv == 36 else [
                        ("seg0", "0x00", 16, "SAME"),
                        ("data", "0x05a00000", 4, "SAME"),
                    ]
                    raw36 = self._build_raw_l36(des_l36, guards=g36, sites=[("data", "0x05a00100", 4, "STOCK")])
                    facts36 = self._parse_readcheck_like_ct6(36, raw36)
                    if _bad_lv == 36:
                        self.assertEqual(facts36["level3638"]["guards"], {"same": 2, "differs": 0})
                    return {"library_on_camera_after": False, "result": facts36}, raw36

                res = self._run_simulated_putback_harness(
                    pb_steps=pb_steps,
                    apply_steps=apply_steps,
                    pins=pins,
                    available_libs=available_libs,
                    readback_fn=_rb_dup,
                    expected_readback_specs=specs_2g,
                )
                self.assertEqual(res["rc"], 1)
                self.assertEqual(res["recovery"]["status"], "unverified")
                self.assertFalse(res["recovery"]["verified"])
                self.assertTrue(res["manifest_exists"])
                self.assertIn("duplicate guard", res["recovery"]["reason"].lower())
                self.assertIn(CIG.RECOVERY_TOKEN_UNVERIFIED, res["stdout"])
                self.assertNotIn(CIG.RECOVERY_TOKEN_RESTORED, res["stdout"])

        # 5. Missing raw readback text -> fail closed (unverified, manifest RETAINED, exit 1)
        with self.subTest(case="missing_raw_readback_bytes_fails_closed"):
            def _rb_no_raw(lv: int, _des: str, _idx: int):
                ct6, _raw = _make_l18_reading() if lv == 18 else _make_l36_reading()
                return ct6, None

            res = self._run_simulated_putback_harness(
                pb_steps=pb_steps,
                apply_steps=apply_steps,
                pins=pins,
                available_libs=available_libs,
                readback_fn=_rb_no_raw,
                expected_readback_specs=specs_1g,
            )
            self.assertEqual(res["rc"], 1)
            self.assertEqual(res["recovery"]["status"], "unverified")
            self.assertFalse(res["recovery"]["verified"])
            self.assertTrue(res["manifest_exists"])
            self.assertIn("missing raw readcheck_result.txt", res["recovery"]["reason"].lower())
            self.assertIn(CIG.RECOVERY_TOKEN_UNVERIFIED, res["stdout"])
            self.assertNotIn(CIG.RECOVERY_TOKEN_RESTORED, res["stdout"])

        # 6. Missing design spec in expected_readback_specs -> marks step uncovered, 0 fresh calls, manifest RETAINED
        for missing_key, expected_uncovered in (
            ((18, des_l18), f"L20:{des_l18}"),
            ((36, des_l36), f"L38:{des_l36}"),
        ):
            with self.subTest(missing_spec=missing_key):
                partial_specs = {k: v for k, v in specs_1g.items() if k != missing_key}
                res = self._run_simulated_putback_harness(
                    pb_steps=pb_steps,
                    apply_steps=apply_steps,
                    pins=pins,
                    available_libs=available_libs,
                    readback_fn=lambda lv, _des, _idx: _make_l18_reading() if lv == 18 else _make_l36_reading(),
                    expected_readback_specs=partial_specs,
                )
                self.assertEqual(res["rc"], 1)
                self.assertEqual(res["recovery"]["fresh_stock_calls"], 0)
                self.assertEqual(res["recovery"]["status"], "unverified")
                self.assertFalse(res["recovery"]["verified"])
                self.assertEqual(res["recovery"]["uncovered_steps"], [expected_uncovered])
                self.assertTrue(res["manifest_exists"])
                self.assertIn(CIG.RECOVERY_TOKEN_UNVERIFIED, res["stdout"])
                self.assertNotIn(CIG.RECOVERY_TOKEN_RESTORED, res["stdout"])

    def test_readback_expectations_manifest_is_clean_room_and_matches_headers(self) -> None:
        """Verify tools/readback_expectations.json covers 100% of pins, holds zero Sony bytes, and matches local headers."""
        import apply_a7cii_suite as SUITE  # noqa: E402

        manifest_path = CIG.DEFAULT_READBACK_EXPECTATIONS_PATH
        self.assertTrue(manifest_path.is_file(), f"missing {manifest_path}")
        raw_text = manifest_path.read_text(encoding="utf-8")
        # Clean-room token audit: no firmware byte fields or hex payload blobs
        for forbidden in ('"stock"', '"changed"', '"pb_block"', '"old_target"', '"new_off"', '"payload"', '"bytes"'):
            self.assertNotIn(forbidden, raw_text)
        raw_obj = json.loads(raw_text)
        self.assertIsInstance(raw_obj, dict)

        specs = CIG.load_readback_expectations(manifest_path)
        self.assertEqual(len(specs), len(raw_obj))

        # 100% coverage of every L18 and L36 pin in apply_a7cii_suite.CUSTOM_PINS
        for (lv, des) in SUITE.CUSTOM_PINS:
            if lv in (18, 36):
                self.assertIn((lv, des), specs, f"missing readback expectation for L{lv}:{des}")

        # Validate every entry strictly for structural clean-room schema, uniqueness & 64-hex SHA-256 digests
        self.assertEqual(len(specs), 81, f"expected 81 designs (73 L36 + 8 L18), got {len(specs)}")
        base_36_keys = {"level", "design", "library", "guards", "sites", "labels", "pointers", "relptrs", "trees", "pointer_count", "tree_count"}
        opt_36_keys = {"libobj_hooks", "libobj_guards"}
        allowed_18_keys = {"level", "design", "library", "guards", "sites", "section_counts"}
        for (lv, des), spec in specs.items():
            if lv == 36:
                self.assertTrue(base_36_keys.issubset(spec.keys()), f"missing required keys in L36:{des}")
                self.assertTrue(set(spec.keys()).issubset(base_36_keys | opt_36_keys), f"unexpected keys in L36:{des}")
                self.assertGreater(len(spec["guards"]), 0, f"L36:{des} has zero guards")
                seen_g = set()
                for sec, off_s, ln, dig in spec["guards"]:
                    self.assertIn(sec, ("seg0", "data"))
                    self.assertRegex(off_s, r"^0x[0-9a-f]+$")
                    self.assertTrue(1 <= int(ln) <= 16)
                    self.assertRegex(dig, r"^[0-9a-f]{64}$", f"invalid guard digest in L36:{des}")
                    seen_g.add((sec, int(off_s, 16), int(ln)))
                self.assertEqual(len(seen_g), len(spec["guards"]))
                for sec, off_s, ln, dig in spec["sites"] + spec["labels"]:
                    self.assertIn(sec, ("seg0", "data"))
                    self.assertRegex(off_s, r"^0x[0-9a-f]+$")
                    self.assertTrue(1 <= int(ln) <= 16)
                    self.assertRegex(dig, r"^[0-9a-f]{64}$", f"invalid site/label digest in L36:{des}")
                self.assertIsInstance(spec["library"], str)
                self.assertTrue(spec["library"].startswith("appFw.so"))
                self.assertEqual(len(spec["pointers"]), int(spec["pointer_count"]))
                seen_p = set()
                for va, dig in spec["pointers"]:
                    self.assertRegex(va, r"^0x[0-9a-f]+$")
                    self.assertRegex(dig, r"^[0-9a-f]{64}$", f"invalid pointer digest in L36:{des}")
                    seen_p.add(int(va, 16))
                self.assertEqual(len(seen_p), len(spec["pointers"]))
                for va, dig in spec.get("relptrs", []):
                    self.assertRegex(va, r"^0x[0-9a-f]+$")
                    self.assertRegex(dig, r"^[0-9a-f]{64}$", f"invalid relptr digest in L36:{des}")
                if "libObj.so" in spec["library"]:
                    lh = spec.get("libobj_hooks")
                    self.assertIsInstance(lh, dict)
                    self.assertEqual(set(lh.keys()), {"is_dirty", "preswap"})
                    self.assertRegex(lh["is_dirty"], r"^[0-9a-f]{64}$")
                    self.assertRegex(lh["preswap"], r"^[0-9a-f]{64}$")
                    lg = spec.get("libobj_guards")
                    self.assertIsInstance(lg, list)
                    self.assertEqual(len(lg), 5)
                    for gnm, goff, gln, gdig in lg:
                        self.assertIn(gnm, CIG.LIBOBJ_GUARD_NAMES)
                        self.assertRegex(goff, r"^0x[0-9a-f]+$")
                        self.assertTrue(1 <= int(gln) <= 64)
                        self.assertRegex(gdig, r"^[0-9a-f]{64}$")
                self.assertEqual(len(spec["trees"]), int(spec["tree_count"]))
                for cont, key, old_val in spec["trees"]:
                    self.assertRegex(cont, r"^0x[0-9a-f]+$")
                    self.assertIsInstance(key, int)
                    self.assertIsInstance(old_val, int)
            else:
                self.assertEqual(lv, 18)
                self.assertEqual(set(spec.keys()), allowed_18_keys, f"unexpected keys in L18:{des}")
                self.assertGreater(len(spec["guards"]), 0, f"L18:{des} has zero guards")
                seen_g18 = set()
                for tag, idx, off_s, ln, dig in spec["guards"]:
                    self.assertIn(tag, ("av", "lm", "ld"))
                    self.assertGreaterEqual(int(idx), 0)
                    self.assertRegex(off_s, r"^0x[0-9a-f]+$")
                    self.assertTrue(1 <= int(ln) <= 16)
                    self.assertRegex(dig, r"^[0-9a-f]{64}$", f"invalid guard digest in L18:{des}")
                    seen_g18.add((tag, int(idx), int(off_s, 16), int(ln)))
                self.assertEqual(len(seen_g18), len(spec["guards"]))
                for tag, idx, off_s, ln, dig in spec["sites"]:
                    self.assertIn(tag, ("av", "lm", "ld"))
                    self.assertGreaterEqual(int(idx), 0)
                    self.assertRegex(off_s, r"^0x[0-9a-f]+$")
                    self.assertTrue(1 <= int(ln) <= 16)
                    self.assertRegex(dig, r"^[0-9a-f]{64}$", f"invalid site digest in L18:{des}")
                sc = spec["section_counts"]
                self.assertEqual(set(sc.keys()), {"av_cam", "libmpr", "data_segment"})

        # When local upstream CT6 kit is present, cross-check 100% of headers (all 69/69 digests + synthetic raw reports!)
        # AND real camera_private midi_fiz result (positive + tampered byte rejection).
        cands = [
            REPO_ROOT / "a7cii-open-gate-test/windows/tools/camera_tests/CT6_memory_read_check",
            REPO_ROOT.parent / "a7cii-open-gate-kit-v1/windows/tools/camera_tests/CT6_memory_read_check",
        ]
        ct6_dir = next((p for p in cands if (p / "helper_pp").is_dir() and (p / "helper").is_dir()), None)
        if ct6_dir is None:
            return

        def _strip_comments(s: str) -> str:
            return re.sub(r"//[^\n]*", "", re.sub(r"/\*.*?\*/", "", s, flags=re.S))

        def _brace_body(text: str, pat: str) -> str | None:
            m = re.search(pat, text)
            if not m:
                return None
            i = text.find("{", m.end() - 1)
            depth = 0
            for j in range(i, len(text)):
                if text[j] == "{":
                    depth += 1
                elif text[j] == "}":
                    depth -= 1
                    if depth == 0:
                        return text[i + 1 : j]
            return None

        def _parse_entries(body: str | None) -> list[str]:
            if not body:
                return []
            out: list[str] = []
            depth = 0
            start = None
            for idx, ch in enumerate(body):
                if ch == "{":
                    if depth == 0:
                        start = idx + 1
                    depth += 1
                elif ch == "}":
                    depth -= 1
                    if depth == 0 and start is not None:
                        ent = body[start:idx].strip()
                        if ent:
                            out.append(ent)
                        start = None
            return out

        def _parse_c_int(tok: str) -> int:
            t = re.sub(r"^\s*\([^)]+\)\s*", "", tok.strip()).rstrip("uUlL")
            v = int(t, 0)
            if "(int)" in tok and v >= 0x80000000:
                v -= 0x100000000
            return v

        def _parse_sites_full(body: str | None) -> list[tuple[int, int, int, str]]:
            out: list[tuple[int, int, int, str]] = []
            for ent in _parse_entries(body):
                m = re.match(
                    r"\s*(0x[0-9a-fA-F]+|\d+)[uUlL]*\s*,\s*(0x[0-9a-fA-F]+|\d+)[uUlL]*\s*,\s*(0x[0-9a-fA-F]+|\d+)[uUlL]*\s*,\s*\{([^}]*)\}",
                    ent,
                )
                self.assertIsNotNone(m)
                off_i, ln_i, kind_i = int(m.group(1), 0), int(m.group(2), 0), int(m.group(3), 0)
                raw_vals = [_parse_c_int(x) for x in m.group(4).split(",") if x.strip()]
                out.append((off_i, ln_i, kind_i, bytes(raw_vals[:ln_i]).hex()))
            return out

        def _parse_quads(body: str | None) -> list[tuple[int, int, int, int]]:
            return [tuple(_parse_c_int(x) for x in ent.split(",") if x.strip()) for ent in _parse_entries(body)]

        def _get_def(text: str, name: str) -> int | None:
            m = re.search(rf"#define\s+{name}\s+(0x[0-9a-fA-F]+|\d+)", text)
            return int(m.group(1), 0) if m else None

        def _c_hex_u64(v: int) -> str:
            """Replicate C pb_x() / mp_putx() minimal even-digit 0x formatting."""
            be = v.to_bytes(8, "big")
            k = 0
            while k < 7 and be[k] == 0:
                k += 1
            return "0x" + be[k:].hex()

        rand_app_lo = 0x7F71234000
        rand_app_hi = rand_app_lo + 0x51A7000
        rand_obj_lo = 0x7F82345000
        rand_obj_hi = rand_obj_lo + 0x25B000
        rand_ops_ptr = 0x7F81001000

        verified_69 = 0
        for (lv, des), spec in specs.items():
            if lv == 36:
                hdr = ct6_dir / "helper_pp" / f"expected_pb_{des}.h"
                if not hdr.is_file():
                    hdr = ct6_dir / "helper" / f"expected_pb_{des}.h"
                self.assertTrue(hdr.is_file(), f"missing header {hdr}")
                txt = _strip_comments(hdr.read_text(encoding="utf-8", errors="replace"))
                n_s0 = _get_def(txt, "PB_N_S0")
                n_ds = _get_def(txt, "PB_N_DS")
                n_ptr = _get_def(txt, "PB_N_PTR") or 0
                n_tree = _get_def(txt, "PB_N_TREE") or 0
                s0 = _parse_sites_full(_brace_body(txt, r"struct\s+pb_site\s+pb_s0\s*\[[^\]]*\]\s*=\s*\{"))[:n_s0]
                ds = _parse_sites_full(_brace_body(txt, r"struct\s+pb_site\s+pb_ds\s*\[[^\]]*\]\s*=\s*\{"))[:n_ds]
                ptrs_q = _parse_quads(_brace_body(txt, r"struct\s+pb_ptr\s+pb_ptr\s*\[[^\]]*\]\s*=\s*\{"))[:n_ptr]
                trees_q = _parse_quads(_brace_body(txt, r"struct\s+pb_treev\s+pb_trees\s*\[[^\]]*\]\s*=\s*\{"))[:n_tree]

                exp_g = [[sec, f"0x{o:x}", l, CIG.compute_l36_row_digest(des, sec, "guard", o, l, hx)] for sec, arr in (("seg0", s0), ("data", ds)) for o, l, k, hx in arr if k == 0]
                exp_s = [[sec, f"0x{o:x}", l, CIG.compute_l36_row_digest(des, sec, "site", o, l, hx)] for sec, arr in (("seg0", s0), ("data", ds)) for o, l, k, hx in arr if k == 1]
                exp_l = [[sec, f"0x{o:x}", l, CIG.compute_l36_row_digest(des, sec, "label", o, l, hx)] for sec, arr in (("seg0", s0), ("data", ds)) for o, l, k, hx in arr if k == 2]
                exp_p = [[f"0x{va:x}", CIG.compute_l36_ptr_digest(des, va, old_t, kind="ptr")] for va, _fo, old_t, _no in ptrs_q]
                self.assertEqual(spec["guards"], exp_g, f"L36 guards/digest mismatch for {des}")
                self.assertEqual(spec["sites"], exp_s, f"L36 sites/digest mismatch for {des}")
                self.assertEqual(spec["labels"], exp_l, f"L36 labels/digest mismatch for {des}")
                self.assertEqual(spec["pointers"], exp_p, f"L36 pointers/digest mismatch for {des}")
                self.assertEqual(spec["pointer_count"], len(ptrs_q), f"L36 ptr_count mismatch for {des}")
                self.assertEqual(spec["tree_count"], len(trees_q), f"L36 tree_count mismatch for {des}")

                # Synthesize wire-accurate L36 report matching real C pb_x/puthex formatting and randomized ASLR base!
                syn_guards = [(sec, _c_hex_u64(o), l, "SAME", hx) for sec, arr in (("seg0", s0), ("data", ds)) for o, l, k, hx in arr if k == 0]
                syn_sites = [(sec, _c_hex_u64(o), l, "STOCK", hx) for sec, arr in (("seg0", s0), ("data", ds)) for o, l, k, hx in arr if k == 1]
                syn_labels = [(sec, _c_hex_u64(o), l, "FILE", hx) for sec, arr in (("seg0", s0), ("data", ds)) for o, l, k, hx in arr if k == 2]
                syn_ptrs = [(_c_hex_u64(va), _c_hex_u64((rand_app_lo + old_t) if old_t else 0), "STOCK") for va, _fo, old_t, _no in ptrs_q]
                syn_trees = [(_c_hex_u64(va), k_i, "0x6bfc00", old_v, "STOCK") for va, k_i, old_v, _nv in trees_q]
                # CMP-C1: Scan ALL L36 headers for clab_rel_ptrs (not just cinema_lab_label_c2_v1!)
                rp_body = _brace_body(txt, r"struct\s+clab_rel_ptr\s+clab_rel_ptrs\s*\[[^\]]*\]\s*=\s*\{")
                rps_q = _parse_quads(rp_body) if rp_body is not None else []
                n_rp_def = _get_def(txt, "CLAB_N_RELPTR") or _get_def(txt, "PB_N_RELPTR")
                if n_rp_def is not None:
                    rps_q = rps_q[:n_rp_def]
                exp_rp = [[f"0x{va:x}", CIG.compute_l36_ptr_digest(des, va, old_r, kind="relptr")] for va, _fo, old_r, _nr in rps_q]
                self.assertEqual(spec["relptrs"], exp_rp, f"L36 relptrs/digest mismatch for {des}")
                syn_relptrs = [(_c_hex_u64(va), _c_hex_u64((rand_app_lo + old_r) if old_r else 0), "STOCK") for va, _fo, old_r, _nr in rps_q]
                syn_extra: list[str] = []
                if "libObj.so" in spec["library"]:
                    def _parse_u32_hex(arr_nm: str, cnt: int) -> str:
                        m_u = re.search(rf"static\s+const\s+u32\s+{arr_nm}\[{cnt}\]\s*=\s*\{{([^}}]+)\}};", txt)
                        self.assertIsNotNone(m_u, f"missing {arr_nm} in {hdr}")
                        ws = [int(x.strip().rstrip("uU"), 16) for x in m_u.group(1).split(",") if x.strip()]
                        self.assertEqual(len(ws), cnt)
                        return b"".join(struct.pack("<I", w) for w in ws).hex()

                    lg_defs = [
                        ("is_dirty", 0x159C28, 24, _parse_u32_hex("PB_G_IS_DIRTY", 6)),
                        ("preswap", 0x159D80, 24, _parse_u32_hex("PB_G_PRESWAP", 6)),
                        ("gperm", 0x1074C8, 32, _parse_u32_hex("PB_G_GPERM", 8)),
                        ("gfxeng", 0x173A50, 16, _parse_u32_hex("PB_G_GFXENG_INST", 4)),
                        ("drain_wgt", 0x173D6C, 32, _parse_u32_hex("PB_G_DRAIN_WGT", 8)),
                    ]
                    exp_lg = [[nm, f"0x{off:x}", ln, CIG.compute_l36_libobj_guard_digest(des, nm, off, ln, hx)] for nm, off, ln, hx in lg_defs]
                    self.assertEqual(spec.get("libobj_guards"), exp_lg, f"L36 libobj_guards digest mismatch for {des}")
                    syn_extra = [
                        f"libObj.so mapped at 0x{rand_obj_lo:x}-0x{rand_obj_hi:x} r-xp",
                        "libsencore.so mapped at 0x7f83000000-0x7f83040000 r-xp",
                        *[f"  libObj guard {nm} {_c_hex_u64(off)} {ln} SAME {hx}" for nm, off, ln, hx in lg_defs],
                        f"  libObj guards SAME, ops_ptr={_c_hex_u64(rand_ops_ptr)}",
                        f"  libObj ops[+0x20] is_dirty {_c_hex_u64(rand_ops_ptr + 0x20)} {_c_hex_u64(rand_obj_lo + 0x159C28)} STOCK",
                        f"  libObj ops[+0xc8] preswap  {_c_hex_u64(rand_ops_ptr + 0xC8)} {_c_hex_u64(rand_obj_lo + 0x159D80)} STOCK",
                    ]
                syn_raw = self._build_raw_l36(
                    des,
                    guards=syn_guards,
                    sites=syn_sites,
                    labels=syn_labels,
                    ptrs=syn_ptrs,
                    relptrs=syn_relptrs,
                    trees=syn_trees,
                    library=spec["library"],
                    map_start=rand_app_lo,
                    map_end=rand_app_hi,
                    extra_lines=syn_extra,
                )
                ok_syn, msg_syn = CIG.verify_raw_readback_guards_and_sites(
                    36, des, syn_raw, self._parse_readcheck_like_ct6(36, syn_raw), spec
                )
                self.assertTrue(ok_syn, f"69-design L36 self-consistency failed for {des}: {msg_syn}")
                verified_69 += 1
            else:
                hdr = ct6_dir / "helper_pp" / f"expected_mp_{des}.h"
                if not hdr.is_file():
                    hdr = ct6_dir / "helper" / f"expected_mp_{des}.h"
                self.assertTrue(hdr.is_file(), f"missing header {hdr}")
                txt = _strip_comments(hdr.read_text(encoding="utf-8", errors="replace"))
                av = _parse_sites_full(_brace_body(txt, r"struct\s+mp_site\s+mp_av\s*\[[^\]]*\]\s*=\s*\{"))
                lm = _parse_sites_full(_brace_body(txt, r"struct\s+mp_site\s+mp_lm\s*\[[^\]]*\]\s*=\s*\{"))
                ld = _parse_sites_full(_brace_body(txt, r"struct\s+mp_site\s+mp_ld\s*\[[^\]]*\]\s*=\s*\{")) if re.search(r"struct\s+mp_site\s+mp_ld\s*\[", txt) else []
                exp_g = (
                    [["av", i, f"0x{o:x}", l, CIG.compute_l18_row_digest(des, "av", i, "guard", o, l, hx)] for i, (o, l, k, hx) in enumerate(av) if k == 0]
                    + [["lm", i, f"0x{o:x}", l, CIG.compute_l18_row_digest(des, "lm", i, "guard", o, l, hx)] for i, (o, l, k, hx) in enumerate(lm) if k == 0]
                    + [["ld", i, f"0x{o:x}", l, CIG.compute_l18_row_digest(des, "ld", i, "guard", o, l, hx)] for i, (o, l, k, hx) in enumerate(ld) if k == 0]
                )
                exp_s = (
                    [["av", i, f"0x{o:x}", l, CIG.compute_l18_row_digest(des, "av", i, "site", o, l, hx)] for i, (o, l, k, hx) in enumerate(av) if k == 1]
                    + [["lm", i, f"0x{o:x}", l, CIG.compute_l18_row_digest(des, "lm", i, "site", o, l, hx)] for i, (o, l, k, hx) in enumerate(lm) if k == 1]
                    + [["ld", i, f"0x{o:x}", l, CIG.compute_l18_row_digest(des, "ld", i, "site", o, l, hx)] for i, (o, l, k, hx) in enumerate(ld) if k == 1]
                )
                self.assertEqual(spec["guards"], exp_g, f"L18 guards/digest mismatch for {des}")
                self.assertEqual(spec["sites"], exp_s, f"L18 sites/digest mismatch for {des}")

                syn_g18 = (
                    [("av", i, _c_hex_u64(o), l, "SAME", hx) for i, (o, l, k, hx) in enumerate(av) if k == 0]
                    + [("lm", i, _c_hex_u64(o), l, "SAME", hx) for i, (o, l, k, hx) in enumerate(lm) if k == 0]
                    + [("ld", i, _c_hex_u64(o), l, "SAME", hx) for i, (o, l, k, hx) in enumerate(ld) if k == 0]
                )
                syn_s18 = (
                    [("av", i, _c_hex_u64(o), l, "STOCK", hx) for i, (o, l, k, hx) in enumerate(av) if k == 1]
                    + [("lm", i, _c_hex_u64(o), l, "STOCK", hx) for i, (o, l, k, hx) in enumerate(lm) if k == 1]
                    + [("ld", i, _c_hex_u64(o), l, "STOCK", hx) for i, (o, l, k, hx) in enumerate(ld) if k == 1]
                )
                syn_raw18 = self._build_raw_l18(
                    des,
                    guards=syn_g18,
                    sites=syn_s18,
                    has_data_segment=bool(ld),
                    library=spec["library"],
                    map_start=rand_app_lo,
                    map_end=rand_app_hi,
                )
                ok_syn18, msg_syn18 = CIG.verify_raw_readback_guards_and_sites(
                    18, des, syn_raw18, self._parse_readcheck_like_ct6(18, syn_raw18), spec
                )
                self.assertTrue(ok_syn18, f"72-design L18 self-consistency failed for {des}: {msg_syn18}")
                verified_69 += 1

        self.assertEqual(verified_69, 81)

        # Real saved L36 midi_fiz_c2_v1 result cross-check (if present locally)
        real_midi = ct6_dir.parents[2] / "camera_private" / "CT6_20261226T182712Z_level36_run_midi_fiz_c2_v1" / "readcheck_result.txt"
        if real_midi.is_file():
            raw_midi = real_midi.read_bytes()
            facts_midi = self._parse_readcheck_like_ct6(36, raw_midi)
            ok_real, msg_real = CIG.verify_raw_readback_guards_and_sites(
                36, "midi_fiz_c2_v1", raw_midi, facts_midi, specs[(36, "midi_fiz_c2_v1")]
            )
            self.assertTrue(ok_real, msg_real)
            # Removing one guard line from the real file MUST fail closed!
            trimmed = b"".join(
                ln for ln in raw_midi.splitlines(keepends=True)
                if not ln.startswith(b"  data guard 0x059a1d50 ") and not ln.startswith(b"== done, bytes written")
            )
            tampered = self._finalize_raw_readcheck(trimmed)
            facts_t = self._parse_readcheck_like_ct6(36, tampered)
            self.assertTrue(facts_t["complete"])
            self.assertEqual(facts_t["level3638"]["guards"]["differs"], 0)
            ok_t, _msg_t = CIG.verify_raw_readback_guards_and_sites(
                36, "midi_fiz_c2_v1", tampered, facts_t, specs[(36, "midi_fiz_c2_v1")]
            )
            self.assertFalse(ok_t)
            # Mutating 1 byte of a real SAME guard or STOCK site or STOCK ptr while keeping labels intact MUST fail closed!
            body_orig = raw_midi.split(b"== done, bytes written", 1)[0]
            for label, row_pat in (
                ("real_guard_byte_flip", rb"(^  data guard 0x05a3c51c 4 SAME )([0-9a-f]{8})$"),
                ("real_site_byte_flip", rb"(^  data site 0x05a3c4f6 2 STOCK )([0-9a-f]{4})$"),
                ("real_ptr_val_flip", rb"(^  ptr 0x05a3c510 0x)([0-9a-f]+)( STOCK)$"),
            ):
                with self.subTest(real_midi_tamper=label):
                    def _flip_last_hex(m: re.Match[bytes]) -> bytes:
                        hx = m.group(2)
                        last = b"1" if hx[-1:] == b"0" else b"0"
                        tail = m.group(3) if m.lastindex and m.lastindex >= 3 else b""
                        return m.group(1) + hx[:-1] + last + tail

                    body_mut, n_sub = re.subn(row_pat, _flip_last_hex, body_orig, count=1, flags=re.M)
                    self.assertEqual(n_sub, 1)
                    mut_raw = self._finalize_raw_readcheck(body_mut)
                    mut_facts = self._parse_readcheck_like_ct6(36, mut_raw)
                    self.assertEqual(mut_facts["level3638"]["verdict"], "READY")
                    ok_m, msg_m = CIG.verify_raw_readback_guards_and_sites(
                        36, "midi_fiz_c2_v1", mut_raw, mut_facts, specs[(36, "midi_fiz_c2_v1")]
                    )
                    self.assertFalse(ok_m)
                    self.assertIn("digest mismatch", msg_m)

    def test_nelson_v44_2_observed_byte_tamper_and_missing_digest_regressions(self) -> None:
        """Regression suite for Nelson's v44.2 safety report: all 8 spoofed-byte cases (00->01 SAME / 00->02 STOCK)
        across L18+L36 pass 1 & pass 2, missing reference digests, synthetic value_sha256/expected_hex pins,
        and label/ptr/relptr/libObj tamper checks."""
        des_l18 = "nelson_l18_v1"
        des_l36 = "nelson_l36_v1"
        sha_20, sha_18 = "1" * 64, "2" * 64
        sha_38, sha_36 = "3" * 64, "4" * 64

        pb_steps = [
            (20, des_l18, sha_20, "level1920", "Put back L18"),
            (38, des_l36, sha_38, "level3638", "Put back L36"),
        ]
        apply_steps = [
            (19, des_l18, sha_20, "level1920", "Apply L19"),
            (37, des_l36, sha_38, "level3638", "Apply L37"),
        ]
        pins = {
            (20, des_l18): sha_20,
            (18, des_l18): sha_18,
            (38, des_l36): sha_38,
            (36, des_l36): sha_36,
        }
        available_libs = {
            (20, des_l18): b"NELSON_L20",
            (18, des_l18): b"NELSON_L18",
            (38, des_l36): b"NELSON_L38",
            (36, des_l36): b"NELSON_L36",
        }

        specs_stock00 = {
            (18, des_l18): {
                "level": 18,
                "design": des_l18,
                "library": "appFw.so",
                "guards": [self._pin_l18_row(des_l18, "lm", 0, "guard", "0x100", 1, "00")],
                "sites": [self._pin_l18_row(des_l18, "lm", 1, "site", "0x200", 1, "00")],
                "section_counts": {
                    "av_cam": {"guards": 0, "sites": 0},
                    "libmpr": {"guards": 1, "sites": 1},
                    "data_segment": None,
                },
            },
            (36, des_l36): {
                "level": 36,
                "design": des_l36,
                "library": "appFw.so",
                "guards": [self._pin_l36_row(des_l36, "seg0", "guard", "0x100", 1, "00")],
                "sites": [self._pin_l36_row(des_l36, "data", "site", "0x5a00100", 1, "00")],
                "labels": [],
                "pointers": [],
                "relptrs": [],
                "trees": [],
                "pointer_count": 0,
                "tree_count": 0,
            },
        }

        def _make_l18(guard_hex: str | None = "00", site_hex: str | None = "00") -> tuple[dict, bytes]:
            raw = self._build_raw_l18(
                des_l18,
                guards=[("lm", 0, "0x0100", 1, "SAME", guard_hex)],
                sites=[("lm", 1, "0x0200", 1, "STOCK", site_hex)],
                verdict="READY",
            )
            facts = self._parse_readcheck_like_ct6(18, raw)
            return {"library_on_camera_after": False, "result": facts}, raw

        def _make_l36(guard_hex: str | None = "00", site_hex: str | None = "00") -> tuple[dict, bytes]:
            raw = self._build_raw_l36(
                des_l36,
                guards=[("seg0", "0x0100", 1, "SAME", guard_hex)],
                sites=[("data", "0x05a00100", 1, "STOCK", site_hex)],
                verdict="READY",
            )
            facts = self._parse_readcheck_like_ct6(36, raw)
            return {"library_on_camera_after": False, "result": facts}, raw

        # 1. Clean 2-pass control: both passes report exact pinned stock 00 -> PASS, RESTORED, manifest cleared!
        with self.subTest(case="clean_control_both_passes_00"):
            ct6_18, raw_18 = _make_l18("00", "00")
            ct6_36, raw_36 = _make_l36("00", "00")
            self.assertTrue(CIG.verify_raw_readback_guards_and_sites(18, des_l18, raw_18, ct6_18["result"], specs_stock00[(18, des_l18)])[0])
            self.assertTrue(CIG.verify_raw_readback_guards_and_sites(36, des_l36, raw_36, ct6_36["result"], specs_stock00[(36, des_l36)])[0])
            res_ok = self._run_simulated_putback_harness(
                pb_steps=pb_steps,
                apply_steps=apply_steps,
                pins=pins,
                available_libs=available_libs,
                readback_fn=lambda lv, _des, _idx: _make_l18() if lv == 18 else _make_l36(),
                expected_readback_specs=specs_stock00,
            )
            self.assertEqual(res_ok["rc"], 0)
            self.assertEqual(res_ok["recovery"]["status"], "restored")
            self.assertTrue(res_ok["recovery"]["verified"])
            self.assertEqual(res_ok["recovery"]["fresh_stock_calls"], 4)
            self.assertFalse(res_ok["manifest_exists"])
            self.assertIn(CIG.RECOVERY_TOKEN_RESTORED, res_ok["stdout"])
            self.assertNotIn(CIG.RECOVERY_TOKEN_UNVERIFIED, res_ok["stdout"])

        # 2. ALL 8 of Nelson's exact byte-tamper cases (4 guard 00->01 SAME + 4 site 00->02 STOCK across L18/L36 p1/p2):
        #    BOTH direct verify_raw_readback_guards_and_sites() AND full two-pass _run_putback_one_session MUST fail closed!
        nelson_8_cases = [
            ("guard_l18_pass1_00_to_01_SAME", 1, 18, "01", "00", "guard"),
            ("guard_l36_pass1_00_to_01_SAME", 2, 36, "01", "00", "guard"),
            ("guard_l18_pass2_00_to_01_SAME", 3, 18, "01", "00", "guard"),
            ("guard_l36_pass2_00_to_01_SAME", 4, 36, "01", "00", "guard"),
            ("site_l18_pass1_00_to_02_STOCK", 1, 18, "00", "02", "site"),
            ("site_l36_pass1_00_to_02_STOCK", 2, 36, "00", "02", "site"),
            ("site_l18_pass2_00_to_02_STOCK", 3, 18, "00", "02", "site"),
            ("site_l36_pass2_00_to_02_STOCK", 4, 36, "00", "02", "site"),
        ]
        for label, bad_call_idx, bad_lv, g_hex, s_hex, kind_word in nelson_8_cases:
            with self.subTest(nelson_case=label):
                # 2a. Direct comparator check (confirming upstream parser is fooled into READY/0 differs/0 other!)
                bad_ct6, bad_raw = _make_l18(g_hex, s_hex) if bad_lv == 18 else _make_l36(g_hex, s_hex)
                bad_des = des_l18 if bad_lv == 18 else des_l36
                if bad_lv == 18:
                    self.assertEqual(bad_ct6["result"]["level18"]["verdict"], "READY")
                    self.assertEqual(bad_ct6["result"]["level18"]["libmpr"]["differs"], 0)
                    self.assertEqual(bad_ct6["result"]["level18"]["libmpr"]["other"], 0)
                else:
                    self.assertEqual(bad_ct6["result"]["level3638"]["verdict"], "READY")
                    self.assertEqual(bad_ct6["result"]["level3638"]["guards"]["differs"], 0)
                    self.assertEqual(bad_ct6["result"]["level3638"]["sites"]["other"], 0)
                ok_dir, msg_dir = CIG.verify_raw_readback_guards_and_sites(
                    bad_lv, bad_des, bad_raw, bad_ct6["result"], specs_stock00[(bad_lv, bad_des)]
                )
                self.assertFalse(ok_dir, f"Direct comparator must reject {label}")
                self.assertIn("digest mismatch", msg_dir)
                self.assertIn(kind_word, msg_dir)

                # 2b. Full two-pass put-back harness: MUST retain last_applied_suite.json and mark RECOVERY_UNVERIFIED!
                def _rb_tamper(lv: int, _des: str, call_idx: int, _bad_at=bad_call_idx, _gh=g_hex, _sh=s_hex):
                    if call_idx == _bad_at:
                        return _make_l18(_gh, _sh) if lv == 18 else _make_l36(_gh, _sh)
                    return _make_l18("00", "00") if lv == 18 else _make_l36("00", "00")

                res = self._run_simulated_putback_harness(
                    pb_steps=pb_steps,
                    apply_steps=apply_steps,
                    pins=pins,
                    available_libs=available_libs,
                    readback_fn=_rb_tamper,
                    expected_readback_specs=specs_stock00,
                )
                self.assertEqual(res["rc"], 1)
                self.assertEqual(res["recovery"]["status"], "unverified")
                self.assertFalse(res["recovery"]["verified"])
                self.assertEqual(res["recovery"]["fresh_stock_calls"], bad_call_idx)
                self.assertTrue(res["manifest_exists"], f"last_applied_suite.json MUST be retained for {label}")
                self.assertIn(CIG.RECOVERY_TOKEN_UNVERIFIED, res["stdout"])
                self.assertNotIn(CIG.RECOVERY_TOKEN_RESTORED, res["stdout"])
                self.assertIn("digest mismatch", res["recovery"]["reason"])

        # 3. Missing / empty / malformed reference digests -> fail closed & retain manifest!
        missing_digest_specs = [
            ("l18_guard_no_digest_4tuple", 18, dict(specs_stock00[(18, des_l18)], guards=[["lm", 0, "0x100", 1]])),
            ("l18_guard_empty_digest", 18, dict(specs_stock00[(18, des_l18)], guards=[["lm", 0, "0x100", 1, ""]])),
            ("l18_site_none_digest", 18, dict(specs_stock00[(18, des_l18)], sites=[["lm", 1, "0x200", 1, None]])),
            ("l36_guard_no_digest_3tuple", 36, dict(specs_stock00[(36, des_l36)], guards=[["seg0", "0x100", 1]])),
            ("l36_guard_short_digest", 36, dict(specs_stock00[(36, des_l36)], guards=[["seg0", "0x100", 1, "a" * 63]])),
            ("l36_site_empty_digest", 36, dict(specs_stock00[(36, des_l36)], sites=[["data", "0x5a00100", 1, ""]])),
            ("l36_dict_without_pin_keys", 36, dict(specs_stock00[(36, des_l36)], guards=[{"sec": "seg0", "off": "0x100", "len": 1}])),
            ("l18_dict_without_pin_keys", 18, dict(specs_stock00[(18, des_l18)], sites=[{"tag": "lm", "idx": 1, "off": "0x200", "len": 1}])),
        ]
        for label, bad_lv, bad_spec in missing_digest_specs:
            with self.subTest(missing_digest=label):
                test_specs = dict(specs_stock00)
                test_specs[(bad_lv, des_l18 if bad_lv == 18 else des_l36)] = bad_spec
                res = self._run_simulated_putback_harness(
                    pb_steps=pb_steps,
                    apply_steps=apply_steps,
                    pins=pins,
                    available_libs=available_libs,
                    readback_fn=lambda lv, _des, _idx: _make_l18("00", "00") if lv == 18 else _make_l36("00", "00"),
                    expected_readback_specs=test_specs,
                )
                self.assertEqual(res["rc"], 1)
                self.assertEqual(res["recovery"]["status"], "unverified")
                self.assertFalse(res["recovery"]["verified"])
                self.assertTrue(res["manifest_exists"], f"manifest MUST be retained on {label}")
                self.assertIn(CIG.RECOVERY_TOKEN_UNVERIFIED, res["stdout"])
                self.assertNotIn(CIG.RECOVERY_TOKEN_RESTORED, res["stdout"])
                self.assertIn("reference digest", res["recovery"]["reason"].lower())

        # 4. Missing observed hex bytes on guard or site row -> fail closed!
        for label, lv, gh, sh in (
            ("l18_guard_missing_hex", 18, None, "00"),
            ("l18_site_empty_hex", 18, "00", ""),
            ("l36_guard_missing_hex", 36, None, "00"),
            ("l36_site_empty_hex", 36, "00", ""),
        ):
            with self.subTest(missing_hex=label):
                c_p, r_b = _make_l18(gh, sh) if lv == 18 else _make_l36(gh, sh)
                d_n = des_l18 if lv == 18 else des_l36
                ok_m, _msg_m = CIG.verify_raw_readback_guards_and_sites(lv, d_n, r_b, c_p["result"], specs_stock00[(lv, d_n)])
                self.assertFalse(ok_m, f"Must fail closed on {label}")

        # 5. Synthetic dict pins supporting value_sha256 (raw bytes SHA-256) and expected_hex:
        sha_00 = hashlib.sha256(b"\x00").hexdigest()
        for pin_mode, pin_dict in (
            ("value_sha256", {"value_sha256": sha_00}),
            ("expected_hex", {"expected_hex": "00"}),
        ):
            with self.subTest(synthetic_pin_mode=pin_mode):
                syn_specs = {
                    (18, des_l18): {
                        "level": 18,
                        "design": des_l18,
                        "library": "appFw.so",
                        "guards": [{"tag": "lm", "idx": 0, "off": "0x100", "len": 1, **pin_dict}],
                        "sites": [{"tag": "lm", "idx": 1, "off": "0x200", "len": 1, **pin_dict}],
                        "section_counts": {"av_cam": {"guards": 0, "sites": 0}, "libmpr": {"guards": 1, "sites": 1}, "data_segment": None},
                    },
                    (36, des_l36): {
                        "level": 36,
                        "design": des_l36,
                        "library": "appFw.so",
                        "guards": [{"sec": "seg0", "off": "0x100", "len": 1, **pin_dict}],
                        "sites": [{"sec": "data", "off": "0x5a00100", "len": 1, **pin_dict}],
                        "labels": [],
                        "pointers": [],
                        "relptrs": [],
                        "trees": [],
                        "pointer_count": 0,
                        "tree_count": 0,
                    },
                }
                c18_ok, r18_ok = _make_l18("00", "00")
                c36_ok, r36_ok = _make_l36("00", "00")
                self.assertTrue(CIG.verify_raw_readback_guards_and_sites(18, des_l18, r18_ok, c18_ok["result"], syn_specs[(18, des_l18)])[0])
                self.assertTrue(CIG.verify_raw_readback_guards_and_sites(36, des_l36, r36_ok, c36_ok["result"], syn_specs[(36, des_l36)])[0])
                c18_bad, r18_bad = _make_l18("01", "00")
                c36_bad, r36_bad = _make_l36("00", "02")
                self.assertFalse(CIG.verify_raw_readback_guards_and_sites(18, des_l18, r18_bad, c18_bad["result"], syn_specs[(18, des_l18)])[0])
                self.assertFalse(CIG.verify_raw_readback_guards_and_sites(36, des_l36, r36_bad, c36_bad["result"], syn_specs[(36, des_l36)])[0])

        # 6. Label / ASLR-relocated ptr / NULL ptr / relptr / libObj tamper rejections + randomized ASLR pass!
        rand_lo, rand_hi = 0x7FA1230000, 0x7FA63D7000
        rand_obj_lo, rand_obj_hi = 0x7FB4560000, 0x7FB47BB000
        spec_rich = {
            "level": 36,
            "design": "scope_osd_c2_v1",
            "library": "appFw.so + libObj.so",
            "guards": [self._pin_l36_row("scope_osd_c2_v1", "seg0", "guard", "0x0", 4, "01020304")],
            "sites": [self._pin_l36_row("scope_osd_c2_v1", "data", "site", "0x5a00100", 1, "00")],
            "labels": [self._pin_l36_row("scope_osd_c2_v1", "data", "label", "0x5a00080", 4, "11223344")],
            "pointers": [
                self._pin_l36_ptr("scope_osd_c2_v1", "0x5a00200", 0x132A000),
                self._pin_l36_ptr("scope_osd_c2_v1", "0x5a00208", 0),
            ],
            "relptrs": [self._pin_l36_ptr("scope_osd_c2_v1", "0x5a00300", 0x200040, kind="relptr")],
            "libobj_hooks": self._pin_libobj_hooks("scope_osd_c2_v1"),
            "libobj_guards": self._pin_libobj_guards("scope_osd_c2_v1"),
            "trees": [],
            "pointer_count": 2,
            "tree_count": 0,
        }
        good_libobj = [
            f"libObj.so mapped at 0x{rand_obj_lo:x}-0x{rand_obj_hi:x} r-xp",
            "libsencore.so mapped at 0x7fb5000000-0x7fb5040000 r-xp",
            *self._synth_libobj_guard_lines(),
            "  libObj guards SAME, ops_ptr=0x7fb0000000",
            f"  libObj ops[+0x20] is_dirty 0x7fb0000020 0x{rand_obj_lo + 0x159C28:x} STOCK",
            f"  libObj ops[+0xc8] preswap  0x7fb00000c8 0x{rand_obj_lo + 0x159D80:x} STOCK",
        ]
        raw_rich_ok = self._build_raw_l36(
            "scope_osd_c2_v1",
            guards=[("seg0", "0x00", 4, "SAME", "01020304")],
            sites=[("data", "0x05a00100", 1, "STOCK", "00")],
            labels=[("data", "0x05a00080", 4, "FILE", "11223344")],
            ptrs=[("0x05a00200", f"0x{rand_lo + 0x132A000:x}", "STOCK"), ("0x05a00208", "0x00", "STOCK")],
            relptrs=[("0x05a00300", f"0x{rand_lo + 0x200040:x}", "STOCK")],
            library="appFw.so + libObj.so",
            map_start=rand_lo,
            map_end=rand_hi,
            extra_lines=good_libobj,
        )
        ok_r, msg_r = CIG.verify_raw_readback_guards_and_sites(
            36, "scope_osd_c2_v1", raw_rich_ok, self._parse_readcheck_like_ct6(36, raw_rich_ok), spec_rich
        )
        self.assertTrue(ok_r, msg_r)

        tamper_variants = [
            ("label_hex_tamper", dict(labels=[("data", "0x05a00080", 4, "FILE", "11223345")])),
            ("ptr_rel_shifted", dict(ptrs=[("0x05a00200", f"0x{rand_lo + 0x132A004:x}", "STOCK"), ("0x05a00208", "0x00", "STOCK")])),
            ("null_ptr_nonzero", dict(ptrs=[("0x05a00200", f"0x{rand_lo + 0x132A000:x}", "STOCK"), ("0x05a00208", "0x04", "STOCK")])),
            ("null_ptr_equals_base", dict(ptrs=[("0x05a00200", f"0x{rand_lo + 0x132A000:x}", "STOCK"), ("0x05a00208", f"0x{rand_lo:x}", "STOCK")])),
            ("relptr_shifted", dict(relptrs=[("0x05a00300", f"0x{rand_lo + 0x200044:x}", "STOCK")])),
            ("libobj_dirty_target_shifted", dict(extra_lines=[*good_libobj[:-2], f"  libObj ops[+0x20] is_dirty 0x7fb0000020 0x{rand_obj_lo + 0x159C2C:x} STOCK", good_libobj[-1]])),
            ("libobj_preswap_slot_wrong", dict(extra_lines=[*good_libobj[:-1], f"  libObj ops[+0xc8] preswap  0x7fb00000cc 0x{rand_obj_lo + 0x159D80:x} STOCK"])),
        ]
        for label, overrides in tamper_variants:
            with self.subTest(rich_tamper=label):
                kw = dict(
                    guards=[("seg0", "0x00", 4, "SAME", "01020304")],
                    sites=[("data", "0x05a00100", 1, "STOCK", "00")],
                    labels=[("data", "0x05a00080", 4, "FILE", "11223344")],
                    ptrs=[("0x05a00200", f"0x{rand_lo + 0x132A000:x}", "STOCK"), ("0x05a00208", "0x00", "STOCK")],
                    relptrs=[("0x05a00300", f"0x{rand_lo + 0x200040:x}", "STOCK")],
                    library="appFw.so + libObj.so",
                    map_start=rand_lo,
                    map_end=rand_hi,
                    extra_lines=good_libobj,
                )
                kw.update(overrides)
                raw_bad = self._build_raw_l36("scope_osd_c2_v1", **kw)
                ok_b, _msg_b = CIG.verify_raw_readback_guards_and_sites(
                    36, "scope_osd_c2_v1", raw_bad, self._parse_readcheck_like_ct6(36, raw_bad), spec_rich
                )
                self.assertFalse(ok_b, f"Must reject {label}")

        # Missing libobj_hooks or bare pointer string without digest -> fail closed!
        spec_no_libobj = dict(spec_rich)
        spec_no_libobj.pop("libobj_hooks")
        self.assertFalse(CIG.verify_raw_readback_guards_and_sites(36, "scope_osd_c2_v1", raw_rich_ok, self._parse_readcheck_like_ct6(36, raw_rich_ok), spec_no_libobj)[0])
        spec_bare_ptr = dict(spec_rich, pointers=["0x5a00200", "0x5a00208"])
        self.assertFalse(CIG.verify_raw_readback_guards_and_sites(36, "scope_osd_c2_v1", raw_rich_ok, self._parse_readcheck_like_ct6(36, raw_rich_ok), spec_bare_ptr)[0])


    def test_redteam_p0_raw_readback_hardening_presection_identities_and_headers(self) -> None:
        """Red-team P0 #1/#2/#3: pre-section !! lines, ptr/tree identities, euid/header/library/mapping/smuggled headers."""
        des36 = "rt_l36_v1"
        des18 = "rt_l18_v1"
        spec36 = {
            "level": 36,
            "design": des36,
            "library": "appFw.so",
            "guards": [self._pin_l36_row(des36, "seg0", "guard", "0x0", 16)],
            "sites": [self._pin_l36_row(des36, "data", "site", "0x5a00100", 4)],
            "labels": [],
            "pointers": [self._pin_l36_ptr(des36, "0x5a00200", 0x7F64000000 - 0x7F62CD6000)],
            "relptrs": [],
            "trees": [["0x7602f70", 42, 100]],
            "pointer_count": 1,
            "tree_count": 1,
        }
        spec18 = {
            "level": 18,
            "design": des18,
            "library": "appFw.so",
            "guards": [self._pin_l18_row(des18, "lm", 0, "guard", "0x100", 4)],
            "sites": [self._pin_l18_row(des18, "lm", 1, "site", "0x200", 4)],
            "section_counts": {
                "av_cam": {"guards": 0, "sites": 0},
                "libmpr": {"guards": 1, "sites": 1},
                "data_segment": None,
            },
        }

        good36_raw = self._build_raw_l36(
            des36,
            guards=[("seg0", "0x00", 16, "SAME")],
            sites=[("data", "0x05a00100", 4, "STOCK")],
            ptrs=[("0x05a00200", "0x7f64000000", "STOCK")],
            trees=[("0x07602f70", 42, "0x6bfc00", 100, "STOCK")],
        )
        good36_facts = self._parse_readcheck_like_ct6(36, good36_raw)
        ok36, msg36 = CIG.verify_raw_readback_guards_and_sites(36, des36, good36_raw, good36_facts, spec36)
        self.assertTrue(ok36, msg36)

        good18_raw = self._build_raw_l18(
            des18,
            guards=[("lm", 0, "0x0100", 4, "SAME")],
            sites=[("lm", 1, "0x0200", 4, "STOCK")],
        )
        good18_facts = self._parse_readcheck_like_ct6(18, good18_raw)
        ok18, msg18 = CIG.verify_raw_readback_guards_and_sites(18, des18, good18_raw, good18_facts, spec18)
        self.assertTrue(ok18, msg18)

        # P0 #1: Pre-section !! line outside benign /proc|/sys copy_file -> REJECTED!
        bad_pre36 = self._build_raw_l36(
            des36,
            guards=[("seg0", "0x00", 16, "SAME")],
            sites=[("data", "0x05a00100", 4, "STOCK")],
            ptrs=[("0x05a00200", "0x7f64000000", "STOCK")],
            trees=[("0x07602f70", 42, "0x6bfc00", 100, "STOCK")],
            pre_lines=["!! unexpected level1 fault"],
        )
        self.assertFalse(
            CIG.verify_raw_readback_guards_and_sites(36, des36, bad_pre36, self._parse_readcheck_like_ct6(36, bad_pre36), spec36)[0]
        )
        bad_pre18 = self._build_raw_l18(
            des18,
            guards=[("lm", 0, "0x0100", 4, "SAME")],
            sites=[("lm", 1, "0x0200", 4, "STOCK")],
            pre_lines=["!! read failed -21"],  # outside == file /proc/... -> rejected!
        )
        self.assertFalse(
            CIG.verify_raw_readback_guards_and_sites(18, des18, bad_pre18, self._parse_readcheck_like_ct6(18, bad_pre18), spec18)[0]
        )
        # Forged parsed problems != 0 -> REJECTED!
        forged_prob = dict(good36_facts, problems=1)
        self.assertFalse(CIG.verify_raw_readback_guards_and_sites(36, des36, good36_raw, forged_prob, spec36)[0])
        # Genuine real-camera level1() /proc/driver/pcie/* -21 EISDIR -> ACCEPTED when count matches!
        real_pcie_l18 = self._build_raw_l18(
            des18,
            guards=[("lm", 0, "0x0100", 4, "SAME")],
            sites=[("lm", 1, "0x0200", 4, "STOCK")],
            pre_lines=["== dir /proc/driver/pcie", "entries 1", "== file /proc/driver/pcie/0", "", "!! read failed -21", "", "== end 0 bytes"],
        )
        f_pcie = self._parse_readcheck_like_ct6(18, real_pcie_l18)
        self.assertEqual(f_pcie["problems"], 1)
        ok_pcie, msg_pcie = CIG.verify_raw_readback_guards_and_sites(18, des18, real_pcie_l18, f_pcie, spec18)
        self.assertTrue(ok_pcie, msg_pcie)

        # P0 #2: Fabricated/substituted L36 pointer VA or tree container/key/stock_value (still STOCK & same count!) -> REJECTED!
        for label, bad_ptrs, bad_trees in (
            ("wrong_ptr_va", [("0x00000001", "0x7f64000000", "STOCK")], [("0x07602f70", 42, "0x6bfc00", 100, "STOCK")]),
            ("wrong_tree_container", [("0x05a00200", "0x7f64000000", "STOCK")], [("0x07602f74", 42, "0x6bfc00", 100, "STOCK")]),
            ("wrong_tree_key", [("0x05a00200", "0x7f64000000", "STOCK")], [("0x07602f70", 43, "0x6bfc00", 100, "STOCK")]),
            ("wrong_tree_value", [("0x05a00200", "0x7f64000000", "STOCK")], [("0x07602f70", 42, "0x6bfc00", 101, "STOCK")]),
        ):
            with self.subTest(p0_2=label):
                raw_bad = self._build_raw_l36(
                    des36,
                    guards=[("seg0", "0x00", 16, "SAME")],
                    sites=[("data", "0x05a00100", 4, "STOCK")],
                    ptrs=bad_ptrs,
                    trees=bad_trees,
                )
                self.assertFalse(
                    CIG.verify_raw_readback_guards_and_sites(36, des36, raw_bad, self._parse_readcheck_like_ct6(36, raw_bad), spec36)[0]
                )

        # P0 #3: header_ok=None, euid!=0, missing sha256, wrong verb, wrong library, non-r-xp mapping, smuggled level 37/38 or 19/20
        self.assertFalse(CIG.verify_raw_readback_guards_and_sites(36, des36, good36_raw, dict(good36_facts, header_ok=None), spec36)[0])
        self.assertFalse(CIG.verify_raw_readback_guards_and_sites(36, des36, good36_raw, dict(good36_facts, sha256=None), spec36)[0])
        bad_euid_raw = self._build_raw_l36(
            des36,
            guards=[("seg0", "0x00", 16, "SAME")],
            sites=[("data", "0x05a00100", 4, "STOCK")],
            ptrs=[("0x05a00200", "0x7f64000000", "STOCK")],
            trees=[("0x07602f70", 42, "0x6bfc00", 100, "STOCK")],
            euid=1000,
        )
        self.assertFalse(
            CIG.verify_raw_readback_guards_and_sites(36, des36, bad_euid_raw, self._parse_readcheck_like_ct6(36, bad_euid_raw), spec36)[0]
        )
        bad_lib_raw = self._build_raw_l36(
            des36,
            guards=[("seg0", "0x00", 16, "SAME")],
            sites=[("data", "0x05a00100", 4, "STOCK")],
            ptrs=[("0x05a00200", "0x7f64000000", "STOCK")],
            trees=[("0x07602f70", 42, "0x6bfc00", 100, "STOCK")],
            library="libOther.so",
        )
        self.assertFalse(
            CIG.verify_raw_readback_guards_and_sites(36, des36, bad_lib_raw, self._parse_readcheck_like_ct6(36, bad_lib_raw), spec36)[0]
        )
        bad_perm_raw = self._build_raw_l36(
            des36,
            guards=[("seg0", "0x00", 16, "SAME")],
            sites=[("data", "0x05a00100", 4, "STOCK")],
            ptrs=[("0x05a00200", "0x7f64000000", "STOCK")],
            trees=[("0x07602f70", 42, "0x6bfc00", 100, "STOCK")],
            map_perms="r--p",
        )
        self.assertFalse(
            CIG.verify_raw_readback_guards_and_sites(36, des36, bad_perm_raw, self._parse_readcheck_like_ct6(36, bad_perm_raw), spec36)[0]
        )
        smuggled_37_raw = self._build_raw_l36(
            des36,
            guards=[("seg0", "0x00", 16, "SAME")],
            sites=[("data", "0x05a00100", 4, "STOCK")],
            ptrs=[("0x05a00200", "0x7f64000000", "STOCK")],
            trees=[("0x07602f70", 42, "0x6bfc00", 100, "STOCK")],
            pre_lines=[f"== level 37: apply the sites of {des36} in appFw.so"],
        )
        self.assertFalse(
            CIG.verify_raw_readback_guards_and_sites(36, des36, smuggled_37_raw, self._parse_readcheck_like_ct6(36, smuggled_37_raw), spec36)[0]
        )
        smuggled_19_raw = self._build_raw_l18(
            des18,
            guards=[("lm", 0, "0x0100", 4, "SAME")],
            sites=[("lm", 1, "0x0200", 4, "STOCK")],
            pre_lines=[f"== level 19: apply the main-processor sites of {des18}"],
        )
        self.assertFalse(
            CIG.verify_raw_readback_guards_and_sites(18, des18, smuggled_19_raw, self._parse_readcheck_like_ct6(18, smuggled_19_raw), spec18)[0]
        )
        bad_l18_perm = self._build_raw_l18(
            des18,
            guards=[("lm", 0, "0x0100", 4, "SAME")],
            sites=[("lm", 1, "0x0200", 4, "STOCK")],
            map_perms="rw-p",
        )
        self.assertFalse(
            CIG.verify_raw_readback_guards_and_sites(18, des18, bad_l18_perm, self._parse_readcheck_like_ct6(18, bad_l18_perm), spec18)[0]
        )

        # Positive control: scope_osd_c2_v1 dual-library header ("appFw.so + libObj.so") with r-xp mapping + libObj guards & both STOCK hooks
        spec_scope = {
            "level": 36,
            "design": "scope_osd_c2_v1",
            "library": "appFw.so + libObj.so",
            "guards": [self._pin_l36_row("scope_osd_c2_v1", "seg0", "guard", "0x0", 16)],
            "sites": [self._pin_l36_row("scope_osd_c2_v1", "data", "site", "0x5a00100", 4)],
            "labels": [],
            "pointers": [self._pin_l36_ptr("scope_osd_c2_v1", "0x5a00200", 0x7F64000000 - 0x7F62CD6000)],
            "relptrs": [],
            "libobj_hooks": self._pin_libobj_hooks("scope_osd_c2_v1"),
            "libobj_guards": self._pin_libobj_guards("scope_osd_c2_v1"),
            "trees": [["0x7602f70", 42, 100]],
            "pointer_count": 1,
            "tree_count": 1,
        }
        scope_libobj_ok = [
            "libObj.so mapped at 0x7f61000000-0x7f612dc000 r-xp",
            "libsencore.so mapped at 0x7f60800000-0x7f60840000 r-xp",
            *self._synth_libobj_guard_lines(),
            "  libObj guards SAME, ops_ptr=0x7f60000000",
            "  libObj ops[+0x20] is_dirty 0x7f60000020 0x7f61159c28 STOCK",
            "  libObj ops[+0xc8] preswap  0x7f600000c8 0x7f61159d80 STOCK",
        ]
        scope_raw = self._build_raw_l36(
            "scope_osd_c2_v1",
            guards=[("seg0", "0x00", 16, "SAME")],
            sites=[("data", "0x05a00100", 4, "STOCK")],
            ptrs=[("0x05a00200", "0x7f64000000", "STOCK")],
            trees=[("0x07602f70", 42, "0x6bfc00", 100, "STOCK")],
            library="appFw.so + libObj.so",
            extra_lines=scope_libobj_ok,
        )
        ok_sc, msg_sc = CIG.verify_raw_readback_guards_and_sites(
            36, "scope_osd_c2_v1", scope_raw, self._parse_readcheck_like_ct6(36, scope_raw), spec_scope
        )
        self.assertTrue(ok_sc, msg_sc)

    def test_redteam_p0_manifest_schema_pin_matching_and_duplicates(self) -> None:
        """Red-team P0 #4 + P1 #5: strict atomic last_applied_suite.json schema, SHA pin match, and duplicate rejection."""
        import apply_a7cii_suite as SUITE  # noqa: E402

        sha_a = "a" * 64
        sha_b = "b" * 64
        sha_c = "c" * 64
        apply_steps = [
            (37, "scope_osd_c2_v1", sha_a, "level3638", "Scopes"),
            (19, "proxy_autogate_c2_v1", sha_b, "level1920", "Proxy"),
        ]
        with tempfile.TemporaryDirectory() as tmpdir:
            fake_OG = types.SimpleNamespace(PRIVATE=Path(tmpdir))
            self.assertTrue(SUITE._save_last_applied_suite(fake_OG, "verify-subset", "NTSC", apply_steps))
            mpath = SUITE._last_applied_suite_path(fake_OG)
            self.assertTrue(mpath.is_file())
            self.assertFalse(mpath.with_name(mpath.name + ".tmp").exists())

            saved = SUITE._load_last_applied_suite(fake_OG)
            self.assertIsNotNone(saved)
            self.assertTrue(SUITE._match_last_applied_suite(saved, "verify-subset", "NTSC", apply_steps))
            # Mismatched mode, family, order, or SHA pin -> MUST NOT MATCH!
            self.assertFalse(SUITE._match_last_applied_suite(saved, "menus-only", "NTSC", apply_steps))
            self.assertFalse(SUITE._match_last_applied_suite(saved, "verify-subset", "PAL", apply_steps))
            self.assertFalse(SUITE._match_last_applied_suite(saved, "verify-subset", "NTSC", list(reversed(apply_steps))))
            self.assertFalse(
                SUITE._match_last_applied_suite(
                    saved, "verify-subset", "NTSC",
                    [(37, "scope_osd_c2_v1", sha_c, "level3638", "Scopes"), apply_steps[1]],
                )
            )

            # Malformed / legacy 2-element / empty / duplicate manifests -> fail closed (None), NEVER crash!
            bad_payloads = [
                {"mode": "verify-subset", "family": "NTSC", "steps": [[37, "scope_osd_c2_v1"]]},  # legacy 2-tuple (no SHA)
                {"mode": "verify-subset", "family": "NTSC", "steps": []},
                {"mode": "", "family": "NTSC", "steps": [[37, "scope_osd_c2_v1", sha_a]]},
                {"mode": "verify-subset", "family": "SECAM", "steps": [[37, "scope_osd_c2_v1", sha_a]]},
                {"mode": "verify-subset", "family": "NTSC", "steps": [[19]]},
                {"mode": "verify-subset", "family": "NTSC", "steps": [["bad", "x", sha_a]]},
                {"mode": "verify-subset", "family": "NTSC", "steps": [None]},
                {"mode": "verify-subset", "family": "NTSC", "steps": [[37, "scope_osd_c2_v1", "not_hex"]]},
                {"mode": "verify-subset", "family": "NTSC", "steps": [[37, "scope_osd_c2_v1", sha_a], [37, "scope_osd_c2_v1", sha_a]]},
            ]
            for idx, bad in enumerate(bad_payloads):
                with self.subTest(bad_manifest=idx):
                    mpath.write_text(json.dumps(bad), encoding="utf-8")
                    self.assertIsNone(SUITE._load_last_applied_suite(fake_OG))

            # Duplicate steps passed to _run_putback_one_session fail closed immediately
            dup_steps = [
                (38, "scope_osd_c2_v1", sha_a, "level3638", "Put back 1"),
                (38, "scope_osd_c2_v1", sha_a, "level3638", "Put back 2"),
            ]
            pb_done, pb_ref, pb_rec = SUITE._run_putback_one_session(
                dup_steps, "2.01", "NTSC", None, fake_OG, types.SimpleNamespace(PINS={}, MODEL="ILCE-7CM2"),
                applied_session_matched=True,
            )
            self.assertEqual(pb_done, 0)
            self.assertEqual(pb_rec["status"], "unverified")
            self.assertFalse(pb_rec["verified"])
            self.assertIn("duplicate", pb_rec["reason"])

            # _finalize_putback_decision fails closed if _clear_last_applied_suite fails!
            restored_rec = {
                "verified": True,
                "status": "restored",
                "fresh_readback_covers_all_steps": True,
                "uncovered_steps": [],
                "fresh_stock_calls": 4,
                "reason": "verified",
            }
            buf = io.StringIO()
            with mock.patch.object(SUITE, "_clear_last_applied_suite", return_value=False), contextlib.redirect_stdout(buf):
                rc = SUITE._finalize_putback_decision(fake_OG, apply_steps, 2, [], restored_rec, CIG)
            self.assertEqual(rc, 1)
            self.assertIn(CIG.RECOVERY_TOKEN_UNVERIFIED, buf.getvalue())
            self.assertNotIn(CIG.RECOVERY_TOKEN_RESTORED, buf.getvalue())

    def test_redteam_p1_connect_retry_recovery_state_and_verify_subset_mode(self) -> None:
        """Red-team P1 #1/#2/#3 + Bonus Surface 5 (--mode verify-subset 2-step L18+L36 subset)."""
        import apply_a7cii_suite as SUITE  # noqa: E402

        # P1 #1: _gated_connect fails closed on 0 cameras, 2 MSC cameras, or 1 MSC + 1 Service BEFORE orig_connect!
        for label, msc_list, senser_list in (
            ("zero_devices", [], []),
            ("two_msc_cameras", [types.SimpleNamespace(idVendor=0x054C, idProduct=0x0E8A), types.SimpleNamespace(idVendor=0x054C, idProduct=0x0DF3)], []),
            ("msc_plus_senser", [types.SimpleNamespace(idVendor=0x054C, idProduct=0x0E8A)], [types.SimpleNamespace(idVendor=0x054C, idProduct=0x0336)]),
        ):
            with self.subTest(gated_connect=label):
                orig_calls = [0]
                fake_R = types.SimpleNamespace(PATHS=(), known_answer=lambda s, c: None, read=lambda c, p: (False, b""))
                fake_c = types.SimpleNamespace(StopTest=_FakeStopTest)
                fake_svc = types.SimpleNamespace(
                    SENSER_PIDS=(0x0336,),
                    libusb_devices=lambda _m=msc_list, _s=senser_list: (_m, _s),
                    connect=lambda _sess: (orig_calls.__setitem__(0, orig_calls[0] + 1), None)[1],
                )
                CIG.install_identity_gate(fake_R, fake_c, fake_svc, service_required=True)
                with self.assertRaises(_FakeStopTest) as ctx:
                    fake_svc.connect(_FakeSession())
                self.assertIn("ambiguous Sony USB device count", str(ctx.exception))
                self.assertEqual(orig_calls[0], 0)

        # P1 #1: service_required=True fails loudly if ct1_stage2_service cannot be imported
        fake_R2 = types.SimpleNamespace(PATHS=(), known_answer=lambda s, c: None, read=lambda c, p: (False, b""))
        fake_c2 = types.SimpleNamespace(StopTest=_FakeStopTest)
        with mock.patch.dict(sys.modules, {"ct1_stage2_service": None}):
            with self.assertRaises(RuntimeError) as ctx_sr:
                CIG.install_identity_gate(fake_R2, fake_c2, service=None, service_required=True)
            self.assertIn("ct1_stage2_service unavailable", str(ctx_sr.exception))

        # P1 #2: _should_retry_usb_handshake only allows pre-Step-1 attempt 0 USB errors
        usb_err = type("USBError", (Exception,), {})("libusb timeout")
        self.assertTrue(SUITE._should_retry_usb_handshake(usb_err, attempt=0, step1_started=False))
        self.assertFalse(SUITE._should_retry_usb_handshake(usb_err, attempt=0, step1_started=True))
        self.assertFalse(SUITE._should_retry_usb_handshake(usb_err, attempt=1, step1_started=False))
        self.assertFalse(SUITE._should_retry_usb_handshake(ValueError("not usb"), attempt=0, step1_started=False))

        # P1 #3: capture_recovery_state protocol anomaly & empty-file sha256
        probes, base_files = _make_synthetic_probes()
        lib_path = b"/tmp/jiritsu/libJit.so"
        with self.subTest(capture="absent_with_nonempty_bytes_raises"):
            def bad_read(_cam, path: bytes) -> tuple[bool, bytes]:
                if path == lib_path:
                    return False, b"stray_payload"
                return True, base_files[path]

            with self.assertRaises(_FakeStopTest) as ctx_an:
                CIG.capture_recovery_state(_FakeSession(), object(), bad_read, lib_path, _FakeStopTest, probes=probes)
            self.assertIn("PROTOCOL ANOMALY", str(ctx_an.exception))

        with self.subTest(capture="present_empty_file_computes_empty_sha256"):
            def empty_present_read(_cam, path: bytes) -> tuple[bool, bytes]:
                if path == lib_path:
                    return True, b""
                return True, base_files[path]

            st = CIG.capture_recovery_state(_FakeSession(), object(), empty_present_read, lib_path, _FakeStopTest, probes=probes)
            self.assertTrue(st["helper_present"])
            self.assertEqual(st["helper_sha256"], hashlib.sha256(b"").hexdigest())

        # Bonus Surface 5: --mode verify-subset 100%-covered 2-step L18+L36 subset
        ap = SUITE.build_arg_parser()
        args = ap.parse_args(["--mode", "verify-subset"])
        SUITE.validate_cli_args(args)
        dummy_OG = types.SimpleNamespace(HEVC25=(19, "hevc25_c2_v1", "0" * 64, "level1920", "HEVC"))
        plan = SUITE.build_plan(args, dummy_OG)
        self.assertEqual([(lv, des) for lv, des, *_ in plan], [(37, "scope_osd_c2_v1"), (19, "proxy_autogate_c2_v1")])
        pb_plan = SUITE.build_putback_plan(plan, SUITE.CUSTOM_PINS)
        self.assertEqual([(lv, des) for lv, des, *_ in pb_plan], [(20, "proxy_autogate_c2_v1"), (38, "scope_osd_c2_v1")])
        chk_steps, uncovered = SUITE._resolve_putback_fresh_readback_steps(pb_plan, SUITE.CUSTOM_PINS)
        self.assertEqual(uncovered, [])
        self.assertEqual([(lv, des) for lv, des, *_ in chk_steps], [(18, "proxy_autogate_c2_v1"), (36, "scope_osd_c2_v1")])
        specs = CIG.load_readback_expectations()
        self.assertIn((18, "proxy_autogate_c2_v1"), specs)
        self.assertIn((36, "scope_osd_c2_v1"), specs)
        self.assertEqual(specs[(36, "scope_osd_c2_v1")]["library"], "appFw.so + libObj.so")
        # Conflicting opt-in flag rejected on verify-subset
        with self.assertRaises(SystemExit):
            SUITE.validate_cli_args(ap.parse_args(["--mode", "verify-subset", "--hevc30"]))



    def test_f03_f13_scope_osd_libobj_smuggled_headers_unread_and_service_required(self) -> None:
        """Regression suite for F-03 (scope_osd libObj.so) and F-13 (smuggled headers, UNREAD seg0/data, service_required)."""
        spec_scope = {
            "level": 36,
            "design": "scope_osd_c2_v1",
            "library": "appFw.so + libObj.so",
            "guards": [self._pin_l36_row("scope_osd_c2_v1", "seg0", "guard", "0x0", 16)],
            "sites": [self._pin_l36_row("scope_osd_c2_v1", "data", "site", "0x5a00100", 4)],
            "labels": [],
            "pointers": [self._pin_l36_ptr("scope_osd_c2_v1", "0x5a00200", 0x7F64000000 - 0x7F62CD6000)],
            "relptrs": [],
            "libobj_hooks": self._pin_libobj_hooks("scope_osd_c2_v1"),
            "libobj_guards": self._pin_libobj_guards("scope_osd_c2_v1"),
            "trees": [["0x7602f70", 42, 100]],
            "pointer_count": 1,
            "tree_count": 1,
        }
        spec18 = {
            "level": 18,
            "design": "proxy_autogate_c2_v1",
            "library": "appFw.so",
            "guards": [self._pin_l18_row("proxy_autogate_c2_v1", "lm", 0, "guard", "0x100", 4)],
            "sites": [self._pin_l18_row("proxy_autogate_c2_v1", "lm", 1, "site", "0x200", 4)],
            "section_counts": {
                "av_cam": {"guards": 0, "sites": 0},
                "libmpr": {"guards": 1, "sites": 1},
                "data_segment": None,
            },
        }

        def _make_scope(extra_lines: list[str], pre_lines: list[str] | None = None) -> bytes:
            return self._build_raw_l36(
                "scope_osd_c2_v1",
                guards=[("seg0", "0x00", 16, "SAME")],
                sites=[("data", "0x05a00100", 4, "STOCK")],
                ptrs=[("0x05a00200", "0x7f64000000", "STOCK")],
                trees=[("0x07602f70", 42, "0x6bfc00", 100, "STOCK")],
                library="appFw.so + libObj.so",
                extra_lines=extra_lines,
                pre_lines=pre_lines,
            )

        base_ok = [
            "libObj.so mapped at 0x7f61000000-0x7f612dc000 r-xp",
            "libsencore.so mapped at 0x7f60800000-0x7f60840000 r-xp",
            *self._synth_libobj_guard_lines(),
            "  libObj guards SAME, ops_ptr=0x7f60000000",
            "  libObj ops[+0x20] is_dirty 0x7f60000020 0x7f61159c28 STOCK",
            "  libObj ops[+0xc8] preswap  0x7f600000c8 0x7f61159d80 STOCK",
        ]
        raw_ok = _make_scope(base_ok)
        self.assertTrue(
            CIG.verify_raw_readback_guards_and_sites(
                36, "scope_osd_c2_v1", raw_ok, self._parse_readcheck_like_ct6(36, raw_ok), spec_scope
            )[0]
        )

        # F-03 negative cases: missing/tampered libObj.so/libsencore.so mapping, guards, or hooks MUST fail closed!
        bad_scope_cases = [
            ("missing_libobj_mapping", base_ok[1:]),
            ("missing_sencore_mapping", [base_ok[0], *base_ok[2:]]),
            ("non_rxp_libobj_mapping", ["libObj.so mapped at 0x7f61000000-0x7f612dc000 rw-p", *base_ok[1:]]),
            ("missing_libobj_guard_byte_row", [*base_ok[:2], *base_ok[3:]]),
            ("tampered_libobj_guard_hex", [*base_ok[:2], base_ok[2][:-2] + "ff", *base_ok[3:]]),
            ("missing_libobj_guards", [*base_ok[:-3], *base_ok[-2:]]),
            ("libobj_guard_differs", [*base_ok[:-3], "  libObj guard is_dirty DIFFERS", *base_ok[-3:]]),
            ("libobj_guard_unreadable", [*base_ok[:-3], "  libObj guard preswap unreadable", *base_ok[-3:]]),
            ("missing_is_dirty_hook", [*base_ok[:-2], base_ok[-1]]),
            ("missing_preswap_hook", [*base_ok[:-1]]),
            ("is_dirty_target", [*base_ok[:-2], "  libObj ops[+0x20] is_dirty 0x7f60000020 0x7f70001000 TARGET (the block)", base_ok[-1]]),
            ("preswap_other", [*base_ok[:-1], "  libObj ops[+0xc8] preswap  0x7f600000c8 0xdeadbeef OTHER"]),
            ("preswap_unreadable", [*base_ok[:-1], "  libObj ops[+0xc8] preswap  0x7f600000c8 unreadable"]),
        ]
        for label, lines in bad_scope_cases:
            with self.subTest(scope_osd_case=label):
                raw_bad = _make_scope(lines)
                ok, _msg = CIG.verify_raw_readback_guards_and_sites(
                    36, "scope_osd_c2_v1", raw_bad, self._parse_readcheck_like_ct6(36, raw_bad), spec_scope
                )
                self.assertFalse(ok, f"Expected F-03 rejection on {label}")

        # F-13: Strict smuggled level header allowlist rejects ANY level != expected on L36 & L18
        for smuggled in (
            "== level 6: apply something",
            "== level 17: write cpapp",
            "== level 19: apply mp",
            "== level 37: apply appFw",
            "== level 38 verdict: READY: spoofed",
        ):
            with self.subTest(smuggled_l36=smuggled):
                raw_sm = _make_scope(base_ok, pre_lines=[smuggled])
                ok, msg = CIG.verify_raw_readback_guards_and_sites(
                    36, "scope_osd_c2_v1", raw_sm, self._parse_readcheck_like_ct6(36, raw_sm), spec_scope
                )
                self.assertFalse(ok)
                self.assertIn("smuggled level", msg)

        for smuggled18 in (
            "== level 6: write cp",
            "== level 17: write cp",
            "== level 37: write ap",
            "== level 20 verdict: READY: spoofed",
        ):
            with self.subTest(smuggled_l18=smuggled18):
                raw_sm18 = self._build_raw_l18(
                    "proxy_autogate_c2_v1",
                    guards=[("lm", 0, "0x0100", 4, "SAME")],
                    sites=[("lm", 1, "0x0200", 4, "STOCK")],
                    pre_lines=[smuggled18],
                )
                ok, msg = CIG.verify_raw_readback_guards_and_sites(
                    18, "proxy_autogate_c2_v1", raw_sm18, self._parse_readcheck_like_ct6(18, raw_sm18), spec18
                )
                self.assertFalse(ok)
                self.assertIn("smuggled level", msg)

        # F-13: Terse loader UNREAD seg0 / UNREAD data lines fail closed
        for terse_err in ("  UNREAD seg0 0x01234560", "  UNREAD data 0x05a00100"):
            with self.subTest(terse_unread=terse_err):
                raw_u = _make_scope([*base_ok, terse_err])
                ok, msg = CIG.verify_raw_readback_guards_and_sites(
                    36, "scope_osd_c2_v1", raw_u, self._parse_readcheck_like_ct6(36, raw_u), spec_scope
                )
                self.assertFalse(ok)
                self.assertIn("mismatch/unread", msg)

        # F-13: service_required=True fails loudly if connect is missing or module absent, and propagates via _install_identity_gate_into_kit
        import apply_a7cii_suite as SUITE  # noqa: E402

        fake_R = types.SimpleNamespace(PATHS=(), known_answer=lambda s, c: None, read=lambda c, p: (False, b""))
        fake_c = types.SimpleNamespace(StopTest=_FakeStopTest)
        fake_bad_svc = types.SimpleNamespace(SENSER_PIDS=(0x0336,))  # missing connect
        with self.assertRaises(RuntimeError):
            CIG.install_identity_gate(fake_R, fake_c, fake_bad_svc, service_required=True)

        fake_P = types.SimpleNamespace(R=types.SimpleNamespace(PATHS=(), known_answer=lambda s, c: None, read=lambda c, p: (False, b"")), c=fake_c)
        fake_OG = types.SimpleNamespace(one_session_modules=lambda: (fake_c, fake_P.R, types.SimpleNamespace()))
        with mock.patch.dict(sys.modules, {"ct1_stage2_service": None}):
            with self.assertRaises(RuntimeError):
                SUITE._install_identity_gate_into_kit(fake_P, fake_OG, service_required=True)

    def test_suite_conflict_guards_mkstemp_manifest_and_issue18_headers(self) -> None:
        """Regression suite for 4 new validate_cli_args guards, mkstemp manifest, explicit --putback mismatch guard, and Issue #18."""
        import apply_a7cii_suite as SUITE  # noqa: E402

        ap = SUITE.build_arg_parser()
        # 1. All 4 new conflict guards MUST reject cleanly
        # Wave 54 (0x00C2FD00): --anamorphic-ibis now coexists cleanly with --af-spot and --highfps-scope
        SUITE.validate_cli_args(ap.parse_args(["--mode", "multi", "--lab-ff60p-2f", "--af-spot", "--no-wake-heal", "--anamorphic-ibis"]))
        SUITE.validate_cli_args(ap.parse_args(["--mode", "menus-only", "--highfps-scope", "--anamorphic-ibis"]))
        for bad_argv in (
            ["--mode", "menus-only", "--lab-allfps", "--anamorphic-ibis"],
            ["--mode", "menus-only", "--pal", "--lab-58k-50p", "--anamorphic-ibis"],
            ["--mode", "menus-only", "--lab-og1080-hfr", "--anamorphic-ibis"],
            ["--mode", "menus-only", "--lab-lowrs", "--anamorphic-ibis"],
            ["--mode", "menus-only", "--highfps-scope", "--lab-ff60p-2f"],
            ["--mode", "multi", "--no-ff60p", "--lab-ff60p-2f"],
            ["--mode", "multi", "--pal", "--no-ff60p", "--lab-pal50-ff"],
            ["--mode", "menus-only", "--lab-58k-50p"],  # missing --pal
        ):
            with self.subTest(conflict_guard=bad_argv):
                with self.assertRaises(SystemExit):
                    SUITE.validate_cli_args(ap.parse_args(bad_argv))

        # Valid PAL --lab-58k-50p and --force-mismatch flag parse & validate cleanly
        SUITE.validate_cli_args(ap.parse_args(["--mode", "menus-only", "--pal", "--lab-58k-50p"]))
        self.assertTrue(ap.parse_args(["--mode", "multi", "--putback", "--force-mismatch"]).force_mismatch)

        # 2. Atomic mkstemp manifest write leaves no .tmp files and preserves valid schema
        with tempfile.TemporaryDirectory() as td:
            p_td = Path(td)
            fake_OG = types.SimpleNamespace(PRIVATE=p_td)
            steps = [(37, "scope_osd_c2_v1", "a" * 64, "level3638", "Scopes")]
            self.assertTrue(SUITE._save_last_applied_suite(fake_OG, "verify-subset", "NTSC", steps))
            self.assertEqual(list(p_td.glob("*.tmp")), [])
            loaded = SUITE._load_last_applied_suite(fake_OG)
            self.assertIsNotNone(loaded)
            self.assertEqual(loaded["steps"], [(37, "scope_osd_c2_v1", "a" * 64)])

        # 3. Issue #18: zero active CP builders still emit the stale 0x01a533b4 NVRAM guard
        for rel in (
            "tools/builders/build_mode_a_and_og_w15.py",
            "tools/builders/build_cp_safe_v3.py",
            "tools/builders/build_og57_69_cp_safe_v1.py",
            "tools/builders/build_og_multi_cp_v1.py",
        ):
            src = (REPO_ROOT / rel).read_text(encoding="utf-8")
            self.assertNotIn('(0x01a533b4, b"\x00")', src, f"Stale 0x01a533b4 guard still present in {rel}")
            self.assertIn("0x004c0e04", src.lower())
            self.assertIn("0x004c0e30", src.lower())

        # 4. Stale dsqmenu_c2_v1 pruned from readback_expectations.json
        specs = CIG.load_readback_expectations()
        self.assertNotIn((36, "dsqmenu_c2_v1"), specs)
        self.assertIn((36, "dsqmenu_c2_v2"), specs)

    def test_pilot_ap_security_and_stager_wiring(self) -> None:
        """Regression suite for pilot_ap_flasher.py identity/rollback/manifest-path hardening and SD stager fixes."""
        pilot_tools = REPO_ROOT / "pilot-ap" / "tools"
        if str(pilot_tools) not in sys.path:
            sys.path.insert(0, str(pilot_tools))
        import pilot_ap_flasher as PAF  # noqa: E402
        import stage_sd_card as SSC  # noqa: E402
        import stage_sd_cinemalab as SSCL  # noqa: E402

        # 1. Level 6 classified as "cp" in both stagers
        for mod in (SSC, SSCL):
            self.assertEqual(mod.classify_step_kind(6), "cp")
            self.assertEqual(mod.classify_step_kind(16), "cp")
            self.assertEqual(mod.classify_step_kind(19), "av")
            self.assertEqual(mod.classify_step_kind(37), "ap")

        # 2. flagship-pal uses --mode multi --pal (NOT NTSC --lab-ff60p-2f!) and ap-only drops orphaned CP menus
        for rel in ("pilot-ap/tools/stage_sd_cinemalab.py", "pilot-ap/tools/stage_sd_card.py"):
            src = (REPO_ROOT / rel).read_text(encoding="utf-8")
            self.assertNotIn('["--mode", "multi", "--pal", "--lab-ff60p-2f"]', src)
            self.assertIn('["--mode", "multi", "--pal"]', src)
            self.assertIn("suite.validate_cli_args(parsed)", src)
            for flag in ("--no-cineei", "--no-ff60p", "--no-focusmap-og", "--no-markers-og"):
                self.assertIn(flag, src)

        # 3. backup_manifest.json filename traversal & symlink rejection
        with tempfile.TemporaryDirectory() as td:
            bdir = Path(td)
            outside = bdir.parent / "outside_escape.bin"
            (bdir / "backup_manifest.json").write_text(
                json.dumps({
                    "backup_verified": True,
                    "appfw_backup": {"file": "../outside_escape.bin", "sha256": "0" * 64},
                    "wbi2_backup": {"file": "pilot_wbi_hdr.stock.bak", "sha256": "0" * 64},
                }),
                encoding="utf-8",
            )
            with self.assertRaises(RuntimeError) as ctx_trav:
                PAF.verify_existing_host_backup(bdir, 16, "0" * 64)
            self.assertIn("basename", str(ctx_trav.exception).lower())

            # Absolute path also rejected
            (bdir / "backup_manifest.json").write_text(
                json.dumps({
                    "backup_verified": True,
                    "appfw_backup": {"file": str(outside.resolve()), "sha256": "0" * 64},
                    "wbi2_backup": {"file": "pilot_wbi_hdr.stock.bak", "sha256": "0" * 64},
                }),
                encoding="utf-8",
            )
            with self.assertRaises(RuntimeError):
                PAF.verify_existing_host_backup(bdir, 16, "0" * 64)

        # 4. stage_sd_cinemalab.verify_staged_sd rejects ../ traversal in modules.json & profile.txt
        with tempfile.TemporaryDirectory() as td:
            sd = Path(td)
            (sd / "pilot" / "modules" / "project_a7cii_bridge").mkdir(parents=True)
            (sd / "pilot" / "modules.json").write_text(
                json.dumps({
                    "schema": "pilot.modules.v2",
                    "model": "a7c2",
                    "firmware": "2.01",
                    "require_sha256": True,
                    "modules": [{"name": "../escape.so", "model": "a7c2", "sha256": "a" * 64}],
                }),
                encoding="utf-8",
            )
            with self.assertRaises(ValueError) as ctx_sd:
                SSCL.verify_staged_sd(sd)
            self.assertIn("basename", str(ctx_sd.exception).lower())

        # 5. MockCameraTransport enforces USB PID gate + rollback on-camera appFw.so SHA-256 verification!
        with tempfile.TemporaryDirectory() as td:
            cam_dir = Path(td) / "cam"
            cam_dir.mkdir()
            (cam_dir / "appFw.so").write_bytes(b"FOREIGN_FW_BYTES")
            (cam_dir / "nflasha5").write_bytes(b"WBI2" + b"\x00" * 508)
            # Wrong USB PID (A7 IV 0x0DF3) MUST fail closed
            (cam_dir / "camera_meta.json").write_text(
                json.dumps({"model": "ILCE-7CM2", "firmware": "2.01", "battery_pct": 90, "usr_free_bytes": 200_000_000, "usb_vid": 0x054C, "usb_pid": 0x0DF3, "usb_mode": "msc"}),
                encoding="utf-8",
            )
            tr_bad_pid = PAF.MockCameraTransport(cam_dir, allow_synthetic_fixture=True)
            with self.assertRaises(RuntimeError) as ctx_pid:
                tr_bad_pid.verify_identity_gate()
            self.assertIn("IDENTITY REFUSED", str(ctx_pid.exception))

            # Rollback appFw.so SHA-256 check rejects foreign on-camera binary
            with self.assertRaises(RuntimeError) as ctx_rb:
                tr_bad_pid.verify_rollback_appfw_sha256(16, {"a" * 64, "b" * 64})
            self.assertIn("Rollback preflight FAILED", str(ctx_rb.exception))

            # Matching stock/patched SHA passes rollback check
            good_sha = hashlib.sha256(b"FOREIGN_FW_BYTES").hexdigest()
            rb_ok = tr_bad_pid.verify_rollback_appfw_sha256(16, {good_sha})
            self.assertTrue(rb_ok["verified"])

        # 6. PilotCliTransport enforces USB PID + 5-partition SHA-256 BEFORE invoking pilot-cli
        with tempfile.TemporaryDirectory() as td:
            p_td = Path(td)
            fake_cli = p_td / "pilot.py"
            fake_cli.write_text("raise SystemExit('MUST NOT BE INVOKED')\n", encoding="utf-8")
            # Minimal valid ET_DYN/AArch64 ELF64 header (64 B)
            elf_hdr = bytearray(64)
            elf_hdr[:6] = b"\x7fELF\x02\x01"
            struct.pack_into("<HH", elf_hdr, 16, 3, 183)
            writer_so = p_td / "pilot_ap_flash_a7c2.so"
            writer_so.write_bytes(bytes(elf_hdr))
            pilot_so = p_td / "pilot_a7c2.so"
            pilot_so.write_bytes(bytes(elf_hdr))
            fake_map = p_td / "patch.json"
            fake_map.write_text("{}", encoding="utf-8")
            tr_cli = PAF.PilotCliTransport(
                pilot_cli=fake_cli,
                map_path=fake_map,
                writer_path=writer_so,
                pilot_dso_path=pilot_so,
                backup_dir=p_td / "bak",
                strategy="2stage-barrier",
            )
            fake_ct6_c = types.SimpleNamespace(use_pmca=lambda: None, StopTest=_FakeStopTest, Session=_FakeSession)
            fake_ct6_R = types.SimpleNamespace(PATHS=(), known_answer=lambda s, c: None, read=lambda c, p: (False, b""))
            fake_P_mod = types.SimpleNamespace(install=lambda: None, c=fake_ct6_c, R=fake_ct6_R)
            fake_svc_wrong = types.SimpleNamespace(
                SENSER_PIDS=(0x0336,),
                libusb_devices=lambda: ([types.SimpleNamespace(idVendor=0x054C, idProduct=0x0DF3)], []),
                connect=lambda _s: (_ for _ in ()).throw(AssertionError("connect must not run on wrong PID")),
            )
            with (
                mock.patch.object(PAF, "_find_ct6_dir", return_value=p_td),
                mock.patch.dict(sys.modules, {"c2_level_run": fake_P_mod, "ct1_stage2_service": fake_svc_wrong}),
            ):
                with self.assertRaises(RuntimeError) as ctx_cli_pid:
                    tr_cli.verify_identity_gate()
                self.assertIn("IDENTITY REFUSED", str(ctx_cli_pid.exception))
                self.assertIn("054c:0df3", str(ctx_cli_pid.exception))


    def test_probe_build_diff_scenarios_and_zero_leak(self) -> None:
        """Regression suite for --probe-build-diff (Issue #15): ELF section diff, -0x1000 shifts, stamp mask, verdicts & zero raw byte leakage."""
        import struct

        def make_synth_elf64(
            *,
            text_va: int,
            text_bytes: bytes,
            rodata_va: int,
            rodata_bytes: bytes,
            rx_tail_pad: int,
            data_va: int,
            data_bytes: bytes,
            bss_size: int,
        ) -> bytes:
            """Build a valid minimal ELF64 LE shared object with 2 PT_LOAD segments and exact section layout."""
            # Segment 0 (RX): file offset 0..seg0_end, vaddr 0..seg0_end
            # Place .text at text_va, .rodata at rodata_va, optional inter-segment RX tail padding
            ehdr_sz = 64
            phnum = 2
            phent = 56
            ph_off = ehdr_sz
            seg0_end = rodata_va + len(rodata_bytes) + rx_tail_pad
            # Segment 1 (RW): file offset aligned to 0x1000 after seg0_end; vaddr = data_va
            data_off = (seg0_end + 0xFFF) & ~0xFFF
            data_end_off = data_off + len(data_bytes)
            bss_va = data_va + len(data_bytes)

            shstrtab = b"\x00.text\x00.rodata\x00.data\x00.bss\x00.shstrtab\x00"
            shstr_off = (data_end_off + 7) & ~7
            shoff = (shstr_off + len(shstrtab) + 7) & ~7
            shnum = 6
            shent = 64
            total_sz = shoff + shnum * shent

            buf = bytearray(total_sz)
            # ELF64 header
            buf[0:16] = b"\x7fELF\x02\x01\x01" + b"\x00" * 9
            struct.pack_into(
                "<HHIQQQIHHHHHH",
                buf,
                16,
                3,          # ET_DYN
                183,        # EM_AARCH64
                1,          # EV_CURRENT
                0,          # e_entry
                ph_off,     # e_phoff
                shoff,      # e_shoff
                0,          # e_flags
                ehdr_sz,    # e_ehsize
                phent,      # e_phentsize
                phnum,      # e_phnum
                shent,      # e_shentsize
                shnum,      # e_shnum
                5,          # e_shstrndx (.shstrtab)
            )
            # PT_LOAD[0] (RX): vaddr=0, offset=0, filesz=seg0_end, memsz=seg0_end
            struct.pack_into("<IIQQQQQQ", buf, ph_off, 1, 5, 0, 0, 0, seg0_end, seg0_end, 0x10000)
            # PT_LOAD[1] (RW): vaddr=data_va, offset=data_off, filesz=len(data_bytes), memsz=len(data_bytes)+bss_size
            struct.pack_into(
                "<IIQQQQQQ",
                buf,
                ph_off + phent,
                1,
                6,
                data_off,
                data_va,
                data_va,
                len(data_bytes),
                len(data_bytes) + bss_size,
                0x10000,
            )
            # Payloads
            buf[text_va : text_va + len(text_bytes)] = text_bytes
            buf[rodata_va : rodata_va + len(rodata_bytes)] = rodata_bytes
            buf[data_off : data_off + len(data_bytes)] = data_bytes
            buf[shstr_off : shstr_off + len(shstrtab)] = shstrtab

            # Section headers: [0] NULL, [1] .text, [2] .rodata, [3] .data, [4] .bss, [5] .shstrtab
            sec_defs = [
                (0, 0, 0, 0, 0, 0),
                (shstrtab.index(b".text"), 1, 6, text_va, text_va, len(text_bytes)),
                (shstrtab.index(b".rodata"), 1, 2, rodata_va, rodata_va, len(rodata_bytes)),
                (shstrtab.index(b".data"), 1, 3, data_va, data_off, len(data_bytes)),
                (shstrtab.index(b".bss"), 8, 3, bss_va, data_end_off, bss_size),
                (shstrtab.index(b".shstrtab"), 3, 0, 0, shstr_off, len(shstrtab)),
            ]
            for idx, (nm, typ, flg, va, off, sz) in enumerate(sec_defs):
                struct.pack_into("<IIQQQQIIQQ", buf, shoff + idx * shent, nm, typ, flg, va, off, sz, 0, 0, 1, 0)
            return bytes(buf)

        # Canonical synthetic libmpr.so matching real key offsets:
        #   .text @ 0x083540 (0x4000 B)
        #   .rodata @ 0x2e4000 (0x530 B) -> covers stamp window 0x2e43b4..0x2e441c
        #   RX inter-segment tail pad 0x1000 B -> covers RX cave 0x2e4700..0x2e4ff0
        #   .data @ 0x302000 (0x2000 B), .bss @ 0x304000, size=0x1551c0 -> bss_end=0x4591c0, page_end=0x45a000
        lm_text = bytes([0x11] * 0x4000)
        lm_rodata = bytearray([0x22] * 0x530)
        stamp_rel = CIG.LIBMPR_STAMP_WINDOW[0] - 0x2E4000
        stamp_len = CIG.LIBMPR_STAMP_WINDOW[1] - CIG.LIBMPR_STAMP_WINDOW[0]
        lm_rodata[stamp_rel : stamp_rel + stamp_len] = b"Oct 11 2025 ".ljust(stamp_len, b"A")
        lm_data = bytes([0x33] * 0x2000)
        ref_lm = make_synth_elf64(
            text_va=0x083540,
            text_bytes=lm_text,
            rodata_va=0x2E4000,
            rodata_bytes=bytes(lm_rodata),
            rx_tail_pad=0x1000,
            data_va=0x302000,
            data_bytes=lm_data,
            bss_size=0x1551C0,
        )

        # Canonical synthetic appFw.so with .text @ 0x10000, .rodata @ 0x14000, .data @ 0x30000
        af_text = bytes([0x44] * 0x4000)
        af_rodata = bytes([0x55] * 0x2000)
        af_data = bytes([0x66] * 0x2000)
        ref_af = make_synth_elf64(
            text_va=0x10000,
            text_bytes=af_text,
            rodata_va=0x14000,
            rodata_bytes=af_rodata,
            rx_tail_pad=0x100,
            data_va=0x30000,
            data_bytes=af_data,
            bss_size=0x4000,
        )

        mod_sites = {
            "libmpr.so": [
                (0x083600, 16, "og_multi_file_w15_c2_v1", "MP:site"),
                (CIG.LIBMPR_RX_CAVE_RANGE[0], CIG.LIBMPR_RX_CAVE_RANGE[1] - CIG.LIBMPR_RX_CAVE_RANGE[0], "libmpr_rx_cave", "rx_cave"),
            ],
            "appFw.so": [
                (0x10100, 16, "cinema_lab_label_c2_v1", "L36:guards"),
                (0x10200, 4, "cinema_lab_label_c2_v1", "L36:sites"),
                (0x30080, 8, "cinema_lab_label_c2_v1", "L36:ptr"),
            ],
        }

        # 1. Canonical exact match -> FULL_SUITE_CANDIDATE
        rep_eq = CIG.evaluate_build_diff(ref_lm, ref_lm, ref_af, ref_af, mod_sites=mod_sites, camera_build_id="32014_05.2025101101")
        self.assertEqual(rep_eq["verdict"], CIG.VERDICT_FULL_SUITE_CANDIDATE)
        self.assertTrue(rep_eq["appfw_safe"] and rep_eq["libmpr_safe"])
        self.assertTrue(rep_eq["libmpr_bss_tail"]["safe"])
        self.assertEqual(rep_eq["libmpr"]["mod_sites"]["matched"], 2)
        self.assertEqual(rep_eq["appFw"]["mod_sites"]["matched"], 3)

        # 2. libmpr.so .rodata stamp-only diff inside 0x2e43b4..0x2e441c -> FULL_SUITE_CANDIDATE (excl_stamp == 0)
        lm_rodata_sep = bytearray(lm_rodata)
        lm_rodata_sep[stamp_rel : stamp_rel + stamp_len] = b"Sep 23 2025 ".ljust(stamp_len, b"B")
        cam_lm_stamp = make_synth_elf64(
            text_va=0x083540,
            text_bytes=lm_text,
            rodata_va=0x2E4000,
            rodata_bytes=bytes(lm_rodata_sep),
            rx_tail_pad=0x1000,
            data_va=0x302000,
            data_bytes=lm_data,
            bss_size=0x1551C0,
        )
        rep_stamp = CIG.evaluate_build_diff(ref_lm, cam_lm_stamp, ref_af, ref_af, mod_sites=mod_sites, camera_build_id="32014_05.2025092301")
        self.assertEqual(rep_stamp["verdict"], CIG.VERDICT_FULL_SUITE_CANDIDATE)
        lm_ro_sec = next(s for s in rep_stamp["libmpr"]["elf_diff"]["sections"] if s["name"] == ".rodata")
        self.assertEqual(lm_ro_sec["status"], "stamp_only_diff")
        self.assertGreater(lm_ro_sec["diff_bytes"], 0)
        self.assertEqual(lm_ro_sec["diff_bytes_excl_stamp"], 0)

        # 3. libmpr.so -0x1000 .data shift (shrinks .data by 4096 B -> .bss page end drops to 0x459000) -> MENUS_ONLY_AP_CANDIDATE
        cam_lm_data_shift = make_synth_elf64(
            text_va=0x083540,
            text_bytes=lm_text,
            rodata_va=0x2E4000,
            rodata_bytes=bytes(lm_rodata),
            rx_tail_pad=0x1000,
            data_va=0x302000,
            data_bytes=lm_data[:-0x1000],
            bss_size=0x1551C0,
        )
        rep_dshift = CIG.evaluate_build_diff(ref_lm, cam_lm_data_shift, ref_af, ref_af, mod_sites=mod_sites, camera_build_id="32014_05.2025092301")
        self.assertEqual(rep_dshift["verdict"], CIG.VERDICT_MENUS_ONLY_AP_CANDIDATE)
        self.assertTrue(rep_dshift["appfw_safe"])
        self.assertFalse(rep_dshift["libmpr_safe"])
        self.assertFalse(rep_dshift["libmpr_bss_tail"]["safe"])
        lm_data_sec = next(s for s in rep_dshift["libmpr"]["elf_diff"]["sections"] if s["name"] == ".data")
        self.assertEqual(lm_data_sec["size_delta"], -4096)

        # 4. libmpr.so -0x1000 .text shift (appFw clean) -> MENUS_ONLY_AP_CANDIDATE + .text layout mismatch
        cam_lm_text_shift = make_synth_elf64(
            text_va=0x083540,
            text_bytes=lm_text[:-0x1000],
            rodata_va=0x2E3000,
            rodata_bytes=bytes(lm_rodata),
            rx_tail_pad=0x1000,
            data_va=0x301000,
            data_bytes=lm_data,
            bss_size=0x1551C0,
        )
        rep_tshift = CIG.evaluate_build_diff(ref_lm, cam_lm_text_shift, ref_af, ref_af, mod_sites=mod_sites, camera_build_id="32014_05.2025092301")
        self.assertEqual(rep_tshift["verdict"], CIG.VERDICT_MENUS_ONLY_AP_CANDIDATE)
        self.assertTrue(rep_tshift["appfw_safe"])
        self.assertFalse(rep_tshift["libmpr_safe"])
        lm_txt_sec = next(s for s in rep_tshift["libmpr"]["elf_diff"]["sections"] if s["name"] == ".text")
        self.assertEqual(lm_txt_sec["size_delta"], -4096)
        self.assertFalse(lm_txt_sec["layout_match"])

        # 5. appFw.so .text mod-site diff + sentinel leakage proof -> INCOMPATIBLE_DEDICATED_BUILD_REQUIRED & ZERO raw byte leakage!
        sentinel_ascii = b"SECRET_SONY_BYTES"
        sentinel_raw = b"\xde\xad\xbe\xef\xca\xfe\xba\xbe"
        af_text_mut = bytearray(af_text)
        af_text_mut[0x100 : 0x100 + len(sentinel_raw)] = sentinel_raw  # hits appFw guard @ 0x10100
        af_rodata_mut = bytearray(af_rodata)
        af_rodata_mut[0x40 : 0x40 + len(sentinel_ascii)] = sentinel_ascii
        cam_af_mut = make_synth_elf64(
            text_va=0x10000,
            text_bytes=bytes(af_text_mut),
            rodata_va=0x14000,
            rodata_bytes=bytes(af_rodata_mut),
            rx_tail_pad=0x100,
            data_va=0x30000,
            data_bytes=af_data,
            bss_size=0x4000,
        )
        rep_bad = CIG.evaluate_build_diff(ref_lm, cam_lm_stamp, ref_af, cam_af_mut, mod_sites=mod_sites, camera_build_id="32014_05.2025092301")
        self.assertEqual(rep_bad["verdict"], CIG.VERDICT_INCOMPATIBLE)
        self.assertFalse(rep_bad["appfw_safe"])
        self.assertEqual(rep_bad["appFw"]["mod_sites"]["matched"], 2)
        self.assertEqual(len(rep_bad["appFw"]["mod_sites"]["failures"]), 1)
        self.assertEqual(rep_bad["appFw"]["mod_sites"]["failures"][0]["design"], "cinema_lab_label_c2_v1")
        self.assertEqual(rep_bad["appFw"]["mod_sites"]["failures"][0]["va"], "0x00010100")

        formatted = CIG.format_build_diff_report(rep_bad)
        serialized = json.dumps(rep_bad)
        for blob in (formatted, serialized):
            self.assertNotIn("SECRET_SONY_BYTES", blob)
            self.assertNotIn("deadbeef", blob.lower())
            self.assertNotIn("cafebabe", blob.lower())
            self.assertNotIn("534543524554", blob.lower())
            self.assertNotIn("Sep 23 2025", blob)
            self.assertNotIn("Oct 11 2025", blob)

        # 6. End-to-end probe_build_diff() on mocked 2025092301 camera (0 writes) + fail-closed bad reference dir + CLI mutual exclusion
        with tempfile.TemporaryDirectory() as td:
            bad_ref = Path(td) / "bad_unpacked"
            bad_ref.mkdir()
            (bad_ref / "libmpr.so").write_bytes(b"corrupt")
            (bad_ref / "appFw.so").write_bytes(b"corrupt")
            read_calls: list[bytes] = []
            with self.assertRaises(_FakeStopTest):
                CIG.probe_build_diff(
                    _FakeSession(),
                    object(),
                    lambda _cam, wp: (read_calls.append(wp) or True, b""),
                    _FakeStopTest,
                    unpacked_dir=bad_ref,
                )
            self.assertEqual(read_calls, [], "Bad local reference must abort BEFORE reading camera!")

        # L-1: Foreign DeviceInfo.xml or chassis MUST abort BEFORE reading 100 MB appFw.so!
        syn_probes, syn_id_files = _make_synthetic_probes()
        precheck_pair = (syn_probes[0], syn_probes[2])
        for bad_label, bad_fs in (
            ("foreign_deviceinfo", {syn_probes[0].wire_path: b"WRONG_DEVICEINFO", syn_probes[2].wire_path: syn_id_files[syn_probes[2].wire_path]}),
            ("foreign_chassis", {syn_probes[0].wire_path: syn_id_files[syn_probes[0].wire_path], syn_probes[2].wire_path: b"CXD99999+CXD99999\n"}),
        ):
            with self.subTest(probe_build_diff_precheck=bad_label):
                seen_paths: list[bytes] = []
                with self.assertRaises(_FakeStopTest):
                    CIG.probe_build_diff(
                        _FakeSession(),
                        object(),
                        lambda _cam, wp, _fs=bad_fs, _sp=seen_paths: (_sp.append(wp) or (wp in _fs), _fs.get(wp, b"")),
                        _FakeStopTest,
                        ref_binaries=(ref_lm, ref_af),
                        precheck_probes=precheck_pair,
                        tag=f"bad_{bad_label}",
                    )
                self.assertNotIn(b"../../usr/lib/appFw.so", seen_paths)
                self.assertNotIn(b"../../usr/lib/libmpr.so", seen_paths)

        cam_fs = {
            syn_probes[0].wire_path: syn_id_files[syn_probes[0].wire_path],
            syn_probes[2].wire_path: syn_id_files[syn_probes[2].wire_path],
            b"../../version.txt": b"32014_05.2025092301",
            b"../../usr/lib/libmpr.so": cam_lm_data_shift,
            b"../../usr/lib/appFw.so": ref_af,
        }
        sess = _FakeSession()
        orig_collect = CIG.collect_mod_site_ranges
        CIG.collect_mod_site_ranges = lambda **_kw: mod_sites
        try:
            live_rep = CIG.probe_build_diff(
                sess,
                object(),
                lambda _cam, wp: (wp in cam_fs, cam_fs.get(wp, b"")),
                _FakeStopTest,
                ref_binaries=(ref_lm, ref_af),
                precheck_probes=precheck_pair,
                tag="test_0923",
            )
        finally:
            CIG.collect_mod_site_ranges = orig_collect
        self.assertEqual(live_rep["camera_build_id"], "32014_05.2025092301")
        self.assertEqual(live_rep["verdict"], CIG.VERDICT_MENUS_ONLY_AP_CANDIDATE)
        self.assertIn("VERDICT: MENUS_ONLY_AP_CANDIDATE", "\n".join(sess.messages))

        # CLI mutual exclusion: --probe-identity + --probe-build-diff rejected
        import apply_a7cii_suite as suite
        ap = suite.build_arg_parser()
        parsed = ap.parse_args(["--probe-identity", "--probe-build-diff"])
        with self.assertRaises(SystemExit) as ctx_cli:
            suite.validate_cli_args(parsed)
        self.assertNotEqual(ctx_cli.exception.code, 0)



    def test_beat_nelson_wave_comparator_orchestrator_and_cli_regressions(self) -> None:
        """Comprehensive regression suite for Beat-Nelson Wave (#78 orchestrator + #80 comparator + nonce)."""
        import apply_a7cii_suite as SUITE  # noqa: E402
        import dump_wave10_telemetry as DWT  # noqa: E402

        des36 = "bn_l36_v1"
        spec36 = {
            "level": 36,
            "design": des36,
            "library": "appFw.so",
            "guards": [self._pin_l36_row(des36, "seg0", "guard", "0x0", 4, "01020304")],
            "sites": [self._pin_l36_row(des36, "data", "site", "0x5a00100", 4, "aabbccdd")],
            "labels": [],
            "pointers": [self._pin_l36_ptr(des36, "0x5a00200", 0x100000)],
            "relptrs": [self._pin_l36_ptr(des36, "0x5a00300", 0x200000, kind="relptr")],
            "trees": [["0x7602f70", 7, 11]],
            "pointer_count": 1,
            "tree_count": 1,
        }
        base_lo, base_hi = 0x7F62CD6000, 0x7F67E7D000

        def _good36(**kw) -> bytes:
            defaults = dict(
                guards=[("seg0", "0x00", 4, "SAME", "01020304")],
                sites=[("data", "0x05a00100", 4, "STOCK", "aabbccdd")],
                ptrs=[("0x05a00200", f"0x{base_lo + 0x100000:x}", "STOCK")],
                relptrs=[("0x05a00300", f"0x{base_lo + 0x200000:x}", "STOCK")],
                trees=[("0x07602f70", 7, "0x7f68000000", 11, "STOCK")],
                map_start=base_lo,
                map_end=base_hi,
            )
            defaults.update(kw)
            return self._build_raw_l36(des36, **defaults)

        ok0, msg0 = CIG.verify_raw_readback_guards_and_sites(
            36, des36, _good36(), self._parse_readcheck_like_ct6(36, _good36()), spec36
        )
        self.assertTrue(ok0, msg0)

        # CMP-H1: Strict full-line allowlist rejects 1/3-space smuggling, same-level apply, write/error tokens, contradictory sites summary
        for tag, extra_line in (
            ("1space_smuggle", " seg0 guard 0x00 4 DIFFERS ffffffff"),
            ("3space_smuggle", "   data site 0x05a00100 4 TARGET 00000000"),
            ("same_level_apply", f"== level 36: apply the sites of {des36} in appFw.so"),
            ("done_line", "DONE: every site holds the target bytes (apply)"),
            ("not_done_line", "NOT DONE: a step failed; every site this run touched was put back"),
            ("nothing_to_do", "NOTHING TO DO: every site already holds the target bytes (put back)"),
            ("undo_incomplete", "UNDO INCOMPLETE: main-processor memory may be partly changed"),
            ("written_and_read_back", "data site 0x5a00100: written and read back"),
            ("unreadable_at", "  UNREADABLE @ 0x5a00100"),
            ("write_fail", "  WRITE FAIL @ 0x5a00100"),
            ("mapped_block_at", "mapped block at 0x7f70000000 data at 0x7f70010000"),
            ("block_mapped", "block mapped: 0x7f70000000"),
            ("contradictory_sites_summary", "sites: 99 stock, 0 target"),
            ("contradictory_labels_summary", "sites: 4 stock, 0 target; label slots: 0 runtime text, 1 the file's"),
            ("foreign_mapping_line", "libEvil.so mapped at 0x7f50000000-0x7f51000000 r-xp"),
        ):
            with self.subTest(cmp_h1=tag):
                raw_b = _good36(extra_lines=[extra_line])
                self.assertFalse(
                    CIG.verify_raw_readback_guards_and_sites(36, des36, raw_b, self._parse_readcheck_like_ct6(36, raw_b), spec36)[0],
                    f"CMP-H1 must reject {tag}",
                )

        # Positive control: exact matching sites summary line IS accepted!
        raw_sum_ok = _good36(extra_lines=["sites: 4 stock, 0 target"])
        self.assertTrue(
            CIG.verify_raw_readback_guards_and_sites(36, des36, raw_sum_ok, self._parse_readcheck_like_ct6(36, raw_sum_ok), spec36)[0]
        )

        # CMP-H1: f36 write-side fields (done, undone, undo_incomplete, written, refused, nothing_to_do, put_back_by_the_undo) rejected!
        raw_ok = _good36()
        f_ok = self._parse_readcheck_like_ct6(36, raw_ok)
        for bad_field in ("done", "undone", "undo_incomplete", "written", "refused", "nothing_to_do", "put_back_by_the_undo"):
            f_bad = json.loads(json.dumps(f_ok))
            f_bad["level3638"][bad_field] = True
            self.assertFalse(CIG.verify_raw_readback_guards_and_sites(36, des36, raw_ok, f_bad, spec36)[0])

        # CMP-H2: pre-section rejects !! read failed -21 outside /proc/driver/pcie/ and rejects DIFFERS/block/NUL/non-ASCII
        for tag, pre_ls in (
            ("pcie_bang_under_maps", ["== file /proc/self/maps", "!! read failed -21", "== end 0 bytes"]),
            ("pre_block_in_place", ["== file /proc/version", "block in place at 0x7f70000000", "== end 0 bytes"]),
            ("pre_differs", ["== file /proc/version", "DIFFERS", "== end 0 bytes"]),
            ("pre_undo_incomplete", ["== file /proc/version", "UNDO INCOMPLETE", "== end 0 bytes"]),
        ):
            with self.subTest(cmp_h2=tag):
                raw_b = _good36(pre_lines=pre_ls)
                self.assertFalse(
                    CIG.verify_raw_readback_guards_and_sites(36, des36, raw_b, self._parse_readcheck_like_ct6(36, raw_b), spec36)[0]
                )

        # CMP-H3: anchored trailer (no glue onto verdict line), no NUL/non-ASCII, no leading zeros on lengths
        glued_body = raw_ok.split(b"== done, bytes written", 1)[0][:-1]
        glued_prefix = b"== done, bytes written before this line: "
        glued_raw = glued_body + glued_prefix + str(len(glued_body) + len(glued_prefix)).encode("ascii") + b"\n"
        self.assertFalse(CIG.verify_raw_readback_guards_and_sites(36, des36, glued_raw, self._parse_readcheck_like_ct6(36, glued_raw), spec36)[0])
        nul_raw = self._finalize_raw_readcheck(raw_ok.split(b"== done, bytes written", 1)[0].replace(b"no block in place", b"no block in place\x00"))
        self.assertFalse(CIG.verify_raw_readback_guards_and_sites(36, des36, nul_raw, self._parse_readcheck_like_ct6(36, nul_raw), spec36)[0])
        lead0_raw = self._finalize_raw_readcheck(raw_ok.split(b"== done, bytes written", 1)[0].replace(b"seg0 guard 0x00 4 ", b"seg0 guard 0x00 04 "))
        self.assertFalse(CIG.verify_raw_readback_guards_and_sites(36, des36, lead0_raw, self._parse_readcheck_like_ct6(36, lead0_raw), spec36)[0])

        # CMP-H4: unaligned mapping, tiny RX span, unaligned tree node
        for tag, kw in (
            ("unaligned_lo", dict(map_start=base_lo + 4, map_end=base_hi)),
            ("tiny_rx_span", dict(map_start=base_lo, map_end=base_lo + 0x1000)),
            ("unaligned_tree_node", dict(trees=[("0x07602f70", 7, "0x7f68000003", 11, "STOCK")])),
            ("null_tree_node", dict(trees=[("0x07602f70", 7, "0x00", 11, "STOCK")])),
        ):
            with self.subTest(cmp_h4=tag):
                raw_b = _good36(**kw)
                self.assertFalse(
                    CIG.verify_raw_readback_guards_and_sites(36, des36, raw_b, self._parse_readcheck_like_ct6(36, raw_b), spec36)[0]
                )

        # CMP-H5: collect_mod_site_ranges routes L18 libmpr.so rows to libmpr.so, NOT appFw.so!
        with tempfile.TemporaryDirectory() as td:
            exp_p = Path(td) / "exp.json"
            exp_p.write_text(json.dumps({
                "18:mp_test_v1": {
                    "level": 18,
                    "design": "mp_test_v1",
                    "library": "libmpr.so",
                    "guards": [["lm", 0, "0x1234", 4, "a" * 64]],
                    "sites": [["ld", 0, "0x5678", 4, "b" * 64]],
                    "section_counts": {"av_cam": {"guards": 0, "sites": 0}, "libmpr": {"guards": 1, "sites": 0}, "data_segment": {"guards": 0, "sites": 1}},
                },
            }), encoding="utf-8")
            ranges = CIG.collect_mod_site_ranges(expectations_path=exp_p, helper_dirs=[])
            self.assertIn((0x1234, 4, "mp_test_v1", "L18:lm:guards"), ranges["libmpr.so"])
            self.assertIn((0x5678, 4, "mp_test_v1", "L18:ld:sites"), ranges["libmpr.so"])
            self.assertEqual(ranges["appFw.so"], [])

        # CMP-M1 & M3: giant >2^64 rel_target no struct.error crash; malformed L18 section_counts no KeyError; conflicting alias pins; bool tree key/val
        self.assertFalse(CIG._verify_rel_ptr_pin({"value_sha256": "a" * 64}, 1 << 70, "a" * 64))
        bad_l18_spec = {
            "level": 18, "design": "bad_sc_v1", "library": "appFw.so",
            "guards": [self._pin_l18_row("bad_sc_v1", "lm", 0, "guard", "0x100", 4)],
            "sites": [self._pin_l18_row("bad_sc_v1", "lm", 1, "site", "0x200", 4)],
            "section_counts": {"av_cam": {"guards": True, "sites": 0}, "libmpr": {}, "data_segment": None},
        }
        raw18 = self._build_raw_l18("bad_sc_v1", guards=[("lm", 0, "0x0100", 4, "SAME")], sites=[("lm", 1, "0x0200", 4, "STOCK")])
        ok_sc, _ = CIG.verify_raw_readback_guards_and_sites(18, "bad_sc_v1", raw18, self._parse_readcheck_like_ct6(18, raw18), bad_l18_spec)
        self.assertFalse(ok_sc)
        with self.assertRaises(ValueError):
            CIG._parse_byte_row_pin_dict({"sha256": "a" * 64, "row_sha256": "b" * 64}, 4, "conflict")
        with self.assertRaises(ValueError):
            CIG._parse_rel_ptr_pin_dict({"expected_rel": "0x10", "old_target": "0x20"}, "conflict_rel")
        f_bool_tree = json.loads(json.dumps(f_ok))
        f_bool_tree["level3638"]["trees"] = [{"container": "0x7602f70", "key": True, "node": "0x7f68000000", "value": 11, "state": "STOCK"}]
        self.assertFalse(CIG.verify_raw_readback_guards_and_sites(36, des36, raw_ok, f_bool_tree, spec36)[0])

        # C-3 & C-4: verify_two_pass_recovery rejects expected_step_count=None/0, detects Pass1!=Pass2 ASLR drift,
        # checks RESULT_PATH hygiene, and ALWAYS runs final helper-absence audit on early return & except!
        probes, base_files = _make_synthetic_probes()
        lib_p = b"/tmp/jiritsu/libJit.so"
        res_p = b"/tmp_wbshd/readcheck_result.txt"
        cam0 = _FakeCameraFS(base_files)
        v_none = CIG.verify_two_pass_recovery(
            _FakeSession(), cam0, cam0.read, lib_p, lambda i: (True, "ok"), _FakeStopTest,
            applied_session_matched=True, all_putback_steps_ok=True, probes=probes, expected_step_count=None,
        )
        self.assertFalse(v_none["verified"])
        self.assertTrue(v_none["helper_absent"])

        # Stranded helper on early-return (all_putback_steps_ok=False) MUST be detected & flagged!
        cam_stranded = _FakeCameraFS({**base_files, lib_p: b"STUCK_LIB"})
        v_str = CIG.verify_two_pass_recovery(
            _FakeSession(), cam_stranded, cam_stranded.read, lib_p, lambda i: (True, "ok"), _FakeStopTest,
            applied_session_matched=True, all_putback_steps_ok=False, probes=probes, expected_step_count=1,
        )
        self.assertFalse(v_str["verified"])
        self.assertTrue(v_str["stranded_helper_detected"])
        self.assertIn("STILL PRESENT", v_str["reason"])

        # Pass 1 vs Pass 2 ASLR base drift MUST fail closed!
        fp1 = {"checked_keys": ["36:a"], "lib_bases": {"appFw.so": (0x7F62CD6000, 0x7F67E7D000)}, "av_cam_phys": None, "libobj_ops_ptr": None}
        fp2 = {"checked_keys": ["36:a"], "lib_bases": {"appFw.so": (0x7F63CD6000, 0x7F68E7D000)}, "av_cam_phys": None, "libobj_ops_ptr": None}
        v_aslr = CIG.verify_two_pass_recovery(
            _FakeSession(), cam0, cam0.read, lib_p, lambda i: (True, "ok", fp1 if i == 1 else fp2), _FakeStopTest,
            applied_session_matched=True, all_putback_steps_ok=True, probes=probes,
            expected_step_count=1, require_runtime_fingerprint=True,
        )
        self.assertFalse(v_aslr["verified"])
        self.assertIn("drifted", v_aslr["reason"])

        # Stale RESULT_PATH before Pass 1 MUST fail closed!
        cam_res = _FakeCameraFS({**base_files, res_p: b"stale"})
        v_res = CIG.verify_two_pass_recovery(
            _FakeSession(), cam_res, cam_res.read, lib_p, lambda i: (True, "ok", fp1), _FakeStopTest,
            applied_session_matched=True, all_putback_steps_ok=True, probes=probes,
            expected_step_count=1, result_path=res_p, require_runtime_fingerprint=True,
        )
        self.assertFalse(v_res["verified"])
        self.assertIn("stale readback result", v_res["reason"])

        # C-2 & H-3: in_progress manifest invalidates match; mid-putback manifest mutation refuses unlink; broken symlink refuses unlink; recovery nonce binding!
        with tempfile.TemporaryDirectory() as td:
            fake_OG = types.SimpleNamespace(PRIVATE=Path(td))
            s1 = [(37, "scope_osd_c2_v1", "a" * 64, "level3638", "Scopes")]
            self.assertTrue(SUITE._save_last_applied_suite(fake_OG, "verify-subset", "NTSC", s1, in_progress=True))
            loaded_ip = SUITE._load_last_applied_suite(fake_OG)
            self.assertIsNotNone(loaded_ip)
            self.assertTrue(loaded_ip["in_progress"])
            self.assertFalse(SUITE._match_last_applied_suite(loaded_ip, "verify-subset", "NTSC", s1))

            self.assertTrue(SUITE._save_last_applied_suite(fake_OG, "verify-subset", "NTSC", s1, in_progress=False))
            snap_sha = SUITE._manifest_sha256(fake_OG)
            self.assertIsNotNone(snap_sha)
            # Mutate manifest mid-putback -> _clear_last_applied_suite refuses to unlink!
            SUITE._last_applied_suite_path(fake_OG).write_text('{"mutated": true}\n', encoding="utf-8")
            self.assertFalse(SUITE._clear_last_applied_suite(fake_OG, expected_sha256=snap_sha))
            self.assertTrue(SUITE._last_applied_suite_path(fake_OG).is_file())

            # Valid recovery nonce binding in _finalize_putback_decision!
            self.assertTrue(SUITE._save_last_applied_suite(fake_OG, "verify-subset", "NTSC", s1, in_progress=False))
            snap2 = SUITE._manifest_sha256(fake_OG)
            nonce = "0123456789abcdef0123456789abcdef"
            restored_rec = {
                "status": "restored", "verified": True, "fresh_readback_covers_all_steps": True,
                "uncovered_steps": [], "fresh_stock_calls": 2, "helper_absent": True,
                "stranded_helper_detected": False, "runtime_continuity_verified": True, "reason": "ok",
            }
            buf_n = io.StringIO()
            with contextlib.redirect_stdout(buf_n):
                rc_n = SUITE._finalize_putback_decision(
                    fake_OG, [(38, "scope_osd_c2_v1", "b" * 64, "level3638", "pb")], 1, [], restored_rec, CIG,
                    expected_manifest_sha=snap2, recovery_nonce=nonce,
                )
            self.assertEqual(rc_n, 0)
            self.assertIn(f"\n{CIG.RECOVERY_TOKEN_RESTORED} [nonce={nonce}]\n", "\n" + buf_n.getvalue())
            # Invalid nonce rejected by validate_cli_args!
            ap = SUITE.build_arg_parser()
            with self.assertRaises(SystemExit):
                SUITE.validate_cli_args(ap.parse_args(["--recovery-nonce", "NOT-HEX!"]))

        # C-1: StopTest inside _run_putback_one_session routes cleanly to RECOVERY_STATUS: UNVERIFIED (rc=1, no UnboundLocalError!)
        with tempfile.TemporaryDirectory() as td_c1:
            class _FakeStopTestC1(Exception):
                pass
            class _FakeSessC1:
                def __init__(self, *_a, **_kw):
                    self.results = {}
                    self.status = "completed"
                def __enter__(self):
                    return self
                def __exit__(self, exc_type, exc, tb):
                    if exc_type is _FakeStopTestC1:
                        self.status = "stopped"
                        return True
                    return False
                def say(self, *_a, **_kw):
                    pass
            class _FakeAdapterC1:
                def __init__(self, _R, _c, soft=(), name="pb"):
                    self.name = name
                def key(self, step):
                    return step[1]
                def pin(self, step):
                    return step[2]
                def prepare(self, _step):
                    return b"FAKE_ELF"
                def offline_checks(self, _step, _lib):
                    pass
            fake_c_c1 = types.SimpleNamespace(
                Session=_FakeSessC1,
                StopTest=_FakeStopTestC1,
                EXPECTED_FIRMWARE="2.01",
                print_pnp=lambda *_a, **_kw: None,
            )
            fake_R_c1 = types.SimpleNamespace(
                PATHS=(),
                RESULT_PATH=b"/tmp_wbshd/readcheck_result.txt",
                LIB_PATH=b"/tmp/jiritsu/libJit.so",
                KNOWN_LIBS={},
                known_answer=lambda s, c: None,
                read=lambda c, p: (False, b""),
                service_session=lambda *_a, **_kw: (_ for _ in ()).throw(_FakeStopTestC1("USB drop")),
            )
            fake_osn_c1 = types.SimpleNamespace(
                DesignAdapter=_FakeAdapterC1,
                libraries=lambda steps, ad: {ad.key(s): b"FAKE_ELF" for s in steps},
                selftest=lambda steps, libs, ad: ([], []),
                known_libs=lambda steps, ad: {},
                body=lambda *_a, **_kw: None,
            )
            fake_svc_c1 = types.SimpleNamespace(
                SENSER_PIDS=(0x0336,),
                libusb_devices=lambda: ([], [(0x054C, 0x0336)]),
                connect=lambda _sess: (_ for _ in ()).throw(_FakeStopTestC1("simulated USB disconnect")),
            )
            pb_step_c1 = (38, "scope_osd_c2_v1", "b" * 64, "level3638", "pb")
            fake_P_c1 = types.SimpleNamespace(
                MODEL="ILCE-7CM2",
                PINS={(38, "scope_osd_c2_v1"): "b" * 64, (36, "scope_osd_c2_v1"): "c" * 64},
            )
            fake_OG_c1 = types.SimpleNamespace(
                PRIVATE=Path(td_c1),
                wait_for_drive=lambda first=True: True,
                one_session_modules=lambda: (fake_c_c1, fake_R_c1, fake_osn_c1),
            )
            saved_svc = sys.modules.get("ct1_stage2_service")
            sys.modules["ct1_stage2_service"] = fake_svc_c1
            try:
                done_c1, ref_c1, rec_c1 = SUITE._run_putback_one_session(
                    [pb_step_c1], "2.01", "NTSC", None, fake_OG_c1, fake_P_c1,
                    applied_session_matched=True,
                    expected_readback_specs={(36, "scope_osd_c2_v1"): spec36},
                )
            finally:
                if saved_svc is None:
                    sys.modules.pop("ct1_stage2_service", None)
                else:
                    sys.modules["ct1_stage2_service"] = saved_svc
            self.assertEqual(done_c1, 0)
            self.assertFalse(rec_c1["verified"])
            self.assertEqual(rec_c1["status"], "unverified")
            buf_c1 = io.StringIO()
            with contextlib.redirect_stdout(buf_c1):
                rc_c1 = SUITE._finalize_putback_decision(fake_OG_c1, [pb_step_c1], done_c1, ref_c1, rec_c1, CIG)
            self.assertEqual(rc_c1, 1)
            self.assertIn(CIG.RECOVERY_TOKEN_UNVERIFIED, buf_c1.getvalue())
            self.assertNotIn(CIG.RECOVERY_TOKEN_RESTORED, buf_c1.getvalue())

        # M-2: install_identity_gate does NOT set _a7cii_msc_pid_gate_installed when service.connect is missing
        fake_r2 = types.SimpleNamespace(PATHS=(), known_answer=lambda s, c: None, read=lambda c, p: (False, b""))
        fake_c2 = types.SimpleNamespace(StopTest=_FakeStopTest)
        fake_svc_no_conn = types.SimpleNamespace(SENSER_PIDS=())
        CIG.install_identity_gate(fake_r2, fake_c2, fake_svc_no_conn, service_required=False)
        self.assertFalse(getattr(fake_svc_no_conn, "_a7cii_msc_pid_gate_installed", False))

        # C-4 / H-1: dump_wave10_telemetry health check rejects helper residue even when done == expected!
        res_residue = {
            "one_session": {
                "done": 1,
                "stopped_at": None,
                "steps": [{"step": "og_menu_c2_v1", "ok": True, "ct6": {"library_on_camera_after": True}}],
            }
        }
        self.assertFalse(DWT._check_one_session_live_health(res_residue, 1, "test_residue"))



    def test_beat_nelson_phase2_closure_all_9_items(self) -> None:
        """Regression suite for Beat-Nelson Phase 2 closure (#101 P2-1..P2-4 + #102 CMP2-H1/M1/M2/L1/L2)."""
        import apply_a7cii_suite as SUITE  # noqa: E402

        # --- CMP2-H1 (a): readcheck.c:3710 data-label tallying AND custom loader tallying BOTH pass; arbitrary wrong counts rejected ---
        des_dl = "phase2_dl_v1"
        spec_dl = {
            "level": 36,
            "design": des_dl,
            "library": "appFw.so",
            "guards": [self._pin_l36_row(des_dl, "seg0", "guard", "0x0", 4, "01020304")],
            "sites": [self._pin_l36_row(des_dl, "data", "site", "0x5a00100", 4, "aabbccdd")],
            "labels": [
                self._pin_l36_row(des_dl, "seg0", "label", "0x100", 4, "11111111"),
                self._pin_l36_row(des_dl, "data", "label", "0x5a00080", 4, "22222222"),
                self._pin_l36_row(des_dl, "data", "label", "0x5a00090", 4, "33333333"),
            ],
            "pointers": [],
            "relptrs": [],
            "trees": [],
            "pointer_count": 0,
            "tree_count": 0,
        }
        dl_kw = dict(
            guards=[("seg0", "0x00", 4, "SAME", "01020304")],
            sites=[("data", "0x05a00100", 4, "STOCK", "aabbccdd")],
            labels=[
                ("seg0", "0x0100", 4, "FILE", "11111111"),
                ("data", "0x05a00080", 4, "FILE", "22222222"),
                ("data", "0x05a00090", 4, "FILE", "33333333"),
            ],
        )
        # Custom loader style: (1 stock, 3 file labels)
        raw_cust = self._build_raw_l36(des_dl, **dl_kw, sites_summary_line="sites: 1 stock, 0 target; label slots: 0 runtime text, 3 the file's")
        self.assertTrue(CIG.verify_raw_readback_guards_and_sites(36, des_dl, raw_cust, self._parse_readcheck_like_ct6(36, raw_cust), spec_dl)[0])
        # Upstream readcheck.c:3710 style: (1 + 2 data labels = 3 stock, 1 seg0 label)
        raw_rc = self._build_raw_l36(des_dl, **dl_kw, sites_summary_line="sites: 3 stock, 0 target; label slots: 0 runtime text, 1 the file's")
        self.assertTrue(CIG.verify_raw_readback_guards_and_sites(36, des_dl, raw_rc, self._parse_readcheck_like_ct6(36, raw_rc), spec_dl)[0])
        # Contradictory intermediate count (2 stock, 2 file) MUST fail closed!
        raw_bad_dl = self._build_raw_l36(des_dl, **dl_kw, sites_summary_line="sites: 2 stock, 0 target; label slots: 0 runtime text, 2 the file's")
        self.assertFalse(CIG.verify_raw_readback_guards_and_sites(36, des_dl, raw_bad_dl, self._parse_readcheck_like_ct6(36, raw_bad_dl), spec_dl)[0])
        # Omitted label slots when seg0_labels == 1 MUST fail closed!
        raw_bad_nolbl = self._build_raw_l36(des_dl, **dl_kw, sites_summary_line="sites: 3 stock, 0 target")
        self.assertFalse(CIG.verify_raw_readback_guards_and_sites(36, des_dl, raw_bad_nolbl, self._parse_readcheck_like_ct6(36, raw_bad_nolbl), spec_dl)[0])

        # --- CMP2-H1 (b): stills_fx_c2_v1 alternate summary + optional no_block_in_place strictly scoped to 3 designs ---
        spec_sfx = {
            "level": 36, "design": "stills_fx_c2_v1", "library": "appFw.so",
            "guards": [self._pin_l36_row("stills_fx_c2_v1", "seg0", "guard", "0x0", 4, "01020304")],
            "sites": [self._pin_l36_row("stills_fx_c2_v1", "data", "site", "0x5a00100", 4, "aabbccdd")],
            "labels": [], "pointers": [], "relptrs": [], "trees": [], "pointer_count": 0, "tree_count": 0,
        }
        raw_sfx = self._build_raw_l36(
            "stills_fx_c2_v1",
            guards=[("seg0", "0x00", 4, "SAME", "01020304")],
            sites=[("data", "0x05a00100", 4, "STOCK", "aabbccdd")],
            omit_no_block=True,
            sites_summary_line="sites stock=1 target=0 runtime=0 bad=0",
        )
        self.assertTrue(CIG.verify_raw_readback_guards_and_sites(36, "stills_fx_c2_v1", raw_sfx, self._parse_readcheck_like_ct6(36, raw_sfx), spec_sfx)[0])
        # Non-allowlisted design omitting no_block_in_place OR using stills_fx summary MUST fail closed!
        raw_nonallow_nob = self._build_raw_l36(des_dl, **dl_kw, omit_no_block=True, sites_summary_line="sites: 3 stock, 0 target; label slots: 0 runtime text, 1 the file's")
        self.assertFalse(CIG.verify_raw_readback_guards_and_sites(36, des_dl, raw_nonallow_nob, self._parse_readcheck_like_ct6(36, raw_nonallow_nob), spec_dl)[0])
        raw_nonallow_sfx = self._build_raw_l36(des_dl, **dl_kw, sites_summary_line="sites stock=1 target=0 runtime=0 bad=0")
        self.assertFalse(CIG.verify_raw_readback_guards_and_sites(36, des_dl, raw_nonallow_sfx, self._parse_readcheck_like_ct6(36, raw_nonallow_sfx), spec_dl)[0])

        # --- CMP2-L1: Omitting L36 sites summary OR omitting L18 summary lines MUST fail closed! ---
        raw_no_sum36 = self._build_raw_l36(des_dl, **dl_kw, sites_summary_line=None)
        self.assertFalse(CIG.verify_raw_readback_guards_and_sites(36, des_dl, raw_no_sum36, self._parse_readcheck_like_ct6(36, raw_no_sum36), spec_dl)[0])
        spec18_s = {
            "level": 18, "design": "p2_l18_v1", "library": "appFw.so",
            "guards": [self._pin_l18_row("p2_l18_v1", "av", 0, "guard", "0x100", 4), self._pin_l18_row("p2_l18_v1", "lm", 0, "guard", "0x200", 4)],
            "sites": [self._pin_l18_row("p2_l18_v1", "lm", 1, "site", "0x300", 4)],
            "section_counts": {"av_cam": {"guards": 1, "sites": 0}, "libmpr": {"guards": 1, "sites": 1}, "data_segment": None},
        }
        raw18_nosum = self._build_raw_l18(
            "p2_l18_v1",
            guards=[("av", 0, "0x100", 4, "SAME"), ("lm", 0, "0x200", 4, "SAME")],
            sites=[("lm", 1, "0x300", 4, "STOCK")],
            emit_summaries=False,
        )
        self.assertFalse(CIG.verify_raw_readback_guards_and_sites(18, "p2_l18_v1", raw18_nosum, self._parse_readcheck_like_ct6(18, raw18_nosum), spec18_s)[0])

        # --- CMP2-M1: Overlapping library RX ranges + libsencore.so before appFw.so MUST fail closed! ---
        spec_sc = {
            "level": 36, "design": "scope_osd_c2_v1", "library": "appFw.so + libObj.so",
            "guards": [self._pin_l36_row("scope_osd_c2_v1", "seg0", "guard", "0x0", 16)],
            "sites": [self._pin_l36_row("scope_osd_c2_v1", "data", "site", "0x5a00100", 4)],
            "labels": [], "pointers": [], "relptrs": [], "trees": [],
            "libobj_hooks": self._pin_libobj_hooks("scope_osd_c2_v1"),
            "libobj_guards": self._pin_libobj_guards("scope_osd_c2_v1"),
            "pointer_count": 0, "tree_count": 0,
        }
        # Overlapping libObj.so range inside appFw.so (0x7f62cd6000-0x7f67e7d000)
        raw_overlap = self._build_raw_l36(
            "scope_osd_c2_v1", library="appFw.so + libObj.so",
            guards=[("seg0", "0x00", 16, "SAME")], sites=[("data", "0x05a00100", 4, "STOCK")],
            extra_lines=[
                "libObj.so mapped at 0x7f62cd6000-0x7f63000000 r-xp",
                "libsencore.so mapped at 0x7f60800000-0x7f60840000 r-xp",
                *self._synth_libobj_guard_lines(),
                "  libObj guards SAME, ops_ptr=0x7f60000000",
                "  libObj ops[+0x20] is_dirty 0x7f60000020 0x7f62e2fc28 STOCK",
                "  libObj ops[+0xc8] preswap  0x7f600000c8 0x7f62e2fd80 STOCK",
            ],
        )
        self.assertFalse(CIG.verify_raw_readback_guards_and_sites(36, "scope_osd_c2_v1", raw_overlap, self._parse_readcheck_like_ct6(36, raw_overlap), spec_sc)[0])
        # libsencore.so appearing BEFORE appFw.so
        raw_order_ok = self._build_raw_l36(
            "scope_osd_c2_v1", library="appFw.so + libObj.so",
            guards=[("seg0", "0x00", 16, "SAME")], sites=[("data", "0x05a00100", 4, "STOCK")],
            extra_lines=[
                "libObj.so mapped at 0x7f61000000-0x7f612dc000 r-xp",
                "libsencore.so mapped at 0x7f60800000-0x7f60840000 r-xp",
                *self._synth_libobj_guard_lines(),
                "  libObj guards SAME, ops_ptr=0x7f60000000",
                "  libObj ops[+0x20] is_dirty 0x7f60000020 0x7f61159c28 STOCK",
                "  libObj ops[+0xc8] preswap  0x7f600000c8 0x7f61159d80 STOCK",
            ],
        )
        raw_sencore_first = self._finalize_raw_readcheck(
            raw_order_ok.split(b"== done, bytes written", 1)[0]
            .replace(b"libsencore.so mapped at 0x7f60800000-0x7f60840000 r-xp\n", b"")
            .replace(b"appFw.so mapped at ", b"libsencore.so mapped at 0x7f60800000-0x7f60840000 r-xp\nappFw.so mapped at ", 1)
        )
        self.assertFalse(CIG.verify_raw_readback_guards_and_sites(36, "scope_osd_c2_v1", raw_sencore_first, self._parse_readcheck_like_ct6(36, raw_sencore_first), spec_sc)[0])

        # --- CMP2-M2: pre-section smuggling (TARGET/UNREADABLE/MISMATCH/== done,) and unclosed == file block MUST fail closed! ---
        for p2_tag, pre_ls in (
            ("smuggle_target", ["== file /proc/version", "  seg0 site 0x0 4 TARGET deadbeef", "== end 32 bytes"]),
            ("smuggle_unread", ["== file /proc/version", "  UNREADABLE @ 0x0", "== end 16 bytes"]),
            ("smuggle_done", ["== file /proc/version", "== done, bytes written before this line: 0", "== end 0 bytes"]),
            ("unclosed_pcie_file", ["== file /proc/driver/pcie/fake", "!! read failed -21"]),
            ("stray_after_end", ["== file /proc/driver/pcie/a", "== end 0 bytes", "!! read failed -21"]),
        ):
            with self.subTest(cmp2_m2=p2_tag):
                raw_pre_bad = self._build_raw_l36(des_dl, **dl_kw, pre_lines=pre_ls)
                self.assertFalse(CIG.verify_raw_readback_guards_and_sites(36, des_dl, raw_pre_bad, self._parse_readcheck_like_ct6(36, raw_pre_bad), spec_dl)[0])
        # Positive control: genuine closed == file /proc/driver/pcie/<x> with !! read failed -21 + == end 0 bytes + == dir /proc/driver/pcie PASSES!
        raw_pre_ok = self._build_raw_l36(
            des_dl, **dl_kw,
            pre_lines=["== dir /proc/driver/pcie", "ep0", "== file /proc/driver/pcie/ep0", "!! read failed -21", "== end 0 bytes"],
        )
        self.assertTrue(CIG.verify_raw_readback_guards_and_sites(36, des_dl, raw_pre_ok, self._parse_readcheck_like_ct6(36, raw_pre_ok), spec_dl)[0])

        # --- CMP2-L2: parsed tree node None/mismatch, underscore hex, conflicting sec/off/len aliases, preswap 10 spaces ---
        spec_tr = {
            "level": 36, "design": "p2_tr_v1", "library": "appFw.so",
            "guards": [self._pin_l36_row("p2_tr_v1", "seg0", "guard", "0x0", 4, "01020304")],
            "sites": [], "labels": [], "pointers": [], "relptrs": [],
            "trees": [["0x7602f70", 7, 11]], "pointer_count": 0, "tree_count": 1,
        }
        raw_tr = self._build_raw_l36("p2_tr_v1", guards=[("seg0", "0x00", 4, "SAME", "01020304")], sites=[], trees=[("0x07602f70", 7, "0x7f68000000", 11, "STOCK")])
        f_tr_none = self._parse_readcheck_like_ct6(36, raw_tr)
        f_tr_none["level3638"]["trees"][0]["node"] = None
        self.assertFalse(CIG.verify_raw_readback_guards_and_sites(36, "p2_tr_v1", raw_tr, f_tr_none, spec_tr)[0])
        f_tr_shift = self._parse_readcheck_like_ct6(36, raw_tr)
        f_tr_shift["level3638"]["trees"][0]["node"] = "0x7f68000040"
        self.assertFalse(CIG.verify_raw_readback_guards_and_sites(36, "p2_tr_v1", raw_tr, f_tr_shift, spec_tr)[0])
        with self.assertRaises(ValueError):
            CIG._parse_hex_offset("0x7f62_cd6000")
        with self.assertRaises(ValueError):
            CIG._parse_l36_byte_spec_rows([{"sec": "seg0", "section": "data", "off": "0x0", "len": 4, "sha256": "a" * 64}], "guard")
        with self.assertRaises(ValueError):
            CIG._parse_l36_byte_spec_rows([{"sec": "seg0", "off": "0x0", "offset": "0x4", "len": 4, "sha256": "a" * 64}], "guard")
        with self.assertRaises(ValueError):
            CIG._parse_l36_byte_spec_rows([{"sec": "seg0", "off": "0x0", "len": 4, "length": 8, "sha256": "a" * 64}], "guard")
        # CMP3-L1: conflicting offset/length aliases in dict-form libobj_guards must be rejected cleanly
        _lg_base = [
            {"name": nm, "off": "0x10", "len": 4, "sha256": "a" * 64}
            for nm in CIG.LIBOBJ_GUARD_NAMES
        ]
        self.assertEqual(len(CIG._parse_libobj_guard_pins(_lg_base, "scope_osd_c2_v1")), len(CIG.LIBOBJ_GUARD_NAMES))
        _lg_agree = [dict(r) for r in _lg_base]
        _lg_agree[0].update({"offset": "0x10", "length": 4})
        self.assertEqual(len(CIG._parse_libobj_guard_pins(_lg_agree, "scope_osd_c2_v1")), len(CIG.LIBOBJ_GUARD_NAMES))
        _lg_bad_off = [dict(r) for r in _lg_base]
        _lg_bad_off[0]["offset"] = "0x20"
        with self.assertRaises(ValueError):
            CIG._parse_libobj_guard_pins(_lg_bad_off, "scope_osd_c2_v1")
        _lg_bad_len = [dict(r) for r in _lg_base]
        _lg_bad_len[0]["length"] = 8
        with self.assertRaises(ValueError):
            CIG._parse_libobj_guard_pins(_lg_bad_len, "scope_osd_c2_v1")
        raw_preswap_10sp = self._finalize_raw_readcheck(
            raw_order_ok.split(b"== done, bytes written", 1)[0].replace(b"preswap  0x", b"preswap          0x")
        )
        self.assertFalse(CIG.verify_raw_readback_guards_and_sites(36, "scope_osd_c2_v1", raw_preswap_10sp, self._parse_readcheck_like_ct6(36, raw_preswap_10sp), spec_sc)[0])

        # --- P2-2 & P2-4: H-4 R.DESIGN_LIBS sync for local_pins.json AND independent residue reporting when ok=False ---
        with tempfile.TemporaryDirectory() as td_p2:
            tdp = Path(td_p2)
            local_so_bytes = b"LOCAL_L36_SYNTH_ELF"
            local_l36_sha = hashlib.sha256(local_so_bytes).hexdigest()
            local_l38_sha = "2" * 64
            (tdp / "libJit_c2_level36_scope_osd_c2_v1.so").write_bytes(local_so_bytes)
            seen_design_libs: dict = {"scope_osd_c2_v1": {36: ("../helper_c2/libJit_c2_level36_scope_osd_c2_v1.so", "9" * 64)}}
            class _StopP2(Exception):
                pass
            class _SessP2:
                def __init__(self, *_a, **_kw):
                    self.results = {}
                def __enter__(self):
                    return self
                def __exit__(self, et, ev, tb):
                    return et is _StopP2
                def say(self, *_a):
                    pass
            class _AdP2:
                def __init__(self, R_m, c_m, soft=(), name="pb"):
                    self.R = R_m
                    self.name = name
                def key(self, s): return s[1]
                def pin(self, s): return s[2]
                def prepare(self, s):
                    # Verify R.DESIGN_LIBS matches s[2] just like upstream one_session.py:33-35!
                    if s[0] == 36:
                        entry = self.R.DESIGN_LIBS.get(s[1], {}).get(s[0])
                        if not entry or entry[1] != s[2]:
                            raise SystemExit("apply's pin is not the runner's")
                    return b"FAKE"
                def offline_checks(self, _s, _b): pass
            fake_c_p2 = types.SimpleNamespace(Session=_SessP2, StopTest=_StopP2, EXPECTED_FIRMWARE="2.01", print_pnp=lambda *a: None)
            fake_R_p2 = types.SimpleNamespace(
                PATHS=(), RESULT_PATH=b"/tmp_wbshd/readcheck_result.txt", LIB_PATH=b"/tmp/jiritsu/libJit.so",
                KNOWN_LIBS={}, DESIGN_LIBS=seen_design_libs,
                known_answer=lambda s, c: None, read=lambda c, p: (False, b""),
                service_session=lambda s, i, fn, b: fn(i),
            )
            def _osn_body_p24(sess, cam, plan, libs, ad, first_clear=None):
                sess.results["one_session"] = {
                    "steps": [{"step": "scope_osd_c2_v1", "ok": False, "text": "refused", "ct6": {"library_on_camera_after": True}}],
                    "stopped_at": None,
                }
            fake_osn_p2 = types.SimpleNamespace(
                DesignAdapter=_AdP2, libraries=lambda st, ad: {ad.key(s): b"FAKE" for s in st},
                selftest=lambda st, lb, ad: ([], []), known_libs=lambda st, ad: {},
                body=_osn_body_p24, StepSession=lambda s, n: s,
            )
            fake_svc_p2 = types.SimpleNamespace(
                SENSER_PIDS=(0x0336,), libusb_devices=lambda: ([], [types.SimpleNamespace(idVendor=0x054C, idProduct=0x0336)]),
                connect=lambda s: types.SimpleNamespace(getId=lambda: (0x054C, 0x0336)),
            )
            pb_st = (38, "scope_osd_c2_v1", local_l38_sha, "level3638", "pb")
            fake_P_p2 = types.SimpleNamespace(MODEL="ILCE-7CM2", PINS={(38, "scope_osd_c2_v1"): local_l38_sha, (36, "scope_osd_c2_v1"): "9" * 64})
            fake_OG_p2 = types.SimpleNamespace(PRIVATE=tdp, wait_for_drive=lambda first=True: True, one_session_modules=lambda: (fake_c_p2, fake_R_p2, fake_osn_p2))
            saved_s2 = sys.modules.get("ct1_stage2_service")
            orig_load_lp = SUITE._load_local_pins
            orig_ecc = SUITE.ensure_custom_copied
            orig_kit_c2 = SUITE.KIT_C2
            orig_v_elf = SUITE._verify_local_elf_so
            sys.modules["ct1_stage2_service"] = fake_svc_p2
            SUITE._load_local_pins = lambda _args=None: {(36, "scope_osd_c2_v1"): local_l36_sha}
            SUITE.ensure_custom_copied = lambda *_a, **_kw: None
            SUITE.KIT_C2 = tdp
            SUITE._verify_local_elf_so = lambda _p, _s: True
            try:
                done_p2, ref_p2, rec_p2 = SUITE._run_putback_one_session(
                    [pb_st], "2.01", "NTSC", None, fake_OG_p2, fake_P_p2,
                    applied_session_matched=True,
                    expected_readback_specs={(36, "scope_osd_c2_v1"): spec_sc},
                    strict_pins=False,
                )
            finally:
                SUITE._load_local_pins = orig_load_lp
                SUITE.ensure_custom_copied = orig_ecc
                SUITE.KIT_C2 = orig_kit_c2
                SUITE._verify_local_elf_so = orig_v_elf
                if saved_s2 is None:
                    sys.modules.pop("ct1_stage2_service", None)
                else:
                    sys.modules["ct1_stage2_service"] = saved_s2
            # P2-2: R.DESIGN_LIBS was synced to local_l36_sha so check step is covered (uncovered_steps == [])!
            self.assertEqual(seen_design_libs["scope_osd_c2_v1"][36][1], local_l36_sha)
            self.assertEqual(rec_p2["uncovered_steps"], [])
            # P2-4: BOTH ok=False AND has_residue=True reported in ref_p2!
            self.assertEqual(done_p2, 0)
            self.assertEqual(len(ref_p2), 2)
            self.assertTrue(any("not confirmed deleted" in r[2] for r in ref_p2))

        # --- P2-1: _tracked_service_session MUST exclude offline SimDriver & write=False / stage=='simulated' sessions ---
        suite_src = (REPO_ROOT / "tools" / "apply_a7cii_suite.py").read_text(encoding="utf-8")
        idx_ts = suite_src.index("def _tracked_service_session(")
        ts_body = suite_src[idx_ts : idx_ts + 500]
        self.assertIn("SimDriver", ts_body)
        self.assertIn('"simulated"', ts_body)
        self.assertIn('"write"', ts_body)


if __name__ == "__main__":
    unittest.main(verbosity=2)
