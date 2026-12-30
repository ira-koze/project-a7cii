#!/usr/bin/env python3
"""
SPDX-FileCopyrightText: 2026 project-a7cii contributors
SPDX-License-Identifier: GPL-3.0-only

test_a7cii_camera_mcp.py — Offline Unit & Protocol Regression Suite for:
  1. `tools/a7cii_camera_mcp.py` (JSON-RPC 2.0 MCP stdio framing, all 6 tools, PII redaction,
     strict live-USB fail-closed gate, Wave 45.1 module telemetry breakdowns).
  2. `pilot-ap/tools/pilot_ap_flasher.py --transport {auto,pilot-cli,ct6}` (`Ct6ReadOnlyPreflightTransport`
     read-only ELF64 Capstone audit, simulated CT6 preflight host backup, and write-phase refusal).
"""
from __future__ import annotations

import contextlib
import hashlib
import importlib.util
import io
import json
import shutil
import sys
import tempfile
import types
import unittest
from pathlib import Path
from unittest import mock

sys.dont_write_bytecode = True

TOOLS_DIR = Path(__file__).resolve().parent.parent
REPO_ROOT = TOOLS_DIR.parent
PILOT_TOOLS_DIR = REPO_ROOT / "pilot-ap" / "tools"
for _p in (TOOLS_DIR, PILOT_TOOLS_DIR):
    if str(_p) not in sys.path:
        sys.path.insert(0, str(_p))

import a7cii_camera_mcp as mcp  # noqa: E402
import pilot_ap_flasher as paf  # noqa: E402

_HAS_ZIGLANG = importlib.util.find_spec("ziglang") is not None


class CameraMcpProtocolAndToolsTests(unittest.TestCase):
    def test_stdio_content_length_and_newline_jsonrpc(self) -> None:
        srv = mcp.CameraMcpServer(allow_live_usb=False)

        # 1. Content-Length framed initialize + notification + ping + tools/list
        msgs = [
            {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {"protocolVersion": "2024-11-05"}},
            {"jsonrpc": "2.0", "method": "notifications/initialized"},
            {"jsonrpc": "2.0", "id": 2, "method": "ping"},
            {"jsonrpc": "2.0", "id": 3, "method": "tools/list"},
        ]
        in_buf = io.BytesIO()
        for m in msgs:
            b = json.dumps(m).encode("utf-8")
            in_buf.write(f"Content-Length: {len(b)}\r\n\r\n".encode("ascii") + b)
        in_buf.seek(0)
        out_buf = io.BytesIO()
        self.assertEqual(srv.serve_stdio(in_buf, out_buf), 0)

        out_raw = out_buf.getvalue()
        parsed_resps: list[dict] = []
        pos = 0
        while pos < len(out_raw):
            hdr_end = out_raw.index(b"\r\n\r\n", pos)
            hdr = out_raw[pos:hdr_end].decode("ascii")
            clen = int(hdr.split(":", 1)[1].strip())
            body_start = hdr_end + 4
            parsed_resps.append(json.loads(out_raw[body_start : body_start + clen].decode("utf-8")))
            pos = body_start + clen

        self.assertEqual([r["id"] for r in parsed_resps], [1, 2, 3])
        self.assertEqual(parsed_resps[0]["result"]["serverInfo"]["name"], "project-a7cii-camera-mcp")
        tools = parsed_resps[2]["result"]["tools"]
        self.assertEqual(len(tools), 6)

        # 2. Newline-delimited MCP framing + adam_ai_af_comparison tool call
        nl_req = json.dumps({
            "jsonrpc": "2.0",
            "id": 99,
            "method": "tools/call",
            "params": {"name": "adam_ai_af_comparison", "arguments": {}},
        }).encode("utf-8") + b"\n"
        nl_out = io.BytesIO()
        self.assertEqual(srv.serve_stdio(io.BytesIO(nl_req), nl_out), 0)
        nl_resp = json.loads(nl_out.getvalue().decode("utf-8").strip())
        self.assertEqual(nl_resp["id"], 99)
        self.assertFalse(nl_resp["result"]["isError"])
        sc = nl_resp["result"]["structuredContent"]
        self.assertIn("Adam", sc["hardware_silicon"]["ai_coprocessor"])
        self.assertEqual(sc["writes_performed"], 0)

    def test_live_usb_strictly_refused_without_allow_flag(self) -> None:
        srv = mcp.CameraMcpServer(allow_live_usb=False)
        for tname, targs in (
            ("camera_identity_status", {"live_usb": True}),
            ("decode_module_telemetry", {"design": "precap_timeshift_c2_v1", "live_usb": True}),
        ):
            resp = srv.handle_jsonrpc_message({
                "jsonrpc": "2.0",
                "id": 7,
                "method": "tools/call",
                "params": {"name": tname, "arguments": targs},
            })
            assert resp is not None
            self.assertTrue(resp["result"]["isError"])
            self.assertIn("LIVE USB REFUSED", resp["result"]["structuredContent"]["error"])

    def test_forensics_pii_redaction_and_wave45_1_telemetry_decoders(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            cp = Path(td)
            sdir = cp / "CT6_20261230T010203Z_synthetic_wave45_1"
            sdir.mkdir(parents=True)
            (sdir / "results.json").write_text(
                json.dumps({
                    "stage": "telemetry_wave45_1",
                    "completed": True,
                    "library_on_camera_after": False,
                    "usb_device": r"USB\VID_054C&PID_0E8A\9988776655",
                    "one_session": {"steps": [{"ok": True}, {"ok": True}]},
                }),
                encoding="utf-8",
            )
            (sdir / "precap_timeshift_c2_v1_readcheck_result.txt").write_text(
                "== level 36: check (read-only) the sites of precap_timeshift_c2_v1 in appFw.so\n"
                "data words: 0x0 0x4 0x2 0x2 0x1 0x01000030 0x0 0x2 0x2 0x0 0x1 0x0 0x32011101 0x0 0x2 0x0\n"
                "== level 36 verdict: APPLIED: every site holds the design's bytes\n",
                encoding="utf-8",
            )
            (sdir / "arcade_optin_c2_v1_readcheck_result.txt").write_text(
                "== level 36: check (read-only) the sites of arcade_optin_c2_v1 in appFw.so\n"
                "block in place at 0x7f50000000 data=0x7f50010000 staged=1 gets=5 commits=2 last=1 label=1 lid=0x01000107\n"
                "  arcade_optin: mode=1 phase=2 rseq=1 mmap=1 exit=0 frames=120 score=350 hi=500 inp=42\n"
                "== level 36 verdict: APPLIED: every site holds the design's bytes\n",
                encoding="utf-8",
            )

            srv = mcp.CameraMcpServer(allow_live_usb=False, extra_sessions_dir=cp)
            forensics = srv.call_tool("analyze_session_forensics", {"session_dir": sdir.name})
            dumped = json.dumps(forensics)
            self.assertNotIn("9988776655", dumped)
            self.assertEqual(forensics["sessions_scanned"], 1)
            s0 = forensics["sessions"][0]
            self.assertFalse(s0["helper_left_on_camera"])
            self.assertIn("0.5s S1", s0["decoded_modules"]["precap_timeshift_c2_v1"]["wave45_1"]["active_mode_name"])
            self.assertEqual(s0["decoded_modules"]["arcade_optin_c2_v1"]["wave45_1"]["score"], 350)

            dec_auto = srv.call_tool("decode_module_telemetry", {
                "design": "auto_recog_c2_v1",
                "dw_words": [0, 5, 2, 1, 1, 0x01000101, 0, 0, 2, 1, 0, 0, 9, 0, 1, 1, 0, 0, 1, 1],
            })
            self.assertTrue(dec_auto["found"])
            self.assertEqual(dec_auto["structured"]["wave45_1"]["last_target_name"], "Human")
            self.assertEqual(dec_auto["structured"]["wave45_1"]["lock_loss_hysteresis_ms"], 1500)

            checklist = srv.call_tool("silicon_proof_checklist", {"session_filter": "Session 1"})
            self.assertTrue(checklist["found"])
            self.assertGreater(checklist["item_count"], 5)


class Ct6ReadOnlyPreflightTransportTests(unittest.TestCase):
    def test_ct6_ro_preflight_write_refusal(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            tpath = Path(td)
            # --install and --rollback with --transport ct6 MUST fail closed (rc=2, 0 NAND writes)
            rc_ins = paf.main([
                "--install", "--yes", "--transport", "ct6",
                "--backup-dir", str(tpath / "bak"),
            ])
            self.assertEqual(rc_ins, 2)
            rc_rb = paf.main([
                "--rollback", "--yes", "--transport", "ct6",
                "--backup-dir", str(tpath / "bak"),
            ])
            self.assertEqual(rc_rb, 2)
            # --mock-camera-dir + --transport ct6 MUST also fail closed (rc=2)
            rc_mix = paf.main([
                "--preflight-only", "--transport", "ct6",
                "--mock-camera-dir", str(tpath),
                "--backup-dir", str(tpath / "bak"),
            ])
            self.assertEqual(rc_mix, 2)

    @unittest.skipUnless(_HAS_ZIGLANG, "ziglang compiler not installed in bare Python CI")
    def test_ct6_ro_preflight_dso_audit(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            tpath = Path(td)
            so_p, raw, sha = paf.build_ct6_ro_preflight_so(tpath / "probe_bld")
            self.assertTrue(so_p.is_file())
            self.assertLessEqual(len(raw), paf.CT6_RO_PREFLIGHT_MAX_BYTES)
            self.assertEqual(len(sha), 64)

    def test_ct6_ro_preflight_simulated_session_saves_verified_backup(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            tpath = Path(td)
            orig_appfw = bytearray(b"\x7fELF\x02\x01" + b"\x11" * 4090)
            orig_appfw[0x100:0x104] = b"ORIG"
            patched_appfw = bytearray(orig_appfw)
            patched_appfw[0x100:0x104] = b"PTCH"
            stock_sha = hashlib.sha256(bytes(orig_appfw)).hexdigest()
            patched_sha = hashlib.sha256(bytes(patched_appfw)).hexdigest()
            cfg = {
                "cp_patching_allowed": False,
                "target": {
                    "model": "ILCE-7CM2",
                    "firmware": "2.01",
                    "binary_size": len(orig_appfw),
                    "binary_sha256": stock_sha,
                    "patched_binary_sha256": patched_sha,
                },
                "patches": [{
                    "id": "w0",
                    "file_offset": "0x100",
                    "length": 4,
                    "original_bytes": b"ORIG".hex(),
                    "target_bytes": b"PTCH".hex(),
                }],
            }
            wbi_512 = b"WBI2" + b"\xA5" * 508

            def run_with_payload(batt_pct: int, free_bytes: int = 61_339_648) -> dict:
                res_txt = (
                    "A7C2PILOTFLASH\nRESULT=OK\nmode=ct6-preflight-ro\n"
                    "nand_writes=0\ncp_nand_writes=0\nusr_statfs_rc=0\n"
                    f"usr_magic_dec={0xEF53}\nusr_free_bytes={free_bytes}\n"
                    f"battery_pct={batt_pct}\nwbi_read_ok=1\nwbi_hex={wbi_512.hex()}\n"
                ).encode("ascii")
                state = {"sony_res": b""}

                class _FakeGuard:
                    def __init__(self) -> None:
                        self.rules: dict = {}
                        self._big = 0
                        self._path_set = b""
                        self._device = types.SimpleNamespace(sendSenserPacket=None)

                    def send(self, pFunc: int, data: bytes, oData=None):
                        return (0, b"")

                fake_guard = _FakeGuard()

                class _FakeSession:
                    def __init__(self, stage: str, write: bool = False, test: str = "CT6") -> None:
                        self.stage = stage

                    def __enter__(self):
                        return self

                    def __exit__(self, et, ev, tb):
                        return False

                def _fake_read(_cam, wire_path: bytes):
                    if wire_path == b"../../version.txt":
                        return True, b"32014_05.2025101101"
                    if wire_path == b"../../tmp/Sony_Test_Result":
                        return (True, state["sony_res"]) if state["sony_res"] else (False, b"")
                    if wire_path == b"../../usr/lib/appFw.so":
                        return True, bytes(orig_appfw)
                    return False, b""

                selected = [b""]

                def _fake_select(_cam, wire_path: bytes) -> None:
                    selected[0] = wire_path
                    fake_guard._path_set = wire_path

                def _fake_cmd(_cam, cmd_id: int, payload: bytes):
                    if cmd_id == 2:  # SET_FILE2
                        state["sony_res"] = res_txt
                    elif cmd_id == 3 and selected[0] == b"../../tmp/Sony_Test_Result":  # FILE_DELETE2
                        state["sony_res"] = b""
                    return 0, b""

                def _fake_remove(_sess, _cam, out_meta: dict) -> None:
                    out_meta["library_on_camera_after"] = False

                fake_R = types.SimpleNamespace(
                    GUARDS=[fake_guard],
                    PATHS=set(),
                    SET_FILE_PATH=1,
                    SET_FILE2=2,
                    FILE_DELETE2=3,
                    ST_OK=0,
                    LIB_PATH=b"../../tmp/jiritsu/libJit.so",
                    BUSY_PATH=b"../../tmp/jbusy",
                    read=_fake_read,
                    select=_fake_select,
                    command=_fake_cmd,
                    remove=_fake_remove,
                    text=lambda st: f"0x{st:08x}",
                    service_session=lambda sess, inner, body_fn, _buf: body_fn(inner),
                )
                fake_c = types.SimpleNamespace(
                    PFUNC_ADJUST=0x10,
                    Session=_FakeSession,
                    JiritsuSession=_FakeSession,
                    StopTest=RuntimeError,
                    ServiceGuard=_FakeGuard,
                    use_pmca=lambda: None,
                    sha256=lambda b: hashlib.sha256(b).hexdigest(),
                    classify_service_packet=lambda *a: "OTHER",
                )
                fake_P = types.SimpleNamespace(install=lambda: None, R=fake_R, c=fake_c)
                fake_svc = types.SimpleNamespace(connect=lambda _s: object())
                fake_cig = types.SimpleNamespace(
                    install_identity_gate=lambda *a, **kw: None,
                    verify_camera_identity=lambda *a, **kw: {
                        "verified": True,
                        "model": "ILCE-7CM2",
                        "firmware": "2.01",
                    },
                )

                bak_dir = tpath / f"bak_{batt_pct}"
                tr = paf.Ct6ReadOnlyPreflightTransport(probe_stage_dir=tpath / "probe_sim", _sim_driver=object())
                stub_so_ctx = contextlib.nullcontext()
                if not _HAS_ZIGLANG:
                    stub_so = tpath / "probe_sim" / "pilot_ct6_preflight_ro.so"
                    stub_so.parent.mkdir(parents=True, exist_ok=True)
                    stub_raw = b"\x7fELF" + b"\x00" * 60
                    stub_so.write_bytes(stub_raw)
                    stub_sha = hashlib.sha256(stub_raw).hexdigest()
                    stub_so_ctx = mock.patch.object(
                        paf, "build_ct6_ro_preflight_so", return_value=(stub_so, stub_raw, stub_sha)
                    )
                with (
                    stub_so_ctx,
                    mock.patch.object(paf, "_find_ct6_dir", return_value=tpath),
                    mock.patch.object(paf, "_import_camera_identity_gate", return_value=fake_cig),
                    mock.patch.dict(sys.modules, {"c2_level_run": fake_P, "ct1_stage2_service": fake_svc}),
                ):
                    rep = paf.run_preflight_gate(
                        tr,
                        cfg,
                        strategy="2stage-barrier",
                        expected_size=len(orig_appfw),
                        expected_stock_sha=stock_sha,
                        backup_dir=bak_dir,
                        save_backup=True,
                    )
                self.assertEqual(tr.nand_writes, 0)
                self.assertEqual(state["sony_res"], b"")
                self.assertEqual((bak_dir / "appFw.stock.so").read_bytes(), bytes(orig_appfw))
                self.assertEqual((bak_dir / "pilot_wbi_hdr.stock.bak").read_bytes(), wbi_512)
                return rep

            rep_ok = run_with_payload(82)
            self.assertTrue(rep_ok["preflight_ok"])
            self.assertEqual(rep_ok["battery_pct"], 82)
            self.assertEqual(rep_ok["nand_writes"], 0)
            self.assertTrue(rep_ok["backup_saved_and_verified"])

            with self.assertRaises(RuntimeError) as ctx_low:
                run_with_payload(45)
            self.assertIn("Battery too low", str(ctx_low.exception))


if __name__ == "__main__":
    unittest.main(verbosity=2)
