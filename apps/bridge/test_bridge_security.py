"""Comprehensive security & functional tests for the Wave 31 Wireless Director's Remote Web UI.

Covers:
  - GET / and GET /remote strict CSP, X-Content-Type-Options, X-Frame-Options, Referrer-Policy
  - Localhost frictionless token injection vs. strict LAN no-token-in-HTML Pairing Gate
  - Static asset serving & path traversal / encoded traversal / symlink rejection (403)
  - Token enforcement (Bearer + X-Bridge-Token, zero query-string auth) across all /api/remote/*
  - Synced v31.0 presets, Wave 31 flags (--lab-allfps, --lab-6k30p-scope, --unlock-lang,
    --force-english, --no-pro-audio, --no-cinema-vitals, --no-cine-fiz), and conflict rejection
  - 11 Spectral Cinema LUTs catalog, .cube 2 MB size cap (413), slot 1..16 bounds (400), shell=False
  - Sanitized VITALS_REPORT.JSON & THERMAL_LOG.CSV readout (0 PII) + clean standby state
  - Live Auto-Restore Watch toggle, Digital Slate persistence, 640x480 Screen Grab, Telemetry & Put-Back
  - Strict zero-leak & zero-CDN policy scan across ALL files in apps/bridge/

Run with:
    python -B -m unittest discover -s apps/bridge -p "test_*.py" -v
"""
from __future__ import annotations

import http.client
import json
import os
from pathlib import Path
import re
import shutil
import socket
import struct
import sys
import tempfile
import threading
import time
import unittest
from unittest import mock

HERE = Path(__file__).resolve().parent
DESKTOP_DIR = HERE.parent / "desktop"
for p in (HERE, DESKTOP_DIR):
    if str(p) not in sys.path:
        sys.path.insert(0, str(p))

import bridge_server as B  # noqa: E402
import loader_model as M  # noqa: E402


def _make_valid_cube(size: int = 17, title: str = "RemoteTestCube") -> str:
    lines = [f'TITLE "{title}"', f"LUT_3D_SIZE {size}"]
    denom = float(size - 1)
    for b in range(size):
        for g in range(size):
            for r in range(size):
                lines.append(f"{r / denom:.5f} {g / denom:.5f} {b / denom:.5f}")
    return "\n".join(lines) + "\n"


class TestBridgeWirelessRemoteSecurity(unittest.TestCase):
    def setUp(self) -> None:
        self._tmpdir = tempfile.TemporaryDirectory()
        self.tmp = Path(self._tmpdir.name)
        self.profile_path = self.tmp / "profile.json"
        self.vitals_dir = self.tmp / "vitals"
        self.luts_dir = self.tmp / "luts"
        self.luts_dir.mkdir(parents=True, exist_ok=True)
        (self.luts_dir / "a7cii_kodak_2383_d65_33.cube").write_text(
            _make_valid_cube(17, "Kodak2383D65"), encoding="utf-8"
        )

        self.suite_calls: list[list[str]] = []
        self.lut_calls: list[tuple[list[str], int]] = []
        self.grab_calls: list[bool] = []

        def stub_suite_runner(cli_args: list[str], job: B.JobState) -> int:
            self.suite_calls.append(cli_args)
            job.emit_line(f"Step 1 of 1: Executed {' '.join(cli_args)}")
            job.emit_line("ALL 1 STEPS PASSED ONE-SESSION SELFTEST (no USB touched).")
            return 0

        def stub_lut_runner(cli_args: list[str], cube_text: str, job: B.JobState) -> int:
            self.lut_calls.append((cli_args, len(cube_text)))
            job.emit_line("Step 1 of 1: Stamped 48,128 B IPSX volatile RAM MLUT (0 flash writes).")
            return 0

        def stub_grab_runner(live: bool, job: B.JobState) -> tuple[int, bytes | None, str | None]:
            self.grab_calls.append(live)
            job.emit_line("Step 1 of 1: Captured 640x480 frame.")
            return 0, B.render_standby_monitor_png(), ("live_usb_stub" if live else "preview_stub")

        self.local_token = "local-remote-token-abcdef1234567890"
        self.local_rt = B.BridgeRuntime(
            token=self.local_token,
            runner=stub_suite_runner,
            lut_runner=stub_lut_runner,
            screen_grab_runner=stub_grab_runner,
            usb_detector=lambda: (
                [
                    M.DetectedCamera(
                        vid=0x054C,
                        pid=0x0E8A,
                        state="mass_storage",
                        label="Sony a7C II — Mass Storage (054C:0E8A)",
                        driver="libusb0",
                        masked_id="USB\\VID_054C&PID_0E8A\\***99",
                    )
                ],
                None,
            ),
            lan_enabled=False,
            profile_path=self.profile_path,
            luts_dir=self.luts_dir,
            vitals_dir=self.vitals_dir,
            last_applied_suite_path=self.tmp / "last_applied_suite.json",
        )
        self.local_srv, _ = B.create_server(host="127.0.0.1", port=0, runtime=self.local_rt)
        self.local_port = self.local_srv.server_address[1]
        self.local_thr = threading.Thread(target=self.local_srv.serve_forever, daemon=True)
        self.local_thr.start()

        self.lan_token = "lan-remote-token-zyxwvu9876543210"
        self.lan_rt = B.BridgeRuntime(
            token=self.lan_token,
            runner=stub_suite_runner,
            lut_runner=stub_lut_runner,
            screen_grab_runner=stub_grab_runner,
            usb_detector=lambda: ([], None),
            lan_enabled=True,
            profile_path=self.tmp / "lan_profile.json",
            luts_dir=self.luts_dir,
            vitals_dir=self.vitals_dir,
            last_applied_suite_path=self.tmp / "lan_last_applied_suite.json",
            auth_fail_max=50,
        )
        self.lan_srv, _ = B.create_server(host="127.0.0.1", port=0, runtime=self.lan_rt)
        self.lan_port = self.lan_srv.server_address[1]
        self.lan_thr = threading.Thread(target=self.lan_srv.serve_forever, daemon=True)
        self.lan_thr.start()

    def tearDown(self) -> None:
        for rt, srv, thr in (
            (self.local_rt, self.local_srv, self.local_thr),
            (self.lan_rt, self.lan_srv, self.lan_thr),
        ):
            rt.stop_auto_restore_loop()
            srv.shutdown()
            srv.server_close()
            thr.join(timeout=2)
        self._tmpdir.cleanup()

    def _raw_req(
        self,
        port: int,
        method: str,
        path: str,
        body: bytes | dict | None = None,
        headers: dict[str, str] | None = None,
    ) -> tuple[int, dict[str, str], bytes]:
        conn = http.client.HTTPConnection("127.0.0.1", port, timeout=5)
        try:
            hdrs = dict(headers or {})
            payload: bytes | None = None
            if isinstance(body, dict):
                payload = json.dumps(body).encode("utf-8")
                hdrs.setdefault("Content-Type", "application/json")
            elif isinstance(body, bytes):
                payload = body
                hdrs.setdefault("Content-Type", "application/json")
            try:
                conn.request(method, path, body=payload, headers=hdrs)
            except (BrokenPipeError, ConnectionAbortedError, ConnectionResetError):
                # The server may reject an oversized body and close the socket
                # before the client finishes writing it. The HTTP response is
                # still available on the connection and is checked below.
                pass
            resp = conn.getresponse()
            raw = resp.read()
            resp_headers = {k.lower(): v for k, v in resp.getheaders()}
            return resp.status, resp_headers, raw
        finally:
            conn.close()

    def _wait_job(self, port: int, token: str, job_id: str) -> dict:
        for _ in range(120):
            st, _, raw = self._raw_req(
                port,
                "GET",
                f"/api/jobs/{job_id}",
                headers={"Authorization": f"Bearer {token}"},
            )
            if st == 200:
                snap = json.loads(raw.decode("utf-8"))
                if snap["status"] != "running":
                    return snap
            time.sleep(0.01)
        self.fail(f"Job {job_id} did not finish in time")

    def test_remote_html_headers_csp_and_lan_token_isolation(self) -> None:
        for route in ("/", "/remote"):
            # Localhost loopback mode: serves strict headers & frictionless session token
            st, hdrs, raw = self._raw_req(self.local_port, "GET", route)
            self.assertEqual(st, 200, msg=route)
            self.assertIn("text/html", hdrs.get("content-type", ""))
            self.assertEqual(hdrs.get("x-content-type-options"), "nosniff")
            self.assertEqual(hdrs.get("x-frame-options"), "DENY")
            self.assertEqual(hdrs.get("referrer-policy"), "no-referrer")
            self.assertEqual(hdrs.get("cache-control"), "no-store")
            csp = hdrs.get("content-security-policy", "")
            self.assertIn("default-src 'self'", csp)
            self.assertIn("script-src 'self'", csp)
            self.assertIn("style-src 'self'", csp)
            self.assertIn("frame-ancestors 'none'", csp)
            self.assertNotIn("unsafe-inline", csp)

            html = raw.decode("utf-8")
            self.assertEqual(len(re.findall(r"<h1\b", html)), 1)
            self.assertIn(f'content="{self.local_token}"', html)
            self.assertIn('name="bridge-lan-mode" content="false"', html)
            self.assertNotIn("https://", html)
            self.assertNotIn("http://", html)
            self.assertNotIn("style=", html)
            for tab_text in ("Apply", "Live", "LUTs", "Slate &amp; Vitals"):
                self.assertIn(tab_text, html)

            # LAN mode (--bind 0.0.0.0 / --lan): NEVER embed session token in HTML!
            st_lan, hdrs_lan, raw_lan = self._raw_req(self.lan_port, "GET", route)
            self.assertEqual(st_lan, 200, msg=f"LAN {route}")
            self.assertEqual(hdrs_lan.get("x-frame-options"), "DENY")
            self.assertEqual(hdrs_lan.get("x-content-type-options"), "nosniff")
            html_lan = raw_lan.decode("utf-8")
            self.assertNotIn(self.lan_token, html_lan)
            self.assertIn('name="bridge-session-token" content=""', html_lan)
            self.assertIn('name="bridge-lan-mode" content="true"', html_lan)

    def test_static_assets_and_traversal_symlink_rejection(self) -> None:
        for asset, expected_ct in (
            ("/static/remote.css", "text/css"),
            ("/static/remote.js", "application/javascript"),
        ):
            st, hdrs, raw = self._raw_req(self.lan_port, "GET", asset)
            self.assertEqual(st, 200, msg=asset)
            self.assertIn(expected_ct, hdrs.get("content-type", ""))
            self.assertEqual(hdrs.get("x-content-type-options"), "nosniff")
            self.assertEqual(hdrs.get("x-frame-options"), "DENY")
            self.assertIn("default-src 'self'", hdrs.get("content-security-policy", ""))
            self.assertGreater(len(raw), 100)

        # Path traversal & disallowed file probes MUST be rejected with 403
        traversal_paths = (
            "/static/../bridge_server.py",
            "/static/..%2fbridge_server.py",
            "/static/%2e%2e/bridge_server.py",
            "/static/%2e%2e%2fbridge_server.py",
            "/static/%2E%2E%5Cbridge_server.py",
            "/static/..%5cbridge_server.py",
            "/static/.env",
            "/static/nested/remote.js",
            "/static/bridge_server.py",
            "/static/remote.html",
        )
        for bad_path in traversal_paths:
            st, _, raw = self._raw_req(self.lan_port, "GET", bad_path)
            self.assertEqual(st, 403, msg=f"Expected 403 for {bad_path}, got {st}")
            self.assertNotIn(b"BridgeRuntime", raw)
            self.assertNotIn(self.lan_token.encode("utf-8"), raw)

        # Missing benign CSS asset returns 404 (not 500)
        st_404, _, _ = self._raw_req(self.lan_port, "GET", "/static/nonexistent.css")
        self.assertEqual(st_404, 404)

        # Symlink rejection inside static_dir (tests real OS symlink if permitted, else patched is_symlink)
        iso_static = self.tmp / "iso_static"
        iso_static.mkdir()
        shutil.copy2(B.STATIC_DIR / "remote.css", iso_static / "remote.css")
        secret_file = self.tmp / "host_secret.txt"
        secret_file.write_text("TOP_SECRET_OUTSIDE_STATIC", encoding="utf-8")

        sym_rt = B.BridgeRuntime(token="sym-tok-123", static_dir=iso_static, lan_enabled=True)
        sym_srv, _ = B.create_server(host="127.0.0.1", port=0, runtime=sym_rt)
        sym_port = sym_srv.server_address[1]
        sym_thr = threading.Thread(target=sym_srv.serve_forever, daemon=True)
        sym_thr.start()
        try:
            link_path = iso_static / "escape.css"
            created_real_symlink = False
            try:
                os.symlink(secret_file, link_path)
                created_real_symlink = True
            except OSError:
                created_real_symlink = False

            if created_real_symlink:
                st_sym, _, raw_sym = self._raw_req(sym_port, "GET", "/static/escape.css")
                self.assertEqual(st_sym, 403)
                self.assertNotIn(b"TOP_SECRET_OUTSIDE_STATIC", raw_sym)
            else:
                # Windows without SeCreateSymbolicLinkPrivilege: verify symlink guard directly
                with mock.patch.object(Path, "is_symlink", return_value=True):
                    st_sym, _, raw_sym = self._raw_req(sym_port, "GET", "/static/remote.css")
                    self.assertEqual(st_sym, 403)
                    self.assertNotIn(b":root", raw_sym)
        finally:
            sym_srv.shutdown()
            sym_srv.server_close()
            sym_thr.join(timeout=2)

    def test_lan_token_auth_bearer_and_x_bridge_token_and_no_query_auth(self) -> None:
        endpoints = (
            ("GET", "/api/remote/presets", None),
            ("GET", "/api/remote/luts", None),
            ("POST", "/api/remote/lut-push", {"lut_id": "kodak_2383_d65", "slot": 1}),
            ("GET", "/api/remote/vitals", None),
            ("GET", "/api/remote/watch", None),
            ("POST", "/api/remote/watch", {"enabled": False}),
            ("GET", "/api/remote/slate", None),
            ("POST", "/api/remote/slate", {"roll": "A002", "scene": "03", "take": "01", "lens": "50mm"}),
            ("GET", "/api/remote/screen-grab/latest", None),
            ("GET", "/api/remote/screen-grab/meta", None),
            ("POST", "/api/remote/screen-grab", {"live": False}),
            ("POST", "/api/remote/telemetry", {"pal": False, "live": False}),
            ("POST", "/api/remote/putback", {"mode": "multi", "pal": False, "live": False}),
        )
        for method, path, body in endpoints:
            # 1. No token -> 401
            st_no, _, _ = self._raw_req(self.lan_port, method, path, body=body)
            self.assertEqual(st_no, 401, msg=f"LAN no token on {method} {path}")

            # 2. Query-string token smuggle MUST be rejected (401)
            st_qs, _, _ = self._raw_req(self.lan_port, method, f"{path}?token={self.lan_token}", body=body)
            self.assertEqual(st_qs, 401, msg=f"Query token must fail on {method} {path}")

            # 3. Valid X-Bridge-Token succeeds (200 or 202)
            st_x, _, raw_x = self._raw_req(
                self.lan_port,
                method,
                path,
                body=body,
                headers={"X-Bridge-Token": self.lan_token},
            )
            self.assertIn(st_x, (200, 202), msg=f"X-Bridge-Token failed on {method} {path}: {st_x} {raw_x!r}")
            if st_x == 202:
                self._wait_job(self.lan_port, self.lan_token, json.loads(raw_x.decode("utf-8"))["job_id"])

            # 4. Valid Authorization: Bearer succeeds (200 or 202)
            st_b, _, raw_b = self._raw_req(
                self.lan_port,
                method,
                path,
                body=body,
                headers={"Authorization": f"Bearer {self.lan_token}"},
            )
            self.assertIn(st_b, (200, 202), msg=f"Bearer failed on {method} {path}: {st_b} {raw_b!r}")
            if st_b == 202:
                self._wait_job(self.lan_port, self.lan_token, json.loads(raw_b.decode("utf-8"))["job_id"])

    def test_v31_presets_sync_and_plan_validation(self) -> None:
        st, _, raw = self._raw_req(
            self.local_port,
            "GET",
            "/api/remote/presets",
            headers={"Authorization": f"Bearer {self.local_token}"},
        )
        self.assertEqual(st, 200)
        data = json.loads(raw.decode("utf-8"))
        self.assertEqual(data["bridge_version"], "3.2.0")
        self.assertEqual(data["suite_version"], "45.2")
        preset_ids = [p["id"] for p in data["presets"]]
        self.assertEqual(preset_ids, ["flagship", "menus_only", "allfps", "scope_6k30p", "lang_english"])
        for flag in (
            "--lab-allfps",
            "--lab-6k30p-scope",
            "--unlock-lang",
            "--force-english",
            "--no-pro-audio",
            "--no-cinema-vitals",
            "--no-cine-fiz",
            "--no-session-snap",
            "--no-proxy-autogate",
            "--no-ddx",
            "--no-auto-recog",
            "--no-focus-hold",
            "--no-ultra-hdr",
            "--no-ibis-assist",
            "--no-menu-icons",
            "--unfilter-lens",
            "--arcade",
            "--bt-a2dp",
            "--lab-58k-50p",
            "--bt-earbud-mic",
            "--field-triggers",
            "--vintage-lens",
            "--wifi-gallery",
            "--apple-live-photo",
            "--face-af-burst",
            "--melanin-lab",
            "--af-pro",
            "--usb-mic",
            "--qr-labs",
            "--srt-monitor",
            "--anamorphic-ibis",
            "--no-rec-mag",
            "--tc-jamsync",
            "--freed-vp",
            "--midi-fiz",
            "--instax-print",
        ):
            self.assertIn(flag, data["supported_flags"])

        # Wave 31 --lab-6k30p-scope plan + Lab Wake-Heal
        st_6k, _, raw_6k = self._raw_req(
            self.local_port,
            "POST",
            "/api/plan",
            body={"mode": "menus-only", "lab_6k30p_scope": True, "action": "go"},
            headers={"Authorization": f"Bearer {self.local_token}"},
        )
        self.assertEqual(st_6k, 200)
        p6k = json.loads(raw_6k.decode("utf-8"))
        self.assertTrue(p6k["valid"])
        self.assertTrue(p6k["wake_heal_active"])
        self.assertEqual(p6k["total_steps"], 65)
        self.assertIn("--lab-6k30p-scope", p6k["cli_args"])

        # Wave 31 --lab-6k30p-scope with wake_heal=False emits --no-wake-heal (51 steps)
        st_6k_off, _, raw_6k_off = self._raw_req(
            self.local_port,
            "POST",
            "/api/plan",
            body={"mode": "menus-only", "lab_6k30p_scope": True, "wake_heal": False, "action": "go"},
            headers={"Authorization": f"Bearer {self.local_token}"},
        )
        self.assertEqual(st_6k_off, 200)
        p6k_off = json.loads(raw_6k_off.decode("utf-8"))
        self.assertFalse(p6k_off["wake_heal_active"])
        self.assertEqual(p6k_off["total_steps"], 64)
        self.assertIn("--no-wake-heal", p6k_off["cli_args"])

        # Wave 31 language unlock + Wave 31 modular disables
        st_lang, _, raw_lang = self._raw_req(
            self.local_port,
            "POST",
            "/api/plan",
            body={
                "mode": "multi",
                "lab_ff60p_2f": True,
                "unlock_lang": True,
                "disabled_modules": ["pro_audio_lab", "cinema_vitals", "cine_fiz", "session_snap", "hw_ctrl", "vertical_ntsc"],
                "action": "selftest",
            },
            headers={"Authorization": f"Bearer {self.local_token}"},
        )
        self.assertEqual(st_lang, 200)
        plang = json.loads(raw_lang.decode("utf-8"))
        for expected_flag in ("--unlock-lang", "--no-pro-audio", "--no-cinema-vitals", "--no-cine-fiz", "--no-session-snap", "--no-hw-ctrl", "--no-vertical-ntsc"):
            self.assertIn(expected_flag, plang["cli_args"])

        # Wave 31 conflicts MUST return 400
        for bad_plan in (
            {"mode": "multi", "unlock_lang": True, "force_english": True},
            {"mode": "shutter-only", "force_english": True},
            {"mode": "multi", "lab_6k30p_scope": True},
            {"mode": "menus-only", "pal": True, "lab_6k30p_scope": True},
            {"mode": "menus-only", "lab_6k30p_scope": True, "lab_allfps": True},
            {"mode": "menus-only", "lab_6k30p_scope": "yes"},
        ):
            st_bad, _, _ = self._raw_req(
                self.local_port,
                "POST",
                "/api/plan",
                body=bad_plan,
                headers={"Authorization": f"Bearer {self.local_token}"},
            )
            self.assertEqual(st_bad, 400, msg=f"Expected 400 for {bad_plan!r}")

    def test_lut_catalog_upload_bounds_and_slot_validation(self) -> None:
        auth = {"Authorization": f"Bearer {self.local_token}"}
        st, _, raw = self._raw_req(self.local_port, "GET", "/api/remote/luts", headers=auth)
        self.assertEqual(st, 200)
        cat = json.loads(raw.decode("utf-8"))
        self.assertEqual(cat["spectral_count"], 11)
        self.assertEqual(len(cat["luts"]), 11)
        self.assertEqual(cat["slots"], list(range(1, 17)))
        self.assertEqual(cat["max_upload_bytes"], 2 * 1024 * 1024)

        valid_cube = _make_valid_cube(17, "DirectorLook")

        # Invalid slots rejected (400)
        for bad_slot in (0, 17, -1, "1", True, 1.5, None):
            st_s, _, _ = self._raw_req(
                self.local_port,
                "POST",
                "/api/remote/lut-push",
                body={"cube_text": valid_cube, "slot": bad_slot},
                headers=auth,
            )
            self.assertEqual(st_s, 400, msg=f"Expected 400 for slot={bad_slot!r}")

        # Oversized .cube upload (> 2 MiB) MUST return 413 Payload Too Large
        oversized = b'{"slot":1,"cube_text":"' + (b"0" * (B.MAX_LUT_BODY_BYTES + 256)) + b'"}'
        st_413, _, _ = self._raw_req(
            self.local_port,
            "POST",
            "/api/remote/lut-push",
            body=oversized,
            headers=auth,
        )
        self.assertEqual(st_413, 413)

        # Malformed .cube content rejected (400)
        for bad_cube in (
            "LUT_3D_SIZE 65\n0 0 0\n",
            "LUT_3D_SIZE 17\n0.0 0.0 0.0\n",
            "LUT_3D_SIZE 17\n\x00\n",
            "not a cube at all",
        ):
            st_bc, _, _ = self._raw_req(
                self.local_port,
                "POST",
                "/api/remote/lut-push",
                body={"cube_text": bad_cube, "slot": 2},
                headers=auth,
            )
            self.assertEqual(st_bc, 400)

        # Valid custom .cube upload to boundary slots 1 and 16 succeeds
        for slot_num in (1, 16):
            st_ok, _, raw_ok = self._raw_req(
                self.local_port,
                "POST",
                "/api/remote/lut-push",
                body={"cube_text": valid_cube, "filename": "../../evil/look.cube", "slot": slot_num},
                headers=auth,
            )
            self.assertEqual(st_ok, 202)
            snap = self._wait_job(self.local_port, self.local_token, json.loads(raw_ok.decode("utf-8"))["job_id"])
            self.assertEqual(snap["status"], "succeeded")
            # Filename sanitized to basename only (zero path traversal)
            self.assertIn("look.cube", snap["cli_args"])
            self.assertNotIn("../../evil/look.cube", snap["cli_args"])
            self.assertIn(str(slot_num), snap["cli_args"])

    def test_vitals_standby_and_pii_redacted_readout(self) -> None:
        auth = {"Authorization": f"Bearer {self.local_token}"}

        # 1. Standby state when directory does not exist yet
        st0, _, raw0 = self._raw_req(self.local_port, "GET", "/api/remote/vitals", headers=auth)
        self.assertEqual(st0, 200)
        v0 = json.loads(raw0.decode("utf-8"))
        self.assertEqual(v0["status"], "standby")
        self.assertFalse(v0["available"])
        self.assertTrue(v0["privacy_redacted"])

        # 2. Populated VITALS_REPORT.JSON + THERMAL_LOG.CSV with injected PII fields stripped
        self.vitals_dir.mkdir(parents=True, exist_ok=True)
        (self.vitals_dir / "VITALS_REPORT.JSON").write_text(
            json.dumps({
                "schema": "a7cii.vitals.v1",
                "camera": "ILCE-7CM2",
                "firmware": "2.01",
                "samples": 20,
                "duration_s": 190,
                "peak_temp_c": 52.4,
                "min_temp_c": 38.2,
                "avg_temp_c": 45.3,
                "shield_engage_c": 48.0,
                "shield_release_c": 45.0,
                "shield_triggers": 1,
                "shield_active": False,
                "batt_end_mv": 7840,
                "batt_pct": 74,
                "sd_free_mb": 589370,
                "est_rec_min": 412,
                "serial": "SENSITIVE_CAMERA_SERIAL_XYZ",
                "host_path": "/private/secret/path",
            }),
            encoding="utf-8",
        )
        (self.vitals_dir / "THERMAL_LOG.CSV").write_text(
            "elapsed_s,temp_c,trend_dc_min,batt_mv,batt_pct,sd_free_mb,est_rec_min,roll_deg10,pitch_deg10,shield_active\n"
            "0,38.2,0,7840,74,589370,412,2,-4,0\n"
            "80,48.3,76,7840,74,589370,412,2,-4,1\n"
            "190,42.8,-26,7840,74,589370,412,2,-4,0\n",
            encoding="utf-8",
        )

        st1, _, raw1 = self._raw_req(self.local_port, "GET", "/api/remote/vitals", headers=auth)
        self.assertEqual(st1, 200)
        text1 = raw1.decode("utf-8")
        self.assertNotIn("SENSITIVE_CAMERA_SERIAL_XYZ", text1)
        self.assertNotIn("/private/secret/path", text1)
        v1 = json.loads(text1)
        self.assertEqual(v1["status"], "ok")
        self.assertTrue(v1["available"])
        self.assertEqual(v1["summary"]["current_temp_c"], 42.8)
        self.assertEqual(v1["summary"]["peak_temp_c"], 52.4)
        self.assertEqual(v1["summary"]["batt_v"], 7.84)
        self.assertEqual(v1["summary"]["est_rec_min"], 412)
        self.assertEqual(v1["summary"]["shield_triggers"], 1)
        self.assertEqual(len(v1["history"]), 3)

    def test_watch_slate_screen_grab_and_putback(self) -> None:
        auth = {"Authorization": f"Bearer {self.local_token}"}

        # Watch toggle ON then OFF
        st_w, _, raw_w = self._raw_req(
            self.local_port, "POST", "/api/remote/watch", body={"enabled": True, "cooldown_sec": 45}, headers=auth
        )
        self.assertEqual(st_w, 200)
        w = json.loads(raw_w.decode("utf-8"))
        self.assertTrue(w["enabled"])
        self.assertTrue(w["watching"])
        self.assertEqual(w["nand_writes"], 0)

        st_w2, _, raw_w2 = self._raw_req(
            self.local_port, "POST", "/api/remote/watch", body={"enabled": False}, headers=auth
        )
        self.assertEqual(st_w2, 200)
        self.assertFalse(json.loads(raw_w2.decode("utf-8"))["enabled"])

        # Digital Slate sanitization & persistence
        st_sl, _, raw_sl = self._raw_req(
            self.local_port,
            "POST",
            "/api/remote/slate",
            body={"roll": "B004", "scene": "12A", "take": "07", "lens": "<script>35mm</script>"},
            headers=auth,
        )
        self.assertEqual(st_sl, 200)
        sl = json.loads(raw_sl.decode("utf-8"))["slate"]
        self.assertEqual(sl["roll"], "B004")
        self.assertNotIn("<", sl["lens"])
        self.assertNotIn(">", sl["lens"])

        # Screen Grab PNG header & exact 640x480 IHDR dimensions
        st_png, hdrs_png, png_bytes = self._raw_req(
            self.local_port, "GET", "/api/remote/screen-grab/latest", headers=auth
        )
        self.assertEqual(st_png, 200)
        self.assertEqual(hdrs_png.get("content-type"), "image/png")
        self.assertEqual(png_bytes[:8], b"\x89PNG\r\n\x1a\n")
        w_px, h_px = struct.unpack(">II", png_bytes[16:24])
        self.assertEqual((w_px, h_px), (640, 480))

        # Put-Back & Telemetry reject smuggled fields and emit strict allowlisted argv
        st_pb_bad, _, _ = self._raw_req(
            self.local_port, "POST", "/api/remote/putback", body={"mode": "multi; rm -rf /"}, headers=auth
        )
        self.assertEqual(st_pb_bad, 400)

        st_pb, _, raw_pb = self._raw_req(
            self.local_port, "POST", "/api/remote/putback", body={"mode": "multi", "live": False}, headers=auth
        )
        self.assertEqual(st_pb, 202)
        snap_pb = self._wait_job(self.local_port, self.local_token, json.loads(raw_pb.decode("utf-8"))["job_id"])
        self.assertEqual(snap_pb["status"], "succeeded")
        self.assertEqual(self.suite_calls[-1], ["--mode", "multi", "--putback", "--selftest"])

    def test_token_file_and_pi_dongle_artifacts(self) -> None:
        good_tok = "AbCdEf0123456789_GhIjKlMnOpQrStUvWxYz-1234"
        tok_file = self.tmp / "bridge_token"
        tok_file.write_text(good_tok + "\n", encoding="utf-8")
        self.assertEqual(B.load_token_file(tok_file), good_tok)

        # Weak short token and invalid whitespace token MUST fail
        short_file = self.tmp / "short_token"
        short_file.write_text("too-short\n", encoding="utf-8")
        with self.assertRaises(ValueError):
            B.load_token_file(short_file)

        bad_ws = self.tmp / "ws_token"
        bad_ws.write_text("a" * 20 + " " + "b" * 20 + "\n", encoding="utf-8")
        with self.assertRaises(ValueError):
            B.load_token_file(bad_ws)

        with self.assertRaises(ValueError):
            B.load_token_file(self.tmp / "missing_token_file")

        with mock.patch.object(Path, "is_symlink", return_value=True):
            with self.assertRaises(ValueError):
                B.load_token_file(tok_file)

        # Verify zero-solder Pi Zero 2 W dongle installer & systemd service template
        installer = HERE / "install_pi_dongle.sh"
        service = HERE / "a7cii-pocket-dongle.service"
        self.assertTrue(installer.is_file())
        self.assertTrue(service.is_file())

        inst_bytes = installer.read_bytes()
        svc_bytes = service.read_bytes()
        self.assertNotIn(b"\r\n", inst_bytes, msg="install_pi_dongle.sh must use LF line endings")
        self.assertNotIn(b"\r\n", svc_bytes, msg="a7cii-pocket-dongle.service must use LF line endings")

        inst_text = inst_bytes.decode("utf-8")
        svc_text = svc_bytes.decode("utf-8")
        for needle in ("set -euo pipefail", "chmod 600", "--watch-auto-restore", "--bind 0.0.0.0", "--token-file", "secrets.token_urlsafe(32)"):
            self.assertIn(needle, inst_text)
        for needle in ("--watch-auto-restore", "--bind 0.0.0.0", "--token-file /etc/a7cii-bridge/token", "PYTHONDONTWRITEBYTECODE=1"):
            self.assertIn(needle, svc_text)

        # Hardened Pi installer & systemd unit assertions
        for needle in (
            "pwd -P",
            "^/[A-Za-z0-9._/-]+$",
            "-L \"${TOKEN_FILE}\"",
            "a7cii-bridge",
            "054c",
            "0e8a",
            "0336",
            "StateDirectory=a7cii-bridge",
            "--profile-path ${PROFILE_PATH}",
            "systemctl restart",
            "WorkingDirectory=${INSTALL_DIR}",
            "ExecStart=/usr/bin/python3 -B \"${BRIDGE_PY}\"",
            "NoNewPrivileges=true",
            "ProtectKernelTunables=true",
            "ProtectKernelModules=true",
            "ProtectControlGroups=true",
            "RestrictSUIDSGID=true",
            "UMask=0077",
        ):
            self.assertIn(needle, inst_text, msg=f"Missing hardening directive in install_pi_dongle.sh: {needle}")
        for needle in (
            "User=a7cii-bridge",
            "Group=a7cii-bridge",
            "StateDirectory=a7cii-bridge",
            "--profile-path /var/lib/a7cii-bridge/profile.json",
            "WorkingDirectory=/opt/sony-a7cii-feature-research",
            "ExecStart=/usr/bin/python3 -B \"/opt/sony-a7cii-feature-research/apps/bridge/bridge_server.py\"",
            "NoNewPrivileges=true",
            "ProtectKernelTunables=true",
            "ProtectKernelModules=true",
            "ProtectControlGroups=true",
            "RestrictSUIDSGID=true",
            "UMask=0077",
        ):
            self.assertIn(needle, svc_text, msg=f"Missing hardening directive in a7cii-pocket-dongle.service: {needle}")
        # Per systemd.exec(5), WorkingDirectory= must NOT be double-quoted
        self.assertNotIn('WorkingDirectory="', inst_text)
        self.assertNotIn('WorkingDirectory="', svc_text)

    def test_loopback_host_header_regex_and_global_rejection(self) -> None:
        for good in ("127.0.0.1", "127.0.0.1:8742", "localhost", "localhost:8742", "[::1]", "[::1]:8742"):
            self.assertTrue(B.is_valid_loopback_host_header(good), msg=good)
        for bad in (None, "", "[::1].evil", "[::1].evil:8742", "127.0.0.1:evil", "127.0.0.1:99999", "127.0.0.1:0", "evil.example.com"):
            self.assertFalse(B.is_valid_loopback_host_header(bad), msg=repr(bad))

        def _send_raw_http(port: int, raw_req: bytes) -> bytes:
            with socket.create_connection(("127.0.0.1", port), timeout=3.0) as s:
                s.sendall(raw_req)
                chunks: list[bytes] = []
                while True:
                    data = s.recv(4096)
                    if not data:
                        break
                    chunks.append(data)
                return b"".join(chunks)

        # Exact bound-port enforcement in helper
        self.assertTrue(B.is_valid_loopback_host_header(f"127.0.0.1:{self.local_port}", expected_port=self.local_port))
        self.assertFalse(B.is_valid_loopback_host_header("127.0.0.1:9999", expected_port=self.local_port))
        self.assertFalse(B.is_valid_loopback_host_header("127.0.0.1", expected_port=self.local_port))
        self.assertTrue(B.is_valid_loopback_host_header("127.0.0.1", expected_port=80))

        # Missing, duplicate, wrong-port, portless, and malicious Hosts MUST be rejected globally on loopback bind (403, 0 token leak)
        probes = (
            b"GET /health HTTP/1.1\r\nConnection: close\r\n\r\n",
            b"GET / HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n",
            b"GET / HTTP/1.1\r\nHost: 127.0.0.1:9999\r\nConnection: close\r\n\r\n",
            f"GET / HTTP/1.1\r\nHost: 127.0.0.1:{self.local_port}\r\nHost: untrusted.example\r\nConnection: close\r\n\r\n".encode("ascii"),
            b"GET /remote HTTP/1.1\r\nHost: [::1].evil\r\nConnection: close\r\n\r\n",
            b"GET /remote HTTP/1.1\r\nHost: 127.0.0.1:evil\r\nConnection: close\r\n\r\n",
            b"GET /static/remote.css HTTP/1.1\r\nHost: evil.example\r\nConnection: close\r\n\r\n",
            b"POST /api/jobs HTTP/1.1\r\nHost: evil.example\r\nContent-Length: 2\r\nConnection: close\r\n\r\n{}",
        )
        for probe in probes:
            raw_resp = _send_raw_http(self.local_port, probe)
            first_line = raw_resp.split(b"\r\n", 1)[0]
            self.assertIn(b"403", first_line, msg=f"Expected 403 for {probe!r}, got {first_line!r}")
            self.assertNotIn(self.local_token.encode("utf-8"), raw_resp)

        # Framing, NaN/Infinity, Server header, JSON send_error, SSE full-queue finish, and Windows reuse parity
        te_get = _send_raw_http(
            self.local_port,
            f"GET /health HTTP/1.1\r\nHost: 127.0.0.1:{self.local_port}\r\nTransfer-Encoding: chunked\r\nConnection: close\r\n\r\n".encode("ascii"),
        )
        self.assertIn(b"501", te_get.split(b"\r\n", 1)[0])
        self.assertIn(b"Server: A7CIIBridge", te_get)
        self.assertNotIn(b"BaseHTTP", te_get)

        te_post = _send_raw_http(
            self.local_port,
            f"POST /api/plan HTTP/1.1\r\nHost: 127.0.0.1:{self.local_port}\r\nAuthorization: Bearer {self.local_token}\r\nTransfer-Encoding: chunked\r\nContent-Length: 2\r\nConnection: close\r\n\r\n{{}}".encode("ascii"),
        )
        self.assertIn(b"501", te_post.split(b"\r\n", 1)[0])

        dup_cl = _send_raw_http(
            self.local_port,
            f"POST /api/plan HTTP/1.1\r\nHost: 127.0.0.1:{self.local_port}\r\nAuthorization: Bearer {self.local_token}\r\nContent-Length: 2\r\nContent-Length: 9999\r\nConnection: close\r\n\r\n{{}}".encode("ascii"),
        )
        self.assertIn(b"400", dup_cl.split(b"\r\n", 1)[0])

        nan_resp = _send_raw_http(
            self.local_port,
            f"POST /api/auto-restore HTTP/1.1\r\nHost: 127.0.0.1:{self.local_port}\r\nAuthorization: Bearer {self.local_token}\r\nContent-Length: 20\r\nConnection: close\r\n\r\n{{\"cooldown_sec\":NaN}}".encode("ascii"),
        )
        self.assertIn(b"400", nan_resp.split(b"\r\n", 1)[0])

        put_resp = _send_raw_http(
            self.local_port,
            f"PUT /health HTTP/1.1\r\nHost: 127.0.0.1:{self.local_port}\r\nConnection: close\r\n\r\n".encode("ascii"),
        )
        self.assertIn(b"501", put_resp.split(b"\r\n", 1)[0])
        self.assertIn(b"application/json", put_resp)
        self.assertNotIn(b"<html", put_resp.lower())

        self.assertEqual(B.BoundedThreadingHTTPServer.allow_reuse_address, (os.name != "nt"))

        # Full-queue SSE finish MUST guarantee delivery of 'done' + None sentinel
        job = B.JobState(job_id="0123456789abcdef", mode="multi", family="NTSC", action="selftest", cli_args=[])
        _, q = job.subscribe()
        assert q is not None
        for i in range(300):
            job.emit_line(f"line {i}")
        self.assertEqual(q.qsize(), 256)
        job.finish(0)
        drained: list[object] = []
        while not q.empty():
            drained.append(q.get_nowait())
        self.assertIn(None, drained)
        self.assertTrue(any(isinstance(x, tuple) and x[0] == "done" for x in drained))

    def test_rate_limiter_bounds_locked_map_and_global_lan_cap(self) -> None:
        rt = B.BridgeRuntime(
            token="rate-limit-test-token-0123456789abcdef",
            lan_enabled=True,
            auth_fail_max=2,
            auth_global_fail_max=1000,
            auth_window_sec=60.0,
            auth_lockout_sec=60.0,
        )
        t0 = 1000.0
        for i in range(B.AUTH_TRACKED_IPS_MAX + 50):
            ip = f"10.0.{i // 256}.{i % 256}"
            rt.record_auth_failure(ip, now=t0)
            rt.record_auth_failure(ip, now=t0)
        self.assertLessEqual(len(rt._auth_locked_until), B.AUTH_TRACKED_IPS_MAX)
        self.assertLessEqual(len(rt._auth_failures), B.AUTH_TRACKED_IPS_MAX)
        # Expired entries are swept once clock passes lockout
        self.assertEqual(rt.is_auth_throttled("10.0.0.1", now=t0 + 120.0), 0.0)
        self.assertEqual(len(rt._auth_locked_until), 0)

        # Global LAN failed-auth cap throttles brand-new spoofed IPs
        rt_global = B.BridgeRuntime(
            token="global-cap-test-token-0123456789abcdef",
            lan_enabled=True,
            auth_fail_max=5,
            auth_global_fail_max=6,
            auth_window_sec=60.0,
            auth_lockout_sec=30.0,
        )
        for i in range(6):
            rt_global.record_auth_failure(f"192.168.1.{i + 1}", now=2000.0)
        self.assertGreater(rt_global.is_auth_throttled("192.168.1.250", now=2001.0), 0.0)
        self.assertEqual(rt_global.is_auth_throttled("192.168.1.250", now=2035.0), 0.0)

    def test_token_file_hides_raw_token_from_startup_logs(self) -> None:
        secret_tok = "SuperSecretTokenValue0123456789ABCDEFGH"
        uri = f"a7cii-bridge://192.168.1.10:8742?token={secret_tok}"
        t_line, u_line = B.format_startup_token_lines(secret_tok, uri, from_token_file=True)
        self.assertNotIn(secret_tok, t_line)
        self.assertNotIn(secret_tok, u_line)
        self.assertIn("<loaded from token file; hidden from logs>", t_line)
        self.assertIn("<loaded from token file; hidden from logs>", u_line)
        t_open, u_open = B.format_startup_token_lines(secret_tok, uri, from_token_file=False)
        self.assertIn(secret_tok, t_open)
        self.assertIn(secret_tok, u_open)

    def test_slate_vitals_and_screen_grab_symlink_and_size_caps(self) -> None:
        # Slate rejects symlinked targets and leaves zero stray .tmp files
        sd_dir = self.tmp / "sd_sym_test"
        (sd_dir / "PRIVATE" / "CINEMALAB").mkdir(parents=True)
        rt = B.BridgeRuntime(
            token="slate-sec-tok-0123456789abcdefgh",
            profile_path=self.tmp / "slate_prof" / "profile.json",
            sd_root=sd_dir,
        )
        with mock.patch.object(B, "_is_symlink_or_junction", return_value=True):
            st, body = rt.save_slate_payload({"roll": "Z009"})
            self.assertEqual(st, 200)
            self.assertFalse(body["persisted"])
            self.assertFalse(body["sd_synced"])
            vitals = rt.remote_vitals_payload()
            self.assertFalse(vitals["available"])

        st_ok, body_ok = rt.save_slate_payload({"roll": "B002", "scene": "04", "take": "01"})
        self.assertEqual(st_ok, 200)
        self.assertTrue(body_ok["persisted"])
        self.assertTrue(body_ok["sd_synced"])
        self.assertEqual(list((sd_dir / "PRIVATE" / "CINEMALAB").glob("*.tmp")), [])

        # Screen-grab 4 MiB cap rejects oversized PNG reads
        self.assertEqual(B.MAX_SCREEN_GRAB_BYTES, 4 * 1024 * 1024)
        big_file = self.tmp / "oversized.png"
        big_file.write_bytes(b"\x00" * (B.MAX_SCREEN_GRAB_BYTES + 16))
        self.assertIsNone(B._safe_read_bounded_bytes(big_file, B.MAX_SCREEN_GRAB_BYTES))

    def test_handler_timeout_and_bounded_connection_semaphore(self) -> None:
        handler_cls = B.make_handler_class(self.local_rt)
        self.assertEqual(handler_cls.timeout, 15.0)
        # Verify BoundedThreadingHTTPServer enforces max_connections with 503
        cap_rt = B.BridgeRuntime(token="cap-tok-0123456789abcdefgh", lan_enabled=False)
        cap_srv, _ = B.create_server(host="127.0.0.1", port=0, runtime=cap_rt, max_connections=1)
        cap_port = cap_srv.server_address[1]
        cap_thr = threading.Thread(target=cap_srv.serve_forever, daemon=True)
        cap_thr.start()
        try:
            # Hold the sole connection slot open with an idle TCP client
            with socket.create_connection(("127.0.0.1", cap_port), timeout=3.0) as holder:
                holder.sendall(b"GET /health HTTP/1.1\r\n")  # incomplete headers keep handler active
                time.sleep(0.08)
                st2, _, raw2 = self._raw_req(cap_port, "GET", "/health")
                self.assertEqual(st2, 503)
                self.assertIn(b"limit reached", raw2)
            # Once holder closes, new requests succeed cleanly
            time.sleep(0.08)
            st3, _, _ = self._raw_req(cap_port, "GET", "/health")
            self.assertEqual(st3, 200)
        finally:
            cap_srv.shutdown()
            cap_srv.server_close()
            cap_thr.join(timeout=2)

    def test_lut_push_equals_flag_putback_last_and_dynamic_denominators(self) -> None:
        # Missing flags synced into V31_SUPPORTED_FLAGS
        for flag in ("--no-swipe-clean-ui", "--no-shutter-sound", "--lab-scope120p", "--lab-raw-video"):
            self.assertIn(flag, B.V31_SUPPORTED_FLAGS)

        # LUT push passes --name=<display_name> safely even with leading dash
        auth = {"Authorization": f"Bearer {self.local_token}"}
        st_l, _, raw_l = self._raw_req(
            self.local_port,
            "POST",
            "/api/remote/lut-push",
            body={"cube_text": _make_valid_cube(17), "slot": 2, "name": "-LeadingDash", "usb_send": False},
            headers=auth,
        )
        self.assertEqual(st_l, 202)
        snap_l = self._wait_job(self.local_port, self.local_token, json.loads(raw_l.decode("utf-8"))["job_id"])
        self.assertIn("--name=-LeadingDash", snap_l["cli_args"])
        self.assertNotIn("--name", snap_l["cli_args"])

        # Dynamic telemetry total_steps matches apply_a7cii_suite.py (58, not hardcoded 28)
        st_t, _, raw_t = self._raw_req(
            self.local_port,
            "POST",
            "/api/remote/telemetry",
            body={"pal": False, "live": False},
            headers=auth,
        )
        self.assertEqual(st_t, 202)
        tel_created = json.loads(raw_t.decode("utf-8"))
        self.assertGreaterEqual(tel_created["total_steps"], 57)
        self._wait_job(self.local_port, self.local_token, tel_created["job_id"])

        # Put-Back defaults to --putback-last with dynamic total_steps when last_applied_suite.json exists
        last_json = self.tmp / "last_applied_suite.json"
        last_json.write_text(
            json.dumps({
                "mode": "multi",
                "family": "NTSC",
                "steps": [[37, f"mod_{i}", "a" * 64] for i in range(19)],
            }),
            encoding="utf-8",
        )
        recorded: list[list[str]] = []

        def _rec_runner(args: list[str], job: B.JobState) -> int:
            recorded.append(list(args))
            return 0

        pb_rt = B.BridgeRuntime(
            token="pb-last-tok-0123456789abcdefgh",
            runner=_rec_runner,
            last_applied_suite_path=last_json,
            lan_enabled=False,
        )
        st_pb, created_pb = pb_rt.start_remote_putback({"mode": "multi", "live": False})
        self.assertEqual(st_pb, 202)
        self.assertEqual(created_pb["cli_args"], ["--putback-last", "--selftest"])
        self.assertEqual(created_pb["total_steps"], 19)
        for _ in range(100):
            j = pb_rt.get_job(created_pb["job_id"])
            if j and j.snapshot()["status"] != "running":
                break
            time.sleep(0.01)
        self.assertEqual(recorded[-1], ["--putback-last", "--selftest"])

    def test_auto_restore_watcher_and_http_job_usb_mutual_exclusion(self) -> None:
        entered = threading.Event()
        release = threading.Event()
        watcher_calls: list[list[str]] = []
        http_calls: list[list[str]] = []

        def _blocking_watcher_exec(cli_args: list[str]) -> tuple[int, str]:
            watcher_calls.append(list(cli_args))
            entered.set()
            release.wait(timeout=3.0)
            return 0, "ok"

        def _http_runner(cli_args: list[str], job: B.JobState) -> int:
            http_calls.append(list(cli_args))
            return 0

        rt = B.BridgeRuntime(
            token="usb-mutex-tok-0123456789abcdefgh",
            runner=_http_runner,
            profile_path=self.tmp / "mutex_prof" / "profile.json",
            auto_restore_enabled=True,
            auto_restore_executor=_blocking_watcher_exec,
            lan_enabled=False,
        )
        self.assertIsNotNone(rt.watcher)
        assert rt.watcher is not None

        # 1. While AutoRestoreWatcher holds USB mutex, HTTP job MUST get 409 Conflict
        t = threading.Thread(target=rt.watcher._suite_executor, args=(["--mode", "multi", "--go"],), daemon=True)
        t.start()
        self.assertTrue(entered.wait(timeout=2.0))
        self.assertTrue(rt.has_active_job())
        st_conflict, resp_conflict = rt.start_job({"mode": "multi", "action": "selftest"})
        self.assertEqual(st_conflict, 409)
        self.assertEqual(http_calls, [])
        release.set()
        t.join(timeout=2.0)
        self.assertFalse(rt.has_active_job())

        # 2. While HTTP job holds USB mutex, AutoRestoreWatcher executor MUST refuse to run concurrently
        http_entered = threading.Event()
        http_release = threading.Event()

        def _blocking_http_runner(cli_args: list[str], job: B.JobState) -> int:
            http_entered.set()
            http_release.wait(timeout=3.0)
            return 0

        rt.runner = _blocking_http_runner
        st_ok, created = rt.start_job({"mode": "multi", "action": "selftest"})
        self.assertEqual(st_ok, 202)
        self.assertTrue(http_entered.wait(timeout=2.0))
        rc_busy, msg_busy = rt.watcher._suite_executor(["--mode", "multi", "--go"])
        self.assertNotEqual(rc_busy, 0)
        self.assertIn("busy", msg_busy.lower())
        self.assertEqual(len(watcher_calls), 1)  # did NOT execute a second concurrent USB call
        http_release.set()
        for _ in range(100):
            j = rt.get_job(created["job_id"])
            if j and j.snapshot()["status"] != "running":
                break
            time.sleep(0.01)

    def test_putback_manifest_path_schema_unsupported_flag_and_fallback_guards(self) -> None:
        # BR_1: Canonical windows/camera_private/last_applied_suite.json resolves; wrong windows/tools/... does NOT.
        repo_root = self.tmp / "fake_repo"
        suite_script = repo_root / "tools" / "apply_a7cii_suite.py"
        suite_script.parent.mkdir(parents=True, exist_ok=True)
        suite_script.write_text("# supports '--putback' and '--putback-last'\n", encoding="utf-8")

        upstream = repo_root / "a7cii-open-gate-test"
        wrong_manifest = upstream / "windows" / "tools" / "camera_private" / "last_applied_suite.json"
        wrong_manifest.parent.mkdir(parents=True, exist_ok=True)
        valid_payload = {
            "mode": "multi",
            "family": "NTSC",
            "steps": [[37, "shutter_dial_c2_v22", "a" * 64], [19, "markers_og_c2_v1", "b" * 64]],
        }
        wrong_manifest.write_text(json.dumps(valid_payload), encoding="utf-8")
        self.assertIsNone(B._resolve_last_applied_suite_path(suite_script, env={}))

        real_manifest = upstream / "windows" / "camera_private" / "last_applied_suite.json"
        real_manifest.parent.mkdir(parents=True, exist_ok=True)
        real_manifest.write_text(json.dumps(valid_payload), encoding="utf-8")
        resolved = B._resolve_last_applied_suite_path(suite_script, env={})
        self.assertEqual(resolved, real_manifest)
        loaded = B._load_last_applied_suite(resolved, root=upstream)
        self.assertIsNotNone(loaded)
        assert loaded is not None
        self.assertEqual(len(loaded["steps"]), 2)

        # Reject ancestor symlinks/junctions (e.g. windows or camera_private symlinked)
        orig_sym = B._is_symlink_or_junction

        def _fake_ancestor_sym(path: Path) -> bool:
            if path.name == "camera_private":
                return True
            return orig_sym(path)

        with mock.patch.object(B, "_is_symlink_or_junction", side_effect=_fake_ancestor_sym):
            self.assertIsNone(B._resolve_last_applied_suite_path(suite_script, env={}))
            self.assertIsNone(B._load_last_applied_suite(real_manifest))

        # Schema validation: accept valid 2-element [level, design]; reject empty, bad level, bad design, duplicates
        ok_2 = self.tmp / "ok2.json"
        ok_2.write_text(json.dumps({"steps": [[19, "markers_og_c2_v1"], [37, "scope_osd_c2_v1"]]}), encoding="utf-8")
        self.assertIsNotNone(B._load_last_applied_suite(ok_2))

        for bad_name, bad_doc in (
            ("empty_steps", {"steps": []}),
            ("bad_level", {"steps": [[99, "foo_c2_v1"]]}),
            ("bool_level", {"steps": [[True, "foo_c2_v1"]]}),
            ("bad_design", {"steps": [[37, "../evil"]]}),
            ("bad_sha", {"steps": [[37, "foo_c2_v1", "not_a_sha"]]}),
            ("dup_pair", {"steps": [[37, "foo_c2_v1"], [37, "foo_c2_v1"]]}),
            ("dup_design", {"steps": [[19, "foo_c2_v1"], [37, "foo_c2_v1"]]}),
            ("bad_family", {"mode": "multi", "family": "SECAM", "steps": [[37, "foo_c2_v1"]]}),
            ("extra_tuple", {"steps": [[37, "foo_c2_v1", "a" * 64, "extra"]]}),
        ):
            bf = self.tmp / f"bad_{bad_name}.json"
            bf.write_text(json.dumps(bad_doc), encoding="utf-8")
            self.assertIsNone(B._load_last_applied_suite(bf), msg=f"Expected rejection for {bad_name}")

        # BR_3: Script with '--putback' ONLY (no '--putback-last') MUST fail closed when manifest activates --putback-last
        legacy_repo = self.tmp / "legacy_pb_repo"
        legacy_script = legacy_repo / "tools" / "apply_a7cii_suite.py"
        legacy_script.parent.mkdir(parents=True, exist_ok=True)
        legacy_script.write_text(
            "import sys\n# supports '--putback' only, NOT putback-last\nprint('SHOULD_NOT_RUN')\nsys.exit(0)\n",
            encoding="utf-8",
        )
        legacy_rt = B.BridgeRuntime(
            token="br3-tok-0123456789abcdefgh",
            suite_script=legacy_script,
            last_applied_suite_path=real_manifest,
            profile_path=self.tmp / "br3_prof.json",
            lan_enabled=False,
        )
        st_br3, created_br3 = legacy_rt.start_remote_putback({"mode": "multi", "pal": False, "live": True})
        self.assertEqual(st_br3, 202)
        self.assertEqual(created_br3["cli_args"], ["--putback-last", "--go"])
        snap_br3 = created_br3
        for _ in range(100):
            j = legacy_rt.get_job(created_br3["job_id"])
            if j is not None:
                snap_br3 = j.snapshot()
                if snap_br3["status"] != "running":
                    break
            time.sleep(0.01)
        self.assertEqual(snap_br3["status"], "failed")
        self.assertEqual(snap_br3["exit_code"], 2)
        self.assertEqual(snap_br3["recovery_status"], "unverified")
        self.assertEqual(snap_br3["recovery_label"], "Recovery unverified")
        self.assertNotIn("SHOULD_NOT_RUN", "\n".join(snap_br3["lines"]))
        self.assertIn("RECOVERY_STATUS: UNVERIFIED", "\n".join(snap_br3["lines"]))

        # Mismatched/bare live fallback without last_applied_suite.json and without explicit plan/preset_id MUST be refused
        recorded_fb: list[list[str]] = []

        def _fb_runner(args: list[str], job: B.JobState) -> int:
            recorded_fb.append(list(args))
            nonce = job.recovery_nonce
            if nonce:
                job.emit_line(f"RECOVERY_VERIFIED: RESTORED [nonce={nonce}]")
            return 0

        fb_rt = B.BridgeRuntime(
            token="fb-tok-0123456789abcdefgh",
            suite_script=self.tmp / "no_manifest_repo" / "tools" / "apply_a7cii_suite.py",
            runner=_fb_runner,
            profile_path=self.tmp / "fb_prof.json",
            lan_enabled=False,
        )
        st_bare, resp_bare = fb_rt.start_remote_putback({"mode": "multi", "pal": False, "live": True})
        self.assertEqual(st_bare, 400)
        self.assertEqual(resp_bare["recovery_status"], "unverified")
        self.assertEqual(resp_bare["recovery_label"], "Recovery unverified")
        self.assertEqual(recorded_fb, [])

        # Mismatched mode vs preset_id or plan MUST be refused (400)
        st_mm1, _ = fb_rt.start_remote_putback({"mode": "multi", "preset_id": "allfps", "live": True})
        self.assertEqual(st_mm1, 400)
        st_mm2, _ = fb_rt.start_remote_putback(
            {"mode": "multi", "live": True, "plan": {"mode": "menus-only", "lab_allfps": True}}
        )
        self.assertEqual(st_mm2, 400)
        st_mm3, _ = fb_rt.start_remote_putback(
            {"mode": "multi", "live": True, "plan": {"mode": "multi", "action": "go"}}
        )
        self.assertEqual(st_mm3, 400)

        # Explicit plan preserves all preset/session flags and passes per-run --recovery-nonce
        st_ok, created_ok = fb_rt.start_remote_putback(
            {
                "mode": "menus-only",
                "pal": False,
                "live": True,
                "preset_id": "allfps",
                "plan": {"mode": "menus-only", "lab_allfps": True, "wake_heal": False, "pal": False},
            }
        )
        self.assertEqual(st_ok, 202)
        for _ in range(100):
            j = fb_rt.get_job(created_ok["job_id"])
            if j is not None and j.snapshot()["status"] != "running":
                break
            time.sleep(0.01)
        j_done = fb_rt.get_job(created_ok["job_id"])
        assert j_done is not None
        self.assertEqual(j_done.snapshot()["status"], "succeeded")
        self.assertEqual(j_done.snapshot()["recovery_status"], "restored")
        self.assertIn("--lab-allfps", recorded_fb[-1])
        self.assertIn("--no-wake-heal", recorded_fb[-1])
        self.assertIn("--putback", recorded_fb[-1])
        self.assertIn("--go", recorded_fb[-1])
        self.assertIn("--recovery-nonce", recorded_fb[-1])
        # Raw nonce must NOT be leaked in HTTP snapshot cli_args
        self.assertNotIn("--recovery-nonce", created_ok["cli_args"])

        # /api/jobs MUST refuse putback actions so put-backs always go through /api/remote/putback
        st_jobs_pb, _ = fb_rt.start_job({"mode": "multi", "action": "putback"})
        self.assertEqual(st_jobs_pb, 400)

        # Case-insensitive RECOVERY_STATUS: UNVERIFIED poison MUST fail closed even with valid nonce
        ci_nonce = "0123456789abcdef0123456789abcdef"
        for poison_line in (
            "recovery_status: unverified",
            "Recovery_Status: Unverified (drift)",
            "WARN  rEcOvErY_sTaTuS: uNvErIfIeD: CP mismatch",
        ):
            self.assertTrue(B._is_recovery_unverified_line(poison_line), msg=poison_line)
            self.assertFalse(
                B.has_verified_putback_proof(
                    [poison_line, f"RECOVERY_VERIFIED: RESTORED [nonce={ci_nonce}]"],
                    expected_nonce=ci_nonce,
                ),
                msg=poison_line,
            )

        def _ci_poison_runner(args: list[str], job: B.JobState) -> int:
            n = args[args.index("--recovery-nonce") + 1]
            job.emit_line("Recovery_Status: Unverified (lowercase/mixed poison)")
            job.emit_line(f"RECOVERY_VERIFIED: RESTORED [nonce={n}]")
            return 0

        fb_rt.runner = _ci_poison_runner
        st_ci, created_ci = fb_rt.start_remote_putback(
            {
                "mode": "menus-only",
                "pal": False,
                "live": True,
                "plan": {"mode": "menus-only", "lab_allfps": True, "pal": False},
            }
        )
        self.assertEqual(st_ci, 202)
        for _ in range(100):
            j = fb_rt.get_job(created_ci["job_id"])
            if j is not None and j.snapshot()["status"] != "running":
                break
            time.sleep(0.01)
        j_ci = fb_rt.get_job(created_ci["job_id"])
        assert j_ci is not None
        snap_ci = j_ci.snapshot()
        self.assertEqual(snap_ci["status"], "failed")
        self.assertEqual(snap_ci["exit_code"], 2)
        self.assertEqual(snap_ci["recovery_status"], "unverified")
        self.assertEqual(snap_ci["recovery_label"], "Recovery unverified")

        # remote.js static fail-closed checks: EOF handling, active_job_action tracking, hardcoded Recovery unverified
        remote_js = (HERE / "static" / "remote.js").read_text(encoding="utf-8")
        self.assertIn("active_job_action", remote_js)
        self.assertIn("if (!sawDone)", remote_js)
        self.assertIn('"Stream ended unexpectedly"', remote_js)
        self.assertNotIn('payload.recovery_label || "Recovery unverified"', remote_js)
        self.assertIn("body.preset_id = preset.id", remote_js)

    def test_zero_shell_true_zero_cdn_and_zero_personal_leaks_across_bridge_tree(self) -> None:
        # Dynamically construct forbidden strings so this test file stays 100% clean-room
        forbidden_tokens = (
            "ko" + "ze",
            "hr" + "nt",
            "chro" + "nos",
            "269b" + "71cd",
            "7caa" + "d0a3",
            "d115b0" + "14fa88",
            "LICENSE_" + "TYPE_",
            "C:\\" + "Users\\",
            "cl" + "nes",
        )
        cdn_patterns = (
            "fonts.googleapis.com",
            "cdnjs.cloudflare.com",
            "unpkg.com",
            "cdn.jsdelivr.net",
            "bootstrapcdn.com",
        )

        # Verify zero shell=True anywhere in bridge_server.py
        srv_src = (HERE / "bridge_server.py").read_text(encoding="utf-8")
        self.assertNotIn("shell=True", srv_src)
        self.assertIn("shell=False", srv_src)

        scanned = 0
        for root, dirs, files in os.walk(HERE):
            self.assertNotIn("__pycache__", dirs, msg=f"Forbidden __pycache__ under {root}")
            for fname in files:
                fpath = Path(root) / fname
                self.assertNotEqual(fpath.suffix.lower(), ".pyc", msg=f"Forbidden .pyc: {fpath.name}")
                text = fpath.read_text(encoding="utf-8", errors="replace")
                low = text.lower()
                for tok in forbidden_tokens:
                    self.assertNotIn(tok.lower(), low, msg=f"Forbidden leak token found in {fpath.name}")
                if fpath.parent.name == "static":
                    for cdn in cdn_patterns:
                        self.assertNotIn(cdn, low, msg=f"External CDN reference in {fpath.name}")
                scanned += 1
        self.assertGreaterEqual(scanned, 6)


if __name__ == "__main__":
    unittest.main()
