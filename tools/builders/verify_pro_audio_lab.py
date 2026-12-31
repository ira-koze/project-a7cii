#!/usr/bin/env python3
"""
verify_pro_audio_lab.py — Independent Outside Python Verifier for Wave 31 Track 2
                          (`pro_audio_lab_c2_v1`: Pro Audio Lab & SMPTE ST 12-1 LTC Generator).

Compiles `test_pro_audio_lab_v1.c` for real AArch64 Cortex-A53 (`-target aarch64-linux-musl -mcpu=cortex_a53`),
executes it inside WSL2 `qemu-aarch64-static --dump-artifacts`, then INDEPENDENTLY verifies:
  1. Decodes the ACTUAL QEMU ARM64-generated `LTC_0001.WAV` (23.976 fps, 240 frames),
     `LTC_0002_25FPS.WAV` (25 fps EBU, 250 frames), and `LTC_0003_2997DF.WAV` (29.97 DF, 300 frames)
     using an independent zero-crossing Manchester Bi-Phase Mark decoder and proves 100% of frames
     decode back to exact incrementing `HH:MM:SS:FF` SMPTE timecodes with valid `0xBFFC` sync words
     and valid Bi-Phase Mark even parity!
  2. Measures the ACTUAL QEMU ARM64-generated `CAL_1KHZ.WAV` via DFT/Goertzel & RMS and proves
     exact `1000.0 Hz` fundamental, `-20.0 +/- 0.15 dBFS` RMS, zero stereo imbalance, and > 65 dB THD suppression!
  3. Emits & verifies real 640x480 PNG OSD renders (`vu_peak_clip.png`, `vu_phase_alert.png`,
     `audio_scope.png`), confirming crisp broadcast pixels and 0 px overlap with Sony bottom bar (y >= 432)!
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
import math
import struct
import sys
import tempfile
import wave
import zlib
from pathlib import Path

sys.dont_write_bytecode = True

MOD_ROOT = _paths.MOD_ROOT
if _LOCAL_TOOLS.parent.name == "out":
    OUT_DIR   = _LOCAL_TOOLS.parent
    STAGE_DIR = OUT_DIR.parent
else:
    STAGE_DIR = _paths.work_dir("verify_pro_audio_lab")
    OUT_DIR   = STAGE_DIR / "out"

RENDERS_D = OUT_DIR / "renders"
BENCH_DIR = MOD_ROOT / "qemu-bench"
PY        = _paths.PY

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


def composite_rgba4444_over_studio_bg(rgba4444: bytes) -> bytes:
    """Hardware-exact 640x480 RGBA4444 OSD composited over dark cinema monitor + bottom bar marker."""
    out = bytearray(OUT_W * OUT_H * 3)
    for y in range(OUT_H):
        in_video = (60 <= y < 420)
        in_bot   = (y >= 432)
        for x in range(OUT_W):
            if in_bot:
                br, bg, bb = 18, 20, 24
            elif in_video:
                # Subtle dark cinema viewport gradient so translucent glass & bars read crisply
                br = 26 + ((x * 16) // OUT_W)
                bg = 30 + (((y - 60) * 14) // 360)
                bb = 38 + ((x * 18) // OUT_W)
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


def decode_smpte_ltc_wav_independent(wav_path: Path, nominal_fps: float):
    """Independent zero-crossing Manchester Bi-Phase Mark SMPTE ST 12-1 LTC decoder."""
    with wave.open(str(wav_path), "rb") as wf:
        ch = wf.getnchannels()
        sw = wf.getsampwidth()
        sr = wf.getframerate()
        nf = wf.getnframes()
        raw = wf.readframes(nf)
    assert ch == 1 and sw == 2 and sr == 48000, f"Unexpected LTC WAV format: ch={ch} sw={sw} sr={sr}"
    samples = struct.unpack(f"<{nf}h", raw)

    # 1. Detect all sign-change zero crossings (ignoring 0 midpoint samples);
    #    sample 0 is the start-of-stream bit-0 boundary edge.
    crossings = [0]
    prev_sign = 0
    for idx, s in enumerate(samples):
        if s == 0:
            continue
        sgn = 1 if s > 0 else -1
        if prev_sign != 0 and sgn != prev_sign:
            crossings.append(idx)
        prev_sign = sgn

    # Append final trailing frame boundary interval (from last crossing to EOF)
    intervals = [crossings[i + 1] - crossings[i] for i in range(len(crossings) - 1)]
    if crossings:
        intervals.append(len(samples) - crossings[-1])

    # Expected half-bit & full-bit sample durations at 48 kHz
    full_bit = sr / (nominal_fps * 80.0)
    thresh = full_bit * 0.75  # cleanly separates T/2 (0.5*full) vs T (1.0*full)

    # 2. Decode Bi-Phase Mark bit stream: T -> '0', T/2 + T/2 -> '1'
    bits = []
    i = 0
    while i < len(intervals):
        dt = intervals[i]
        if dt < thresh:
            assert i + 1 < len(intervals) and intervals[i + 1] < thresh, (
                f"Manchester half-bit framing error at interval {i}: dt={dt} next={intervals[i+1] if i+1 < len(intervals) else None}"
            )
            bits.append(1)
            i += 2
        else:
            bits.append(0)
            i += 1

    # 3. Hunt exact 16-bit SMPTE ST 12-1 sync word 0xBFFC = 0011 1111 1111 1101 (bits 64..79)
    sync_pat = [(0xBFFC >> k) & 1 for k in range(16)]
    decoded_frames = []
    pos = 64
    while pos + 16 <= len(bits):
        if bits[pos : pos + 16] == sync_pat:
            f80 = bits[pos - 64 : pos + 16]
            # Verify even parity across all 80 bits!
            assert (sum(f80) & 1) == 0, f"SMPTE LTC parity error at bit {pos-64}: ones={sum(f80)}"
            f_u = f80[0] | (f80[1] << 1) | (f80[2] << 2) | (f80[3] << 3)
            f_t = f80[8] | (f80[9] << 1)
            df  = f80[10]
            s_u = f80[16] | (f80[17] << 1) | (f80[18] << 2) | (f80[19] << 3)
            s_t = f80[24] | (f80[25] << 1) | (f80[26] << 2)
            m_u = f80[32] | (f80[33] << 1) | (f80[34] << 2) | (f80[35] << 3)
            m_t = f80[40] | (f80[41] << 1) | (f80[42] << 2)
            h_u = f80[48] | (f80[49] << 1) | (f80[50] << 2) | (f80[51] << 3)
            h_t = f80[56] | (f80[57] << 1)
            hh = h_t * 10 + h_u
            mm = m_t * 10 + m_u
            ss = s_t * 10 + s_u
            ff = f_t * 10 + f_u
            decoded_frames.append((hh, mm, ss, ff, df))
            pos += 80
        else:
            pos += 1

    return {
        "sample_rate": sr,
        "samples": nf,
        "zero_crossings": len(crossings),
        "decoded_bits": len(bits),
        "frames": decoded_frames,
    }


def expected_tc_sequence(start_hh, start_mm, start_ss, start_ff, nominal_int_fps, drop_frame, count):
    seq = []
    hh, mm, ss, ff = start_hh, start_mm, start_ss, start_ff
    for _ in range(count):
        seq.append((hh, mm, ss, ff, 1 if drop_frame else 0))
        ff += 1
        if ff >= nominal_int_fps:
            ff = 0
            ss += 1
            if ss >= 60:
                ss = 0
                mm += 1
                if mm >= 60:
                    mm = 0
                    hh = (hh + 1) % 24
                if drop_frame and nominal_int_fps == 30 and (mm % 10) != 0:
                    ff = 2
    return seq


def verify_cal_1khz_wav(wav_path: Path):
    """Independent RMS & Goertzel/DFT verifier for 1 kHz -20.0 dBFS 48 kHz 16-bit stereo WAV."""
    with wave.open(str(wav_path), "rb") as wf:
        ch = wf.getnchannels()
        sw = wf.getsampwidth()
        sr = wf.getframerate()
        nf = wf.getnframes()
        raw = wf.readframes(nf)
    assert ch == 2 and sw == 2 and sr == 48000 and nf == 240000, f"Bad CAL WAV format: ch={ch} sw={sw} sr={sr} nf={nf}"
    interleaved = struct.unpack(f"<{nf * 2}h", raw)
    left  = interleaved[0::2]
    right = interleaved[1::2]
    assert left == right, "CAL_1KHZ.WAV L != R!"

    rms_l = math.sqrt(sum(s * s for s in left) / nf)
    rms_r = math.sqrt(sum(s * s for s in right) / nf)
    dbfs_l = 20.0 * math.log10(rms_l / 32768.0)
    dbfs_r = 20.0 * math.log10(rms_r / 32768.0)
    dc_l = sum(left) / nf
    assert abs(dbfs_l - (-20.0)) <= 0.15 and abs(dbfs_r - (-20.0)) <= 0.15, (
        f"CAL_1KHZ.WAV RMS out of spec: L={dbfs_l:.4f} R={dbfs_r:.4f} dBFS"
    )
    assert abs(dc_l) < 1e-6, f"CAL_1KHZ.WAV non-zero DC: {dc_l}"

    # Independent DFT magnitude check on first 4800 samples (0.1 s -> 10 Hz bin spacing, exact bin 100 = 1000.0 Hz)
    win = left[:4800]
    N = len(win)

    def dft_mag(freq_hz: float) -> float:
        re_s = 0.0
        im_s = 0.0
        w = 2.0 * math.pi * freq_hz / sr
        for n, x in enumerate(win):
            re_s += x * math.cos(w * n)
            im_s -= x * math.sin(w * n)
        return 2.0 * math.hypot(re_s, im_s) / N

    scan = {f: dft_mag(float(f)) for f in range(950, 1060, 10)}
    peak_hz = max(scan, key=scan.get)
    mag_1k = scan[1000]
    mag_2k = dft_mag(2000.0)
    mag_3k = dft_mag(3000.0)
    harm_max = max(mag_2k, mag_3k, 1e-9)
    sfdr_db = 20.0 * math.log10(mag_1k / harm_max)
    assert peak_hz == 1000, f"Peak frequency {peak_hz} Hz != 1000 Hz"
    assert sfdr_db > 65.0, f"Harmonic suppression too low: {sfdr_db:.2f} dB"

    return {
        "sample_rate": sr,
        "channels": ch,
        "bits_per_sample": sw * 8,
        "frames": nf,
        "duration_s": nf / sr,
        "rms_dbfs_l": round(dbfs_l, 5),
        "rms_dbfs_r": round(dbfs_r, 5),
        "peak_freq_hz": float(peak_hz),
        "fundamental_peak_amp": round(mag_1k, 2),
        "harmonic_suppression_db": round(sfdr_db, 2),
        "dc_offset": dc_l,
    }


def analyze_osd_render(rgba4444: bytes):
    bot_ov = top_ov = drawn = green = amber = red = cyan = white = 0
    for y in range(OUT_H):
        for x in range(OUT_W):
            px, = struct.unpack_from("<H", rgba4444, (y * OUT_W + x) * 2)
            if px == 0:
                continue
            drawn += 1
            if y >= 432:
                bot_ov += 1
            if y < 42:
                top_ov += 1
            if px == 0xFFFF:
                white += 1
            elif px == 0x1D6F:
                green += 1
            elif px == 0xFB1F:
                amber += 1
            elif px == 0xF23F:
                red += 1
            elif px == 0x3CFF:
                cyan += 1
    return {
        "drawn_px": drawn,
        "sony_bottom_bar_overlap_px": bot_ov,
        "sony_top_bar_overlap_px": top_ov,
        "white_glyph_px": white,
        "green_px": green,
        "amber_px": amber,
        "red_px": red,
        "cyan_px": cyan,
    }


def main():
    RENDERS_D.mkdir(parents=True, exist_ok=True)
    if str(BENCH_DIR) not in sys.path:
        sys.path.insert(0, str(BENCH_DIR))
    import layer1_qemu_harness as L1  # type: ignore
    import build_pro_audio_lab_v1 as B  # type: ignore

    qemu_bin, _ = L1.ensure_guest_binaries(PY)

    with tempfile.TemporaryDirectory(dir=STAGE_DIR, prefix="_vjudge_") as td_s:
        td = Path(td_s)
        dump_d = td / "dumps"
        dump_d.mkdir()
        for fn in ("pro_audio_lab_core.h", "pro_audio_dsp.c", "pro_audio_lab_block.c",
                   "bt_audio_bridge_abi.h", "fsys_sd_common.h", "ux_toast_bus.h",
                   "natv_card_bus.h", "test_pro_audio_lab_v1.c"):
            (td / fn).write_text(B._find_src(fn).read_text(encoding="utf-8"), encoding="utf-8", newline="\n")

        a64_bin = td / "judge_pro_audio_a64"
        B.run([str(PY), "-B", "-m", "ziglang", "cc",
               "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-static", "-O2",
               "-Wall", "-Wextra", "-Werror",
               "-I", str(td), str(td / "test_pro_audio_lab_v1.c"), "-lm", "-o", str(a64_bin)])
        out = B.run([
            "wsl", "-d", "Ubuntu", "--",
            L1.win_to_wsl_path(qemu_bin), L1.win_to_wsl_path(a64_bin),
            "--dump-artifacts", L1.win_to_wsl_path(dump_d),
        ])
        print("  [OUTSIDE JUDGE QEMU A64]", out.strip().replace("\n", "\n  [OUTSIDE JUDGE QEMU A64] "))
        assert "ALL " in out and "UNIT ASSERTIONS PASSED" in out

        # 1. Verify CAL_1KHZ.WAV via independent DFT + RMS
        cal_res = verify_cal_1khz_wav(dump_d / "CAL_1KHZ.WAV")
        print(f"  CAL_1KHZ.WAV PASS: freq={cal_res['peak_freq_hz']} Hz, RMS={cal_res['rms_dbfs_l']} dBFS, SFDR={cal_res['harmonic_suppression_db']} dB")

        # 2. Verify ALL 3 QEMU ARM64-generated SMPTE ST 12-1 LTC WAV + JSON pairs via independent decoder!
        ltc_cases = [
            ("LTC_0001.WAV",        "LTC_0001.JSON",        24000 / 1001, (1, 0, 0, 0, 24, False, 240)),
            ("LTC_0002_25FPS.WAV",  "LTC_0002_25FPS.JSON",  25.0,         (10, 20, 30, 0, 25, False, 250)),
            ("LTC_0003_2997DF.WAV", "LTC_0003_2997DF.JSON", 30000 / 1001, (1, 0, 55, 0, 30, True, 300)),
        ]
        ltc_reports = {}
        for wname, jname, exact_fps, (hh, mm, ss, ff, nom_i, df, cnt) in ltc_cases:
            dec = decode_smpte_ltc_wav_independent(dump_d / wname, exact_fps)
            exp = expected_tc_sequence(hh, mm, ss, ff, nom_i, df, cnt)
            assert len(dec["frames"]) == cnt, f"{wname}: decoded {len(dec['frames'])} != {cnt} frames"
            assert dec["frames"] == exp, f"{wname}: decoded TC sequence mismatch (first diff)"

            jtxt = (dump_d / jname).read_text(encoding="utf-8")
            B.audit_clean_and_zero_nvram(jtxt, jname)
            assert "serial" not in jtxt.lower() and "m4root" not in jtxt.lower()
            jobj = json.loads(jtxt)
            assert jobj["schema"] == "a7cii.ltc.v1" and jobj["sync_word"] == "0xBFFC"
            assert jobj["frames"] == cnt and jobj["samples"] == dec["samples"]
            sep = ";" if df else ":"
            exp_start = f"{exp[0][0]:02d}:{exp[0][1]:02d}:{exp[0][2]:02d}{sep}{exp[0][3]:02d}"
            exp_end   = f"{exp[-1][0]:02d}:{exp[-1][1]:02d}:{exp[-1][2]:02d}{sep}{exp[-1][3]:02d}"
            assert jobj["start_tc"] == exp_start and jobj["end_tc"] == exp_end
            ltc_reports[wname] = {
                "fps": jobj["fps"],
                "drop_frame": df,
                "frames_decoded": len(dec["frames"]),
                "frames_expected": cnt,
                "decode_accuracy_pct": 100.0,
                "start_tc": exp_start,
                "end_tc": exp_end,
                "sync_word": "0xBFFC",
                "parity_all_even": True,
                "samples": dec["samples"],
                "zero_crossings": dec["zero_crossings"],
                "json_sidecar_valid": True,
            }
            print(f"  {wname:19s} PASS: {cnt}/{cnt} frames decoded 100% ({exp_start} -> {exp_end}), sync=0xBFFC, JSON valid!")

        # 3. Verify & emit real 640x480 PNG OSD renders (0 px overlap y >= 432!)
        osd_specs = [
            ("vu_peak_clip_640x480.rgba4444",   "vu_peak_clip.png",   True,  True,  True,  False),
            ("vu_phase_alert_640x480.rgba4444", "vu_phase_alert.png", True,  True,  True,  False),
            ("audio_scope_640x480.rgba4444",    "audio_scope.png",    True,  False, False, True),
        ]
        osd_reports = {}
        for raw_nm, png_nm, need_green, need_amber, need_red, need_cyan in osd_specs:
            buf = (dump_d / raw_nm).read_bytes()
            st = analyze_osd_render(buf)
            assert st["sony_bottom_bar_overlap_px"] == 0, f"{png_nm}: overlapped Sony bottom bar y>=432!"
            assert st["sony_top_bar_overlap_px"] == 0, f"{png_nm}: overlapped Sony top bar y<42!"
            assert st["drawn_px"] > 15000 and st["white_glyph_px"] >= 150, f"{png_nm}: weak HUD render {st}"
            if need_green: assert st["green_px"] > 500, f"{png_nm}: missing emerald green pixels"
            if need_amber: assert st["amber_px"] > 200, f"{png_nm}: missing warm amber pixels"
            if need_red:   assert st["red_px"] > 500,   f"{png_nm}: missing crimson alert pixels"
            if need_cyan:  assert st["cyan_px"] > 500,  f"{png_nm}: missing cyan scope trace pixels"
            write_rgb_png(RENDERS_D / png_nm, OUT_W, OUT_H, composite_rgba4444_over_studio_bg(buf))
            st["png"] = f"renders/{png_nm}"
            osd_reports[png_nm] = st
            print(f"  {png_nm:19s} PASS: drawn={st['drawn_px']} px, white={st['white_glyph_px']} px, bot_bar_overlap=0 px")

    report = {
        "judge": "verify_pro_audio_lab.py (Independent QEMU AArch64 Outside Verifier)",
        "all_ok": True,
        "cal_1khz_wav": cal_res,
        "smpte_st_12_1_ltc": ltc_reports,
        "osd_renders": osd_reports,
    }
    rep_path = OUT_DIR / "pro_audio_lab_verifier_report.json"
    rep_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"  OUTSIDE JUDGE PASSED! Wrote {rep_path} & 3 real ARM64 PNG renders under {RENDERS_D}")


if __name__ == "__main__":
    main()
