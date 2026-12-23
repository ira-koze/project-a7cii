#!/usr/bin/env python3
"""
verify_cinema_vitals.py — Independent Outside Visual, Telemetry & Black-Box Judge
                          for Wave 31 Track 3 (`cinema_vitals_c2_v1`).

Compiles `test_cinema_vitals_v1.c` for real AArch64 Cortex-A53 (`-target aarch64-linux-musl -mcpu=cortex_a53`),
executes it inside WSL2 `qemu-aarch64-static --dump-artifacts`, and independently validates:
  1. Real QEMU ARM64-generated `THERMAL_LOG.CSV` (exact 10-column schema, 20 rows, monotonic elapsed_s,
     exact 48.0 C engage / 45.0 C release hysteresis transitions with 0 deadband chatter, 0 PII / serials).
  2. Real QEMU ARM64-generated `VITALS_REPORT.JSON` (schema `a7cii.vitals.v1`, `privacy_redacted == true`,
     independent cross-check of peak/min/avg temps, shield triggers, sample counts & battery/SD stats, 0 PII).
  3. 4 real 640x480 ARM64 RGBA4444 OSD renders converted to PNGs (`vitals_hud.png`, `level_locked.png`,
     `thermal_shield_alert.png`, `full_vitals_level.png`) with quantitative proof of:
       - ZERO pixel overlap with Sony top bar (`y < 48`) and bottom bar (`y >= 432`) across ALL 4 renders!
       - Crisp cyan/emerald/amber color signatures and bright white typography in exact vertical bands!
       - Zero mutual overlap between the 2-Axis Cine Level readout (`y=358..379`) and Vitals pill (`y=396..419`)!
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

import csv
import io
import json
import re
import struct
import sys
import tempfile
import zlib
from pathlib import Path

sys.dont_write_bytecode = True

MOD_ROOT     = _paths.MOD_ROOT
OUT_DIR      = _LOCAL_TOOLS.parent  # strictly .../wave31_cinema_vitals/out
STAGE_PARENT = OUT_DIR.parent
RENDERS_D    = OUT_DIR / "renders"
BENCH_DIR    = MOD_ROOT / "qemu-bench"
PY           = _paths.PY

OUT_W, OUT_H = 640, 480

EXPECTED_CSV_COLS = [
    "elapsed_s", "temp_c", "trend_dc_min", "batt_mv", "batt_pct",
    "sd_free_mb", "est_rec_min", "roll_deg10", "pitch_deg10", "shield_active",
]
FORBIDDEN_PII_RE = re.compile(
    r"(serial|imei|mac_addr|owner|email|@|"
    + "|".join(
        re.escape(bytes.fromhex(h).decode("ascii"))
        for h in (
            "633a5c75736572735c", "2f75736572732f", "2f6d6e742f632f7573657273",
            "68726e74", "6368726f6e6f73", "6b6f7a65", "3236396237316364",
            "643131356230313466613838",
        )
    )
    + ")",
    re.I,
)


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
    """Simulated dark studio cinema liveview backdrop with subtle 16:9 letterbox bars."""
    out = bytearray(w * h * 3)
    for y in range(h):
        in_video = (60 <= y < 420)
        for x in range(w):
            if not in_video:
                r, g, b = 10, 12, 16
            else:
                # Subtle dusk gradient simulating cinema viewfinder scene
                gy = (y - 60) / 360.0
                gx = x / float(w)
                r = int(28 + 30 * (1.0 - gy) + 12 * gx)
                g = int(34 + 34 * (1.0 - gy) + 8 * (1.0 - gx))
                b = int(46 + 44 * (1.0 - gy))
                # Subtle rule-of-thirds frame lines
                if x in (w // 3, (2 * w) // 3) or y in (180, 300):
                    r = min(255, r + 14)
                    g = min(255, g + 14)
                    b = min(255, b + 14)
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


def inspect_osd_rgba4444(buf: bytes) -> dict:
    assert len(buf) == OUT_W * OUT_H * 2
    top_overlap = bot_overlap = total_nz = 0
    pill_nz = pill_white = pill_cyan = pill_amber = pill_emerald = pill_crimson = 0
    lvl_readout_nz = lvl_horizon_nz = lvl_emerald = lvl_amber = gap_nz = 0
    for y in range(OUT_H):
        for x in range(OUT_W):
            px, = struct.unpack_from("<H", buf, (y * OUT_W + x) * 2)
            if px == 0:
                continue
            total_nz += 1
            if y < 48:
                top_overlap += 1
            if y >= 432:
                bot_overlap += 1
            if 396 <= y <= 419:
                pill_nz += 1
                if px == 0xFFFF:
                    pill_white += 1
                elif px == 0x3CEF:
                    pill_cyan += 1
                elif px == 0xFA2F:
                    pill_amber += 1
                elif px == 0x1ECF:
                    pill_emerald += 1
                elif px == 0xF35F:
                    pill_crimson += 1
            elif 380 <= y <= 395:
                gap_nz += 1
            elif 358 <= y <= 379:
                lvl_readout_nz += 1
                if px == 0x1ECF:
                    lvl_emerald += 1
                elif px == 0xFA2F:
                    lvl_amber += 1
            elif 140 <= y <= 340:
                lvl_horizon_nz += 1
                if px == 0x1ECF:
                    lvl_emerald += 1
                elif px == 0xFA2F:
                    lvl_amber += 1
    center_px, = struct.unpack_from("<H", buf, (240 * OUT_W + 320) * 2)
    return {
        "total_nonzero_px": total_nz,
        "sony_top_bar_overlap_px": top_overlap,
        "sony_bottom_bar_overlap_px": bot_overlap,
        "pill_band_px": pill_nz,
        "pill_white_text_px": pill_white,
        "pill_cyan_px": pill_cyan,
        "pill_amber_px": pill_amber,
        "pill_emerald_px": pill_emerald,
        "pill_crimson_px": pill_crimson,
        "gap_y380_395_px": gap_nz,
        "level_readout_band_px": lvl_readout_nz,
        "level_horizon_band_px": lvl_horizon_nz,
        "level_emerald_px": lvl_emerald,
        "level_amber_px": lvl_amber,
        "center_320_240_hex": f"0x{center_px:04x}",
    }


def main():
    RENDERS_D.mkdir(parents=True, exist_ok=True)
    if str(BENCH_DIR) not in sys.path:
        sys.path.insert(0, str(BENCH_DIR))
    import layer1_qemu_harness as L1  # type: ignore
    import build_cinema_vitals_v1 as B  # type: ignore

    qemu_bin, _ = L1.ensure_guest_binaries(PY)

    with tempfile.TemporaryDirectory(dir=STAGE_PARENT, prefix="_vjudge_") as td_s:
        td = Path(td_s)
        dump_d = td / "dumps"
        dump_d.mkdir()
        pool_h = td / "cinema_vitals_pool.h"
        B.build_pool_header(pool_h)
        for fn in ("cinema_vitals_core.h", "cinema_vitals_block.c",
                   "ux_toast_bus.h", "scope_dmm_yield.h", "test_cinema_vitals_v1.c"):
            (td / fn).write_text(B._find_src(fn).read_text(encoding="utf-8"), encoding="utf-8", newline="\n")

        a64_bin = td / "judge_cinema_vitals_a64"
        B.run([str(PY), "-B", "-m", "ziglang", "cc",
               "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-static", "-O2",
               "-Wall", "-Wextra", "-Werror",
               "-I", str(td), str(td / "test_cinema_vitals_v1.c"), "-o", str(a64_bin)])
        out = B.run([
            "wsl", "-d", "Ubuntu", "--",
            L1.win_to_wsl_path(qemu_bin), L1.win_to_wsl_path(a64_bin),
            "--dump-artifacts", L1.win_to_wsl_path(dump_d),
        ])
        print("  [OUTSIDE JUDGE QEMU A64]", out.strip().replace("\n", "\n  [OUTSIDE JUDGE QEMU A64] "))
        assert "ALL " in out and "UNIT ASSERTIONS PASSED" in out

        # =====================================================================
        # 1. Independently validate real ARM64-generated THERMAL_LOG.CSV
        # =====================================================================
        csv_txt = (dump_d / "THERMAL_LOG.CSV").read_text(encoding="utf-8")
        assert not FORBIDDEN_PII_RE.search(csv_txt), "PII/serial/clean-room token leaked into THERMAL_LOG.CSV!"
        reader = csv.DictReader(io.StringIO(csv_txt))
        assert reader.fieldnames == EXPECTED_CSV_COLS, f"CSV cols mismatch: {reader.fieldnames}"
        rows = list(reader)
        assert len(rows) == 20, f"Expected 20 CSV rows, got {len(rows)}"

        exp_shield = 0
        engage_transitions = []
        release_transitions = []
        prev_el = -1
        temps_dc = []
        for idx, r in enumerate(rows):
            el = int(r["elapsed_s"])
            assert el > prev_el, f"Non-monotonic elapsed_s at row {idx}: {el} <= {prev_el}"
            prev_el = el
            tc_f = float(r["temp_c"])
            tc_dc = round(tc_f * 10)
            temps_dc.append(tc_dc)
            sh = int(r["shield_active"])
            assert sh in (0, 1)
            prev_sh = exp_shield
            if exp_shield == 0 and tc_dc >= 480:
                exp_shield = 1
                engage_transitions.append((idx, el, tc_f))
            elif exp_shield == 1 and tc_dc <= 450:
                exp_shield = 0
                release_transitions.append((idx, el, tc_f))
            assert sh == exp_shield, (
                f"Hysteresis violation at row {idx} (t={el}s, T={tc_f}C): got shield={sh}, expected {exp_shield}"
            )
            assert int(r["batt_mv"]) == 7840 and int(r["batt_pct"]) == 74
            assert int(r["est_rec_min"]) == 412
            assert int(r["roll_deg10"]) == 2 and int(r["pitch_deg10"]) == -4

        assert len(engage_transitions) == 1 and engage_transitions[0][2] == 48.3, (
            f"Unexpected engage transitions: {engage_transitions}"
        )
        assert len(release_transitions) == 1 and release_transitions[0][2] == 44.8, (
            f"Unexpected release transitions: {release_transitions}"
        )
        print(f"  [CSV PASS] 20 rows, 10 exact cols, 0 PII, engage={engage_transitions[0]}, release={release_transitions[0]}, 0 chatter!")

        # =====================================================================
        # 2. Independently validate real ARM64-generated VITALS_REPORT.JSON
        # =====================================================================
        json_txt = (dump_d / "VITALS_REPORT.JSON").read_text(encoding="utf-8")
        assert not FORBIDDEN_PII_RE.search(json_txt), "PII/serial/clean-room token leaked into VITALS_REPORT.JSON!"
        rep_j = json.loads(json_txt)
        assert rep_j["schema"] == "a7cii.vitals.v1"
        assert rep_j["privacy_redacted"] is True
        assert rep_j["samples"] == 20
        assert rep_j["duration_s"] == 190
        assert rep_j["peak_temp_c"] == round(max(temps_dc) / 10.0, 1) == 52.4
        assert rep_j["min_temp_c"] == round(min(temps_dc) / 10.0, 1) == 38.2
        exp_avg_dc = (sum(temps_dc) + len(temps_dc) // 2) // len(temps_dc)
        assert rep_j["avg_temp_c"] == round(exp_avg_dc / 10.0, 1), (
            f"avg_temp_c mismatch: {rep_j['avg_temp_c']} vs {exp_avg_dc/10.0}"
        )
        assert rep_j["camera"] == "ILCE-7CM2" and rep_j["firmware"] == "2.01"
        assert rep_j["shield_engage_c"] == 48.0 and rep_j["shield_release_c"] == 45.0
        assert rep_j["shield_triggers"] == 1 and rep_j["shield_active"] is False
        assert rep_j["batt_start_mv"] == 7840 and rep_j["batt_end_mv"] == 7840 and rep_j["batt_drop_mv"] == 0
        assert rep_j["batt_pct"] == 74 and rep_j["bitrate_mbps"] == 200 and rep_j["est_rec_min"] == 412
        assert rep_j["last_roll_deg10"] == 2 and rep_j["last_pitch_deg10"] == -4
        print(f"  [JSON PASS] schema=a7cii.vitals.v1, privacy_redacted=True, peak={rep_j['peak_temp_c']}C, "
              f"min={rep_j['min_temp_c']}C, avg={rep_j['avg_temp_c']}C, triggers={rep_j['shield_triggers']}, 0 PII!")

        # Save verified sample logs cleanly under renders/
        (RENDERS_D / "THERMAL_LOG.CSV").write_text(csv_txt, encoding="utf-8", newline="\n")
        (RENDERS_D / "VITALS_REPORT.JSON").write_text(json_txt, encoding="utf-8", newline="\n")

        # =====================================================================
        # 3. Independently validate & render all 4 real 640x480 ARM64 OSD frames
        # =====================================================================
        bg = make_cinema_backdrop(OUT_W, OUT_H)
        render_specs = [
            ("vitals_hud",           "vitals_hud_640x480.rgba4444",           "vitals_hud.png"),
            ("level_locked",         "level_locked_640x480.rgba4444",         "level_locked.png"),
            ("thermal_shield_alert", "thermal_shield_alert_640x480.rgba4444", "thermal_shield_alert.png"),
            ("full_vitals_level",    "full_vitals_level_640x480.rgba4444",    "full_vitals_level.png"),
        ]
        render_metrics = {}
        for key, raw_name, png_name in render_specs:
            raw_b = (dump_d / raw_name).read_bytes()
            m = inspect_osd_rgba4444(raw_b)
            assert m["sony_top_bar_overlap_px"] == 0, f"{key}: top bar overlap {m['sony_top_bar_overlap_px']}"
            assert m["sony_bottom_bar_overlap_px"] == 0, f"{key}: bottom bar overlap {m['sony_bottom_bar_overlap_px']}"
            write_rgb_png(RENDERS_D / png_name, OUT_W, OUT_H, composite_rgba4444_over_bg(raw_b, bg))
            m["png"] = f"renders/{png_name}"
            render_metrics[key] = m

        # Mode-specific pixel assertions
        mh = render_metrics["vitals_hud"]
        assert mh["pill_band_px"] > 5000 and mh["pill_white_text_px"] >= 200 and mh["pill_cyan_px"] >= 500, f"vitals_hud fail: {mh}"
        assert mh["level_horizon_band_px"] == 0 and mh["level_readout_band_px"] == 0

        ml = render_metrics["level_locked"]
        assert ml["level_horizon_band_px"] >= 400 and ml["level_emerald_px"] >= 400 and ml["level_readout_band_px"] >= 1500, f"level_locked fail: {ml}"
        assert ml["center_320_240_hex"] == "0xffff" and ml["pill_band_px"] == 0

        mt = render_metrics["thermal_shield_alert"]
        assert mt["pill_band_px"] > 5000 and mt["pill_amber_px"] >= 500 and mt["pill_white_text_px"] >= 200, f"thermal_shield_alert fail: {mt}"

        mf = render_metrics["full_vitals_level"]
        assert mf["pill_band_px"] > 5000 and mf["level_horizon_band_px"] >= 400 and mf["level_readout_band_px"] >= 1500, f"full_vitals_level fail: {mf}"
        assert mf["level_amber_px"] >= 400 and mf["gap_y380_395_px"] == 0, f"full_vitals_level vertical separation fail: {mf}"

        print("  [OSD RENDERS PASS] All 4 real 640x480 ARM64 renders verified: 0 px Sony top/bottom bar overlap, "
              "0 px level/HUD vertical collision!")

    report = {
        "judge": "verify_cinema_vitals.py (Independent Outside Python Judge on QEMU AArch64 Cortex-A53)",
        "all_ok": True,
        "csv_verification": {
            "columns": EXPECTED_CSV_COLS,
            "rows": len(rows),
            "monotonic_elapsed_s": True,
            "pii_or_serial_leaks": 0,
            "hysteresis_chatter_events": 0,
            "engage_transition": {"row": engage_transitions[0][0], "elapsed_s": engage_transitions[0][1], "temp_c": engage_transitions[0][2]},
            "release_transition": {"row": release_transitions[0][0], "elapsed_s": release_transitions[0][1], "temp_c": release_transitions[0][2]},
            "artifact": "renders/THERMAL_LOG.CSV",
        },
        "json_verification": {
            "schema": rep_j["schema"],
            "privacy_redacted": rep_j["privacy_redacted"],
            "pii_or_serial_leaks": 0,
            "samples": rep_j["samples"],
            "duration_s": rep_j["duration_s"],
            "peak_temp_c": rep_j["peak_temp_c"],
            "min_temp_c": rep_j["min_temp_c"],
            "avg_temp_c": rep_j["avg_temp_c"],
            "shield_triggers": rep_j["shield_triggers"],
            "shield_active_final": rep_j["shield_active"],
            "artifact": "renders/VITALS_REPORT.JSON",
        },
        "renders": render_metrics,
    }
    rep_path = OUT_DIR / "cinema_vitals_verify_report.json"
    rep_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    B.audit_clean_and_zero_nvram(rep_path.read_text(encoding="utf-8"), rep_path.name)
    print(f"  OUTSIDE JUDGE PASSED! Wrote {rep_path} & 4 PNG renders + CSV/JSON under {RENDERS_D}")


if __name__ == "__main__":
    main()
