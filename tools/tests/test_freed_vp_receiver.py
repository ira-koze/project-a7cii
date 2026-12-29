#!/usr/bin/env python3
"""Unit tests for tools/freed_vp_receiver.py (Wave 43 Track 3)."""
from __future__ import annotations

import ast
import json
import math
from pathlib import Path
import socket
import sys
import tempfile
import threading
import types
import unittest

sys.dont_write_bytecode = True

TESTS_DIR = Path(__file__).resolve().parent
TOOLS_DIR = TESTS_DIR.parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import freed_vp_receiver as rx  # noqa: E402


def _make_mock_bpy():
    state: dict[str, object] = {"keyframes": [], "cameras": {}, "objects": {}, "scene": None}

    class _Dof:
        def __init__(self) -> None:
            self.use_dof = False
            self.focus_distance = 0.0
            self.aperture_fstop = 0.0

        def keyframe_insert(self, data_path: str, frame: int) -> None:
            state["keyframes"].append(("dof." + data_path, frame, getattr(self, data_path)))  # type: ignore[union-attr]

    class _CamData:
        def __init__(self, name: str) -> None:
            self.name = name
            self.sensor_fit = ""
            self.sensor_width = 0.0
            self.sensor_height = 0.0
            self.lens = 0.0
            self.dof = _Dof()

        def keyframe_insert(self, data_path: str, frame: int) -> None:
            state["keyframes"].append((data_path, frame, getattr(self, data_path)))  # type: ignore[union-attr]

    class _Obj:
        def __init__(self, name: str, data: object) -> None:
            self.name = name
            self.data = data
            self.rotation_mode = ""
            self.location = (0.0, 0.0, 0.0)
            self.rotation_euler = (0.0, 0.0, 0.0)

        def keyframe_insert(self, data_path: str, frame: int) -> None:
            state["keyframes"].append((data_path, frame, getattr(self, data_path)))  # type: ignore[union-attr]

    class _CollObjs:
        def __init__(self) -> None:
            self.linked: list[object] = []

        def link(self, obj: object) -> None:
            self.linked.append(obj)

    class _Scene:
        def __init__(self) -> None:
            self.render = types.SimpleNamespace(fps=0, fps_base=1.0)
            self.collection = types.SimpleNamespace(objects=_CollObjs())
            self.frame_start = 0
            self.frame_end = 0
            self.camera = None

    scene = _Scene()
    state["scene"] = scene

    class _CamStore:
        def new(self, name: str) -> _CamData:
            c = _CamData(name)
            state["cameras"][name] = c  # type: ignore[index]
            return c

    class _ObjStore:
        def new(self, name: str, data: object) -> _Obj:
            o = _Obj(name, data)
            state["objects"][name] = o  # type: ignore[index]
            return o

    bpy_mod = types.ModuleType("bpy")
    bpy_mod.context = types.SimpleNamespace(scene=scene)  # type: ignore[attr-defined]
    bpy_mod.data = types.SimpleNamespace(cameras=_CamStore(), objects=_ObjStore())  # type: ignore[attr-defined]
    return bpy_mod, state


class TestFreeDVPReceiver(unittest.TestCase):
    def test_wire_vectors_match_c_core_exact(self) -> None:
        # Exact parity with test_freed_vp_v1.c Vector A & Vector B!
        p0 = rx.encode_freed_d1()
        self.assertEqual(len(p0), 29)
        self.assertEqual(p0[0], 0xD1)
        self.assertEqual(p0[28], 0x6F)
        self.assertEqual(sum(p0) & 0xFF, 0x40)

        pb = rx.encode_freed_d1(
            cam_id=7, pitch_deg=-45.5, yaw_deg=180.0, roll_deg=-0.125,
            x_mm=-1000.0, y_mm=2500.0, z_mm=1200.0, zoom_raw=350, focus_raw=2450,
        )
        self.assertEqual(pb[2:5], bytes((0xE9, 0x40, 0x00)))
        self.assertEqual(pb[5:8], bytes((0x5A, 0x00, 0x00)))
        self.assertEqual(pb[8:11], bytes((0xFF, 0xF0, 0x00)))
        self.assertEqual(pb[11:14], bytes((0xFF, 0x06, 0x00)))
        self.assertEqual(pb[14:17], bytes((0x02, 0x71, 0x00)))
        self.assertEqual(pb[17:20], bytes((0x01, 0x2C, 0x00)))
        self.assertEqual(pb[20:23], bytes((0x00, 0x01, 0x5E)))
        self.assertEqual(pb[23:26], bytes((0x00, 0x09, 0x92)))
        self.assertEqual(pb[26:28], bytes((0x00, 0x00)))
        self.assertEqual(sum(pb) & 0xFF, 0x40)

        dec = rx.decode_freed_d1(pb)
        self.assertEqual(dec.cam_id, 7)
        self.assertAlmostEqual(dec.pitch_deg, -45.5, places=5)
        self.assertAlmostEqual(dec.yaw_deg, 180.0, places=5)
        self.assertAlmostEqual(dec.roll_deg, -0.125, places=5)
        self.assertAlmostEqual(dec.focal_mm, 35.0, places=3)
        self.assertAlmostEqual(dec.focus_m or 0.0, 2.45, places=3)

    def test_saturation_and_corruption_rejected(self) -> None:
        sat = rx.encode_freed_d1(x_mm=999999.0, y_mm=-999999.0, zoom_raw=99999999, focus_raw=rx.U24_MAX)
        dec = rx.decode_freed_d1(sat)
        self.assertEqual(dec.x_raw, rx.S24_MAX)
        self.assertEqual(dec.y_raw, rx.S24_MIN)
        self.assertEqual(dec.zoom_raw, rx.U24_MAX)
        self.assertIsNone(dec.focus_m)

        bad_ck = bytearray(sat)
        bad_ck[28] ^= 0xFF
        with self.assertRaises(ValueError):
            rx.decode_freed_d1(bytes(bad_ck))
        with self.assertRaises(ValueError):
            rx.decode_freed_d1(sat[:28])
        bad_hdr = bytearray(sat)
        bad_hdr[0] = 0xD0
        bad_hdr[28] = rx.freed_checksum(bytes(bad_hdr[:28]))
        with self.assertRaises(ValueError):
            rx.decode_freed_d1(bytes(bad_hdr))

    def test_live_localhost_udp_loopback_and_ue5_check(self) -> None:
        # Allocate ephemeral loopback port first, then start listener on it
        probe = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        probe.bind(("127.0.0.1", 0))
        port = probe.getsockname()[1]
        probe.close()

        captured: dict[str, object] = {}

        def _rx_thread() -> None:
            pkts, stamps, bad = rx.listen_udp("127.0.0.1", port, max_packets=5, timeout_s=3.0, quiet=True)
            captured["pkts"] = pkts
            captured["stamps"] = stamps
            captured["bad"] = bad

        th = threading.Thread(target=_rx_thread, daemon=True)
        th.start()

        # Send 1 intentionally corrupt packet + 5 valid FreeD D1 packets
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as tx:
            import time
            time.sleep(0.05)
            tx.sendto(b"\xD1" + b"\x00" * 28, ("127.0.0.1", port))  # bad checksum (0x00 != 0x6F)
            for i in range(5):
                pkt = rx.encode_freed_d1(
                    cam_id=2, pitch_deg=-10.0 + i * 0.5, yaw_deg=i * 2.0, roll_deg=-0.5,
                    x_mm=0.0, y_mm=0.0, z_mm=1400.0, zoom_raw=350 + i * 10, focus_raw=2000 + i * 100,
                )
                tx.sendto(pkt, ("127.0.0.1", port))
                time.sleep(0.015)

        th.join(timeout=4.0)
        pkts = captured["pkts"]
        stamps = captured["stamps"]
        self.assertEqual(len(pkts), 5)  # type: ignore[arg-type]
        self.assertEqual(captured["bad"], 1)
        chk = rx.ue5_livelink_check(pkts, stamps)  # type: ignore[arg-type]
        self.assertTrue(chk["ok"])
        self.assertEqual(chk["count"], 5)
        self.assertEqual(chk["cam_ids"], [2])

    def test_camdkit_to_blender_script_ast_mock_bpy_and_injection_defense(self) -> None:
        doc = {
            "schema": "smpte.ris.camdkit.freed.v1",
            "protocol": "FreeD-D1",
            "privacy_redacted": True,
            "static": {
                "camera": {
                    "make": "Sony", "model": "ILCE-7CM2", "firmware": "2.01", "camera_id": 1,
                    "active_sensor_physical_dimensions": {"width_mm": 35.6, "height_mm": 23.8},
                    "sensor_mode": "Full-Frame",
                },
                "lens": {"source": "VintageLensBank", "model": "Helios\"; __import__('os').system('echo pwn')#"},
                "clip": "C0042'; raise RuntimeError('pwn')#",
                "capture_frame_rate": {"num": 24000, "den": 1001},
            },
            "sample_count": 3,
            "samples": [
                {
                    "frame": 0, "t_ms": 0, "tc": "01:00:00:00",
                    "tracker": {"rotation_deg": {"pitch": -5.0, "yaw": 10.0, "roll": 1.0}, "translation_mm": {"x": 100, "y": -200, "z": 1500}},
                    "lens": {"pinhole_focal_length_mm": 35.0, "focus_distance_m": 2.4, "f_number": 2.0, "shutter": {"num": 1, "den": 48}},
                },
                {
                    "frame": 1, "t_ms": 42, "tc": "01:00:00:01",
                    "tracker": {"rotation_deg": {"pitch": -3.0, "yaw": 12.0, "roll": 0.5}, "translation_mm": {"x": 100, "y": -200, "z": 1500}},
                    "lens": {"pinhole_focal_length_mm": 50.0, "focus_distance_m": None, "f_number": 2.8, "shutter": {"num": 1, "den": 48}},
                },
                {
                    "frame": 2, "t_ms": 83, "tc": "01:00:00:02",
                    "tracker": {"rotation_deg": {"pitch": 0.0, "yaw": 15.0, "roll": 0.0}, "translation_mm": {"x": 100, "y": -200, "z": 1500}},
                    "lens": {"pinhole_focal_length_mm": 85.0, "focus_distance_m": 4.0, "f_number": 1.8, "shutter": {"num": 1, "den": 48}},
                },
            ],
        }
        src = rx.generate_blender_script(doc)
        # Must parse cleanly & contain zero raw injected code execution
        tree = ast.parse(src)
        self.assertNotIn("__import__", src)
        self.assertNotIn("RuntimeError", src)
        self.assertFalse(any(isinstance(n, ast.Raise) for n in ast.walk(tree)))
        self.assertIn('CLIP_NAME = "A7CII_C0042"', src)

        bpy_mod, state = _make_mock_bpy()
        old_bpy = sys.modules.get("bpy")
        sys.modules["bpy"] = bpy_mod
        try:
            ns: dict[str, object] = {"__name__": "__main__"}
            exec(compile(src, "<generated_blender>", "exec"), ns)
        finally:
            if old_bpy is None:
                sys.modules.pop("bpy", None)
            else:
                sys.modules["bpy"] = old_bpy

        scene = state["scene"]
        self.assertEqual(scene.render.fps, 24)  # type: ignore[union-attr]
        self.assertAlmostEqual(scene.render.fps_base, 1.001, places=5)  # type: ignore[union-attr]
        self.assertEqual(scene.frame_start, 1)  # type: ignore[union-attr]
        self.assertEqual(scene.frame_end, 3)  # type: ignore[union-attr]
        cam_obj = scene.camera  # type: ignore[union-attr]
        self.assertIsNotNone(cam_obj)
        self.assertAlmostEqual(cam_obj.data.sensor_width, 35.6, places=2)
        self.assertAlmostEqual(cam_obj.data.sensor_height, 23.8, places=2)
        self.assertAlmostEqual(cam_obj.location[2], 1.5, places=4)
        self.assertAlmostEqual(cam_obj.rotation_euler[0], math.radians(90.0), places=5)
        self.assertAlmostEqual(cam_obj.rotation_euler[2], math.radians(-15.0), places=5)
        kfs = state["keyframes"]
        # 3 frames x (location + rotation + lens + fstop) + 2 finite focus frames = 14 keyframes!
        self.assertEqual(len(kfs), 14)  # type: ignore[arg-type]

        # Also test CLI --to-blender file output
        with tempfile.TemporaryDirectory() as td:
            in_j = Path(td) / "FREED_C0042.JSON"
            out_py = Path(td) / "shot.py"
            in_j.write_text(json.dumps(doc), encoding="utf-8")
            rc = rx.main(["--to-blender", str(in_j), "-o", str(out_py)])
            self.assertEqual(rc, 0)
            ast.parse(out_py.read_text(encoding="utf-8"))

    def test_udp_hardening_oversized_packet_deadline_cap_and_nested_guards(self) -> None:
        import socket
        import threading
        import time

        # Default bind interface is loopback 127.0.0.1 (not 0.0.0.0)
        self.assertEqual(rx.DEFAULT_BIND_IP, "127.0.0.1")
        self.assertGreaterEqual(rx.UDP_RECV_BUF_BYTES, 2048)

        # Oversized datagrams (> 256 B and > 2048 B triggering WSAEMSGSIZE on Windows) must NOT crash loop
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
            probe.bind(("127.0.0.1", 0))
            port = probe.getsockname()[1]

        captured: dict[str, object] = {}

        def _rx_worker() -> None:
            pkts, stamps, bad = rx.listen_udp(
                bind_ip="127.0.0.1",
                port=port,
                max_packets=2,
                timeout_s=2.0,
                quiet=True,
            )
            captured["pkts"] = pkts
            captured["bad"] = bad

        th = threading.Thread(target=_rx_worker, daemon=True)
        th.start()
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as tx:
            time.sleep(0.05)
            tx.sendto(b"X" * 512, ("127.0.0.1", port))
            tx.sendto(b"Y" * 3000, ("127.0.0.1", port))  # > 2048 B -> WSAEMSGSIZE on Windows
            tx.sendto(rx.encode_freed_d1(cam_id=1, pitch_deg=1.0), ("127.0.0.1", port))
            tx.sendto(rx.encode_freed_d1(cam_id=1, pitch_deg=2.0), ("127.0.0.1", port))
        th.join(timeout=3.0)
        self.assertEqual(len(captured["pkts"]), 2)  # type: ignore[arg-type]
        self.assertGreaterEqual(captured["bad"], 2)  # type: ignore[arg-type]

        # Retention cap bounds pkts/stamps when max_packets == 0 & wall-clock deadline terminates flood
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe2:
            probe2.bind(("127.0.0.1", 0))
            port2 = probe2.getsockname()[1]

        cap2: dict[str, object] = {}

        def _rx_cap() -> None:
            t0 = time.monotonic()
            pkts, stamps, bad = rx.listen_udp(
                bind_ip="127.0.0.1",
                port=port2,
                max_packets=0,
                timeout_s=0.25,
                quiet=True,
                max_retained=3,
            )
            cap2["elapsed"] = time.monotonic() - t0
            cap2["pkts"] = pkts
            cap2["stamps"] = stamps
            cap2["bad"] = bad

        th2 = threading.Thread(target=_rx_cap, daemon=True)
        th2.start()
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as tx2:
            time.sleep(0.04)
            for i in range(8):
                tx2.sendto(rx.encode_freed_d1(cam_id=1, pitch_deg=float(i)), ("127.0.0.1", port2))
                tx2.sendto(b"bad", ("127.0.0.1", port2))
                time.sleep(0.01)
        th2.join(timeout=2.0)
        self.assertLessEqual(len(cap2["pkts"]), 3)  # type: ignore[arg-type]
        self.assertEqual(len(cap2["pkts"]), len(cap2["stamps"]))  # type: ignore[arg-type]
        self.assertLess(cap2["elapsed"], 1.2)  # type: ignore[operator]

        # Non-dict nested fields in camdkit_doc must NEVER crash with AttributeError
        malformed_nested = {
            "schema": "smpte.ris.camdkit.freed.v1",
            "static": {"camera": ["not-a-dict"], "lens": "not-a-dict", "capture_frame_rate": 24},
            "samples": [
                {"frame": 0, "tracker": "bad", "lens": ["bad"]},
                {"frame": 1, "tracker": {"rotation_deg": 123, "translation_mm": [1, 2, 3]}, "lens": None},
            ],
        }
        py_src = rx.generate_blender_script(malformed_nested)
        ast.parse(py_src)


if __name__ == "__main__":
    unittest.main()
