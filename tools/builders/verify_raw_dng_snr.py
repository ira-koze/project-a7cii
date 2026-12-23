#!/usr/bin/env python3
"""
verify_raw_dng_snr.py — Independent Python Outside Judge for Wave 29 `raw_stack_c2_v1` v2.

Parses Adobe DNG 1.4 & CinemaDNG 1.4 files produced by the compiled ARM64 NEON binary
running under WSL2 QEMU from scratch (zero third-party image libraries!) and validates:
  1. All 4 RAW NR `.DNG` files (27 strictly sorted DNG 1.4 tags, exact byte size, RGGB
     CFA phase integrity, empirical SNR gain within +-0.50 dB of theoretical 10*log10(N):
     +6.02 dB @ 4f, +9.03 dB @ 8f, +12.04 dB @ 16f, +9.03 dB @ Handheld 8f Aligned).
  2. Multi-frame CinemaDNG 1.4 sequence (`C0001/C0001_000001.DNG .. C0001_000006.DNG` +
     `C0001/C0001_CDNG.JSON`):
     - Exact 31 strictly ascending TIFF 6.0 / DNG 1.4 / CinemaDNG IFD0 tags
     - `0xC62A` (50730) BaselineExposure == [0, 100]
     - `0xC763` (51043) TimeCodes 8-byte SMPTE ST 12-1 BCD incrementing cleanly frame-by-frame
       (`00:00:00:00 -> 00:00:00:01 -> ... -> 00:00:00:05`)
     - `0xC764` (51044) FrameRate == [24000, 1001]
     - `0xC789` (51081) ReelName == "A001_C0001"
     - Bit-for-bit lossless 14-bit Bayer pixel fidelity vs source Bayer input (`0` pixel diffs!)
     - Spec-compliant `C0001_CDNG.JSON` sidecar matching start/end TC and frame count.
"""
from __future__ import annotations

import argparse
import json
import math
import struct
import sys
from pathlib import Path

sys.dont_write_bytecode = True

TIFF_TYPES = {
    1: ("BYTE", 1),
    2: ("ASCII", 1),
    3: ("SHORT", 2),
    4: ("LONG", 4),
    5: ("RATIONAL", 8),
    10: ("SRATIONAL", 8),
}

TAG_NAMES = {
    254: "NewSubfileType",
    256: "ImageWidth",
    257: "ImageLength",
    258: "BitsPerSample",
    259: "Compression",
    262: "PhotometricInterpretation",
    271: "Make",
    272: "Model",
    273: "StripOffsets",
    274: "Orientation",
    277: "SamplesPerPixel",
    278: "RowsPerStrip",
    279: "StripByteCounts",
    284: "PlanarConfiguration",
    33421: "CFARepeatPatternDim",
    33422: "CFAPattern",
    50706: "DNGVersion",
    50707: "DNGBackwardVersion",
    50708: "UniqueCameraModel",
    50714: "BlackLevel",
    50717: "WhiteLevel",
    50721: "ColorMatrix1",
    50722: "ColorMatrix2",
    50728: "AsShotNeutral",
    50730: "BaselineExposure",
    50778: "CalibrationIlluminant1",
    50779: "CalibrationIlluminant2",
    50829: "ActiveArea",
    51043: "TimeCodes",
    51044: "FrameRate",
    51081: "ReelName",
}


def decode_smpte_bcd(bcd: list[int]) -> str:
    assert len(bcd) == 8, f"SMPTE TimeCodes must be 8 bytes, got {len(bcd)}"
    drop = bool(bcd[0] & 0x40)
    ff = ((bcd[0] & 0x30) >> 4) * 10 + (bcd[0] & 0x0F)
    ss = ((bcd[1] & 0x70) >> 4) * 10 + (bcd[1] & 0x0F)
    mm = ((bcd[2] & 0x70) >> 4) * 10 + (bcd[2] & 0x0F)
    hh = ((bcd[3] & 0x30) >> 4) * 10 + (bcd[3] & 0x0F)
    sep = ";" if drop else ":"
    return f"{hh:02d}:{mm:02d}:{ss:02d}{sep}{ff:02d}"


def parse_dng(path: Path, expected_tags: int = 27) -> tuple[dict[int, dict], list[int], int]:
    data = path.read_bytes()
    assert len(data) >= 16, f"{path.name}: too small ({len(data)} B)"
    assert data[0:2] == b"II", f"{path.name}: not little-endian TIFF ({data[0:2]!r})"
    magic, ifd0_off = struct.unpack_from("<HI", data, 2)
    assert magic == 42, f"{path.name}: bad TIFF magic {magic}"
    assert ifd0_off + 2 <= len(data), f"{path.name}: IFD0 out of range"

    nent, = struct.unpack_from("<H", data, ifd0_off)
    assert nent == expected_tags, f"{path.name}: expected {expected_tags} DNG 1.4 tags, got {nent}"
    end_ifd = ifd0_off + 2 + nent * 12 + 4
    assert end_ifd <= len(data)

    tags: dict[int, dict] = {}
    prev_tag = -1
    for i in range(nent):
        off = ifd0_off + 2 + i * 12
        tag, typ, cnt, voff = struct.unpack_from("<HHII", data, off)
        assert tag > prev_tag, f"{path.name}: IFD tags NOT strictly ascending ({prev_tag} -> {tag})"
        prev_tag = tag
        assert typ in TIFF_TYPES, f"{path.name}: unknown TIFF type {typ} on tag {tag}"
        tname, esz = TIFF_TYPES[typ]
        tot = cnt * esz
        raw = data[off + 8 : off + 8 + tot] if tot <= 4 else data[voff : voff + tot]
        assert len(raw) == tot, f"{path.name}: tag {tag} payload out of bounds"

        if typ == 1:
            val = list(raw)
        elif typ == 2:
            assert raw.endswith(b"\x00"), f"{path.name}: ASCII tag {tag} missing NUL"
            val = raw[:-1].decode("ascii")
        elif typ == 3:
            val = list(struct.unpack(f"<{cnt}H", raw))
            if cnt == 1:
                val = val[0]
        elif typ == 4:
            val = list(struct.unpack(f"<{cnt}I", raw))
            if cnt == 1:
                val = val[0]
        elif typ == 5:
            nums = struct.unpack(f"<{2 * cnt}I", raw)
            val = [[nums[2 * k], nums[2 * k + 1]] for k in range(cnt)]
        elif typ == 10:
            nums = struct.unpack(f"<{2 * cnt}i", raw)
            val = [[nums[2 * k], nums[2 * k + 1]] for k in range(cnt)]
        else:
            raise AssertionError(f"Unhandled type {typ}")

        tags[tag] = {
            "name": TAG_NAMES.get(tag, f"Tag_{tag}"),
            "type": tname,
            "count": cnt,
            "value": val,
        }

    next_ifd, = struct.unpack_from("<I", data, ifd0_off + 2 + nent * 12)
    assert next_ifd == 0, f"{path.name}: expected next_ifd == 0, got {next_ifd}"

    w = tags[256]["value"]
    h = tags[257]["value"]
    assert tags[254]["value"] == 0, "NewSubfileType must be 0"
    assert tags[258]["value"] == 16, "BitsPerSample must be 16"
    assert tags[259]["value"] == 1, "Compression must be 1 (Uncompressed)"
    assert tags[262]["value"] == 32803, "PhotometricInterpretation must be 32803 (CFA)"
    assert tags[271]["value"] == "Sony"
    assert tags[272]["value"] == "ILCE-7CM2"
    assert tags[274]["value"] == 1
    assert tags[277]["value"] == 1, "SamplesPerPixel must be 1"
    assert tags[278]["value"] == h, "RowsPerStrip must equal ImageLength"
    assert tags[279]["value"] == w * h * 2, "StripByteCounts must equal W*H*2"
    assert tags[284]["value"] == 1
    assert tags[33421]["value"] == [2, 2], "CFARepeatPatternDim must be [2, 2]"
    assert tags[33422]["value"] == [0, 1, 1, 2], "CFAPattern must be [0, 1, 1, 2] (RGGB)"
    assert tags[50706]["value"] == [1, 4, 0, 0], "DNGVersion must be [1, 4, 0, 0]"
    assert tags[50707]["value"] == [1, 4, 0, 0], "DNGBackwardVersion must be [1, 4, 0, 0]"
    assert tags[50708]["value"] == "Sony ILCE-7CM2", "UniqueCameraModel mismatch"
    assert tags[50714]["value"] == 512, "BlackLevel must be 512"
    assert tags[50717]["value"] == 16383, "WhiteLevel must be 16383"
    assert tags[50778]["value"] == 17, "CalibrationIlluminant1 must be 17 (StdA)"
    assert tags[50779]["value"] == 21, "CalibrationIlluminant2 must be 21 (D65)"
    assert tags[50829]["value"] == [0, 0, h, w], "ActiveArea must be [0, 0, H, W]"

    for cm_tag in (50721, 50722):
        rats = tags[cm_tag]["value"]
        assert len(rats) == 9
        m = [n / d for n, d in rats]
        det = (
            m[0] * (m[4] * m[8] - m[5] * m[7])
            - m[1] * (m[3] * m[8] - m[5] * m[6])
            + m[2] * (m[3] * m[7] - m[4] * m[6])
        )
        assert abs(det) > 0.1, f"ColorMatrix tag {cm_tag} near-singular (det={det})"

    neut = tags[50728]["value"]
    assert len(neut) == 3 and all(n > 0 and d > 0 for n, d in neut), "Invalid AsShotNeutral"

    pix_off = tags[273]["value"]
    strip_bytes = tags[279]["value"]
    assert pix_off % 16 == 0, f"StripOffsets {pix_off} not 16-byte aligned"
    assert len(data) == pix_off + strip_bytes, (
        f"{path.name}: exact file size mismatch ({len(data)} vs {pix_off + strip_bytes})"
    )

    pixels = list(struct.unpack_from(f"<{w * h}H", data, pix_off))
    assert max(pixels) <= 16383, f"{path.name}: 14-bit ceiling exceeded ({max(pixels)})"
    return tags, pixels, len(data)


def parse_arw_pixels(path: Path, w: int, h: int) -> list[int]:
    data = path.read_bytes()
    assert data[0:2] == b"II"
    pix_off = len(data) - w * h * 2
    assert pix_off == 512
    return list(struct.unpack_from(f"<{w * h}H", data, pix_off))


def compute_noise_rms(img: list[int], truth: list[int], w: int, h: int, margin: int = 0) -> dict:
    ch_names = ("R", "Gr", "Gb", "B")
    sq_all = 0.0
    n_all = 0
    per_ch_sq = [0.0, 0.0, 0.0, 0.0]
    per_ch_bias = [0.0, 0.0, 0.0, 0.0]
    per_ch_n = [0, 0, 0, 0]

    for y in range(margin, h - margin):
        row_off = y * w
        ry = (y & 1) << 1
        for x in range(margin, w - margin):
            idx = row_off + x
            diff = float(img[idx] - truth[idx])
            ch = ry | (x & 1)
            sq_all += diff * diff
            n_all += 1
            per_ch_sq[ch] += diff * diff
            per_ch_bias[ch] += diff
            per_ch_n[ch] += 1

    rms_all = math.sqrt(sq_all / n_all)
    ch_stats = {}
    for c, nm in enumerate(ch_names):
        ch_stats[nm] = {
            "rms": round(math.sqrt(per_ch_sq[c] / per_ch_n[c]), 3),
            "mean_bias_lsb": round(per_ch_bias[c] / per_ch_n[c], 3),
        }
    return {"rms_all": rms_all, "pixels_evaluated": n_all, "channels": ch_stats}


def verify_cinemadng_sequence(seq_dir: Path, w: int, h: int) -> dict:
    dng_files = sorted(seq_dir.glob("C0001_*.DNG"))
    assert len(dng_files) == 6, f"Expected 6 CinemaDNG sequence frames in {seq_dir}, got {len(dng_files)}"

    sidecar_p = seq_dir / "C0001_CDNG.JSON"
    assert sidecar_p.is_file(), f"Missing CinemaDNG sidecar {sidecar_p}"
    sidecar = json.loads(sidecar_p.read_text(encoding="utf-8"))
    assert sidecar["format"] == "CinemaDNG 1.4"
    assert sidecar["clip_id"] == "C0001"
    assert sidecar["reel_name"] == "A001_C0001"
    assert sidecar["width"] == w and sidecar["height"] == h
    assert sidecar["frame_count"] == 6
    assert sidecar["fps_num"] == 24000 and sidecar["fps_den"] == 1001
    assert sidecar["start_tc"] == "00:00:00:00"
    assert sidecar["end_tc"] == "00:00:00:05"
    assert sidecar["dng_tags"] == 31

    frames_summary = []
    cdng_ifd_dump = None
    for idx, df in enumerate(dng_files):
        tags, pixels, fbytes = parse_dng(df, expected_tags=31)
        if cdng_ifd_dump is None:
            cdng_ifd_dump = {str(k): v for k, v in tags.items()}

        assert tags[50730]["type"] == "SRATIONAL" and tags[50730]["value"] == [[0, 100]]
        assert tags[51043]["type"] == "BYTE" and tags[51043]["count"] == 8
        tc_bcd = tags[51043]["value"]
        tc_str = decode_smpte_bcd(tc_bcd)
        exp_tc = f"00:00:00:{idx:02d}"
        assert tc_str == exp_tc, f"{df.name}: TimeCodes mismatch ({tc_str} != {exp_tc})"
        assert tc_bcd[0] == ((idx // 10) << 4) | (idx % 10)
        assert tags[51044]["type"] == "SRATIONAL" and tags[51044]["value"] == [[24000, 1001]]
        assert tags[51081]["type"] == "ASCII" and tags[51081]["value"] == "A001_C0001"

        src_raw_p = seq_dir / f"src_{idx + 1:06d}.raw"
        assert src_raw_p.is_file(), f"Missing source Bayer fixture {src_raw_p}"
        src_pixels = list(struct.unpack(f"<{w * h}H", src_raw_p.read_bytes()))
        diffs = sum(1 for a, b in zip(pixels, src_pixels) if a != b)
        assert diffs == 0, f"{df.name}: NOT bit-for-bit lossless ({diffs} pixel mismatches!)"

        frames_summary.append({
            "frame": idx + 1,
            "file": df.name,
            "file_bytes": fbytes,
            "dng_tags_valid": len(tags),
            "timecode": tc_str,
            "timecode_bcd_hex": bytes(tc_bcd).hex(),
            "frame_rate": "24000/1001",
            "reel_name": tags[51081]["value"],
            "lossless_pixel_diffs": diffs,
            "pass": True,
        })

    print(
        f"  [CinemaDNG PASS] C0001 sequence   | {len(frames_summary)} frames | 31/31 tags | "
        f"TC {frames_summary[0]['timecode']} -> {frames_summary[-1]['timecode']} @ 24000/1001 | "
        f"Reel A001_C0001 | 0 pixel diffs (bit-for-bit lossless!)"
    )
    return {
        "clip_id": "C0001",
        "reel_name": "A001_C0001",
        "frame_count": len(frames_summary),
        "all_lossless": True,
        "sidecar_valid": True,
        "frames": frames_summary,
        "cinemadng_1_4_ifd0_dump": cdng_ifd_dump,
    }


def main() -> int:
    ap = argparse.ArgumentParser(description="Independent DNG 1.4 SNR & CinemaDNG 1.4 Outside Judge")
    ap.add_argument("--fixture-dir", required=True, type=Path)
    ap.add_argument("--report-out", type=Path, default=None)
    args = ap.parse_args()

    fdir: Path = args.fixture_dir
    w, h = 256, 192
    truth_raw = (fdir / "truth_256x192.raw").read_bytes()
    assert len(truth_raw) == w * h * 2
    truth = list(struct.unpack(f"<{w * h}H", truth_raw))

    single_px = parse_arw_pixels(fdir / "single_1f.arw", w, h)
    base_full = compute_noise_rms(single_px, truth, w, h, margin=0)
    base_crop = compute_noise_rms(single_px, truth, w, h, margin=18)

    cases = [
        ("4f_static",         "stack_4f.dng",          4,  0,  6.0206, 0.50),
        ("8f_static",         "stack_8f.dng",          8,  0,  9.0309, 0.50),
        ("16f_static",        "stack_16f.dng",         16, 0, 12.0412, 0.50),
        ("8f_handheld_align", "handheld_8f_align.dng", 8, 18,  9.0309, 0.50),
    ]

    results = []
    ifd_dump = None
    for label, fname, n_frames, margin, expected_db, tol_db in cases:
        fpath = fdir / fname
        tags, pixels, fbytes = parse_dng(fpath, expected_tags=27)
        if ifd_dump is None:
            ifd_dump = {str(k): v for k, v in tags.items()}
        stats = compute_noise_rms(pixels, truth, w, h, margin=margin)
        base_rms = base_crop["rms_all"] if margin > 0 else base_full["rms_all"]
        snr_gain_db = 20.0 * math.log10(base_rms / stats["rms_all"])
        err_db = snr_gain_db - expected_db
        assert abs(err_db) <= tol_db, (
            f"{label}: empirical SNR gain {snr_gain_db:+.2f} dB deviates from theoretical "
            f"+{expected_db:.2f} dB by {err_db:+.2f} dB (> +- {tol_db:.2f} dB)!"
        )
        for ch_nm, cs in stats["channels"].items():
            assert abs(cs["mean_bias_lsb"]) <= 4.0, (
                f"{label} channel {ch_nm} bias {cs['mean_bias_lsb']} LSB indicates CFA phase corruption!"
            )

        rec = {
            "case": label,
            "file": fname,
            "n_frames": n_frames,
            "file_bytes": fbytes,
            "dng_tags_valid": len(tags),
            "baseline_1f_rms": round(base_rms, 3),
            "stacked_rms": round(stats["rms_all"], 3),
            "empirical_snr_gain_db": round(snr_gain_db, 3),
            "theoretical_snr_gain_db": round(expected_db, 3),
            "delta_db": round(err_db, 3),
            "pass": True,
            "rggb_channels": stats["channels"],
        }
        results.append(rec)
        print(
            f"  [DNG/SNR PASS] {label:18s} | {fbytes:7,d} B | 27/27 DNG 1.4 tags | "
            f"RMS {base_rms:6.2f} -> {stats['rms_all']:6.2f} LSB | "
            f"Gain {snr_gain_db:+6.2f} dB (theory +{expected_db:.2f} dB, delta {err_db:+.2f} dB)"
        )

    cdng_seq_dir = fdir / "C0001"
    cdng_report = verify_cinemadng_sequence(cdng_seq_dir, w, h)

    report = {
        "judge": "verify_raw_dng_snr.py (v29.0)",
        "image_dims": [w, h],
        "baseline_1f_rms_full": round(base_full["rms_all"], 3),
        "all_passed": True,
        "cases": results,
        "cinemadng_sequence": cdng_report,
        "dng_1_4_ifd0_dump": ifd_dump,
    }
    if args.report_out is not None:
        args.report_out.parent.mkdir(parents=True, exist_ok=True)
        args.report_out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print("ALL 4 DNG 1.4 SNR GATES + 6-FRAME CINEMADNG 1.4 SEQUENCE GATES PASSED!")
    return 0


if __name__ == "__main__":
    sys.exit(main())
