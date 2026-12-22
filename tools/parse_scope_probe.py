#!/usr/bin/env python3
"""
parse_scope_probe.py — Decoder & GO/NO-GO Readiness Analyzer for Sony ILCE-7CM2 (a7C II Ver. 2.01)
                       100% Read-Only Live Hardware Telemetry Probe (`scope_probe_c2_v1`).

Decodes binary-verified Ver. 2.01 telemetry captured in `/tmp_wbshd/readcheck_result.txt`:
  - cpapp-b.bin VPH UpdateYuv Ch 0 (0x02269860, 0x98 B) & Ch 1 (0x022698f8, 0x98 B)
  - cpapp-b.bin VPH live frame counters (0x01a7e744 Ch 0, 0x01a7e714 Ch 1) across Pass A / Pass B
  - cpapp-b.bin MLUT acquire/owner table (0x01a7e578, 0x80 B) & VFX MLUT state (0x01a6aefc, 0x20 B)
  - libObj.so OffBitmap (W, H, row_pixel_count, format, phys) & pre-swap hook [*(libObj+0x2ec900)+0xc8]
  - appFw.so APPFW_SYSTEM_MODE (*(appFw + 0x07e5d428))

Usage:
  python -B parse_scope_probe.py <readcheck_result.txt> [--json]
  python -B parse_scope_probe.py --selftest
"""

import argparse
import json
import re
import struct
import sys

VPH_CH0_ADDR = 0x02269860
VPH_CH1_ADDR = 0x022698F8
VPH_DESC_LEN = 0x98
VPH_CNT_CH1_ADDR = 0x01A7E714
VPH_CNT_CH0_ADDR = 0x01A7E744
MLUT_TABLE_ADDR = 0x01A7E578
MLUT_TABLE_LEN = 0x80
VFX_MLUT_ADDR = 0x01A6AEFC
VFX_MLUT_LEN = 0x20

LIBOBJ_PRESWAP_OFFSET = 0x159D80

ACQUIRE_TO_IPTYPE = {
    3: (0, "MLUT_0 (0xf4009000)"),
    4: (1, "MLUT_1 (0xf4109000)"),
    5: (2, "MLUT_2 (0xf4209000)"),
    6: (3, "MLUT_3 (0xf4309000)"),
    7: (5, "MLUT_0+1 pair (0xf4509000)"),
    8: (6, "MLUT_2+3 pair (0xf4609000)"),
    9: (4, "MLUT_0..3 all (0xf4409000)"),
}

LIBOBJ_FORMATS = {
    0: "INVALID (0 bpp)",
    1: "ABGR8888 (32 bpp, R@0 G@8 B@16 A@24, native LE [R,G,B,A])",
    2: "ABGR8888_PREMUL (32 bpp, R@0 G@8 B@16 A@24)",
    3: "BGR888 (24 bpp)",
    4: "RGB565 (16 bpp)",
    5: "ARGB8888 (32 bpp, B@0 G@8 R@16 A@24)",
    6: "RGBA5551 (16 bpp)",
    7: "RGBA4444 (16 bpp)",
    8: "A8 (8 bpp alpha)",
    9: "CLUT8 (8 bpp indexed)",
    10: "AL88 (16 bpp)",
}

SYSMODES = {
    1: "Playback",
    2: "Stills",
    3: "Movie",
    4: "USB / Mass Storage",
}


def classify_y_phys(y_phys: int, width: int, height: int, wordlen: int):
    if y_phys == 0:
        return ("NULL", None, False)
    bpp = 4 if wordlen == 1 else 2  # Live silicon proven: 8-bit packed UYVY = 2 B/px, 10-bit = 4 B/px
    min_sz = max(64, width * height * bpp)
    aligned = (y_phys & 0x3F) == 0
    if 0x400000000 <= y_phys and y_phys + min_sz <= 0x500000000:
        return ("LINUX_DRAM", None, aligned)
    if 0x500000000 <= y_phys and y_phys + min_sz <= 0x57E000000:
        return ("CP_DRAM_5G", 0x80000000 + (y_phys - 0x500000000), aligned)
    if 0x800000000 <= y_phys and y_phys + min_sz <= 0x880000000:
        return ("CP_DRAM_8G", y_phys - 0x800000000, aligned)
    return ("OUT_OF_RANGE", None, False)


def decode_vph(raw: bytes) -> dict:
    if len(raw) < VPH_DESC_LEN:
        return {"error": f"short VPH buffer ({len(raw)} < {VPH_DESC_LEN})"}
    y_phys = struct.unpack_from("<Q", raw, 0x00)[0]
    width, height, cx, cy, cw, ch = struct.unpack_from("<6H", raw, 0x08)
    dcd, wordlen, dcd_rate, color_flag = struct.unpack_from("<4I", raw, 0x30)
    aspect, yrange_cs = struct.unpack_from("<2I", raw, 0x4C)
    output_dev = struct.unpack_from("<I", raw, 0x68)[0]
    dx, dy, dw, dh = struct.unpack_from("<4H", raw, 0x6C)
    bank, cp_addr, aligned = classify_y_phys(y_phys, width, height, wordlen)

    valid_dims = (320 <= width <= 1920) and (180 <= height <= 1280)
    valid_bits = wordlen in (0, 1)
    valid_phys = bank in ("LINUX_DRAM", "CP_DRAM_5G", "CP_DRAM_8G") and aligned
    waveform_safe = (dcd == 0) and valid_dims and valid_bits and valid_phys

    return {
        "y_phys": f"0x{y_phys:010x}",
        "y_phys_int": y_phys,
        "bank": bank,
        "cp_addr": f"0x{cp_addr:08x}" if cp_addr is not None else None,
        "aligned_64": aligned,
        "width": width,
        "height": height,
        "crop": [cx, cy, cw, ch],
        "dst": [dx, dy, dw, dh],
        "dcd": dcd,
        "dcd_status": "OFF (uncompressed)" if dcd == 0 else f"ON (compressed, rate={dcd_rate})",
        "wordlen": wordlen,
        "bits": 8 if wordlen == 0 else (10 if wordlen == 1 else -1),
        "dcd_comp_rate": dcd_rate,
        "color_flag": color_flag,
        "aspect": aspect,
        "yrange_cs": yrange_cs,
        "output_dev": output_dev,
        "valid_dims": valid_dims,
        "valid_bits": valid_bits,
        "valid_phys": valid_phys,
        "waveform_safe": waveform_safe,
    }


def decode_mlut(raw_tbl: bytes, raw_vfx: bytes) -> dict:
    slots = []
    if len(raw_tbl) >= 0x20:
        for i in range(4):
            w0, in_use = struct.unpack_from("<2I", raw_tbl, i * 8)
            cfg_words = []
            if len(raw_tbl) >= 0x20 + (i + 1) * 0x18:
                cfg_words = list(struct.unpack_from("<6I", raw_tbl, 0x20 + i * 0x18))
            slots.append({
                "slot": i,
                "mmio_base": f"0x{0xF4009000 + i * 0x100000:08x}",
                "owner_word": f"0x{w0:08x}",
                "in_use": in_use,
                "active": in_use != 0,
                "cfg_hex": [f"0x{x:08x}" for x in cfg_words],
            })
    vfx = {}
    if len(raw_vfx) >= 0x18:
        st, lookname, ei_gain, base_iso, acq_id, extra = struct.unpack_from("<6I", raw_vfx, 0x00)
        iptype, desc = ACQUIRE_TO_IPTYPE.get(acq_id, (None, f"UNKNOWN({acq_id})"))
        vfx = {
            "state": st,
            "lookname": lookname,
            "ei_gain": ei_gain,
            "base_iso": base_iso,
            "acquire_id": acq_id,
            "iptype": iptype,
            "iptype_desc": desc,
            "raw_word5": f"0x{extra:08x}",
        }
    active_slots = [s["slot"] for s in slots if s["active"]]
    idle_slots = [s["slot"] for s in slots if not s["active"]]
    return {
        "slots": slots,
        "active_slots": active_slots,
        "idle_slots": idle_slots,
        "vfx_mlut": vfx,
    }


def parse_probe_text(text: str) -> dict:
    kv = {}
    hex_blobs = {}
    for line in text.splitlines():
        line = line.strip()
        if not line or line.startswith("#") or line.startswith("=="):
            continue
        m_hex = re.match(r"^HEX\s+([A-Za-z0-9_]+)\s+([0-9a-fA-F]+)$", line)
        if m_hex:
            hex_blobs[m_hex.group(1)] = bytes.fromhex(m_hex.group(2))
            continue
        m_kv = re.match(r"^([A-Za-z0-9_]+)=(.+)$", line)
        if m_kv:
            kv[m_kv.group(1)] = m_kv.group(2).strip()

    def get_int(key, default=None):
        v = kv.get(key)
        if v is None:
            return default
        try:
            return int(v, 0)
        except ValueError:
            return default

    # Decode VPH Pass A & Pass B
    vph_a_ch0 = decode_vph(hex_blobs["vph_a_ch0"]) if "vph_a_ch0" in hex_blobs else None
    vph_a_ch1 = decode_vph(hex_blobs["vph_a_ch1"]) if "vph_a_ch1" in hex_blobs else None
    vph_b_ch0 = decode_vph(hex_blobs["vph_b_ch0"]) if "vph_b_ch0" in hex_blobs else None
    vph_b_ch1 = decode_vph(hex_blobs["vph_b_ch1"]) if "vph_b_ch1" in hex_blobs else None

    cnt_a_ch0 = get_int("vph_cnt_a_ch0", 0)
    cnt_b_ch0 = get_int("vph_cnt_b_ch0", 0)
    cnt_a_ch1 = get_int("vph_cnt_a_ch1", 0)
    cnt_b_ch1 = get_int("vph_cnt_b_ch1", 0)
    sleep_ms = get_int("probe_sleep_ms", 80)

    d_ch0 = (cnt_b_ch0 - cnt_a_ch0) & 0xFFFFFFFF
    d_ch1 = (cnt_b_ch1 - cnt_a_ch1) & 0xFFFFFFFF

    # Pick active live VPH channel (prefer one whose counter advanced, else valid_dims)
    active_ch = None
    active_vph = None
    if d_ch0 > 0 and vph_b_ch0 and not vph_b_ch0.get("error"):
        active_ch, active_vph = "ch0 (0x02269860)", vph_b_ch0
    elif d_ch1 > 0 and vph_b_ch1 and not vph_b_ch1.get("error"):
        active_ch, active_vph = "ch1 (0x022698f8)", vph_b_ch1
    elif vph_a_ch0 and vph_a_ch0.get("valid_dims"):
        active_ch, active_vph = "ch0 (0x02269860)", vph_a_ch0
    elif vph_a_ch1 and vph_a_ch1.get("valid_dims"):
        active_ch, active_vph = "ch1 (0x022698f8)", vph_a_ch1

    y_phys_cycled = False
    if vph_a_ch0 and vph_b_ch0 and vph_a_ch0.get("y_phys_int") != vph_b_ch0.get("y_phys_int"):
        y_phys_cycled = True
    if vph_a_ch1 and vph_b_ch1 and vph_a_ch1.get("y_phys_int") != vph_b_ch1.get("y_phys_int"):
        y_phys_cycled = True

    # Sample bytes stats (supports 8-bit packed UYVY [Cb, Y0, Cr, Y1] verified on live silicon)
    sample_info = None
    if "y_sample64" in hex_blobs and len(hex_blobs["y_sample64"]) > 0:
        sb = hex_blobs["y_sample64"]
        evens = sb[0::2]
        odds = sb[1::2]
        c_min = min(evens) if evens else 0
        c_max = max(evens) if evens else 0
        c_mean = round(sum(evens) / len(evens), 2) if evens else 0.0
        y_min = min(odds) if odds else 0
        y_max = max(odds) if odds else 0
        y_mean = round(sum(odds) / len(odds), 2) if odds else 0.0
        is_uyvy = (
            len(sb) >= 4
            and (active_vph is None or active_vph.get("wordlen") == 0)
            and c_min >= 0x40 and c_max <= 0xC0
            and abs(c_mean - 128.0) <= 32.0
            and (len(set(evens)) <= len(set(odds)) or (c_min == 0x80 and c_max == 0x80))
        )
        sample_info = {
            "bytes": len(sb),
            "min": min(sb),
            "max": max(sb),
            "mean": round(sum(sb) / len(sb), 2),
            "unique": len(set(sb)),
            "non_zero": any(b != 0 for b in sb),
            "hex_head16": sb[:16].hex(),
            "is_uyvy_8bit": is_uyvy,
            "pixel_format": "UYVY_8BIT (Cb,Y0,Cr,Y1)" if is_uyvy else "RAW",
            "luma_min": y_min,
            "luma_max": y_max,
            "luma_mean": y_mean,
            "luma_ire_min": round(y_min * 100.0 / 255.0, 1),
            "luma_ire_max": round(y_max * 100.0 / 255.0, 1),
            "chroma_min": c_min,
            "chroma_max": c_max,
            "chroma_mean": c_mean,
        }

    # MLUT decode
    mlut = decode_mlut(hex_blobs.get("mlut_tbl", b""), hex_blobs.get("vfx_mlut", b""))

    # libObj & OffBitmap
    libobj_base = get_int("libObj_base", 0)
    preswap_fn = get_int("libObj_preswap_fn", 0)
    preswap_off = (preswap_fn - libobj_base) if (libobj_base and preswap_fn >= libobj_base) else None
    preswap_match = (preswap_off == LIBOBJ_PRESWAP_OFFSET)

    off_w = get_int("offbmp_w", 0)
    off_h = get_int("offbmp_h", 0)
    off_fmt = get_int("offbmp_fmt", -1)
    off_rowpx = get_int("offbmp_rowpx", 0)
    off_phys = get_int("offbmp_phys", 0)
    off_32bpp = off_fmt in (1, 2, 5)

    sysmode = get_int("appFw_sysmode", -1)

    # GO / NO-GO Readiness Evaluation
    wf_blockers = []
    if sysmode != 3:
        wf_blockers.append(f"camera not in Movie mode (sysmode={sysmode}: {SYSMODES.get(sysmode, 'unknown')}); re-run probe in Movie Live View")
    if not active_vph:
        wf_blockers.append("no valid VPH UpdateYuv descriptor captured")
    else:
        if active_vph["dcd"] != 0:
            wf_blockers.append(f"VPH DCD compression is ON ({active_vph['dcd_status']}) — raw luma read blocked (needs eepicture fallback or DCD disable)")
        if not active_vph["valid_bits"]:
            wf_blockers.append(f"unsupported VPH wordlen={active_vph['wordlen']}")
        if not active_vph["valid_dims"]:
            wf_blockers.append(f"VPH dims {active_vph['width']}x{active_vph['height']} outside 320..1920 x 180..1280")
        if not active_vph["valid_phys"]:
            wf_blockers.append(f"VPH y_phys {active_vph['y_phys']} invalid/unaligned/out-of-range ({active_vph['bank']})")
    if not preswap_match:
        wf_blockers.append(f"libObj pre-swap hook offset mismatch (got {hex(preswap_off) if preswap_off is not None else 'None'}, expected 0x159d80)")
    if not off_32bpp:
        wf_blockers.append(f"OffBitmap format {off_fmt} ({LIBOBJ_FORMATS.get(off_fmt, 'unknown')}) is not 32-bit RGBA/ABGR/ARGB")

    fc_blockers = []
    if not mlut["active_slots"]:
        fc_blockers.append("no active MLUT slot detected in 0x01a7e578 (re-run with Display LUT = ON and OFF to isolate Display-only IPTYPE)")
    if mlut["vfx_mlut"].get("iptype") in (None, 4):
        fc_blockers.append(f"VFX MLUT IPTYPE={mlut['vfx_mlut'].get('iptype')} is not an isolated single Display channel")

    return {
        "probe_complete": kv.get("scope_probe_status") == "OK",
        "sysmode": {"value": sysmode, "name": SYSMODES.get(sysmode, f"Unknown({sysmode})")},
        "libObj": {
            "base": f"0x{libobj_base:016x}",
            "preswap_fn": f"0x{preswap_fn:016x}",
            "preswap_offset": f"0x{preswap_off:x}" if preswap_off is not None else None,
            "preswap_verified": preswap_match,
            "offbitmap": {
                "width": off_w,
                "height": off_h,
                "row_pixel_count": off_rowpx,
                "format_id": off_fmt,
                "format_name": LIBOBJ_FORMATS.get(off_fmt, f"UNKNOWN({off_fmt})"),
                "is_32bpp": off_32bpp,
                "phys": f"0x{off_phys:010x}",
            },
        },
        "vph": {
            "active_channel": active_ch,
            "ch0_pass_a": vph_a_ch0,
            "ch0_pass_b": vph_b_ch0,
            "ch1_pass_a": vph_a_ch1,
            "ch1_pass_b": vph_b_ch1,
            "counter_ch0": {"pass_a": cnt_a_ch0, "pass_b": cnt_b_ch0, "delta": d_ch0,
                            "fps_est": round(d_ch0 * 1000.0 / max(1, sleep_ms), 1)},
            "counter_ch1": {"pass_a": cnt_a_ch1, "pass_b": cnt_b_ch1, "delta": d_ch1,
                            "fps_est": round(d_ch1 * 1000.0 / max(1, sleep_ms), 1)},
            "y_phys_cycled": y_phys_cycled,
            "luma_sample64": sample_info,
        },
        "mlut": mlut,
        "verdict": {
            "waveform_osd_ready": len(wf_blockers) == 0,
            "waveform_blockers": wf_blockers,
            "mlut_false_color_ready": len(fc_blockers) == 0,
            "mlut_blockers": fc_blockers,
        },
    }


def format_report(res: dict) -> str:
    lines = []
    lines.append("=== Sony a7C II (Ver. 2.01) Scope Telemetry Report ===")
    lines.append(f"Probe status : {'OK' if res['probe_complete'] else 'INCOMPLETE'}")
    lines.append(f"System mode  : {res['sysmode']['value']} ({res['sysmode']['name']})")
    lo = res["libObj"]
    ob = lo["offbitmap"]
    lines.append(f"libObj base  : {lo['base']} | pre-swap={lo['preswap_fn']} (off={lo['preswap_offset']}, verified={lo['preswap_verified']})")
    lines.append(f"OffBitmap    : {ob['width']}x{ob['height']} row_px={ob['row_pixel_count']} fmt={ob['format_id']} [{ob['format_name']}] phys={ob['phys']}")

    v = res["vph"]
    lines.append(f"VPH active   : {v['active_channel']} | cycled={v['y_phys_cycled']} | "
                 f"ch0_delta={v['counter_ch0']['delta']} (~{v['counter_ch0']['fps_est']} fps), "
                 f"ch1_delta={v['counter_ch1']['delta']} (~{v['counter_ch1']['fps_est']} fps)")
    for label, d in (("VPH Ch0 (0x02269860)", v["ch0_pass_b"] or v["ch0_pass_a"]),
                     ("VPH Ch1 (0x022698f8)", v["ch1_pass_b"] or v["ch1_pass_a"])):
        if d and not d.get("error"):
            lines.append(f"  {label}: {d['width']}x{d['height']} {d['bits']}-bit DCD={d['dcd_status']} "
                         f"y_phys={d['y_phys']} ({d['bank']}, cp={d['cp_addr']}) dev={d['output_dev']} safe={d['waveform_safe']}")
    if v["luma_sample64"]:
        s = v["luma_sample64"]
        lines.append(
            f"  Sample64     : fmt={s['pixel_format']} raw=[{s['min']}..{s['max']}] mean={s['mean']} unique={s['unique']} head={s['hex_head16']}"
        )
        if s["is_uyvy_8bit"]:
            lines.append(
                f"    UYVY Luma (odd)  : Y=[{s['luma_min']}..{s['luma_max']}] ({s['luma_ire_min']}%..{s['luma_ire_max']}% IRE), mean={s['luma_mean']}"
            )
            lines.append(
                f"    UYVY Chroma(even): Cb/Cr=[{s['chroma_min']}..{s['chroma_max']}], mean={s['chroma_mean']} (neutral=128)"
            )

    m = res["mlut"]
    lines.append(f"MLUT slots   : active={m['active_slots']} idle={m['idle_slots']} | "
                 f"VFX state={m['vfx_mlut'].get('state')} look={m['vfx_mlut'].get('lookname')} "
                 f"acq={m['vfx_mlut'].get('acquire_id')} -> IPTYPE {m['vfx_mlut'].get('iptype')} ({m['vfx_mlut'].get('iptype_desc')})")

    vd = res["verdict"]
    lines.append("")
    lines.append(f"[VERDICT] Live Waveform OSD : {'GO' if vd['waveform_osd_ready'] else 'NO-GO'}")
    for b in vd["waveform_blockers"]:
        lines.append(f"  - BLOCKER: {b}")
    lines.append(f"[VERDICT] Silicon MLUT_FCD  : {'GO' if vd['mlut_false_color_ready'] else 'NO-GO'}")
    for b in vd["mlut_blockers"]:
        lines.append(f"  - BLOCKER: {b}")
    return "\n".join(lines)


def _make_synthetic_vph(y_phys, w, h, dcd, wordlen, out_dev):
    buf = bytearray(VPH_DESC_LEN)
    struct.pack_into("<Q", buf, 0x00, y_phys)
    struct.pack_into("<6H", buf, 0x08, w, h, 0, 0, w, h)
    struct.pack_into("<2I", buf, 0x30, dcd, wordlen)
    struct.pack_into("<I", buf, 0x68, out_dev)
    struct.pack_into("<4H", buf, 0x6C, 0, 0, 960, 640)
    return bytes(buf)


def _make_synthetic_mlut(active_mask=0x2, acq_id=4):
    tbl = bytearray(MLUT_TABLE_LEN)
    for i in range(4):
        if active_mask & (1 << i):
            struct.pack_into("<2I", tbl, i * 8, 1, 1)
    vfx = bytearray(VFX_MLUT_LEN)
    struct.pack_into("<6I", vfx, 0, 2, 7, 800, 800, acq_id, 0)
    return bytes(tbl), bytes(vfx)


def selftest() -> int:
    # Fixture 1: GO — Movie LiveView, Linux DMM 8-bit dcd=0, ABGR8888 OffBitmap, Display MLUT_1
    v0a = _make_synthetic_vph(0x450000000, 640, 480, 0, 0, 2)
    v0b = _make_synthetic_vph(0x450200000, 640, 480, 0, 0, 2)
    v1  = bytes(VPH_DESC_LEN)
    mt, mv = _make_synthetic_mlut(active_mask=0x2, acq_id=4)
    sample = bytes((i * 4) & 0xFF for i in range(64))
    txt1 = "\n".join([
        "== scope_probe_c2_v1 begin",
        "scope_probe_status=OK",
        "appFw_sysmode=3",
        "libObj_base=0x0000007f80000000",
        "libObj_preswap_fn=0x0000007f80159d80",
        "offbmp_w=960",
        "offbmp_h=640",
        "offbmp_rowpx=960",
        "offbmp_fmt=1",
        "offbmp_phys=0x440000000",
        "probe_sleep_ms=80",
        "vph_cnt_a_ch0=100",
        "vph_cnt_b_ch0=105",
        "vph_cnt_a_ch1=0",
        "vph_cnt_b_ch1=0",
        f"HEX vph_a_ch0 {v0a.hex()}",
        f"HEX vph_b_ch0 {v0b.hex()}",
        f"HEX vph_a_ch1 {v1.hex()}",
        f"HEX vph_b_ch1 {v1.hex()}",
        f"HEX mlut_tbl {mt.hex()}",
        f"HEX vfx_mlut {mv.hex()}",
        f"HEX y_sample64 {sample.hex()}",
        "== scope_probe_c2_v1 end",
    ])
    r1 = parse_probe_text(txt1)
    assert r1["probe_complete"] is True
    assert r1["verdict"]["waveform_osd_ready"] is True, r1["verdict"]
    assert r1["verdict"]["mlut_false_color_ready"] is True, r1["verdict"]
    assert r1["vph"]["y_phys_cycled"] is True
    assert r1["vph"]["ch0_pass_b"]["bank"] == "LINUX_DRAM"
    assert r1["libObj"]["offbitmap"]["format_id"] == 1
    assert r1["mlut"]["vfx_mlut"]["iptype"] == 1

    # Fixture 2: GO — CP DRAM 8G 10-bit dcd=0 on Ch 1
    v1a = _make_synthetic_vph(0x812340000, 1024, 576, 0, 1, 1)
    txt2 = txt1.replace(f"HEX vph_a_ch0 {v0a.hex()}", f"HEX vph_a_ch0 {v1.hex()}") \
               .replace(f"HEX vph_b_ch0 {v0b.hex()}", f"HEX vph_b_ch0 {v1.hex()}") \
               .replace(f"HEX vph_a_ch1 {v1.hex()}", f"HEX vph_a_ch1 {v1a.hex()}") \
               .replace(f"HEX vph_b_ch1 {v1.hex()}", f"HEX vph_b_ch1 {v1a.hex()}") \
               .replace("vph_cnt_b_ch0=105", "vph_cnt_b_ch0=100") \
               .replace("vph_cnt_b_ch1=0", "vph_cnt_b_ch1=4")
    r2 = parse_probe_text(txt2)
    assert r2["verdict"]["waveform_osd_ready"] is True
    assert r2["vph"]["ch1_pass_b"]["bank"] == "CP_DRAM_8G"
    assert r2["vph"]["ch1_pass_b"]["cp_addr"] == "0x12340000"
    assert r2["vph"]["ch1_pass_b"]["bits"] == 10

    # Fixture 3: NO-GO — DCD == 1 compressed stream strictly blocks Waveform OSD
    v_dcd = _make_synthetic_vph(0x450000000, 640, 480, 1, 0, 2)
    txt3 = txt1.replace(f"HEX vph_b_ch0 {v0b.hex()}", f"HEX vph_b_ch0 {v_dcd.hex()}")
    r3 = parse_probe_text(txt3)
    assert r3["verdict"]["waveform_osd_ready"] is False
    assert any("DCD compression" in b for b in r3["verdict"]["waveform_blockers"])

    # Fixture 4: NO-GO — Stills mode + wrong pre-swap offset + CLUT8 bitmap
    txt4 = txt1.replace("appFw_sysmode=3", "appFw_sysmode=2") \
               .replace("libObj_preswap_fn=0x0000007f80159d80", "libObj_preswap_fn=0x0000007f80159999") \
               .replace("offbmp_fmt=1", "offbmp_fmt=9")
    r4 = parse_probe_text(txt4)
    assert r4["verdict"]["waveform_osd_ready"] is False
    assert len(r4["verdict"]["waveform_blockers"]) == 3

    # Fixture 5: REAL live-silicon capture (CT6_20261206T034613Z_level31_run_scope_probe_c2_v1)
    txt5 = "\n".join([
        "== scope_probe_c2_v1 begin",
        "probe_mode=READ_ONLY_ZERO_WRITES",
        "appFw_base=0x0000007f62cd6000",
        "libObj_base=0x0000007f92cc9000",
        "libsencore_base=0x0000007f94dbd000",
        "appFw_sysmode=4",
        "libObj_preswap_fn=0x0000007f92e22d80",
        "offbmp_w=640",
        "offbmp_h=480",
        "offbmp_rowpx=640",
        "offbmp_fmt=1",
        "offbmp_phys=0x0438a16100",
        "probe_sleep_ms=80",
        "vph_cnt_a_ch0=2",
        "vph_cnt_b_ch0=2",
        "vph_cnt_a_ch1=0",
        "vph_cnt_b_ch1=0",
        "HEX vph_a_ch0 0000a83d08000000a005380400000000a005380400000000000000000000000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000002000000280000008002e0010000000000000000010000000100000000000000f5a01f00ffffffff0100000000000000",
        "HEX vph_b_ch0 0000a83d08000000a005380400000000a005380400000000000000000000000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000002000000280000008002e0010000000000000000010000000100000000000000f5a01f00ffffffff0100000000000000",
        f"HEX vph_a_ch1 {v1.hex()}",
        f"HEX vph_b_ch1 {v1.hex()}",
        "HEX y_sample64 8026802780288028802780278028802980298028802880298029802a802a802a802b802c802d802c802b802b802c802c80288024802180228029802e80278013",
        "scope_probe_status=OK",
        "== scope_probe_c2_v1 end",
    ])
    r5 = parse_probe_text(txt5)
    assert r5["sysmode"]["value"] == 4 and r5["sysmode"]["name"] == "USB / Mass Storage"
    assert r5["libObj"]["preswap_verified"] is True
    assert r5["libObj"]["offbitmap"]["width"] == 640 and r5["libObj"]["offbitmap"]["height"] == 480
    assert r5["libObj"]["offbitmap"]["format_id"] == 1
    assert r5["vph"]["ch0_pass_a"]["width"] == 1440 and r5["vph"]["ch0_pass_a"]["height"] == 1080
    assert r5["vph"]["ch0_pass_a"]["dcd"] == 0 and r5["vph"]["ch0_pass_a"]["waveform_safe"] is True
    assert r5["vph"]["ch0_pass_a"]["bank"] == "CP_DRAM_8G" and r5["vph"]["ch0_pass_a"]["cp_addr"] == "0x3da80000"
    assert r5["vph"]["luma_sample64"]["is_uyvy_8bit"] is True
    assert r5["vph"]["luma_sample64"]["chroma_min"] == 128 and r5["vph"]["luma_sample64"]["chroma_max"] == 128
    assert r5["vph"]["luma_sample64"]["luma_min"] == 19 and r5["vph"]["luma_sample64"]["luma_max"] == 46
    # Only blocker in USB capture is sysmode=4 (USB mode pauses LiveView)
    assert len(r5["verdict"]["waveform_blockers"]) == 1 and "USB / Mass Storage" in r5["verdict"]["waveform_blockers"][0]

    print("PARSE_SCOPE_PROBE SELFTEST PASSED (5/5 fixtures: Linux DMM 8b GO, CP 8G 10b GO, DCD=1 NO-GO, Stills/Hook/CLUT8 NO-GO, Real CT6 Live Silicon UYVY)")
    print("\n--- Sample Fixture 5 (Real CT6 Silicon) Report ---")
    print(format_report(r5))
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description="Decode a7C II scope_probe_c2_v1 readcheck_result.txt")
    ap.add_argument("input", nargs="?", help="Path to readcheck_result.txt from scope_probe_c2_v1")
    ap.add_argument("--json", action="store_true", help="Print JSON instead of human-readable report")
    ap.add_argument("--selftest", action="store_true", help="Run built-in unit tests on synthetic fixtures")
    args = ap.parse_args()

    if args.selftest:
        return selftest()
    if not args.input:
        ap.error("provide <readcheck_result.txt> or --selftest")
    with open(args.input, "r", encoding="utf-8", errors="replace") as f:
        res = parse_probe_text(f.read())
    if args.json:
        print(json.dumps(res, indent=2))
    else:
        print(format_report(res))
    return 0 if res["probe_complete"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
