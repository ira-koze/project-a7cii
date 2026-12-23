#!/usr/bin/env python3
"""
verify_raw_dng_snr.py — Independent Python Outside Judge for Wave 28 `raw_stack_c2_v1`.

Parses Adobe DNG 1.4 files produced by the compiled ARM64 NEON binary under WSL2 QEMU
from scratch (zero third-party image libraries!), validates EVERY TIFF 6.0 / DNG 1.4 IFD
tag, exact byte size, RGGB CFA channel integrity, and measures empirical SNR improvement
against theoretical `10 * log10(N)` (+6.02 dB @ 4f, +9.03 dB @ 8f, +12.04 dB @ 16f,
and +9.03 dB @ Handheld 8f Aligned) within +-0.50 dB!
"""
from __future__ import annotations

import argparse
import json
import math
import struct
import sys
from pathlib import Path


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
    50778: "CalibrationIlluminant1",
    50779: "CalibrationIlluminant2",
    50829: "ActiveArea",
}


def parse_dng(path: Path) -> tuple[dict[int, dict], list[int], int]:
    data = path.read_bytes()
    assert len(data) >= 16, f"{path.name}: too small ({len(data)} B)"
    assert data[0:2] == b"II", f"{path.name}: not little-endian TIFF ({data[0:2]!r})"
    magic, ifd0_off = struct.unpack_from("<HI", data, 2)
    assert magic == 42, f"{path.name}: bad TIFF magic {magic}"
    assert ifd0_off + 2 <= len(data), f"{path.name}: IFD0 out of range"

    nent, = struct.unpack_from("<H", data, ifd0_off)
    assert nent == 27, f"{path.name}: expected 27 DNG 1.4 tags, got {nent}"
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

    # Validate EVERY required Adobe DNG 1.4 specification tag!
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

    # Verify ColorMatrix1 & ColorMatrix2 are non-singular 3x3 matrices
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
    # Synthetic ARW puts pixel strip at offset 512 (exact length = 512 + w*h*2)
    pix_off = len(data) - w * h * 2
    assert pix_off == 512
    return list(struct.unpack_from(f"<{w * h}H", data, pix_off))


def compute_noise_rms(img: list[int], truth: list[int], w: int, h: int, margin: int = 0) -> dict:
    # Evaluate overall and per-RGGB Bayer channel noise RMS + mean bias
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


def main() -> int:
    ap = argparse.ArgumentParser(description="Independent DNG 1.4 & Empirical SNR Outside Judge")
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
        tags, pixels, fbytes = parse_dng(fpath)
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
        # Verify zero RGGB channel bias/swap across all 4 Bayer channels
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

    report = {
        "judge": "verify_raw_dng_snr.py",
        "image_dims": [w, h],
        "baseline_1f_rms_full": round(base_full["rms_all"], 3),
        "all_passed": True,
        "cases": results,
        "dng_1_4_ifd0_dump": ifd_dump,
    }
    if args.report_out is not None:
        args.report_out.parent.mkdir(parents=True, exist_ok=True)
        args.report_out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print("ALL 4 DNG 1.4 STRUCTURAL & EMPIRICAL SNR GATES PASSED!")
    return 0


if __name__ == "__main__":
    sys.exit(main())
