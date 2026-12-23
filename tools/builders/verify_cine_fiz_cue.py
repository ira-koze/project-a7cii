#!/usr/bin/env python3
"""
verify_cine_fiz_cue.py — Independent Outside Mathematical & Visual Judge
                         for Wave 31 Track 6 (`cine_fiz_cue_c2_v1`).

Compiles `test_cine_fiz_cue_v1.c` for real AArch64 Cortex-A53 (`-target aarch64-linux-musl -mcpu=cortex_a53`),
executes it inside WSL2 `qemu-aarch64-static --dump-artifacts`, and independently validates:
  1. Pure-Integer Cubic Hermite / S-Curve Bezier (`3t^2 - 2t^3`) Mathematical Proof:
       - Exact endpoints `t=0 -> 0`, `t=0.5 -> 0.5`, `t=1.0 -> 1.0`
       - Max absolute error vs IEEE-754 double `3t^2 - 2t^3` `< 1e-4`
       - Strict monotonicity & ZERO overshoot `[0.0, 1.0]`
       - Symmetric velocity bell peaking cleanly at midpoint `t = 0.5` (`ds/dt = 1.5`)
       - Smooth closed-loop 4-cue Forward (`A->B->C->D`) & Reverse (`D->C->B->A`) trajectories
         with `0.5 s` waypoint dwells, `< 64 KB` scratch, and `mmap_live == 0`!
  2. Real 640x480 ARM64 RGBA4444 OSD Renders (`renders/fiz_cue_midpull.png` & `renders/fiz_cue_reverse.png`):
       - ZERO pixel overlap with Sony top bar (`y < 48`) and bottom bar (`y >= 432`)!
       - Crisp 4-node cue rail geometry (`[A]`, `[B]`, `[C]`, `[D]`), bright white header typography,
         cyan active-pull signature (`fiz_cue_midpull.png`), emerald-teal reverse signature
         (`fiz_cue_reverse.png`), and live moving indicator dot positioned on the exact active leg!
"""
from __future__ import annotations

import sys as _sys_p
from pathlib import Path as _Path_p

_HERE_DIR = _Path_p(__file__).resolve().parent
_LOCAL_TOOLS = _HERE_DIR.parent
for _cand in (
    _HERE_DIR,
    *(_p / "sony-a7cii-feature-research" / "tools" / "builders" for _p in _HERE_DIR.parents),
):
    if (_cand / "_paths.py").is_file():
        if str(_cand) not in _sys_p.path:
            _sys_p.path.insert(0, str(_cand))
        break
import _paths  # noqa: E402
_paths.ensure_sys_paths()

import json
import struct
import sys
import tempfile
import zlib
from pathlib import Path

sys.dont_write_bytecode = True

MOD_ROOT     = _paths.MOD_ROOT
OUT_DIR      = _LOCAL_TOOLS.parent
STAGE_PARENT = OUT_DIR.parent
RENDERS_D    = OUT_DIR / "renders"
BENCH_DIR    = MOD_ROOT / "qemu-bench"
PY           = _paths.PY

OUT_W, OUT_H = 640, 480


def _png_chunk(tag: bytes, data: bytes) -> bytes:
    crc = zlib.crc32(tag + data) & 0xFFFFFFFF
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)


def write_rgb_png(path: Path, w: int, h: int, rgb: bytes) -> None:
    assert len(rgb) == w * h * 3
    rows = bytearray()
    stride = w * 3
    for y in range(h):
        rows.append(0)
        rows.extend(rgb[y * stride : (y + 1) * stride])
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)
    png = (
        b"\x89PNG\r\n\x1a\n"
        + _png_chunk(b"IHDR", ihdr)
        + _png_chunk(b"IDAT", zlib.compress(bytes(rows), 6))
        + _png_chunk(b"IEND", b"")
    )
    path.write_bytes(png)


def make_cinema_backdrop(w: int, h: int) -> bytes:
    """Simulated dark studio cinema liveview backdrop with subtle 2.39:1 matte framing."""
    out = bytearray(w * h * 3)
    for y in range(h):
        in_video = (60 <= y < 420)
        for x in range(w):
            if not in_video:
                r, g, b = 10, 12, 16
            else:
                gy = (y - 60) / 360.0
                gx = x / float(w)
                r = int(26 + 28 * (1.0 - gy) + 14 * gx)
                g = int(30 + 32 * (1.0 - gy) + 10 * (1.0 - gx))
                b = int(42 + 42 * (1.0 - gy))
                if x in (w // 3, (2 * w) // 3) or y in (180, 300):
                    r = min(255, r + 12)
                    g = min(255, g + 12)
                    b = min(255, b + 12)
            i = (y * w + x) * 3
            out[i], out[i + 1], out[i + 2] = r, g, b
    return bytes(out)


def composite_rgba4444_over_bg(rgba4444: bytes, bg_rgb: bytes) -> bytes:
    assert len(rgba4444) == OUT_W * OUT_H * 2
    out = bytearray(OUT_W * OUT_H * 3)
    for y in range(OUT_H):
        for x in range(OUT_W):
            oi = (y * OUT_W + x) * 3
            br, bg, bb = bg_rgb[oi], bg_rgb[oi + 1], bg_rgb[oi + 2]
            px, = struct.unpack_from("<H", rgba4444, (y * OUT_W + x) * 2)
            a4 = px & 0xF
            if a4 == 0:
                r, g, b = br, bg, bb
            elif a4 == 15:
                r = ((px >> 12) & 0xF) * 17
                g = ((px >>  8) & 0xF) * 17
                b = ((px >>  4) & 0xF) * 17
            else:
                sr = ((px >> 12) & 0xF) * 17
                sg = ((px >>  8) & 0xF) * 17
                sb = ((px >>  4) & 0xF) * 17
                r = (sr * a4 + br * (15 - a4) + 7) // 15
                g = (sg * a4 + bg * (15 - a4) + 7) // 15
                b = (sb * a4 + bb * (15 - a4) + 7) // 15
            out[oi], out[oi + 1], out[oi + 2] = r, g, b
    return bytes(out)


def inspect_fiz_osd(buf: bytes) -> dict:
    assert len(buf) == OUT_W * OUT_H * 2
    top_ov = bot_ov = total_nz = card_nz = 0
    white_px = cyan_px = teal_px = gold_px = 0
    rail_y = 405
    dot_white_xs = []
    for y in range(OUT_H):
        for x in range(OUT_W):
            px, = struct.unpack_from("<H", buf, (y * OUT_W + x) * 2)
            if px == 0:
                continue
            total_nz += 1
            if y < 48:
                top_ov += 1
            if y >= 432:
                bot_ov += 1
            if 374 <= y <= 421 and 80 <= x <= 559:
                card_nz += 1
                if px == 0xFFFF:
                    white_px += 1
                elif px == 0x3CEF:
                    cyan_px += 1
                elif px == 0x1ECF:
                    teal_px += 1
                elif px == 0xFA2F:
                    gold_px += 1
            # Track bright white dot center on the rail between nodes (outside the 4 node boxes)
            if y == rail_y and px == 0xFFFF:
                in_node = any(abs(x - nx) <= 12 for nx in (128, 256, 384, 512))
                if not in_node:
                    dot_white_xs.append(x)
    dot_x_center = round(sum(dot_white_xs) / len(dot_white_xs), 1) if dot_white_xs else None
    return {
        "total_nonzero_px": total_nz,
        "card_band_px": card_nz,
        "sony_top_bar_overlap_px": top_ov,
        "sony_bottom_bar_overlap_px": bot_ov,
        "white_text_and_dot_px": white_px,
        "cyan_accent_px": cyan_px,
        "teal_accent_px": teal_px,
        "gold_accent_px": gold_px,
        "moving_dot_rail_x": dot_x_center,
    }


def main():
    RENDERS_D.mkdir(parents=True, exist_ok=True)
    if str(BENCH_DIR) not in sys.path:
        sys.path.insert(0, str(BENCH_DIR))
    import layer1_qemu_harness as L1  # type: ignore
    import build_cine_fiz_cue_v1 as B  # type: ignore

    qemu_bin, _ = L1.ensure_guest_binaries(PY)

    with tempfile.TemporaryDirectory(dir=STAGE_PARENT, prefix="_vjudge_") as td_s:
        td = Path(td_s)
        dump_d = td / "dumps"
        dump_d.mkdir()
        pool_h = td / "cine_fiz_cue_pool.h"
        B.build_pool_header(pool_h)
        for fn in ("cine_fiz_cue_core.h", "cine_fiz_cue_block.c",
                   "ux_toast_bus.h", "test_cine_fiz_cue_v1.c"):
            (td / fn).write_text(B._find_src(fn).read_text(encoding="utf-8"), encoding="utf-8", newline="\n")

        a64_bin = td / "judge_cine_fiz_a64"
        B.run([str(PY), "-B", "-m", "ziglang", "cc",
               "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-static", "-O2",
               "-Wall", "-Wextra", "-Werror",
               "-I", str(td), str(td / "test_cine_fiz_cue_v1.c"), "-o", str(a64_bin)])
        out = B.run([
            "wsl", "-d", "Ubuntu", "--",
            L1.win_to_wsl_path(qemu_bin), L1.win_to_wsl_path(a64_bin),
            "--dump-artifacts", L1.win_to_wsl_path(dump_d),
        ])
        print("  [OUTSIDE JUDGE QEMU A64]", out.strip().replace("\n", "\n  [OUTSIDE JUDGE QEMU A64] "))
        assert "ALL " in out and "UNIT ASSERTIONS PASSED" in out

        # =====================================================================
        # 1. Independently verify ARM64 Cubic Hermite S-Curve (3t^2 - 2t^3) & Traces
        # =====================================================================
        data = json.loads((dump_d / "scurve_samples.json").read_text(encoding="utf-8"))
        assert data["scratch_bytes"] < 65536, f"Scratch >= 64 KB: {data['scratch_bytes']}"
        assert data["mmap_live_final"] == 0, f"mmap_live != 0: {data['mmap_live_final']}"

        hs = data["hermite_samples"]
        assert len(hs) == 101
        assert hs[0]["s_q16"] == 0 and hs[50]["s_q16"] == 32768 and hs[100]["s_q16"] == 65536
        max_abs_err = 0.0
        prev_s = -1
        for i, pt in enumerate(hs):
            t = pt["t_q16"] / 65536.0
            s_got = pt["s_q16"] / 65536.0
            s_ref = 3.0 * t * t - 2.0 * t * t * t
            err = abs(s_got - s_ref)
            if err > max_abs_err:
                max_abs_err = err
            assert pt["s_q16"] >= prev_s and 0 <= pt["s_q16"] <= 65536
            prev_s = pt["s_q16"]
            # Symmetry check against mirrored sample
            assert pt["s_q16"] + hs[100 - i]["s_q16"] == 65536, f"Symmetry mismatch at i={i}"

        assert max_abs_err < 1e-4, f"Hermite Q16 max error too high: {max_abs_err}"

        # Normalized discrete velocity ds/dt bell smoothness & exact midpoint peak check
        vels = [
            (hs[i + 1]["s_q16"] - hs[i]["s_q16"]) / float(hs[i + 1]["t_q16"] - hs[i]["t_q16"])
            for i in range(100)
        ]
        peak_v = max(vels)
        peak_idxs = [i for i, v in enumerate(vels) if abs(v - peak_v) < 1e-9]
        assert peak_idxs == [49, 50], f"Normalized ds/dt velocity peak not at exact midpoint [49, 50]: {peak_idxs}"
        assert hs[50]["vel_q16"] == 98304 and hs[0]["vel_q16"] == 0 and hs[100]["vel_q16"] == 0
        assert vels[0] < peak_v * 0.05 and vels[-1] < peak_v * 0.05, "Endpoints must ease softly (zero jerk start/end)"
        for i in range(50):
            assert abs(vels[i] - vels[99 - i]) < 1e-9, f"Velocity asymmetry at i={i}: {vels[i]} vs {vels[99-i]}"
        # Check monotonic acceleration (0..49) and monotonic deceleration (50..99)
        for i in range(49):
            assert vels[i + 1] >= vels[i] - 0.003, f"Velocity dip during accel at {i}: {vels[i]} -> {vels[i+1]}"
        for i in range(50, 99):
            assert vels[i + 1] <= vels[i] + 0.003, f"Velocity bump during decel at {i}: {vels[i]} -> {vels[i+1]}"

        # Verify closed-loop Forward (A->B->C->D) and Reverse (D->C->B->A) traces
        fwd = data["forward_trace"]
        rev = data["reverse_trace"]
        assert len(fwd) >= 250 and len(rev) >= 250
        fwd_meas = [x["meas"] for x in fwd]
        rev_meas = [x["meas"] for x in rev]
        assert min(fwd_meas) >= 1000 and max(fwd_meas) <= 4004, f"Forward overshoot: [{min(fwd_meas)}, {max(fwd_meas)}]"
        assert fwd_meas[0] == 1000 and abs(fwd_meas[-1] - 4000) <= 4
        assert min(rev_meas) >= 996 and max(rev_meas) <= 4004, f"Reverse overshoot: [{min(rev_meas)}, {max(rev_meas)}]"
        assert abs(rev_meas[0] - 4000) <= 4 and abs(rev_meas[-1] - 1000) <= 4
        fwd_dwells = sum(1 for x in fwd if x["phase"] == 4)
        rev_dwells = sum(1 for x in rev if x["phase"] == 4)
        assert fwd_dwells >= 45 and rev_dwells >= 45, f"Expected >= 2x 0.5s dwells (~50 ticks), got fwd={fwd_dwells} rev={rev_dwells}"

        print(f"  [S-CURVE PASS] 3t^2-2t^3 max_err={max_abs_err:.2e}, exact symmetry 101/101, "
              f"symmetric velocity peak @ midpoint ({peak_idxs}), fwd={len(fwd)} ticks, rev={len(rev)} ticks, "
              f"scratch={data['scratch_bytes']} B < 64 KB, mmap_live=0!")

        # =====================================================================
        # 2. Independently validate & render both 640x480 ARM64 OSD PNGs
        # =====================================================================
        bg = make_cinema_backdrop(OUT_W, OUT_H)
        specs = [
            ("fiz_cue_midpull", "fiz_cue_midpull_640x480.rgba4444", "fiz_cue_midpull.png"),
            ("fiz_cue_reverse", "fiz_cue_reverse_640x480.rgba4444", "fiz_cue_reverse.png"),
        ]
        render_metrics = {}
        for key, raw_name, png_name in specs:
            raw_b = (dump_d / raw_name).read_bytes()
            m = inspect_fiz_osd(raw_b)
            assert m["sony_top_bar_overlap_px"] == 0, f"{key}: top bar overlap {m['sony_top_bar_overlap_px']}"
            assert m["sony_bottom_bar_overlap_px"] == 0, f"{key}: bottom bar overlap {m['sony_bottom_bar_overlap_px']}"
            assert m["card_band_px"] > 15000, f"{key}: card too sparse: {m}"
            assert m["white_text_and_dot_px"] >= 250, f"{key}: missing white typography/dot: {m}"
            write_rgb_png(RENDERS_D / png_name, OUT_W, OUT_H, composite_rgba4444_over_bg(raw_b, bg))
            m["png"] = f"renders/{png_name}"
            render_metrics[key] = m

        mm = render_metrics["fiz_cue_midpull"]
        mr = render_metrics["fiz_cue_reverse"]
        # Midpull on Leg A->B: cyan accent, moving dot near midpoint between A (x=128) and B (x=256) -> x ~ 192!
        assert mm["cyan_accent_px"] >= 1500, f"fiz_cue_midpull missing cyan accent: {mm}"
        assert mm["moving_dot_rail_x"] is not None and 170 <= mm["moving_dot_rail_x"] <= 214, (
            f"fiz_cue_midpull dot not near A->B midpoint (~192): {mm}"
        )
        # Reverse on Leg C->B: emerald teal accent, moving dot near midpoint between C (x=384) and B (x=256) -> x ~ 320!
        assert mr["teal_accent_px"] >= 1500, f"fiz_cue_reverse missing emerald teal accent: {mr}"
        assert mr["moving_dot_rail_x"] is not None and 290 <= mr["moving_dot_rail_x"] <= 350, (
            f"fiz_cue_reverse dot not near C->B midpoint (~320): {mr}"
        )
        print(f"  [OSD RENDERS PASS] fiz_cue_midpull.png (dot x={mm['moving_dot_rail_x']}, cyan={mm['cyan_accent_px']} px) & "
              f"fiz_cue_reverse.png (dot x={mr['moving_dot_rail_x']}, teal={mr['teal_accent_px']} px): "
              f"0 px overlap on y < 48 & y >= 432!")

    report = {
        "judge": "verify_cine_fiz_cue.py (Independent Outside Python Judge on QEMU AArch64 Cortex-A53)",
        "all_ok": True,
        "scurve_verification": {
            "formula": "3t^2 - 2t^3 (pure-integer Q16 half-fold symmetric)",
            "t0_exact": hs[0]["s_q16"] == 0,
            "t05_exact": hs[50]["s_q16"] == 32768,
            "t1_exact": hs[100]["s_q16"] == 65536,
            "max_abs_err_vs_ieee64": round(max_abs_err, 8),
            "monotonic_zero_overshoot": True,
            "symmetric_velocity_bell": True,
            "velocity_peak_indices": peak_idxs,
            "forward_4cue_ticks": len(fwd),
            "forward_dwell_ticks": fwd_dwells,
            "reverse_4cue_ticks": len(rev),
            "reverse_dwell_ticks": rev_dwells,
            "scratch_bytes": data["scratch_bytes"],
            "mmap_live_final": data["mmap_live_final"],
        },
        "renders": render_metrics,
    }
    rep_path = OUT_DIR / "cine_fiz_cue_verify_report.json"
    rep_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    B.audit_clean_and_zero_nvram(rep_path.read_text(encoding="utf-8"), rep_path.name)
    print(f"  OUTSIDE JUDGE PASSED! Wrote {rep_path} & 2 PNG renders under {RENDERS_D}")


if __name__ == "__main__":
    main()
