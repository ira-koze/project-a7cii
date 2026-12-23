#!/usr/bin/env python3
"""
verify_ghost_overlay.py — Independent Visual & Mathematical Outside Judge for Wave 30
                          `ghost_overlay_c2_v1` (Continuity Ghost / Onion-Skin 50% + Split-Wipe 50/50
                          + Edge-Diff Alignment + Live Center 16x16 Spot IRE / S-Log3 Stop HUD).

Compiles `test_ghost_overlay_v1.c` for real AArch64 Cortex-A53 NEON (`-target aarch64-linux-musl -mcpu=cortex_a53`),
executes it inside WSL2 `qemu-aarch64-static --dump-renders`, converts the real ARM64 NEON RGBA4444
outputs into viewable PNG images (composited over the simulated live camera plane so humans AND
automated metrics can inspect exact pixels!), and asserts EVERY quantitative visual/math invariant!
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
import os
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

sys.dont_write_bytecode = True

MOD_ROOT  = _paths.MOD_ROOT
OUT_DIR   = _paths.work_dir("verify_ghost_overlay")
RENDERS_D = OUT_DIR / "renders"
BENCH_DIR = MOD_ROOT / "qemu-bench"
PY        = _paths.PY
LOCAL_EXTRA_DIRS = (_paths.SRC_DIR, _paths.TESTS_DIR, _HERE_DIR)

OUT_W, OUT_H = 640, 480
DIVIDER_RGBA4444 = 0xFFCA
BLACK_RGBA4444 = 0x000F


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


def composite_rgba4444_over_live(rgba4444: bytes, live_320x180_rgb: bytes) -> bytes:
    """Hardware-exact 640x480 RGBA4444 OSD composited over 16:9 letterboxed live video [60..420)."""
    out = bytearray(OUT_W * OUT_H * 3)
    for y in range(OUT_H):
        in_video = (60 <= y < 420)
        sy = ((y - 60) * 180) // 360 if in_video else 0
        for x in range(OUT_W):
            if in_video:
                sx = x >> 1
                li = (sy * 320 + sx) * 3
                br, bg, bb = live_320x180_rgb[li], live_320x180_rgb[li + 1], live_320x180_rgb[li + 2]
            else:
                br = bg = bb = 12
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
            oi = (y * OUT_W + x) * 3
            out[oi] = r
            out[oi + 1] = g
            out[oi + 2] = b
    return bytes(out)


def main():
    RENDERS_D.mkdir(parents=True, exist_ok=True)
    if str(BENCH_DIR) not in sys.path:
        sys.path.insert(0, str(BENCH_DIR))
    import layer1_qemu_harness as L1  # type: ignore

    # Import builder helpers to synthesize pool header cleanly
    import build_ghost_overlay_v1 as B  # type: ignore

    qemu_bin, _ = L1.ensure_guest_binaries(PY)

    with tempfile.TemporaryDirectory(dir=OUT_DIR.parent, prefix="_vjudge_") as td_s:
        td = Path(td_s)
        dump_d = td / "dumps"
        dump_d.mkdir()
        pool_h = td / "ghost_overlay_pool.h"
        B.build_pool_header(pool_h)
        for fn in ("ghost_overlay_core.h", "ghost_overlay_neon.c", "ghost_overlay_block.c",
                   "ux_toast_bus.h", "scope_dmm_yield.h", "test_ghost_overlay_v1.c"):
            (td / fn).write_text(B._find_src(fn).read_text(encoding="utf-8"), encoding="utf-8", newline="\n")
        ref_tu = td / "ghost_scalar_ref.c"
        B.write_scalar_ref_tu(ref_tu)

        a64_bin = td / "judge_ghost_a64"
        B.run([str(PY), "-B", "-m", "ziglang", "cc",
               "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-static", "-O2",
               "-Wall", "-Wextra", "-Werror",
               "-I", str(td), str(td / "test_ghost_overlay_v1.c"), str(ref_tu), "-o", str(a64_bin)])
        out = B.run([
            "wsl", "-d", "Ubuntu", "--",
            L1.win_to_wsl_path(qemu_bin), L1.win_to_wsl_path(a64_bin),
            "--dump-renders", L1.win_to_wsl_path(dump_d),
        ])
        print("  [OUTSIDE JUDGE QEMU A64]", out.strip().replace("\n", "\n  [OUTSIDE JUDGE QEMU A64] "))
        assert "GHOST_USE_NEON=1" in out

        metrics = json.loads((dump_d / "neon_render_metrics.json").read_text(encoding="utf-8"))
        ref_rgb  = (dump_d / "ref_320x180.rgb").read_bytes()
        live_rgb = (dump_d / "live_shifted_320x180.rgb").read_bytes()
        ppm_raw  = (dump_d / "REF_0001.PPM").read_bytes()

        # Verify exported PPM header & exact payload length
        assert ppm_raw.startswith(b"P6\n320 180\n255\n")
        assert len(ppm_raw) == len(b"P6\n320 180\n255\n") + 320 * 180 * 3

        # 1. Verify Onion Skin 50% RGBA4444 exact pixel metrics
        onion50 = (dump_d / "onion50_640x480.rgba4444").read_bytes()
        onion_a_sum = 0
        onion_outside_nz = 0
        for y in range(OUT_H):
            for x in range(OUT_W):
                px, = struct.unpack_from("<H", onion50, (y * OUT_W + x) * 2)
                if 60 <= y < 420:
                    onion_a_sum += (px & 0xF)
                elif px != 0:
                    onion_outside_nz += 1
        onion_avg_alpha = onion_a_sum / (360 * 640)
        assert abs(onion_avg_alpha - 7.5) < 1e-6, f"Onion 50% avg alpha {onion_avg_alpha} != 7.5"
        assert onion_outside_nz == 0, f"Onion 50% leaked {onion_outside_nz} px outside [60..420)"
        write_rgb_png(RENDERS_D / "onion50.png", OUT_W, OUT_H, composite_rgba4444_over_live(onion50, live_rgb))

        # 2. Verify Split Wipe 50/50 exact left/divider/right geometry
        split = (dump_d / "split_wipe_640x480.rgba4444").read_bytes()
        left_ok = div_ok = right_ok = True
        for y in range(60, 420):
            for x in range(319):
                px, = struct.unpack_from("<H", split, (y * OUT_W + x) * 2)
                if (px & 0xF) != 0xF:
                    left_ok = False
            for x in (319, 320):
                px, = struct.unpack_from("<H", split, (y * OUT_W + x) * 2)
                if px != DIVIDER_RGBA4444:
                    div_ok = False
            for x in range(321, OUT_W):
                px, = struct.unpack_from("<H", split, (y * OUT_W + x) * 2)
                if px != 0:
                    right_ok = False
        assert left_ok and div_ok and right_ok, f"Split Wipe geometry fail: left={left_ok} div={div_ok} right={right_ok}"
        write_rgb_png(RENDERS_D / "split_wipe.png", OUT_W, OUT_H, composite_rgba4444_over_live(split, live_rgb))

        # 3. Verify Edge Diff Aligned (100% pure black 0x000F) vs Shifted (amber + cyan glow!)
        ed_al = (dump_d / "edge_diff_aligned_640x480.rgba4444").read_bytes()
        ed_sh = (dump_d / "edge_diff_shifted_640x480.rgba4444").read_bytes()
        al_nonblack = 0
        for y in range(60, 420):
            for x in range(OUT_W):
                px, = struct.unpack_from("<H", ed_al, (y * OUT_W + x) * 2)
                if px != BLACK_RGBA4444:
                    al_nonblack += 1
        assert al_nonblack == 0 and metrics["edge_aligned_sad"] == 0, f"Aligned Edge Diff not pure black: {al_nonblack}"

        sh_amber = sh_cyan = sh_black = 0
        for y in range(60, 420):
            for x in range(OUT_W):
                px, = struct.unpack_from("<H", ed_sh, (y * OUT_W + x) * 2)
                if px == BLACK_RGBA4444:
                    sh_black += 1
                else:
                    r4, g4, b4 = (px >> 12) & 0xF, (px >> 8) & 0xF, (px >> 4) & 0xF
                    if r4 >= 6 and r4 > b4 + 3:
                        sh_amber += 1
                    elif b4 >= 6 and b4 > r4 + 3:
                        sh_cyan += 1
        assert sh_amber > 3000 and sh_cyan > 3000 and metrics["edge_shifted_sad"] > 500000, (
            f"Shifted Edge Diff too weak: amber={sh_amber} cyan={sh_cyan} sad={metrics['edge_shifted_sad']}"
        )
        write_rgb_png(RENDERS_D / "edge_diff_aligned.png", OUT_W, OUT_H, composite_rgba4444_over_live(ed_al, ref_rgb))
        write_rgb_png(RENDERS_D / "edge_diff_shifted.png", OUT_W, OUT_H, composite_rgba4444_over_live(ed_sh, live_rgb))

        # 4. Verify Spot IRE + Stop HUD (41% IRE == 0.0 ST + CLIP! variant)
        spot41_buf = (dump_d / "spot_ire_hud_640x480.rgba4444").read_bytes()
        spot94_buf = (dump_d / "spot_ire_clip_640x480.rgba4444").read_bytes()
        assert metrics["spot41_ire"] == 41 and metrics["spot41_stop_x10"] == 0 and metrics["spot41_clip"] == 0
        assert metrics["spot94_ire"] >= 94 and metrics["spot94_clip"] == 1 and "CLIP!" in metrics["spot94_pill"]

        spot_pill_px = spot_reticle_px = spot_bar_overlap = spot_white_text_px = 0
        for y in range(OUT_H):
            for x in range(OUT_W):
                px, = struct.unpack_from("<H", spot41_buf, (y * OUT_W + x) * 2)
                if px != 0:
                    if y >= 432:
                        spot_bar_overlap += 1
                    elif 390 <= y < 425:
                        spot_pill_px += 1
                        if px == 0xFFFF:
                            spot_white_text_px += 1
                    elif 220 <= y <= 260 and 300 <= x <= 340:
                        spot_reticle_px += 1
        assert spot_bar_overlap == 0 and spot_pill_px > 2000 and spot_reticle_px > 40 and spot_white_text_px >= 150, (
            f"Spot HUD metrics fail: pill={spot_pill_px} white={spot_white_text_px} reticle={spot_reticle_px} overlap={spot_bar_overlap}"
        )
        write_rgb_png(RENDERS_D / "spot_ire_hud.png", OUT_W, OUT_H, composite_rgba4444_over_live(spot41_buf, ref_rgb))
        write_rgb_png(RENDERS_D / "spot_ire_clip.png", OUT_W, OUT_H, composite_rgba4444_over_live(spot94_buf, ref_rgb))

    report = {
        "judge": "verify_ghost_overlay.py (QEMU AArch64 Cortex-A53 NEON)",
        "all_ok": True,
        "neon_active": metrics["neon_active"] == 1,
        "ppm_export_verified": {"header": "P6 320x180 255", "bytes": len(ppm_raw)},
        "onion50": {
            "avg_alpha_4bit": onion_avg_alpha,
            "avg_opacity_pct": round(100.0 * onion_avg_alpha / 15.0, 2),
            "outside_viewport_px": onion_outside_nz,
            "png": "renders/onion50.png",
        },
        "split_wipe_50_50": {
            "left_opaque_ok": left_ok,
            "divider_2px_0xffca_ok": div_ok,
            "right_transparent_ok": right_ok,
            "png": "renders/split_wipe.png",
        },
        "edge_diff_match": {
            "aligned_nonblack_px": al_nonblack,
            "aligned_sad": metrics["edge_aligned_sad"],
            "shifted_sad": metrics["edge_shifted_sad"],
            "shifted_divergent_px": metrics["edge_shifted_divergent_px"],
            "shifted_amber_px": sh_amber,
            "shifted_cyan_px": sh_cyan,
            "aligned_png": "renders/edge_diff_aligned.png",
            "shifted_png": "renders/edge_diff_shifted.png",
        },
        "spot_ire_stop_hud": {
            "mid_grey_ire": metrics["spot41_ire"],
            "mid_grey_stop_ev": metrics["spot41_stop_x10"] / 10.0,
            "mid_grey_clip": metrics["spot41_clip"],
            "mid_grey_pill": metrics["spot41_pill"],
            "clip_test_ire": metrics["spot94_ire"],
            "clip_test_clip": metrics["spot94_clip"],
            "clip_test_pill": metrics["spot94_pill"],
            "pill_pixels": spot_pill_px,
            "pill_bright_white_text_pixels": spot_white_text_px,
            "reticle_pixels": spot_reticle_px,
            "sony_bottom_bar_overlap_px": spot_bar_overlap,
            "png": "renders/spot_ire_hud.png",
            "clip_png": "renders/spot_ire_clip.png",
        },
    }
    rep_path = OUT_DIR / "ghost_overlay_visual_report.json"
    rep_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"  OUTSIDE JUDGE PASSED! Wrote {rep_path} & 6 real ARM64 NEON PNG renders under {RENDERS_D}")


if __name__ == "__main__":
    main()
