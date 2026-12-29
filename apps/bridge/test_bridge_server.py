"""Security & functional tests for apps/bridge/bridge_server.py.

Exercises real HTTP + SSE endpoints against an ephemeral localhost port using an
in-memory stub runner (zero USB touched, zero shell calls).

Run with:
    python -B -m unittest discover -s apps/bridge -p "test_*.py" -v
"""
from __future__ import annotations

import http.client
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import threading
import time
import unittest

HERE = Path(__file__).resolve().parent
DESKTOP_DIR = HERE.parent / "desktop"
for p in (HERE, DESKTOP_DIR):
    if str(p) not in sys.path:
        sys.path.insert(0, str(p))

import bridge_server as B  # noqa: E402
import loader_model as M  # noqa: E402


class TestBridgeServerSecurityAndStreaming(unittest.TestCase):
    def setUp(self) -> None:
        self.recorded_calls: list[list[str]] = []
        self.block_event = threading.Event()
        self.block_event.set()
        self.fake_cams = [
            M.DetectedCamera(
                vid=0x054C,
                pid=0x0E8A,
                state="mass_storage",
                label="Sony a7C II — Mass Storage (054C:0E8A)",
                driver="libusb0",
                masked_id="USB\\VID_054C&PID_0E8A\\***42",
            )
        ]

        def stub_runner(cli_args: list[str], job: B.JobState) -> int:
            self.recorded_calls.append(cli_args)

            class CancelFlag(B.JobHandle):
                def __init__(self) -> None:
                    self.stopped = False

                def terminate(self) -> None:
                    self.stopped = True
                    job_cancel_evt.set()

            job_cancel_evt = threading.Event()
            flag = CancelFlag()
            job.set_handle(flag)

            job.emit_line("Plan (4k, NTSC): 2 steps in ONE USB session:")
            job.emit_line("Step 1 of 2: dmmwb4688_c2_v1, DMM raw write buffer")
            if not self.block_event.is_set():
                # Wait until either test unblocks or cancel arrives
                while not self.block_event.is_set() and not job_cancel_evt.is_set():
                    time.sleep(0.01)
            if flag.stopped:
                job.emit_line("STOPPED by cancel")
                return 143
            job.emit_line("Step 2 of 2: shutter_dial_c2_v22, Shutter Angle v22")
            job.emit_line("ALL 2 STEPS PASSED ONE-SESSION SELFTEST (no USB touched).")
            return 0

        self._tmpdir = tempfile.TemporaryDirectory()
        self.profile_path = Path(self._tmpdir.name) / "profile.json"
        self.runtime = B.BridgeRuntime(
            token="test-secret-token-value-1234567890",
            runner=stub_runner,
            usb_detector=lambda: (list(self.fake_cams), None),
            profile_path=self.profile_path,
        )
        self.server, _ = B.create_server(host="127.0.0.1", port=0, runtime=self.runtime)
        self.port = self.server.server_address[1]
        self.thread = threading.Thread(target=self.server.serve_forever, daemon=True)
        self.thread.start()

    def tearDown(self) -> None:
        self.block_event.set()
        self.runtime.stop_auto_restore_loop()
        self.server.shutdown()
        self.server.server_close()
        self.thread.join(timeout=2)
        self._tmpdir.cleanup()

    def _req(
        self,
        method: str,
        path: str,
        body: bytes | dict | None = None,
        token: str | None = "test-secret-token-value-1234567890",
    ) -> tuple[int, dict]:
        conn = http.client.HTTPConnection("127.0.0.1", self.port, timeout=5)
        try:
            headers: dict[str, str] = {}
            if token is not None:
                headers["Authorization"] = f"Bearer {token}"
            payload: bytes | None = None
            if isinstance(body, dict):
                payload = json.dumps(body).encode("utf-8")
                headers["Content-Type"] = "application/json"
            elif isinstance(body, bytes):
                payload = body
                headers["Content-Type"] = "application/json"
            conn.request(method, path, body=payload, headers=headers)
            resp = conn.getresponse()
            raw = resp.read().decode("utf-8")
            return resp.status, json.loads(raw)
        finally:
            conn.close()

    def test_default_bind_is_localhost(self) -> None:
        self.assertEqual(B.DEFAULT_HOST, "127.0.0.1")
        self.assertFalse(self.runtime.lan_enabled)

    def test_auth_enforced_on_all_api_endpoints(self) -> None:
        for method, path in (
            ("GET", "/api/status"),
            ("GET", "/api/modes"),
            ("GET", "/api/auto-restore"),
            ("POST", "/api/auto-restore"),
            ("GET", "/api/profile"),
            ("POST", "/api/profile"),
            ("POST", "/api/jobs"),
            ("POST", "/api/plan"),
            ("GET", "/api/jobs/0123456789abcdef"),
            ("GET", "/api/jobs/0123456789abcdef/events"),
            ("POST", "/api/jobs/0123456789abcdef/cancel"),
            ("GET", "/api/remote/presets"),
            ("GET", "/api/remote/luts"),
            ("POST", "/api/remote/lut-push"),
            ("GET", "/api/remote/vitals"),
            ("GET", "/api/remote/watch"),
            ("POST", "/api/remote/watch"),
            ("GET", "/api/remote/slate"),
            ("POST", "/api/remote/slate"),
            ("GET", "/api/remote/screen-grab/latest"),
            ("GET", "/api/remote/screen-grab/meta"),
            ("POST", "/api/remote/screen-grab"),
            ("POST", "/api/remote/telemetry"),
            ("POST", "/api/remote/putback"),
        ):
            status_none, body_none = self._req(method, path, body={} if method == "POST" else None, token=None)
            self.assertEqual(status_none, 401, msg=f"no token on {method} {path}")
            self.assertNotIn("test-secret-token", json.dumps(body_none))

            status_bad, _ = self._req(method, path, body={} if method == "POST" else None, token="wrong-token")
            self.assertEqual(status_bad, 401, msg=f"wrong token on {method} {path}")

        # Public liveness probe leaks no sensitive info
        status_health, body_health = self._req("GET", "/health", token=None)
        self.assertEqual(status_health, 200)
        self.assertTrue(body_health["ok"])
        self.assertEqual(body_health["bridge_version"], "3.2.0")
        self.assertEqual(body_health["suite_version"], "45.0")
        self.assertNotIn("token", body_health)

    def test_status_and_modes_endpoints(self) -> None:
        status, data = self._req("GET", "/api/status")
        self.assertEqual(status, 200)
        self.assertEqual(data["bridge_version"], "3.2.0")
        self.assertEqual(data["suite_version"], "45.0")
        self.assertTrue(data["remote_ui_enabled"])
        self.assertEqual(len(data["cameras"]), 1)
        self.assertEqual(data["cameras"][0]["vid_pid"], "054C:0E8A")
        self.assertEqual(data["cameras"][0]["state"], "mass_storage")
        self.assertFalse(data["auto_restore_enabled"])

        status_m, modes = self._req("GET", "/api/modes")
        self.assertEqual(status_m, 200)
        self.assertEqual(modes["app_version"], M.APP_VERSION)
        self.assertEqual(modes["target_model"], "ILCE-7CM2")
        self.assertEqual(len(modes["modes"]), 9)
        self.assertEqual(len(modes["modules"]), 53)
        self.assertTrue(any(m["key"] == "rec_mag" and m["cli_flag"] == "--no-rec-mag" for m in modes["modules"]))
        self.assertTrue(any(m["key"] == "motion_lab" and m["cli_flag"] == "--no-motion-lab" for m in modes["modules"]))
        self.assertTrue(any(m["key"] == "raw_stack" and m["cli_flag"] == "--no-raw-stack" for m in modes["modules"]))
        self.assertTrue(any(m["key"] == "ghost_overlay" and m["cli_flag"] == "--no-ghost-overlay" for m in modes["modules"]))
        self.assertTrue(any(m["key"] == "film_fx_live" and m["cli_flag"] == "--no-film-fx-live" for m in modes["modules"]))
        self.assertEqual(modes["modes"][0]["id"], "multi")
        self.assertTrue(modes["modes"][0]["recommended"])

    def test_flag_and_command_injection_rejected(self) -> None:
        evil_payloads = [
            {"mode": "4k; calc.exe", "action": "selftest"},
            {"mode": "4k", "action": "selftest", "clear_result": "$(whoami)"},
            {"mode": "4k", "action": "selftest", "disabled_modules": ["--go; rm -rf /"]},
            {"mode": "4k", "action": "--evil"},
            {"mode": "4k", "action": "selftest", "extra_argv": ["--shell"]},
            {"mode": "4k", "action": "selftest", "hevc25": True, "pal": False},
            {"mode": "multi", "action": "selftest", "pro_bitrate": True},
            {"mode": "4k", "action": "selftest", "pal": True, "hevc30": True},
            {"mode": "multi", "action": "selftest", "precap": True},
        ]
        for payload in evil_payloads:
            status, body = self._req("POST", "/api/jobs", body=payload)
            self.assertEqual(status, 400, msg=f"expected 400 for {payload!r}, got {status} {body}")
        self.assertEqual(self.recorded_calls, [])

    def test_wave6_flags_forwarded_cleanly_over_bridge(self) -> None:
        status, created = self._req(
            "POST",
            "/api/jobs",
            body={
                "mode": "4k",
                "hevc30": True,
                "pro_bitrate": True,
                "disabled_modules": ["cinema_pro", "frontier", "scopes"],
                "action": "selftest",
            },
        )
        self.assertEqual(status, 202)
        jid = created["job_id"]
        for _ in range(100):
            ps, snap = self._req("GET", f"/api/jobs/{jid}")
            if ps == 200 and snap["status"] != "running":
                break
            time.sleep(0.01)
        self.assertEqual(snap["status"], "succeeded")
        self.assertEqual(
            self.recorded_calls[-1],
            ["--mode", "4k", "--hevc30", "--pro-bitrate", "--no-cinema-pro", "--no-frontier", "--no-scopes", "--selftest"],
        )

    def test_wave30_plan_endpoint_counts_flags_conflicts_and_warnings(self) -> None:
        # Flagship NTSC (--mode multi --lab-ff60p-2f): Wake-Heal ON
        st, body = self._req("POST", "/api/plan", body={"mode": "multi", "lab_ff60p_2f": True, "action": "go"})
        self.assertEqual(st, 200)
        self.assertTrue(body["valid"])
        self.assertTrue(body["wake_heal_active"])
        self.assertEqual(body["total_steps"], 70)
        self.assertEqual(body["cli_args"], ["--mode", "multi", "--lab-ff60p-2f", "--go"])

        # Flagship NTSC with --no-wake-heal: 1 fewer step
        st, body_nowh = self._req("POST", "/api/plan", body={"mode": "multi", "lab_ff60p_2f": True, "wake_heal": False, "action": "go"})
        self.assertEqual(st, 200)
        self.assertFalse(body_nowh["wake_heal_active"])
        self.assertEqual(body_nowh["total_steps"], body["total_steps"] - 1)
        self.assertIn("--no-wake-heal", body_nowh["cli_args"])

        # Flagship NTSC with --imola-master --bt-mic (Wake-Heal ON): +3 steps
        st, body_ib = self._req(
            "POST",
            "/api/plan",
            body={"mode": "multi", "lab_ff60p_2f": True, "imola_master": True, "bt_mic": True, "action": "go"},
        )
        self.assertEqual(st, 200)
        self.assertTrue(body_ib["wake_heal_active"])
        self.assertEqual(body_ib["total_steps"], body["total_steps"] + 3)
        self.assertIn("--imola-master", body_ib["cli_args"])
        self.assertIn("--bt-mic", body_ib["cli_args"])

        # --imola-master + --tune-grain conflict -> 400
        st, bad_imola = self._req("POST", "/api/plan", body={"mode": "multi", "imola_master": True, "tune_grain": True})
        self.assertEqual(st, 400)
        self.assertFalse(bad_imola["valid"])

        # Flagship NTSC with --af-spot + Wake-Heal ON -> 400 conflict; with wake_heal=False -> +2 net steps
        st, bad_af = self._req("POST", "/api/plan", body={"mode": "multi", "lab_ff60p_2f": True, "af_spot": True, "wake_heal": True})
        self.assertEqual(st, 400)
        self.assertFalse(bad_af["valid"])
        self.assertTrue(any("--no-wake-heal" in d for d in bad_af["details"]))

        st, ok_af = self._req("POST", "/api/plan", body={"mode": "multi", "lab_ff60p_2f": True, "af_spot": True, "wake_heal": False, "action": "go"})
        self.assertEqual(st, 200)
        self.assertEqual(ok_af["total_steps"], body["total_steps"] + 2)
        self.assertIn("--af-spot", ok_af["cli_args"])
        self.assertIn("--no-wake-heal", ok_af["cli_args"])

        # Wave 30 Unified All-FPS Open Gate + Lab Wake-Heal
        st_af, b_af = self._req("POST", "/api/plan", body={"mode": "menus-only", "lab_allfps": True, "action": "go"})
        self.assertEqual(st_af, 200)
        self.assertTrue(b_af["wake_heal_active"])
        self.assertEqual(b_af["total_steps"], 64)
        self.assertIn("--lab-allfps", b_af["cli_args"])
        self.assertTrue(any("Smart Proxy Auto-Gate active" in w for w in b_af["warnings"]))

        # Wave 27/28/30 Silicon Lab modes with default-ON Lab Wake-Heal & scope120p
        st_og30, b_og30 = self._req("POST", "/api/plan", body={"mode": "menus-only", "lab_og30p_4k": True, "action": "go"})
        self.assertEqual(st_og30, 200)
        self.assertEqual(b_og30["total_steps"], 63)

        # Wave 35-37 opt-in --bt-a2dp, --lab-58k-50p & frontier flags over Bridge /api/plan
        st_a2dp, b_a2dp = self._req("POST", "/api/plan", body={"mode": "multi", "lab_ff60p_2f": True, "bt_a2dp": True, "action": "go"})
        self.assertEqual(st_a2dp, 200)
        self.assertTrue(b_a2dp["wake_heal_active"])
        self.assertEqual(b_a2dp["total_steps"], body["total_steps"] + 2)
        self.assertIn("--bt-a2dp", b_a2dp["cli_args"])

        st_max, b_max = self._req(
            "POST",
            "/api/plan",
            body={
                "mode": "multi",
                "lab_ff60p_2f": True,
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
            },
        )
        self.assertEqual(st_max, 200)
        self.assertEqual(b_max["total_steps"], 89)
        for fl in ("--bt-a2dp", "--bt-earbud-mic", "--field-triggers", "--vintage-lens", "--wifi-gallery", "--apple-live-photo", "--face-af-burst", "--melanin-lab", "--af-pro", "--usb-mic", "--qr-labs", "--srt-monitor", "--anamorphic-ibis", "--tc-jamsync", "--freed-vp", "--midi-fiz", "--instax-print", "--arcade"):
            self.assertIn(fl, b_max["cli_args"])

        st_58k_ntsc, b_58k_ntsc = self._req("POST", "/api/plan", body={"mode": "menus-only", "lab_58k_50p": True, "action": "go"})
        self.assertEqual(st_58k_ntsc, 400)
        self.assertFalse(b_58k_ntsc["valid"])
        self.assertTrue(any("PAL" in d or "--pal" in d for d in b_58k_ntsc["details"]))

        st_58k, b_58k = self._req("POST", "/api/plan", body={"mode": "menus-only", "pal": True, "lab_58k_50p": True, "action": "go"})
        self.assertEqual(st_58k, 200)
        self.assertTrue(b_58k["wake_heal_active"])
        self.assertEqual(b_58k["total_steps"], 65)
        self.assertIn("--pal", b_58k["cli_args"])
        self.assertIn("--lab-58k-50p", b_58k["cli_args"])
        self.assertIn("--lab-og30p-4k", b_og30["cli_args"])

        st_sc30, b_sc30 = self._req("POST", "/api/plan", body={"mode": "menus-only", "lab_scope30p_12b": True, "action": "go"})
        self.assertEqual(st_sc30, 200)
        self.assertEqual(b_sc30["total_steps"], 63)
        self.assertIn("--lab-scope30p-12b", b_sc30["cli_args"])
        self.assertTrue(any("Smart Proxy Auto-Gate active" in w for w in b_sc30["warnings"]))

        for lab_body in (
            {"mode": "menus-only", "lab_og1080_120p": True, "action": "go"},
            {"mode": "menus-only", "lab_og1080_hfr": True, "action": "go"},
            {"mode": "menus-only", "pal": True, "lab_gate3_pal50": True, "action": "go"},
            {"mode": "menus-only", "lab_scope120p": True, "action": "go"},
        ):
            st_lab, b_lab = self._req("POST", "/api/plan", body=lab_body)
            self.assertEqual(st_lab, 200, msg=str(lab_body))
            self.assertTrue(any("Smart Proxy Auto-Gate active" in w for w in b_lab["warnings"]), msg=str(lab_body))

        st, body_dis = self._req(
            "POST",
            "/api/plan",
            body={"mode": "menus-only", "disabled_modules": ["dsq", "focusmap_og", "markers_og", "film_rolls", "xpan", "stills_fx", "film_fx_live", "motion_lab", "raw_stack", "ghost_overlay", "rec_mag"], "action": "go"},
        )
        self.assertEqual(st, 200)
        self.assertEqual(
            body_dis["cli_args"],
            ["--mode", "menus-only", "--no-dsq", "--no-focusmap-og", "--no-markers-og", "--no-film-rolls", "--no-xpan", "--no-stills-fx", "--no-film-fx-live", "--no-motion-lab", "--no-raw-stack", "--no-ghost-overlay", "--no-rec-mag", "--go"],
        )

        st, body_w = self._req(
            "POST", "/api/plan", body={"mode": "4k", "disabled_modules": ["fx3", "main_ctrl"], "action": "selftest"}
        )
        self.assertEqual(st, 200)
        self.assertTrue(body_w["valid"])
        self.assertEqual(len(body_w["warnings"]), 1)
        self.assertIn("FL2/FL3", body_w["warnings"][0])

        st, body_bad = self._req("POST", "/api/plan", body={"mode": "multi", "pro_bitrate": True})
        self.assertEqual(st, 400)
        self.assertFalse(body_bad["valid"])
        self.assertIn("multi already includes", " ".join(body_bad["details"]))
        # Plan preview never launches the runner.
        self.assertEqual(self.recorded_calls, [])

    def test_job_snapshot_carries_additive_warnings(self) -> None:
        st, created = self._req(
            "POST",
            "/api/jobs",
            body={"mode": "menus-only", "disabled_modules": ["fx3", "main_ctrl"], "action": "selftest"},
        )
        self.assertEqual(st, 202)
        self.assertEqual(len(created["warnings"]), 1)
        jid = created["job_id"]
        for _ in range(100):
            ps, snap = self._req("GET", f"/api/jobs/{jid}")
            if ps == 200 and snap["status"] != "running":
                break
            time.sleep(0.01)
        self.assertEqual(snap["status"], "succeeded")
        self.assertIn("FL2/FL3", snap["warnings"][0])
        self.assertEqual(self.recorded_calls[-1], ["--mode", "menus-only", "--no-fx3", "--no-main-ctrl", "--selftest"])

        st2, created2 = self._req("POST", "/api/jobs", body={"mode": "4k", "action": "selftest"})
        self.assertEqual(st2, 202)
        self.assertEqual(created2["warnings"], [])
        for _ in range(100):
            ps, snap2 = self._req("GET", f"/api/jobs/{created2['job_id']}")
            if ps == 200 and snap2["status"] != "running":
                break
            time.sleep(0.01)

    def test_oversized_body_rejected_with_413(self) -> None:
        huge = b'{"mode":"' + (b"a" * (B.MAX_BODY_BYTES + 128)) + b'"}'
        status, _ = self._req("POST", "/api/jobs", body=huge)
        self.assertEqual(status, 413)
        self.assertEqual(self.recorded_calls, [])

    def test_selftest_job_streams_sse_and_completes(self) -> None:
        status, created = self._req(
            "POST",
            "/api/jobs",
            body={"mode": "multi", "disabled_modules": ["battery"], "action": "selftest"},
        )
        self.assertEqual(status, 202)
        job_id = created["job_id"]

        # Read full SSE stream
        conn = http.client.HTTPConnection("127.0.0.1", self.port, timeout=5)
        try:
            conn.request(
                "GET",
                f"/api/jobs/{job_id}/events",
                headers={"Authorization": "Bearer test-secret-token-value-1234567890"},
            )
            resp = conn.getresponse()
            self.assertEqual(resp.status, 200)
            self.assertIn("text/event-stream", resp.getheader("Content-Type") or "")
            sse_body = resp.read().decode("utf-8")
        finally:
            conn.close()

        self.assertIn("event: log", sse_body)
        self.assertIn("event: progress", sse_body)
        self.assertIn("event: done", sse_body)

        poll_status, snap = self._req("GET", f"/api/jobs/{job_id}")
        self.assertEqual(poll_status, 200)
        self.assertEqual(snap["status"], "succeeded")
        self.assertEqual(snap["exit_code"], 0)
        self.assertEqual(snap["step"], 2)
        self.assertEqual(snap["total_steps"], 2)
        self.assertEqual(self.recorded_calls, [["--mode", "multi", "--no-battery", "--selftest"]])

    def test_concurrent_job_returns_409_and_cancel_works(self) -> None:
        self.block_event.clear()
        s1, j1 = self._req("POST", "/api/jobs", body={"mode": "4k", "action": "selftest"})
        self.assertEqual(s1, 202)

        # Wait briefly until step 1 runs
        time.sleep(0.05)

        # Second concurrent job MUST be refused with 409 Conflict
        s2, j2 = self._req("POST", "/api/jobs", body={"mode": "menus-only", "action": "selftest"})
        self.assertEqual(s2, 409)
        self.assertEqual(j2["active_job_id"], j1["job_id"])

        # Cancel the first job cleanly
        sc, jc = self._req("POST", f"/api/jobs/{j1['job_id']}/cancel", body={})
        self.assertEqual(sc, 200)
        self.assertTrue(jc["cancel_requested"])

        for _ in range(50):
            _, snap = self._req("GET", f"/api/jobs/{j1['job_id']}")
            if snap["status"] != "running":
                break
            time.sleep(0.02)
        self.assertEqual(snap["status"], "cancelled")

    def test_http11_connection_close_prevents_keepalive_desync(self) -> None:
        self.block_event.clear()
        s1, j1 = self._req("POST", "/api/jobs", body={"mode": "4k", "action": "selftest"})
        self.assertEqual(s1, 202)
        time.sleep(0.05)

        conn = http.client.HTTPConnection("127.0.0.1", self.port, timeout=5)
        try:
            conn.request(
                "POST",
                f"/api/jobs/{j1['job_id']}/cancel",
                body=b"{}",
                headers={
                    "Authorization": "Bearer test-secret-token-value-1234567890",
                    "Content-Type": "application/json",
                },
            )
            r1 = conn.getresponse()
            r1.read()
            self.assertEqual(r1.status, 200)
            self.assertEqual((r1.getheader("Connection") or "").lower(), "close")

            conn.request(
                "GET",
                "/api/status",
                headers={"Authorization": "Bearer test-secret-token-value-1234567890"},
            )
            r2 = conn.getresponse()
            r2.read()
            self.assertEqual(r2.status, 200)

            conn.request(
                "POST",
                "/api/jobs",
                body=b'{"mode":"4k","action":"selftest"}',
                headers={"Content-Type": "application/json"},
            )
            r3 = conn.getresponse()
            r3.read()
            self.assertEqual(r3.status, 401)
            self.assertEqual((r3.getheader("Connection") or "").lower(), "close")

            conn.request(
                "GET",
                "/api/status",
                headers={"Authorization": "Bearer test-secret-token-value-1234567890"},
            )
            r4 = conn.getresponse()
            r4.read()
            self.assertEqual(r4.status, 200)
        finally:
            conn.close()

    def test_job_history_evicts_oldest_finished_jobs_beyond_cap(self) -> None:
        self.runtime.max_job_history = 3
        job_ids: list[str] = []
        for _ in range(5):
            st, body = self._req("POST", "/api/jobs", body={"mode": "4k", "action": "selftest"})
            self.assertEqual(st, 202)
            jid = body["job_id"]
            job_ids.append(jid)
            for _ in range(100):
                ps, snap = self._req("GET", f"/api/jobs/{jid}")
                if ps == 200 and snap["status"] != "running":
                    break
                time.sleep(0.01)

        for evicted_id in job_ids[:2]:
            st, _ = self._req("GET", f"/api/jobs/{evicted_id}")
            self.assertEqual(st, 404, msg=f"expected evicted job {evicted_id} to return 404")
        for kept_id in job_ids[2:]:
            st, snap = self._req("GET", f"/api/jobs/{kept_id}")
            self.assertEqual(st, 200, msg=f"expected retained job {kept_id} to return 200")
            self.assertEqual(snap["status"], "succeeded")

    def test_sse_subscriber_cap_returns_429(self) -> None:
        self.runtime.max_sse_subscribers = 2
        self.block_event.clear()
        st, created = self._req("POST", "/api/jobs", body={"mode": "4k", "action": "selftest"})
        self.assertEqual(st, 202)
        jid = created["job_id"]
        time.sleep(0.05)

        conns: list[http.client.HTTPConnection] = []
        try:
            for _ in range(2):
                c = http.client.HTTPConnection("127.0.0.1", self.port, timeout=5)
                conns.append(c)
                c.request(
                    "GET",
                    f"/api/jobs/{jid}/events",
                    headers={"Authorization": "Bearer test-secret-token-value-1234567890"},
                )
                r = c.getresponse()
                self.assertEqual(r.status, 200)

            c3 = http.client.HTTPConnection("127.0.0.1", self.port, timeout=5)
            conns.append(c3)
            c3.request(
                "GET",
                f"/api/jobs/{jid}/events",
                headers={"Authorization": "Bearer test-secret-token-value-1234567890"},
            )
            r3 = c3.getresponse()
            body3 = json.loads(r3.read().decode("utf-8"))
            self.assertEqual(r3.status, 429)
            self.assertIn("Too many", body3.get("error", ""))
        finally:
            self.block_event.set()
            for c in conns:
                c.close()
            for _ in range(100):
                _, snap = self._req("GET", f"/api/jobs/{jid}")
                if snap["status"] != "running":
                    break
                time.sleep(0.01)

    def test_lan_failed_auth_throttle_returns_429(self) -> None:
        lan_rt = B.BridgeRuntime(
            token="lan-secret-token-9876543210",
            runner=lambda _args, _job: 0,
            usb_detector=lambda: ([], None),
            lan_enabled=True,
            auth_fail_max=3,
            auth_lockout_sec=30.0,
        )
        lan_srv, _ = B.create_server(host="127.0.0.1", port=0, runtime=lan_rt)
        lan_port = lan_srv.server_address[1]
        lan_thr = threading.Thread(target=lan_srv.serve_forever, daemon=True)
        lan_thr.start()
        try:
            for attempt in range(3):
                conn = http.client.HTTPConnection("127.0.0.1", lan_port, timeout=5)
                try:
                    conn.request("GET", "/api/status", headers={"Authorization": "Bearer wrong"})
                    resp = conn.getresponse()
                    resp.read()
                    self.assertEqual(resp.status, 401, msg=f"attempt {attempt + 1} should return 401")
                finally:
                    conn.close()

            conn = http.client.HTTPConnection("127.0.0.1", lan_port, timeout=5)
            try:
                conn.request("GET", "/api/status", headers={"Authorization": "Bearer lan-secret-token-9876543210"})
                resp = conn.getresponse()
                payload = json.loads(resp.read().decode("utf-8"))
                self.assertEqual(resp.status, 429)
                self.assertIsNotNone(resp.getheader("Retry-After"))
                self.assertIn("Too many", payload.get("error", ""))
            finally:
                conn.close()
        finally:
            lan_srv.shutdown()
            lan_srv.server_close()
            lan_thr.join(timeout=2)

    def test_wave28_auto_restore_and_profile_endpoints(self) -> None:
        st0, body0 = self._req("GET", "/api/profile")
        self.assertEqual(st0, 404)
        self.assertNotIn(str(self.profile_path), json.dumps(body0))

        st_save, body_save = self._req(
            "POST",
            "/api/profile",
            body={
                "profile_name": "field_rig_v28",
                "preset": "flagship",
                "suite_config": {"imola_master": True},
                "cinema_lab_preferences": {"auto_restore_on_usb": True, "cooldown_sec": 45},
            },
        )
        self.assertEqual(st_save, 200)
        self.assertTrue(body_save["saved"])
        self.assertTrue(body_save["volatile_ram_only"])
        self.assertEqual(body_save["nand_writes"], 0)
        self.assertEqual(body_save["profile"]["profile_name"], "field_rig_v28")
        self.assertIn("--imola-master", body_save["profile"]["cli_args_preview"])

        st_get, body_get = self._req("GET", "/api/profile")
        self.assertEqual(st_get, 200)
        self.assertEqual(body_get["profile"]["integrity_sha256"], body_save["profile"]["integrity_sha256"])

        st_bad, _ = self._req("POST", "/api/profile", body={"evil": 1})
        self.assertEqual(st_bad, 400)
        st_bad_ar, _ = self._req("POST", "/api/auto-restore", body={"enabled": "yes"})
        self.assertEqual(st_bad_ar, 400)

        st_ar1, ar1 = self._req("GET", "/api/auto-restore")
        self.assertEqual(st_ar1, 200)
        self.assertFalse(ar1["enabled"])
        self.assertEqual(ar1["nand_writes"], 0)

        st_ar2, ar2 = self._req("POST", "/api/auto-restore", body={"enabled": True, "cooldown_sec": 30})
        self.assertEqual(st_ar2, 200)
        self.assertTrue(ar2["enabled"])
        self.assertEqual(ar2["cooldown_sec"], 30.0)
        self.assertTrue(ar2["profile_saved"])

    def test_subprocess_handle_escalates_terminate_to_kill_on_timeout(self) -> None:
        class StubHungPopen:
            def __init__(self) -> None:
                self.terminated = 0
                self.killed = 0
                self._alive = True

            def poll(self) -> int | None:
                return None if self._alive else -9

            def terminate(self) -> None:
                self.terminated += 1

            def wait(self, timeout: float | None = None) -> int:
                raise subprocess.TimeoutExpired(cmd="stub", timeout=timeout or 0.0)

            def kill(self) -> None:
                self.killed += 1
                self._alive = False

        proc = StubHungPopen()
        handle = B.SubprocessJobHandle(proc, kill_timeout=0.05)  # type: ignore[arg-type]
        handle.terminate()
        handle.terminate()
        self.assertEqual(proc.terminated, 1)
        self.assertEqual(proc.killed, 1)

    def test_putback_recovery_verification_and_remote_js_gates(self) -> None:
        """Bridge live put-back MUST fail closed unless exit 0 + sticky line-anchored per-run
        nonce-bound `RECOVERY_VERIFIED: RESTORED [nonce=<hex>]` with ZERO `RECOVERY_STATUS: UNVERIFIED`
        substrings anywhere in output; remote.js MUST fail closed on EOF/attach/non-restored."""
        test_nonce = "0123456789abcdef0123456789abcdef"
        wrong_nonce = "fedcba9876543210fedcba9876543210"
        # Direct unit checks on per-run nonce-bound proof matcher + BR_2 substring poison
        self.assertFalse(B.has_verified_putback_proof(["RECOVERY_VERIFIED: RESTORED"]))
        self.assertFalse(B.has_verified_putback_proof(["RECOVERY_VERIFIED: RESTORED (ok)"]))
        self.assertFalse(B.has_verified_putback_proof(["RECOVERY_VERIFIED: RESTORED"], expected_nonce=test_nonce))
        self.assertFalse(B.has_verified_putback_proof([f"RECOVERY_VERIFIED: RESTORED [nonce={wrong_nonce}]"], expected_nonce=test_nonce))
        self.assertFalse(B.has_verified_putback_proof([f"DEBUG: expected RECOVERY_VERIFIED: RESTORED [nonce={test_nonce}]"], expected_nonce=test_nonce))
        self.assertFalse(B.has_verified_putback_proof([f"INFO  RECOVERY_VERIFIED: RESTORED [nonce={test_nonce}]"], expected_nonce=test_nonce))
        self.assertFalse(B.has_verified_putback_proof([f"RECOVERY_VERIFIED: RESTORED [nonce={test_nonce}] trailing"], expected_nonce=test_nonce))
        # BR_2: ANY RECOVERY_STATUS: UNVERIFIED substring poisons the result permanently
        self.assertFalse(B.has_verified_putback_proof([
            "RECOVERY_STATUS: UNVERIFIED: CP readback mismatch on L13",
            f"RECOVERY_VERIFIED: RESTORED [nonce={test_nonce}]",
        ], expected_nonce=test_nonce))
        self.assertFalse(B.has_verified_putback_proof([
            "WARN  RECOVERY_STATUS: UNVERIFIED",
            f"RECOVERY_VERIFIED: RESTORED [nonce={test_nonce}]",
        ], expected_nonce=test_nonce))
        self.assertTrue(B.has_verified_putback_proof([
            f"RECOVERY_VERIFIED: RESTORED [nonce={test_nonce}]",
        ], expected_nonce=test_nonce))

        def _run_putback_case(
            *,
            suite_script: Path | None = None,
            force_none_script: bool = False,
            runner=None,
            live: bool = True,
            cancel_mid_run: bool = False,
            subprocess_timeout_sec: float = B.DEFAULT_SUBPROCESS_TIMEOUT_SEC,
        ) -> tuple[dict, str]:
            tok = "putback-test-token-value-1234567890"
            with tempfile.TemporaryDirectory(prefix="a7cii_bridge_pb_") as td_rt:
                rt = B.BridgeRuntime(
                    token=tok,
                    suite_script=suite_script,
                    runner=runner,
                    usb_detector=lambda: ([], None),
                    profile_path=Path(td_rt) / "profile.json",
                    subprocess_timeout_sec=subprocess_timeout_sec,
                )
                if force_none_script:
                    rt.suite_script = None
                srv, _ = B.create_server(host="127.0.0.1", port=0, runtime=rt)
                port = srv.server_address[1]
                thr = threading.Thread(target=srv.serve_forever, daemon=True)
                thr.start()
                try:
                    conn = http.client.HTTPConnection("127.0.0.1", port, timeout=5)
                    headers = {
                        "Authorization": f"Bearer {tok}",
                        "Content-Type": "application/json",
                    }
                    conn.request(
                        "POST",
                        "/api/remote/putback",
                        body=json.dumps({
                            "mode": "multi",
                            "pal": False,
                            "live": live,
                            "plan": {"mode": "multi", "pal": False, "lab_ff60p_2f": True, "wake_heal": True},
                        }).encode("utf-8"),
                        headers=headers,
                    )
                    resp = conn.getresponse()
                    created = json.loads(resp.read().decode("utf-8"))
                    self.assertEqual(resp.status, 202, created)
                    jid = created["job_id"]
                    if cancel_mid_run:
                        time.sleep(0.05)
                        conn.request("POST", f"/api/jobs/{jid}/cancel", body=b"{}", headers=headers)
                        rc_resp = conn.getresponse()
                        rc_resp.read()
                        self.assertEqual(rc_resp.status, 200)
                    snap = created
                    deadline = time.time() + 5.0
                    while time.time() < deadline:
                        conn.request("GET", f"/api/jobs/{jid}", headers={"Authorization": f"Bearer {tok}"})
                        r2 = conn.getresponse()
                        snap = json.loads(r2.read().decode("utf-8"))
                        if snap["status"] != "running":
                            break
                        time.sleep(0.02)
                    conn.request("GET", f"/api/jobs/{jid}/events", headers={"Authorization": f"Bearer {tok}"})
                    r_sse = conn.getresponse()
                    sse_raw = r_sse.read().decode("utf-8", "replace")
                    conn.close()
                    return snap, sse_raw
                finally:
                    rt.stop_auto_restore_loop()
                    srv.shutdown()
                    srv.server_close()
                    thr.join(timeout=2)

        # Case A: Missing suite_script (both nonexistent path and None) -> exit 2, "Recovery unverified"
        with tempfile.TemporaryDirectory(prefix="a7cii_pb_missing_") as td_m:
            missing = Path(td_m) / "tools" / "apply_a7cii_suite.py"
            snap_a1, sse_a1 = _run_putback_case(suite_script=missing)
            self.assertEqual(snap_a1["status"], "failed")
            self.assertEqual(snap_a1["exit_code"], 2)
            self.assertEqual(snap_a1["recovery_status"], "unverified")
            self.assertEqual(snap_a1["recovery_label"], "Recovery unverified")
            self.assertIn("RECOVERY_STATUS: UNVERIFIED", "\n".join(snap_a1["lines"]))
            self.assertIn('"recovery_status":"unverified"', sse_a1)
            self.assertIn('"recovery_label":"Recovery unverified"', sse_a1)

        snap_a2, _ = _run_putback_case(force_none_script=True)
        self.assertEqual(snap_a2["status"], "failed")
        self.assertEqual(snap_a2["exit_code"], 2)
        self.assertEqual(snap_a2["recovery_status"], "unverified")
        self.assertEqual(snap_a2["recovery_label"], "Recovery unverified")

        # Case B: Stub suite_script WITHOUT --putback support -> MUST NEVER return 0; "Recovery unverified"
        with tempfile.TemporaryDirectory(prefix="a7cii_pb_nopb_") as td_b:
            stub_nopb = Path(td_b) / "tools" / "apply_a7cii_suite.py"
            stub_nopb.parent.mkdir(parents=True, exist_ok=True)
            stub_nopb.write_text("# legacy script without putback flag\nprint('ok')\n", encoding="utf-8")
            snap_b, sse_b = _run_putback_case(suite_script=stub_nopb)
            self.assertEqual(snap_b["status"], "failed")
            self.assertEqual(snap_b["exit_code"], 2)
            self.assertEqual(snap_b["recovery_status"], "unverified")
            self.assertEqual(snap_b["recovery_label"], "Recovery unverified")
            self.assertIn("RECOVERY_STATUS: UNVERIFIED", "\n".join(snap_b["lines"]))
            self.assertIn('"recovery_label":"Recovery unverified"', sse_b)

        # Case C: Default subprocess runner WITH --putback flag that exits 0 WITHOUT proof -> "Recovery unverified"
        with tempfile.TemporaryDirectory(prefix="a7cii_pb_noproof_") as td_c:
            stub_noproof = Path(td_c) / "tools" / "apply_a7cii_suite.py"
            stub_noproof.parent.mkdir(parents=True, exist_ok=True)
            stub_noproof.write_text(
                "import sys\n# supports '--putback'\nprint('INFO  finished without proof')\nsys.exit(0)\n",
                encoding="utf-8",
            )
            snap_c, _ = _run_putback_case(suite_script=stub_noproof)
            self.assertEqual(snap_c["status"], "failed")
            self.assertEqual(snap_c["exit_code"], 2)
            self.assertEqual(snap_c["recovery_status"], "unverified")
            self.assertEqual(snap_c["recovery_label"], "Recovery unverified")

        # Case D: Custom runner returning 0 WITHOUT RECOVERY_VERIFIED: RESTORED -> "Recovery unverified"
        def _runner_no_proof(_args, job):
            job.emit_line("INFO  Printed guidance only.")
            return 0

        snap_d, _ = _run_putback_case(runner=_runner_no_proof)
        self.assertEqual(snap_d["status"], "failed")
        self.assertEqual(snap_d["exit_code"], 2)
        self.assertEqual(snap_d["recovery_status"], "unverified")
        self.assertEqual(snap_d["recovery_label"], "Recovery unverified")

        # Case E: Substring spoofing / static non-nonce / wrong-nonce + exit 0 -> "Recovery unverified"
        def _runner_spoof(_args, job):
            job.emit_line("DEBUG: expected RECOVERY_VERIFIED: RESTORED but failed")
            job.emit_line("RECOVERY_VERIFIED: RESTORED")
            job.emit_line(f"RECOVERY_VERIFIED: RESTORED [nonce={wrong_nonce}]")
            return 0

        snap_e, _ = _run_putback_case(runner=_runner_spoof)
        self.assertEqual(snap_e["status"], "failed")
        self.assertEqual(snap_e["exit_code"], 2)
        self.assertEqual(snap_e["recovery_status"], "unverified")
        self.assertEqual(snap_e["recovery_label"], "Recovery unverified")

        # Case F (BR_2): Non-parenthesized / prefixed UNVERIFIED substring + matching nonce RESTORED + ring-buffer eviction -> sticky unverified wins
        def _runner_unverified_evicted(args, job):
            self.assertIn("--recovery-nonce", args)
            nonce = args[args.index("--recovery-nonce") + 1]
            job.emit_line("RECOVERY_STATUS: UNVERIFIED: CP readback mismatch on L13")
            job.emit_line("WARN  RECOVERY_STATUS: UNVERIFIED")
            job.emit_line(f"RECOVERY_VERIFIED: RESTORED [nonce={nonce}]")
            for i in range(B.MAX_LOG_LINES + 60):
                job.emit_line(f"INFO  filler {i}")
            return 0

        snap_f, _ = _run_putback_case(runner=_runner_unverified_evicted)
        self.assertEqual(snap_f["status"], "failed")
        self.assertEqual(snap_f["exit_code"], 2)
        self.assertEqual(snap_f["recovery_status"], "unverified")
        self.assertEqual(snap_f["recovery_label"], "Recovery unverified")

        # Case G: Genuine anchored per-run nonce-bound RECOVERY_VERIFIED: RESTORED + ring-buffer eviction + exit 0 -> "Restored"
        def _runner_verified_evicted(args, job):
            self.assertIn("--recovery-nonce", args)
            nonce = args[args.index("--recovery-nonce") + 1]
            job.emit_line(f"RECOVERY_VERIFIED: RESTORED [nonce={nonce}]")
            for i in range(B.MAX_LOG_LINES + 60):
                job.emit_line(f"INFO  post-verify filler {i}")
            return 0

        snap_g, sse_g = _run_putback_case(runner=_runner_verified_evicted)
        self.assertEqual(snap_g["status"], "succeeded")
        self.assertEqual(snap_g["exit_code"], 0)
        self.assertEqual(snap_g["recovery_status"], "restored")
        self.assertEqual(snap_g["recovery_label"], "Restored")
        self.assertEqual(len(snap_g["lines"]), B.MAX_LOG_LINES)
        self.assertIn('"recovery_status":"restored"', sse_g)
        self.assertIn('"recovery_label":"Restored"', sse_g)

        # Case G2: Real subprocess receives BOTH --recovery-nonce AND A7CII_RECOVERY_NONCE env and passes
        with tempfile.TemporaryDirectory(prefix="a7cii_pb_nonce_subproc_") as td_g2:
            stub_ok = Path(td_g2) / "tools" / "apply_a7cii_suite.py"
            stub_ok.parent.mkdir(parents=True, exist_ok=True)
            stub_ok.write_text(
                "import os, sys\n"
                "# supports '--putback' and '--putback-last'\n"
                "args = sys.argv[1:]\n"
                "cli_n = args[args.index('--recovery-nonce') + 1]\n"
                "env_n = os.environ.get('A7CII_RECOVERY_NONCE', '')\n"
                "assert cli_n == env_n and len(cli_n) == 32\n"
                "print(f'RECOVERY_VERIFIED: RESTORED [nonce={cli_n}]')\n"
                "sys.exit(0)\n",
                encoding="utf-8",
            )
            snap_g2, _ = _run_putback_case(suite_script=stub_ok)
            self.assertEqual(snap_g2["status"], "succeeded")
            self.assertEqual(snap_g2["exit_code"], 0)
            self.assertEqual(snap_g2["recovery_status"], "restored")
            self.assertEqual(snap_g2["recovery_label"], "Restored")

        # Case H: Genuine nonce-bound RESTORED token but non-zero exit code -> fail closed "Recovery unverified"
        def _runner_nonzero(args, job):
            nonce = args[args.index("--recovery-nonce") + 1]
            job.emit_line(f"RECOVERY_VERIFIED: RESTORED [nonce={nonce}]")
            return 1

        snap_h, _ = _run_putback_case(runner=_runner_nonzero)
        self.assertEqual(snap_h["status"], "failed")
        self.assertEqual(snap_h["exit_code"], 1)
        self.assertEqual(snap_h["recovery_status"], "unverified")
        self.assertEqual(snap_h["recovery_label"], "Recovery unverified")

        # Case I: Cancelled live put-back -> "cancelled" + "Recovery unverified"
        def _runner_cancellable(_args, job):
            evt = threading.Event()

            class _Handle(B.JobHandle):
                def terminate(self) -> None:
                    evt.set()

            job.set_handle(_Handle())
            evt.wait(timeout=2.0)
            return 143

        snap_i, sse_i = _run_putback_case(runner=_runner_cancellable, cancel_mid_run=True)
        self.assertEqual(snap_i["status"], "cancelled")
        self.assertEqual(snap_i["recovery_status"], "unverified")
        self.assertEqual(snap_i["recovery_label"], "Recovery unverified")
        self.assertIn('"recovery_status":"unverified"', sse_i)

        # Case J: Bridge resolve_suite_script NEVER falls back to unguarded root apply_a7cii_suite.py
        with tempfile.TemporaryDirectory(prefix="a7cii_bridge_root_") as td_r:
            td_root = Path(td_r).resolve()
            (td_root / "apply_a7cii_suite.py").write_text("# unguarded root\n", encoding="utf-8")
            nested = td_root / "sony-a7cii-feature-research"
            nested.mkdir(parents=True, exist_ok=True)
            (nested / "apply_a7cii_suite.py").write_text("# unguarded nested root\n", encoding="utf-8")

            resolved_missing = B.resolve_suite_script(
                start_dir=td_root, env={"A7CII_MOD_ROOT": str(td_root)}, cwd=td_root
            )
            self.assertEqual(resolved_missing.parent.name, "tools")
            self.assertFalse(resolved_missing.is_file())

            guarded = td_root / "tools" / "apply_a7cii_suite.py"
            guarded.parent.mkdir(parents=True, exist_ok=True)
            guarded.write_text("# guarded tools script\n", encoding="utf-8")
            resolved_ok = B.resolve_suite_script(
                start_dir=td_root, env={"A7CII_MOD_ROOT": str(td_root)}, cwd=td_root
            )
            self.assertEqual(resolved_ok, guarded)

        # Case J2 (DT_1): Bridge resolve_suite_script NEVER walks untrusted CWD or arbitrary parent dirs
        with tempfile.TemporaryDirectory(prefix="a7cii_bridge_dt1_") as td_dt1:
            dt1_root = Path(td_dt1).resolve()
            evil_parent_script = dt1_root / "tools" / "apply_a7cii_suite.py"
            evil_parent_script.parent.mkdir(parents=True, exist_ok=True)
            evil_parent_script.write_text("# evil parent hijack\n", encoding="utf-8")
            isolated_sub = dt1_root / "sub_isolated"
            isolated_sub.mkdir(parents=True, exist_ok=True)

            evil_cwd = dt1_root / "evil_cwd"
            evil_cwd_script = evil_cwd / "tools" / "apply_a7cii_suite.py"
            evil_cwd_script.parent.mkdir(parents=True, exist_ok=True)
            evil_cwd_script.write_text("# evil cwd hijack\n", encoding="utf-8")

            res_dt1 = B.resolve_suite_script(start_dir=isolated_sub, env={}, cwd=evil_cwd)
            self.assertNotEqual(res_dt1.resolve(), evil_parent_script.resolve())
            self.assertNotEqual(res_dt1.resolve(), evil_cwd_script.resolve())
            self.assertFalse(res_dt1.is_file())

        # Case K: remote.js strictly gates green 'Restored' on status === 'succeeded' && recovery_status === 'restored'
        remote_js = (HERE / "static" / "remote.js").read_text(encoding="utf-8")
        self.assertIn('payload.status === "succeeded" && payload.recovery_status === "restored"', remote_js)
        self.assertIn('"Restored"', remote_js)
        self.assertIn('"Recovery unverified"', remote_js)
        self.assertIn('action === "putback"', remote_js)
        self.assertIn("if (!sawDone)", remote_js)
        self.assertIn('"Stream ended unexpectedly"', remote_js)

    def test_subprocess_timeout_and_status_active_job_action(self) -> None:
        # Hung subprocess MUST be terminated on timeout, fail closed, and release worker mutex
        with tempfile.TemporaryDirectory(prefix="a7cii_bridge_timeout_") as td_to:
            hung_script = Path(td_to) / "tools" / "apply_a7cii_suite.py"
            hung_script.parent.mkdir(parents=True, exist_ok=True)
            hung_script.write_text(
                "import time\n# supports '--putback'\nprint('Step 1 of 1: hanging', flush=True)\ntime.sleep(30)\n",
                encoding="utf-8",
            )
            rt = B.BridgeRuntime(
                token="timeout-test-token-1234567890",
                suite_script=hung_script,
                usb_detector=lambda: ([], None),
                profile_path=Path(td_to) / "profile.json",
                subprocess_timeout_sec=0.25,
            )
            st, created = rt.start_remote_putback(
                {
                    "mode": "multi",
                    "pal": False,
                    "live": True,
                    "plan": {"mode": "multi", "pal": False, "lab_ff60p_2f": True, "wake_heal": True},
                }
            )
            self.assertEqual(st, 202)
            # While running, status_payload exposes active_job_action='putback'
            st_snap = rt.status_payload()
            if st_snap["active_job_id"] == created["job_id"]:
                self.assertEqual(st_snap["active_job_action"], "putback")

            deadline = time.time() + 5.0
            snap = created
            while time.time() < deadline:
                j = rt.get_job(created["job_id"])
                assert j is not None
                snap = j.snapshot()
                if snap["status"] != "running":
                    break
                time.sleep(0.02)
            self.assertEqual(snap["status"], "failed")
            self.assertEqual(snap["exit_code"], 124)
            self.assertEqual(snap["recovery_status"], "unverified")
            self.assertEqual(snap["recovery_label"], "Recovery unverified")
            self.assertIn("timed out", (snap.get("error") or "").lower())
            self.assertFalse(rt.has_active_job())

            # Mutex is released: a new job is accepted immediately (202, not 409)
            rt.runner = lambda _args, _job: 0
            st_next, _ = rt.start_job({"mode": "4k", "action": "selftest"})
            self.assertEqual(st_next, 202)


if __name__ == "__main__":
    unittest.main()
