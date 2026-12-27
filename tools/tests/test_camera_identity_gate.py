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
import os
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

        # Case 6: Transport error (e.g. OSError / USBTimeoutError) stops remaining binary reads cleanly
        cam_timeout = _FakeCameraFS(files_ok, fail_paths={b"../../cp/cpapp-b.bin"})
        sess_to = _FakeSession()
        res_to = CIG.verify_camera_identity(
            sess_to, cam_timeout, cam_timeout.read, _FakeStopTest,
            probes=probes, binary_probes=bin_probes, tag="probe_live", collect_all=True,
        )
        self.assertTrue(res_to["verified"])
        self.assertEqual(len(res_to["binary_fingerprints"]), 2)
        self.assertEqual(res_to["binary_fingerprints"][1]["status"], "unavail")
        self.assertNotIn(b"../../usr/lib/appFw.so", cam_timeout.reads)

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



    def test_putback_requires_fresh_stock_readback_for_every_applied_step(self) -> None:
        """Regression suite for Nelson's v44.0 put-back verification findings (CI clean-room safe)."""
        import apply_a7cii_suite as SUITE  # noqa: E402

        synth_probes, synth_files = _make_synthetic_probes()
        lib_path = b"/tmp/jiritsu/libJit.so"

        def _l36_ready_ct6(res_sha: str, *, target_sites: int = 0) -> dict:
            return {
                "library_on_camera_after": False,
                "result": {
                    "complete": True,
                    "sha256": res_sha,
                    "level3638": {
                        "verdict": "READY",
                        "sites": {"stock": 3 - target_sites, "target": target_sites, "other": 0},
                        "guards": {"same": 2, "differs": 0},
                        "pointers": {"stock": 1, "target": 0, "other": 0},
                        "trees": [{"container": "0x10", "key": 1, "node": "0x20", "value": 0, "state": "STOCK"}],
                        "labels": {"file": 1, "runtime": 0, "other": 0},
                        "block": None,
                        "not_stock": [],
                        "problems": [],
                    },
                },
            }

        def _l18_ready_ct6(res_sha: str) -> dict:
            return {
                "library_on_camera_after": False,
                "result": {
                    "complete": True,
                    "sha256": res_sha,
                    "level18": {
                        "verdict": "READY",
                        "av_cam": {"same": 1, "differs": 0, "stock": 2, "target": 0, "other": 0},
                        "libmpr": {"same": 2, "differs": 0, "stock": 3, "target": 0, "other": 0},
                        "data_segment": None,
                        "not_stock": [],
                        "problems": [],
                    },
                },
            }

        def _run_simulated_putback(
            *,
            pb_steps: list[tuple],
            apply_steps: list[tuple],
            pins: dict[tuple[int, str], str],
            available_libs: dict[tuple[int, str], bytes],
            readback_ct6_fn,
        ) -> dict:
            with tempfile.TemporaryDirectory() as tmpdir:
                tmp_path = Path(tmpdir)
                cam = _FakeCameraFS(synth_files)
                cam.getId = lambda: (0x054C, 0x0336)  # type: ignore[attr-defined]
                fresh_call_log: list[tuple[int, str, str | None]] = []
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
                    ss.results["ct6"] = readback_ct6_fn(fake_R.LEVEL, fake_R.DESIGN, call_idx)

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
                        pb_steps, "2.01", "NTSC", None, fake_OG, fake_P,
                        applied_session_matched=True,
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
                    "cam_reads": list(cam.reads),
                    "session_results": dict(sessions_seen[-1].results) if sessions_seen else {},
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
            res = _run_simulated_putback(
                pb_steps=[step_l20],
                apply_steps=[(19, "mock_l20_no_l18", sha_l20_no18, "level1920", "Apply L19")],
                pins={(20, "mock_l20_no_l18"): sha_l20_no18},
                available_libs={(20, "mock_l20_no_l18"): b"L20_BYTES"},
                readback_ct6_fn=lambda lv, des, idx: _l18_ready_ct6(f"sha_{idx}"),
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
            res = _run_simulated_putback(
                pb_steps=[step_l38],
                apply_steps=[(37, "mock_l38_no_l36", sha_l38_no36, "level3638", "Apply L37")],
                pins={(38, "mock_l38_no_l36"): sha_l38_no36},
                available_libs={(38, "mock_l38_no_l36"): b"L38_BYTES"},
                readback_ct6_fn=lambda lv, des, idx: _l36_ready_ct6(f"sha_{idx}"),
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
            res = _run_simulated_putback(
                pb_steps=[st_a, st_b],
                apply_steps=[(19, "mock_l20_no_l18", sha_l20_no18, "level1920", "A"), (37, "mock_l38_a", sha_l38_a, "level3638", "B")],
                pins={(38, "mock_l38_a"): sha_l38_a, (36, "mock_l38_a"): sha_l36_a, (20, "mock_l20_no_l18"): sha_l20_no18},
                available_libs={(38, "mock_l38_a"): b"L38A", (36, "mock_l38_a"): b"L36A", (20, "mock_l20_no_l18"): b"L20"},
                readback_ct6_fn=lambda lv, des, idx: _l36_ready_ct6(f"sha_{idx}"),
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

        # 4. Positive control: 1 covered L38 step with matching L36 pin -> 2 fresh calls, 2 readings, 4 identity/helper checks, RESTORED, cleared, exit 0
        with self.subTest(case="positive_1x_l38_with_l36"):
            st_a = (38, "mock_l38_a", sha_l38_a, "level3638", "Put back L38 A")
            res = _run_simulated_putback(
                pb_steps=[st_a],
                apply_steps=[(37, "mock_l38_a", sha_l38_a, "level3638", "Apply L37 A")],
                pins={(38, "mock_l38_a"): sha_l38_a, (36, "mock_l38_a"): sha_l36_a},
                available_libs={(38, "mock_l38_a"): b"L38A", (36, "mock_l38_a"): b"L36A"},
                readback_ct6_fn=lambda lv, des, idx: _l36_ready_ct6(f"l36_sha_{idx}"),
            )
            self.assertEqual(res["rc"], 0)
            self.assertEqual(res["recovery"]["fresh_stock_calls"], 2)
            self.assertEqual(len(res["fresh_call_log"]), 2)
            self.assertEqual(res["fresh_call_log"], [(36, "mock_l38_a", "pb_res_1"), (36, "mock_l38_a", "l36_sha_1")])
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
            res = _run_simulated_putback(
                pb_steps=[st_a, st_b],
                apply_steps=[(37, "mock_l38_b", sha_l38_b, "level3638", "B"), (37, "mock_l38_a", sha_l38_a, "level3638", "A")],
                pins={(38, "mock_l38_a"): sha_l38_a, (36, "mock_l38_a"): sha_l36_a, (38, "mock_l38_b"): sha_l38_b, (36, "mock_l38_b"): sha_l36_b},
                available_libs={(38, "mock_l38_a"): b"L38A", (36, "mock_l38_a"): b"L36A", (38, "mock_l38_b"): b"L38B", (36, "mock_l38_b"): b"L36B"},
                readback_ct6_fn=lambda lv, des, idx: _l36_ready_ct6(f"l36_sha_{idx}"),
            )
            self.assertEqual(res["rc"], 0)
            self.assertEqual(res["recovery"]["fresh_stock_calls"], 4)
            self.assertEqual(res["recovery"]["covered_steps"], 2)
            self.assertEqual(res["recovery"]["total_steps"], 2)
            self.assertEqual(
                res["fresh_call_log"],
                [
                    (36, "mock_l38_a", "pb_res_2"),
                    (36, "mock_l38_b", "l36_sha_1"),
                    (36, "mock_l38_a", "l36_sha_2"),
                    (36, "mock_l38_b", "l36_sha_3"),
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
            res = _run_simulated_putback(
                pb_steps=[st_20],
                apply_steps=[(19, "mock_l20_with_l18", sha_l20_with18, "level1920", "Apply L19")],
                pins={(20, "mock_l20_with_l18"): sha_l20_with18, (18, "mock_l20_with_l18"): sha_l18_with18},
                available_libs={(20, "mock_l20_with_l18"): b"L20", (18, "mock_l20_with_l18"): b"L18"},
                readback_ct6_fn=lambda lv, des, idx: _l18_ready_ct6(f"l18_sha_{idx}"),
            )
            self.assertEqual(res["rc"], 0)
            self.assertEqual(res["recovery"]["fresh_stock_calls"], 2)
            self.assertEqual(res["fresh_call_log"], [(18, "mock_l20_with_l18", "pb_res_1"), (18, "mock_l20_with_l18", "l18_sha_1")])
            self.assertEqual(res["cam_reads"].count(lib_path), 4)
            self.assertEqual(res["recovery"]["status"], "restored")
            self.assertTrue(res["recovery"]["verified"])
            self.assertTrue(res["recovery"]["fresh_readback_covers_all_steps"])
            self.assertFalse(res["manifest_exists"])
            self.assertIn(CIG.RECOVERY_TOKEN_RESTORED, res["stdout"])

        # 7. Failed second readback: pass 1 READY, pass 2 sites.target == 1 -> 2 fresh calls, unverified, manifest RETAINED, exit 1
        with self.subTest(case="failed_second_readback_sites_target_1"):
            st_a = (38, "mock_l38_a", sha_l38_a, "level3638", "Put back L38 A")
            res = _run_simulated_putback(
                pb_steps=[st_a],
                apply_steps=[(37, "mock_l38_a", sha_l38_a, "level3638", "Apply L37 A")],
                pins={(38, "mock_l38_a"): sha_l38_a, (36, "mock_l38_a"): sha_l36_a},
                available_libs={(38, "mock_l38_a"): b"L38A", (36, "mock_l38_a"): b"L36A"},
                readback_ct6_fn=lambda lv, des, idx: _l36_ready_ct6(f"l36_sha_{idx}", target_sites=0 if idx == 1 else 1),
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
            res = _run_simulated_putback(
                pb_steps=[st_a],
                apply_steps=[(37, "mock_l38_a", sha_l38_a, "level3638", "Apply L37 A")],
                pins={(38, "mock_l38_a"): sha_l38_a, (36, "mock_l38_a"): sha_l36_a},
                available_libs={(38, "mock_l38_a"): b"L38A"},  # L36 helper missing!
                readback_ct6_fn=lambda lv, des, idx: _l36_ready_ct6(f"l36_sha_{idx}"),
            )
            self.assertEqual(res["rc"], 1)
            self.assertEqual(res["recovery"]["fresh_stock_calls"], 0)
            self.assertEqual(res["recovery"]["uncovered_steps"], ["L38:mock_l38_a"])
            self.assertTrue(res["manifest_exists"])
            self.assertIn(CIG.RECOVERY_TOKEN_UNVERIFIED, res["stdout"])

        with self.subTest(case="strict_readback_result_rejections"):
            chk36 = (36, "mock_l38_a", sha_l36_a, "level3638", "Fresh L36")
            chk18 = (18, "mock_l20_with_l18", sha_l18_with18, "level18", "Fresh L18")
            bad_helper = _l36_ready_ct6("s")
            bad_helper["library_on_camera_after"] = True
            self.assertFalse(SUITE._verify_fresh_readback_result(chk36, bad_helper)[0])
            bad_block = _l36_ready_ct6("s")
            bad_block["result"]["level3638"]["block"] = {"at": "0x1000"}
            self.assertFalse(SUITE._verify_fresh_readback_result(chk36, bad_block)[0])
            bad_tree = _l36_ready_ct6("s")
            bad_tree["result"]["level3638"]["trees"] = [{"state": "TARGET"}]
            self.assertFalse(SUITE._verify_fresh_readback_result(chk36, bad_tree)[0])
            bad_label = _l36_ready_ct6("s")
            bad_label["result"]["level3638"]["labels"]["runtime"] = 1
            self.assertFalse(SUITE._verify_fresh_readback_result(chk36, bad_label)[0])
            bad_l18_ns = _l18_ready_ct6("s")
            bad_l18_ns["result"]["level18"]["not_stock"] = ["av 0 site TARGET"]
            self.assertFalse(SUITE._verify_fresh_readback_result(chk18, bad_l18_ns)[0])
            bad_l18_ds = _l18_ready_ct6("s")
            bad_l18_ds["result"]["level18"]["data_segment"] = {"stock": 0, "target": 1, "other": 0}
            self.assertFalse(SUITE._verify_fresh_readback_result(chk18, bad_l18_ds)[0])


if __name__ == "__main__":
    unittest.main(verbosity=2)
