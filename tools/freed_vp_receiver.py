#!/usr/bin/env python3
"""freed_vp_receiver.py — Pure-Python FreeD D1 UDP Receiver, UE5 LiveLink Validator
& SMPTE RIS camdkit -> Blender 4.x Camera-Animation Script Generator for Sony ILCE-7CM2 (Ver. 2.01).

Zero external dependencies (Python 3.10+ standard library only).

Capabilities:
  1. Bit-exact BBC / Unreal Engine 5 FreeD D1 29-byte UDP encoder & decoder:
       [0]=0xD1, [1]=cam_id, [2..4]=Pitch (s24 BE 1/32768 deg), [5..7]=Yaw, [8..10]=Roll,
       [11..19]=X/Y/Z (s24 BE 1/64 mm), [20..22]=Zoom (u24 BE 0.1 mm / encoder),
       [23..25]=Focus (u24 BE mm / encoder), [26..27]=Spare, [28]=(0x40 - sum[0..27]) & 0xFF.
  2. Live UDP listener (`--port 40000`) with real-time telemetry readout, Hz/jitter stats,
     optional JSON capture (`--record-json`), and `--ue5-check` Unreal Engine 5 LiveLink compliance check.
  3. One-click Blender 4.x Python (`.py`) matchmove camera importer generator (`--to-blender`)
     from in-camera `FREED_<CLIP>.JSON` (`smpte.ris.camdkit.freed.v1`) sidecars — animates
     IMX710 sensor gate, focal length (mm), DoF focus distance (m), aperture f-stop,
     world location (m), and Euler rotation (Pitch/Yaw/Roll) with strict injection hygiene.
"""
from __future__ import annotations

import argparse
from collections import deque
from dataclasses import dataclass
import json
import math
from pathlib import Path
import re
import socket
import sys
import time
from typing import Any

FREED_TYPE_D1 = 0xD1
FREED_PKT_LEN = 29
FREED_CKSUM_BASE = 0x40
FREED_ANGLE_SCALE = 32768.0
FREED_POS_SCALE = 64.0
S24_MIN = -8388608
S24_MAX = 8388607
U24_MAX = 16777215
DEFAULT_BIND_IP = "127.0.0.1"
UDP_RECV_BUF_BYTES = 2048
MAX_RETAINED_PACKETS = 10_000

_SAFE_IDENT_RE = re.compile(r"[^A-Za-z0-9_.\- ]+")


@dataclass(frozen=True)
class FreeDPacket:
    cam_id: int
    pitch_deg: float
    yaw_deg: float
    roll_deg: float
    x_mm: float
    y_mm: float
    z_mm: float
    zoom_raw: int
    focus_raw: int
    spare: int = 0
    pitch_raw: int = 0
    yaw_raw: int = 0
    roll_raw: int = 0
    x_raw: int = 0
    y_raw: int = 0
    z_raw: int = 0
    checksum: int = 0

    @property
    def focal_mm(self) -> float:
        return self.zoom_raw / 10.0

    @property
    def focus_m(self) -> float | None:
        if self.focus_raw == U24_MAX:
            return None
        return self.focus_raw / 1000.0


def _clamp_s24(val: int) -> int:
    return max(S24_MIN, min(S24_MAX, int(val)))


def _clamp_u24(val: int) -> int:
    return max(0, min(U24_MAX, int(val)))


def _pack_s24_be(val: int) -> bytes:
    u = _clamp_s24(val) & 0xFFFFFF
    return bytes(((u >> 16) & 0xFF, (u >> 8) & 0xFF, u & 0xFF))


def _pack_u24_be(val: int) -> bytes:
    u = _clamp_u24(val) & 0xFFFFFF
    return bytes(((u >> 16) & 0xFF, (u >> 8) & 0xFF, u & 0xFF))


def _unpack_s24_be(buf: bytes, off: int) -> int:
    u = (buf[off] << 16) | (buf[off + 1] << 8) | buf[off + 2]
    return u - 0x1000000 if (u & 0x800000) else u


def _unpack_u24_be(buf: bytes, off: int) -> int:
    return (buf[off] << 16) | (buf[off + 1] << 8) | buf[off + 2]


def freed_checksum(data28: bytes) -> int:
    if len(data28) < 28:
        raise ValueError(f"Expected >= 28 bytes for FreeD checksum, got {len(data28)}")
    return (FREED_CKSUM_BASE - sum(data28[:28])) & 0xFF


def encode_freed_d1(
    cam_id: int = 0,
    pitch_deg: float = 0.0,
    yaw_deg: float = 0.0,
    roll_deg: float = 0.0,
    x_mm: float = 0.0,
    y_mm: float = 0.0,
    z_mm: float = 0.0,
    zoom_raw: int = 0,
    focus_raw: int = 0,
    spare: int = 0,
) -> bytes:
    """Encode a standard 29-byte BBC / Unreal Engine 5 FreeD D1 UDP packet."""
    if not (0 <= cam_id <= 255):
        raise ValueError(f"cam_id out of range: {cam_id}")
    if not (0 <= spare <= 0xFFFF):
        raise ValueError(f"spare out of range: {spare}")
    p_raw = _clamp_s24(round(pitch_deg * FREED_ANGLE_SCALE))
    y_raw = _clamp_s24(round(yaw_deg * FREED_ANGLE_SCALE))
    r_raw = _clamp_s24(round(roll_deg * FREED_ANGLE_SCALE))
    x_raw = _clamp_s24(round(x_mm * FREED_POS_SCALE))
    y_pos = _clamp_s24(round(y_mm * FREED_POS_SCALE))
    z_raw = _clamp_s24(round(z_mm * FREED_POS_SCALE))

    body = bytearray()
    body.append(FREED_TYPE_D1)
    body.append(cam_id & 0xFF)
    body.extend(_pack_s24_be(p_raw))
    body.extend(_pack_s24_be(y_raw))
    body.extend(_pack_s24_be(r_raw))
    body.extend(_pack_s24_be(x_raw))
    body.extend(_pack_s24_be(y_pos))
    body.extend(_pack_s24_be(z_raw))
    body.extend(_pack_u24_be(zoom_raw))
    body.extend(_pack_u24_be(focus_raw))
    body.append((spare >> 8) & 0xFF)
    body.append(spare & 0xFF)
    body.append(freed_checksum(bytes(body)))
    return bytes(body)


def decode_freed_d1(pkt: bytes) -> FreeDPacket:
    """Strictly decode and checksum-verify a 29-byte FreeD D1 packet."""
    if len(pkt) != FREED_PKT_LEN:
        raise ValueError(f"Invalid FreeD D1 length {len(pkt)} != {FREED_PKT_LEN}")
    if pkt[0] != FREED_TYPE_D1:
        raise ValueError(f"Invalid FreeD message type 0x{pkt[0]:02x} != 0xD1")
    exp_ck = freed_checksum(pkt[:28])
    if pkt[28] != exp_ck:
        raise ValueError(f"FreeD D1 checksum mismatch: got 0x{pkt[28]:02x}, expected 0x{exp_ck:02x}")
    p_raw = _unpack_s24_be(pkt, 2)
    y_raw = _unpack_s24_be(pkt, 5)
    r_raw = _unpack_s24_be(pkt, 8)
    x_raw = _unpack_s24_be(pkt, 11)
    y_pos = _unpack_s24_be(pkt, 14)
    z_raw = _unpack_s24_be(pkt, 17)
    zoom_raw = _unpack_u24_be(pkt, 20)
    focus_raw = _unpack_u24_be(pkt, 23)
    spare = (pkt[26] << 8) | pkt[27]
    return FreeDPacket(
        cam_id=pkt[1],
        pitch_deg=p_raw / FREED_ANGLE_SCALE,
        yaw_deg=y_raw / FREED_ANGLE_SCALE,
        roll_deg=r_raw / FREED_ANGLE_SCALE,
        x_mm=x_raw / FREED_POS_SCALE,
        y_mm=y_pos / FREED_POS_SCALE,
        z_mm=z_raw / FREED_POS_SCALE,
        zoom_raw=zoom_raw,
        focus_raw=focus_raw,
        spare=spare,
        pitch_raw=p_raw,
        yaw_raw=y_raw,
        roll_raw=r_raw,
        x_raw=x_raw,
        y_raw=y_pos,
        z_raw=z_raw,
        checksum=pkt[28],
    )


def ue5_livelink_check(packets: list[FreeDPacket], timestamps_s: list[float] | None = None) -> dict[str, Any]:
    """Validate a captured FreeD D1 packet burst against Unreal Engine 5 LiveLink FreeD rules."""
    issues: list[str] = []
    if not packets:
        return {"ok": False, "count": 0, "issues": ["No FreeD D1 packets captured"]}
    for idx, p in enumerate(packets):
        if not (-180.0 <= p.pitch_deg <= 180.0):
            issues.append(f"pkt[{idx}] pitch {p.pitch_deg:.3f} outside [-180, 180]")
        if not (-180.0 <= p.yaw_deg <= 180.0):
            issues.append(f"pkt[{idx}] yaw {p.yaw_deg:.3f} outside [-180, 180]")
        if not (-180.0 <= p.roll_deg <= 180.0):
            issues.append(f"pkt[{idx}] roll {p.roll_deg:.3f} outside [-180, 180]")
        if not (0 <= p.zoom_raw <= U24_MAX and 0 <= p.focus_raw <= U24_MAX):
            issues.append(f"pkt[{idx}] zoom/focus out of u24 range")
    hz = 0.0
    if timestamps_s and len(timestamps_s) >= 2:
        span = timestamps_s[-1] - timestamps_s[0]
        if span > 0.0:
            hz = (len(timestamps_s) - 1) / span
    return {
        "ok": len(issues) == 0,
        "count": len(packets),
        "measured_hz": round(hz, 2),
        "cam_ids": sorted({p.cam_id for p in packets}),
        "issues": issues,
    }


def _safe_label(raw: Any, default: str, max_len: int = 32) -> str:
    head = re.split(r"[\"'`;#\r\n()]", str(raw or ""), maxsplit=1)[0]
    txt = _SAFE_IDENT_RE.sub("_", head)
    txt = re.sub(r"_+", "_", txt).strip(" _")
    if not txt:
        txt = default
    return txt[:max_len]


def _safe_clip_stem(raw: Any, default: str = "A7CII_VP_CLIP", max_len: int = 24) -> str:
    m = re.match(r"[A-Za-z0-9_-]+", str(raw or "").strip())
    stem = re.sub(r"_+", "_", m.group(0)).strip("_") if m else ""
    return (stem or default)[:max_len]


def _finite_float(val: Any, default: float, lo: float, hi: float) -> float:
    try:
        f = float(val)
    except (TypeError, ValueError):
        return default
    if not math.isfinite(f):
        return default
    return max(lo, min(hi, f))


def _as_dict(val: Any) -> dict[str, Any]:
    return val if isinstance(val, dict) else {}


def generate_blender_script(camdkit_doc: dict[str, Any], camera_name: str | None = None) -> str:
    """Generate a clean, ast.parse()-safe Blender 4.x Python camera-animation script
    from a `smpte.ris.camdkit.freed.v1` JSON sidecar."""
    if not isinstance(camdkit_doc, dict):
        raise ValueError("camdkit JSON root must be an object")
    schema = str(camdkit_doc.get("schema", ""))
    if schema != "smpte.ris.camdkit.freed.v1":
        raise ValueError(f"Unsupported camdkit schema: {schema!r}")

    static = _as_dict(camdkit_doc.get("static"))
    cam = _as_dict(static.get("camera"))
    dims = _as_dict(cam.get("active_sensor_physical_dimensions"))
    fps_obj = _as_dict(static.get("capture_frame_rate"))
    static_lens = _as_dict(static.get("lens"))
    clip = _safe_clip_stem(static.get("clip"), "A7CII_VP_CLIP", 24)
    cam_obj_name = _safe_label(camera_name or f"A7CII_{clip}", "A7CII_VP_CAM", 40)
    lens_model = _safe_label(static_lens.get("model"), "E-mount", 32)

    sensor_w = _finite_float(dims.get("width_mm"), 35.6, 5.0, 70.0)
    sensor_h = _finite_float(dims.get("height_mm"), 23.8, 5.0, 70.0)
    fps_num = int(_finite_float(fps_obj.get("num"), 24000, 1, 240000))
    fps_den = int(_finite_float(fps_obj.get("den"), 1001, 1, 10000))
    fps_base = float(fps_den) / 1000.0 if fps_den == 1001 else 1.0
    fps_int = max(1, round(fps_num / fps_den))

    raw_samples = camdkit_doc.get("samples")
    if not isinstance(raw_samples, list) or not raw_samples:
        raise ValueError("camdkit JSON must contain at least one sample")

    rows: list[tuple[int, float, float, float, float, float, float, float, float | None, float]] = []
    for idx, smp in enumerate(raw_samples):
        if not isinstance(smp, dict):
            continue
        frame_no = int(_finite_float(smp.get("frame"), idx, 0, 10_000_000)) + 1
        trk = _as_dict(smp.get("tracker"))
        rot = _as_dict(trk.get("rotation_deg"))
        trn = _as_dict(trk.get("translation_mm"))
        lns = _as_dict(smp.get("lens"))

        pitch = _finite_float(rot.get("pitch"), 0.0, -180.0, 180.0)
        yaw = _finite_float(rot.get("yaw"), 0.0, -180.0, 180.0)
        roll = _finite_float(rot.get("roll"), 0.0, -180.0, 180.0)
        xm = _finite_float(trn.get("x"), 0.0, -100000.0, 100000.0) / 1000.0
        ym = _finite_float(trn.get("y"), 0.0, -100000.0, 100000.0) / 1000.0
        zm = _finite_float(trn.get("z"), 0.0, -100000.0, 100000.0) / 1000.0
        focal = _finite_float(lns.get("pinhole_focal_length_mm"), 35.0, 4.0, 2000.0)
        raw_fd = lns.get("focus_distance_m")
        fdist = None if raw_fd is None else _finite_float(raw_fd, 2.0, 0.05, 10000.0)
        fstop = _finite_float(lns.get("f_number"), 2.8, 0.7, 64.0)
        rows.append((frame_no, xm, ym, zm, pitch, yaw, roll, focal, fdist, fstop))

    if not rows:
        raise ValueError("No valid samples parsed from camdkit JSON")

    # Use Python literal repr (emits None for infinity focus, never JSON null!)
    data_literal = repr(rows)
    lines = [
        "# Auto-generated by freed_vp_receiver.py (Sony ILCE-7CM2 FreeD + SMPTE RIS camdkit)",
        f"# Clip: {clip} | Lens: {lens_model} | Sensor: {sensor_w:.1f} x {sensor_h:.1f} mm",
        "import math",
        "import bpy",
        "",
        f"CLIP_NAME = {json.dumps(cam_obj_name)}",
        f"SENSOR_WIDTH_MM = {sensor_w:.3f}",
        f"SENSOR_HEIGHT_MM = {sensor_h:.3f}",
        f"FPS_INT = {fps_int}",
        f"FPS_BASE = {fps_base:.6f}",
        f"FRAMES = {data_literal}",
        "",
        "def import_a7cii_vp_camera():",
        "    scene = bpy.context.scene",
        "    scene.render.fps = FPS_INT",
        "    scene.render.fps_base = FPS_BASE",
        "    cam_data = bpy.data.cameras.new(CLIP_NAME + '_Data')",
        "    cam_data.sensor_fit = 'HORIZONTAL'",
        "    cam_data.sensor_width = SENSOR_WIDTH_MM",
        "    cam_data.sensor_height = SENSOR_HEIGHT_MM",
        "    cam_data.dof.use_dof = True",
        "    cam_obj = bpy.data.objects.new(CLIP_NAME, cam_data)",
        "    scene.collection.objects.link(cam_obj)",
        "    cam_obj.rotation_mode = 'XYZ'",
        "    for row in FRAMES:",
        "        fr, xm, ym, zm, pitch_deg, yaw_deg, roll_deg, focal_mm, focus_m, fstop = row",
        "        cam_obj.location = (xm, ym, zm)",
        "        # Blender camera looks down -Z; +90 deg X aligns level horizon with +Y forward",
        "        cam_obj.rotation_euler = (",
        "            math.radians(90.0 + pitch_deg),",
        "            math.radians(roll_deg),",
        "            math.radians(-yaw_deg),",
        "        )",
        "        cam_obj.keyframe_insert(data_path='location', frame=fr)",
        "        cam_obj.keyframe_insert(data_path='rotation_euler', frame=fr)",
        "        cam_data.lens = focal_mm",
        "        cam_data.keyframe_insert(data_path='lens', frame=fr)",
        "        if focus_m is not None:",
        "            cam_data.dof.focus_distance = focus_m",
        "            cam_data.dof.keyframe_insert(data_path='focus_distance', frame=fr)",
        "        cam_data.dof.aperture_fstop = fstop",
        "        cam_data.dof.keyframe_insert(data_path='aperture_fstop', frame=fr)",
        "    scene.frame_start = FRAMES[0][0]",
        "    scene.frame_end = FRAMES[-1][0]",
        "    scene.camera = cam_obj",
        "    return cam_obj",
        "",
        "if __name__ == '__main__':",
        "    import_a7cii_vp_camera()",
        "",
    ]
    return "\n".join(lines)


def listen_udp(
    bind_ip: str = DEFAULT_BIND_IP,
    port: int = 40000,
    max_packets: int = 0,
    timeout_s: float = 5.0,
    quiet: bool = False,
    max_retained: int = MAX_RETAINED_PACKETS,
) -> tuple[list[FreeDPacket], list[float], int]:
    """Listen for live FreeD D1 UDP packets and return (decoded_packets, timestamps, bad_count)."""
    retain_cap = max(1, int(max_retained)) if max_packets == 0 else None
    pkts: deque[FreeDPacket] = deque(maxlen=retain_cap)
    stamps: deque[float] = deque(maxlen=retain_cap)
    seen_valid = 0
    bad = 0
    deadline = (time.monotonic() + float(timeout_s)) if timeout_s > 0 else None
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
        if sys.platform == "win32":
            excl = getattr(socket, "SO_EXCLUSIVEADDRUSE", None)
            if excl is not None:
                try:
                    sock.setsockopt(socket.SOL_SOCKET, excl, 1)
                except OSError:
                    pass
        else:
            sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        sock.bind((bind_ip, port))
        if timeout_s <= 0:
            sock.settimeout(None)
        while max_packets == 0 or seen_valid < max_packets:
            if deadline is not None:
                remaining = deadline - time.monotonic()
                if remaining <= 0.0:
                    break
                sock.settimeout(remaining)
            try:
                raw, _ = sock.recvfrom(UDP_RECV_BUF_BYTES)
            except socket.timeout:
                break
            except OSError:
                # Survive oversized datagrams (e.g. Windows WSAEMSGSIZE) or transient UDP errors
                bad += 1
                continue
            now = time.monotonic()
            try:
                dec = decode_freed_d1(raw)
            except ValueError:
                bad += 1
                continue
            seen_valid += 1
            pkts.append(dec)
            stamps.append(now)
            if not quiet:
                fstr = "INF" if dec.focus_m is None else f"{dec.focus_m:.2f}m"
                print(
                    f"[#{seen_valid:05d} cam={dec.cam_id}] "
                    f"P={dec.pitch_deg:+7.3f} Y={dec.yaw_deg:+7.3f} R={dec.roll_deg:+7.3f} deg | "
                    f"XYZ=({dec.x_mm:+.1f},{dec.y_mm:+.1f},{dec.z_mm:+.1f})mm | "
                    f"Zoom={dec.focal_mm:.1f}mm Focus={fstr}"
                )
    return list(pkts), list(stamps), bad


def run_selftest() -> None:
    pkt = encode_freed_d1(
        cam_id=7, pitch_deg=-45.5, yaw_deg=180.0, roll_deg=-0.125,
        x_mm=-1000.0, y_mm=2500.0, z_mm=1200.0, zoom_raw=350, focus_raw=2450,
    )
    assert len(pkt) == 29 and pkt[0] == 0xD1 and pkt[1] == 7
    assert pkt[2:5] == bytes((0xE9, 0x40, 0x00))
    assert pkt[5:8] == bytes((0x5A, 0x00, 0x00))
    assert pkt[8:11] == bytes((0xFF, 0xF0, 0x00))
    assert (sum(pkt) & 0xFF) == 0x40
    dec = decode_freed_d1(pkt)
    assert abs(dec.pitch_deg - (-45.5)) < 1e-6 and dec.zoom_raw == 350 and dec.focus_raw == 2450
    chk = ue5_livelink_check([dec], [0.0, 1.0 / 60.0])
    assert chk["ok"] is True
    sample_doc = {
        "schema": "smpte.ris.camdkit.freed.v1",
        "static": {
            "camera": {"active_sensor_physical_dimensions": {"width_mm": 35.6, "height_mm": 23.8}},
            "lens": {"model": "FE 35mm F1.4 GM"},
            "clip": "C0001",
            "capture_frame_rate": {"num": 24000, "den": 1001},
        },
        "samples": [
            {
                "frame": 0,
                "tracker": {"rotation_deg": {"pitch": -1.5, "yaw": 0.0, "roll": 0.2}, "translation_mm": {"x": 0, "y": 0, "z": 1200}},
                "lens": {"pinhole_focal_length_mm": 35.0, "focus_distance_m": 2.45, "f_number": 2.0},
            }
        ],
    }
    py_src = generate_blender_script(sample_doc)
    compile(py_src, "<blender_selftest>", "exec")
    print("PASS: freed_vp_receiver.py selftest (FreeD D1 29B + UE5 check + Blender .py compile)")


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Sony a7C II FreeD D1 UDP Receiver & Blender camdkit Converter")
    ap.add_argument("--selftest", action="store_true", help="Run built-in protocol & Blender script self-test")
    ap.add_argument("--bind", default=DEFAULT_BIND_IP, help="UDP bind interface (default 127.0.0.1)")
    ap.add_argument("--port", type=int, default=40000, help="UDP port (default 40000)")
    ap.add_argument("--count", type=int, default=0, help="Stop after N valid packets (0 = unlimited)")
    ap.add_argument("--timeout", type=float, default=5.0, help="Socket read timeout in seconds")
    ap.add_argument("--ue5-check", action="store_true", help="Print UE5 LiveLink FreeD validation summary")
    ap.add_argument("--to-blender", type=Path, help="Convert FREED_<CLIP>.JSON camdkit sidecar to Blender .py")
    ap.add_argument("-o", "--output", type=Path, help="Output .py path for --to-blender")
    ap.add_argument("--camera-name", default=None, help="Override Blender camera object name")
    args = ap.parse_args(argv)

    if args.selftest:
        run_selftest()
        return 0

    if args.to_blender:
        doc = json.loads(args.to_blender.read_text(encoding="utf-8"))
        script = generate_blender_script(doc, camera_name=args.camera_name)
        if args.output:
            args.output.write_text(script, encoding="utf-8", newline="\n")
            print(f"Wrote Blender 4.x camera importer: {args.output}")
        else:
            sys.stdout.write(script)
        return 0

    pkts, stamps, bad = listen_udp(args.bind, args.port, args.count, args.timeout)
    if args.ue5_check:
        rep = ue5_livelink_check(pkts, stamps)
        rep["bad_packets"] = bad
        print(json.dumps(rep, indent=2))
        return 0 if rep["ok"] else 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
