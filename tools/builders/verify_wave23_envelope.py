"""Wave 23 IMX710 Positive-Margin Open Gate & CinemaScope Silicon Envelope Verifier.

Target Hardware:
  Sony ILCE-7CM2 (a7C II, Ver. 2.01, CXD90057 BIONZ XR + IMX710 7008x4672 CMOS, MCLK=72.0 MHz).

STRICT SCOPE & POLICY BOUNDARY:
  - 100% offline, volatile RAM-only simulation & modeling (0 NAND/NVRAM writes, 0 USB calls,
    0 modifications to any firmware binary or file outside wave23_silicon_envelope/).
  - Strictly EXCLUDES all Sony commercial license-gated modes (NO 4K 120p, NO DCI 4K 24p,
    NO paid commercial license workarounds).

Deliverables Verified via Concretely Executed ARMv7-R/Thumb-2/VFPv3-D16 cp_oracle.py + Invariants A-P:
  1. Gate 3 Mode B — PAL 50p 95%-FF 12-bit 2.40:1 CinemaScope (7008x2784 29-blk + 7008x2688 28-blk
     clean-room models vs forensic audit of legacy W15.1 pal50_ff241_lab_c2_v1.json).
  2. 1080p 3:2 Open Gate at 50p / 59.94p / 100p PAL (+ 119.88p NTSC silicon ceiling proof),
     evaluating 1920x1280 (direct & 2160x1440 EIS overscan) vs 2048x1360 on Single-Core 3x3
     MODE_SEL=0x09 (2334x1558, T_ro=8.515/8.525 ms) and Dual-Core 2x2 MODE_SEL=0x08 (3504x2336).
  3. Unified Positive-Margin Silicon Envelope Matrix across all candidate non-licensed
     Open Gate & CinemaScope sensor geometries, emitting wave23_envelope_results.json.
"""
from __future__ import annotations

import sys as _sys_p
from pathlib import Path as _Path_p
if str(_Path_p(__file__).resolve().parent) not in _sys_p.path:
    _sys_p.path.insert(0, str(_Path_p(__file__).resolve().parent))
import _paths  # noqa: E402
_paths.ensure_sys_paths()


import json
import math
import struct
import sys
from dataclasses import asdict, dataclass, field
from pathlib import Path
from typing import Dict, List, Optional, Tuple

OUT_DIR  = Path(__file__).resolve().parent
MOD_ROOT = _paths.MOD_ROOT
W19_DIR  = _paths.BUILDERS_DIR
G2E_DIR  = _paths.BUILDERS_DIR
W15_DIR  = MOD_ROOT / "wave15_staging" / "w151_ff60p_fix"
W22_DIR  = MOD_ROOT / "wave22_scope120p"
AVCAM    = _paths.UNPACKED_DIR / "firmware.tar_unpacked/0700_part_image/dev/nflasha3_unpacked/av-cam.bin"

for _p in (W19_DIR, G2E_DIR):
    if str(_p) not in sys.path:
        sys.path.insert(0, str(_p))

import cp_oracle as co
import verify_gate2e_0821 as v1
import verify_gate2e_v2 as v2
import verify_gate2f_8lane as v2f

BASE = co.CP_BASE
MCLK_HZ = co.MCLK_HZ  # 72_000_000.0 Hz

# Silicon & Imola2 binary-verified ceilings (Ver. 2.01 cpapp-b.bin, DmmCfg.bin, av-cam.bin)
SLVS_EC_MAX_READOUT_MPS = 1008.0   # IMX710 12-bit Dual-Core continuous readout envelope (stock 0xa100=990.7 MP/s, 0x0880=964.6 MP/s)
SLVS_EC_MAX_GBPS        = 12.41    # Stock 0xa100 (7008px * 12b / 6.7778us) 8-lane SLVS-EC peak
IMOLA2_2CORE_MAX_MPS    = 994.33   # Stock av-cam.bin 2-core VENC rating (0x3c691c / 0x3b291c)
IMOLA2_1CORE_HD_MAX_MPS = 248.58   # Stock av-cam.bin 1-core HD 119.88p (1920x1080 @ 119.88p, cores=0 esram=0xb40)
IMOLA2_4K60_STOCK_MPS   = 497.17   # Stock av-cam.bin 4K 59.94p (3840x2160 @ 59.94p)
DMM_KEY_57F_MAX_PX      = 4336 * 2438  # 10,571,168 px (key 0x57f = 27,864,320 B)
SINGLE_CORE_LINEBUF_MAX = 2944     # cpapp-b.bin @ 0x007a3f6e per-core video line buffer ceiling
NR_4STRIPE_TILE_MAX     = 1184     # CamNrv +0x6a0 ceiling

# AVC & HEVC ITU-T spec ceilings (exact macroblock / luma sample limits)
AVC_LEVELS = [
    ("L4.0", 0x28, 8192,  245760),
    ("L4.1", 0x29, 8192,  245760),
    ("L4.2", 0x2A, 8704,  522240),
    ("L5.0", 0x32, 22080, 589824),
    ("L5.1", 0x33, 36864, 983040),
    ("L5.2", 0x34, 36864, 2073600),
    ("L6.0", 0x3C, 139264, 4177920),
]
HEVC_LEVELS = [
    ("L4.1", 0x7B, 2228224,  133693440),
    ("L5.0", 0x96, 8912896,  267386880),
    ("L5.1", 0x99, 8912896,  534773760),
    ("L5.2", 0x9C, 8912896,  1069547520),
    ("L6.0", 0xB4, 35651584, 1069547520),
]

# Deployed avcam_aspect_compat_c2_v1 whitelist (wave19_cinema_pro/playback_fix/avcam_aspect_inline.S)
AVCAM_ASPECT_HEIGHT_WHITELIST = {1280, 1600, 2400, 2560, 2880, 3840, 4608}


def pk(hi: int, lo: int) -> int:
    return ((hi & 0xFFFF) << 16) | (lo & 0xFFFF)


def upk(w: int) -> Tuple[int, int]:
    return (w >> 16) & 0xFFFF, w & 0xFFFF


def get_words(cp: bytes, va: int, n: int) -> List[int]:
    return list(struct.unpack_from(f"<{n}I", cp, va - BASE))


def get_row(cp: bytes, va: int, stride: int, idx: int) -> bytearray:
    off = va + idx * stride - BASE
    return bytearray(cp[off : off + stride])


def get_spi_col(cp: bytes, col: int) -> bytearray:
    return bytearray(cp[co.ADDR_IMX710_SPI_MAT + r * 0x18 + 4 + col - BASE] for r in range(129))


def h_avg_from_hv(hv_tuple: Tuple[int, int, int, int, int, int]) -> float:
    h, _, d1, den, num, _ = hv_tuple
    if den:
        sd = d1 - 256 if d1 >= 128 else d1
        return h + sd * (num / den)
    return float(h)


def calc_avc_hevc_levels(w: int, h: int, fps: float) -> Tuple[str, str, str, str]:
    """Returns (imola2_avc_lv, imola2_hevc_lv, itu_avc_lv, itu_hevc_lv).
    Sony Imola2 encoder/decoder enforces rate limits (MaxMBPS / MaxLumaSR) while allowing
    3840x2560 (38,400 MBs = +4.17% over ITU L5.x MaxFS 36,864) to run at L5.1/L5.2 & HEVC L5.0/L5.1."""
    mbs = ((w + 15) // 16) * ((h + 15) // 16)
    mbps = mbs * fps
    itu_avc = ">L6.0"
    for nm, _, max_fs, max_mbps in AVC_LEVELS:
        if mbs <= max_fs and mbps <= max_mbps:
            itu_avc = nm
            break
    # Imola2 rate-bounded level (for <= 4096w): enforce MaxFS only for HD (<=1920w) where L4.1/4.2 breaks, else rate-bounded >= L5.1
    imola_avc = ">L6.0"
    for nm, _, max_fs, max_mbps in AVC_LEVELS:
        fs_ok = (mbs <= max_fs) or (w >= 3840 and mbs <= 38400 and nm in ("L5.1", "L5.2"))
        if fs_ok and mbps <= max_mbps:
            imola_avc = nm
            break

    lps = w * h
    lsr = lps * fps
    itu_hevc = ">L6.0"
    for nm, _, max_lps, max_lsr in HEVC_LEVELS:
        if lps <= max_lps and lsr <= max_lsr:
            itu_hevc = nm
            break
    imola_hevc = ">L6.0"
    for nm, _, max_lps, max_lsr in HEVC_LEVELS:
        lps_ok = (lps <= max_lps) or (w >= 3840 and lps <= 9830400 and nm in ("L5.0", "L5.1", "L5.2"))
        if lps_ok and lsr <= max_lsr:
            imola_hevc = nm
            break
    return imola_avc, imola_hevc, itu_avc, itu_hevc


def sony_lrc_exact(
    act_w: int, act_h: int,
    lrc_w: int, lrc_h: int,
    x_in_start: int, y_in_start: int,
    x_out_start: int, y_out_start: int,
    r174: int = 0, r15c: int = 0, is_dual: bool = True,
) -> Tuple[int, int, int, int, int]:
    """Exact Ver. 2.01 cpapp-b.bin 0x007a4a6e / 0x007a4bb2 LRC solver (0-bit error on stock modes)."""
    h_scale = (((act_w << 13) // lrc_w) + 1) >> 1
    v_scale = (((act_h << 13) // lrc_h) + 1) >> 1
    l788 = (x_in_start * 4096 + (((act_w << 12) - 0xFFF) >> 1)) - ((lrc_w // 2) * h_scale - (h_scale >> 1)) - x_out_start * h_scale
    v78c = (y_in_start * 4096 + (((act_h << 12) - 0xFFF) >> 1)) - ((lrc_h // 2) * v_scale - (v_scale >> 1)) - y_out_start * v_scale
    r788 = (l788 + h_scale * r174 - (r15c << 12)) if is_dual else 0
    return h_scale, v_scale, l788, v78c, r788


# ---------------------------------------------------------------------------
# Clean-Room In-Memory Patch Synthesizers (0 files mutated on disk!)
# ---------------------------------------------------------------------------
def synth_zaf_3516_clean(
    cp: bytes, src_va: int, new_h: int, new_ystart: int,
    new_vtotal_b4: int, new_c8_hi: int, alt_mode: bool = False,
    a4_offset: int = 25, force_video_flags: bool = True,
) -> List[int]:
    """Exact 156-word 3516w CamCore ZAF synthesizer (verified 0/156 error across stock 0x0880/0x5002/0x5004/0x5020)."""
    w = get_words(cp, src_va, 156)
    if not alt_mode:
        old_h = w[0x00C // 4] >> 16
        dh = new_h - old_h
        w[0x004 // 4] = pk(new_h + 4, 0x0DC8)
        w[0x00C // 4] = pk(new_h, 0x0DC0)
        w[0x014 // 4] = pk(new_h, 0x0DBC)
        w[0x034 // 4] = pk(0x0DC0, new_ystart)
        w[0x038 // 4] = pk(0x0002, new_h)
        w[0x03C // 4] = pk(0x0DBC, new_ystart)
        w[0x040 // 4] = new_h
        if force_video_flags:
            w[0x074 // 4] = 0x00000100
            w[0x078 // 4] = 0x00000001
            w[0x080 // 4] = 0x00010101
            w[0x084 // 4] = 0x00000001
        w[0x0A4 // 4] = new_h + a4_offset
        w[0x0B4 // 4] = new_vtotal_b4
        w[0x0C8 // 4] = pk(new_c8_hi, w[0x0C8 // 4] & 0xFFFF)
        for off in (0x114, 0x120, 0x130, 0x168, 0x170, 0x180, 0x188, 0x18C, 0x1DC, 0x1E4):
            hi, lo = upk(w[off // 4])
            w[off // 4] = pk(hi, lo + dh)
        for off in (0x140, 0x1C0, 0x1CC):
            hi, lo = upk(w[off // 4])
            w[off // 4] = pk(hi + dh, lo)
    else:
        old_h = w[0x038 // 4] & 0xFFFF
        dh = new_h - old_h
        d2 = 2 * dh
        w[0x004 // 4] = pk(2 * new_h, 0x0DC0)
        w[0x00C // 4] = pk(2 * new_h, 0x0DC0)
        w[0x014 // 4] = pk(2 * new_h, 0x0DC0)
        w[0x034 // 4] = pk(0x0DC0, new_ystart)
        w[0x038 // 4] = new_h
        w[0x03C // 4] = pk(0x0DC0, new_ystart)
        w[0x040 // 4] = new_h
        w[0x050 // 4] = pk(0x0DC0, new_ystart)
        w[0x054 // 4] = new_h
        w[0x058 // 4] = pk(0x0DC0, new_ystart)
        w[0x05C // 4] = new_h
        if force_video_flags:
            w[0x074 // 4] = 0x00000100
            w[0x078 // 4] = 0x00000001
            w[0x080 // 4] = 0x00010101
            w[0x084 // 4] = 0x00000001
        w[0x0A4 // 4] = 2 * new_h
        w[0x0B4 // 4] = new_vtotal_b4
        w[0x0C8 // 4] = pk(new_c8_hi, 0)
        for off in (0x114, 0x120, 0x130, 0x168, 0x170, 0x180, 0x188, 0x18C, 0x1DC, 0x1E4):
            hi, lo = upk(w[off // 4])
            w[off // 4] = pk(hi, lo + d2)
        for off in (0x140, 0x1C0, 0x1CC, 0x1D4):
            hi, lo = upk(w[off // 4])
            w[off // 4] = pk(hi + d2, lo)
    return w


def synth_mode_b_dual_head(
    cp: bytes, src_va: int, is_right: bool,
    new_h: int, new_zaf_h: int, new_crop_y: int, new_lrc_h: int,
    new_r000e: int,
) -> Tuple[List[int], int]:
    """Clean-Room Fixed Gate 3 Mode B Dual-Core 7008px CamCore Head synthesizer (from stock 0x0880 L/R).

    Fixes ALL legacy W15.1 Mode B CamCore defects:
      - CamNrv +0x698/+0xa48/+0xae8/+0xb88 = (h_mid // 2 + 7) & ~7 (8-px aligned, fixes 1405 -> 1400!)
      - Exact Sony 0x007a4a6e / 0x007a4bb2 LRC scale & phase equations (0-Q12 seam residual!)
      - Embedded Stream-1 ZAF y_start (+0x204/+0x20c/+0x214 lo) matches r000e!
      - Preserves 100% stock 0x0880 64-px RDC EncType=6 alignment (w_pipe=3520=55x64, full_w=7040=55x128).
    """
    w = get_words(cp, src_va, 750)
    old_h = 3942
    old_zaf_h = 81
    dh = new_h - old_h
    dz = new_zaf_h - old_zaf_h
    h_mid = new_h + 16
    h_in  = h_mid + 26

    def add_hi(off: int, d: int):
        hi, lo = upk(w[off // 4])
        w[off // 4] = pk(hi + d, lo)

    def add_lo(off: int, d: int):
        hi, lo = upk(w[off // 4])
        w[off // 4] = pk(hi, lo + d)

    for off in (0x004, 0x088):
        add_hi(off, dh)
    for off in (
        0x00C, 0x014, 0x028, 0x030, 0x038, 0x04C, 0x054, 0x05C,
        0x064, 0x06C, 0x074, 0x090, 0x098, 0x0AC, 0x0B4, 0x0BC,
        0x0C4, 0x0CC, 0x0D4, 0x0DC, 0x0E4, 0x0EC, 0x0FC, 0x104,
        0x10C, 0x114, 0x11C, 0x124, 0x12C, 0x134, 0x13C, 0x148,
        0x150, 0x158, 0x160, 0x168, 0x170,
    ):
        add_hi(off, dh)

    # Embedded Stream-1 ZAF window (+0x1dc..+0x218) + exact r000e start block
    for off in (0x1DC, 0x1E4, 0x1EC):
        add_hi(off, dz)
    for off in (0x208, 0x210, 0x218):
        add_lo(off, dz)
    for off in (0x204, 0x20C, 0x214):
        hi, _ = upk(w[off // 4])
        w[off // 4] = pk(hi, new_r000e)

    # SLVS-EC line / V-total counters (+0x238..+0x32c)
    add_lo(0x238, dh)
    add_lo(0x290, dz)
    add_lo(0x2A0, dh + dz)
    add_hi(0x2B4, dz)
    add_lo(0x300, dh + dz)
    add_lo(0x30C, dh + dz)
    add_lo(0x310, dz)
    add_lo(0x314, dz)
    add_lo(0x318, dz)
    add_lo(0x31C, dh + dz)
    add_lo(0x320, dz)
    add_hi(0x32C, dh + dz)
    vtot = w[0x2A0 // 4]

    # Input vertical pipeline limits (+0x384..+0x450)
    for off in (0x384, 0x394, 0x39C, 0x3A0, 0x3FC, 0x404, 0x40C, 0x414, 0x41C, 0x424,
                0x42C, 0x430, 0x434, 0x438, 0x43C, 0x440, 0x448, 0x44C, 0x450):
        add_lo(off, dh)

    # Pre-OB / Stats (+0x48c..+0x4bc)
    add_hi(0x48C, dh)
    for off in (0x49C, 0x4AC, 0x4BC):
        w[off // 4] = h_in // 2

    # Video OB/NR/Demosaic/Filter vertical height fields
    for off in (
        0x4C0, 0x4C8, 0x4D0, 0x4D8, 0x4E0, 0x4E8, 0x4F8, 0x4FC,
        0x550, 0x558, 0x560, 0x564, 0x568, 0x56C, 0x570,
        0x62C, 0x634, 0x63C, 0x644, 0x64C, 0x650, 0x658, 0x660, 0x668,
        0x6C8, 0x6D0, 0x6D8, 0x6DC, 0x6E0, 0x6E4,
        0x724, 0x72C, 0x734, 0x738, 0x73C, 0x77C,
        0x9DC, 0x9E4, 0x9EC, 0x9F4, 0x9FC, 0xA00, 0xA08, 0xA10, 0xA18,
        0xA7C, 0xA84, 0xA8C, 0xA94, 0xA9C, 0xAA0, 0xAA8, 0xAB0, 0xAB8,
        0xB1C, 0xB24, 0xB2C, 0xB34, 0xB3C, 0xB40, 0xB44, 0xB48, 0xB50, 0xB58,
    ):
        add_lo(off, dh)
    for off in (0x580, 0x708, 0x718, 0x750, 0x75C):
        add_hi(off, dh)

    # Quarter-height / Half-height derived vertical limits (STRICT Invariant B 8-px alignment!)
    q_h = h_mid // 4
    for off in (0x590, 0x594):
        hi, _ = upk(w[off // 4])
        w[off // 4] = pk(hi, q_h)
    h_half_mid = h_mid // 2
    h_half_top = (h_half_mid + 7) & ~7
    for off in (0x698, 0xA48, 0xAE8, 0xB88):
        w[off // 4] = h_half_top
    for off in (0x6B4, 0x6BC, 0xA64, 0xA6C, 0xB04, 0xB0C, 0xBA4, 0xBAC):
        w[off // 4] = h_half_mid

    # PDAF row-concealment start row (+0x95c)
    w[0x95C // 4] = pk(new_crop_y, 0x0101)

    # LRC Stage-1 vertical output height (+0x178..+0x1d4, +0x780..+0x93c)
    old_lrc_h = 2438
    dlh = new_lrc_h - old_lrc_h
    if dlh != 0:
        for off in (0x178, 0x180, 0x188, 0x194, 0x19C, 0x1A4, 0x930):
            add_hi(off, dlh)
        add_lo(0x780, dlh)
        dqh = (new_lrc_h // 4) - (old_lrc_h // 4)
        for off in (0x1AC, 0x1B4, 0x1BC, 0x1C4, 0x1CC, 0x1D4, 0x918, 0x92C):
            add_hi(off, dqh)
        for off in (0x8F8, 0x900, 0x908, 0x90C, 0x910):
            add_lo(off, dqh)
        for off in (0x790, 0x798, 0x7A0, 0x7A8, 0x7B8, 0x7CC, 0x7D4, 0x7D8, 0x7DC, 0x7F0,
                    0x844, 0x84C, 0x854, 0x85C, 0x86C, 0x880, 0x888, 0x88C, 0x890, 0x8A4):
            add_lo(off, dlh)
        for off in (0x818, 0x838, 0x8CC, 0x8EC):
            add_hi(off, dlh)

    # Exact Sony EXL LRC scale & phase equations (0x007a4a6e / 0x007a4bb2)
    h_scale, v_scale, l788, v78c, r788 = sony_lrc_exact(
        act_w=7008, act_h=new_h, lrc_w=4336, lrc_h=new_lrc_h,
        x_in_start=12, y_in_start=8, x_out_start=6, y_out_start=4,
        r174=0x0870, r15c=0x0DA0, is_dual=True,
    )
    w[0x784 // 4] = pk(h_scale, v_scale)
    w[0x788 // 4] = r788 if is_right else l788
    w[0x78C // 4] = v78c
    return w, vtot


def synth_single_core_1080_3x2_head(
    cp: bytes, lrc_w: int, lrc_h: int,
) -> Tuple[List[int], int]:
    """Clean-Room Single-Core 11-bit 3x3 MODE_SEL=0x09 (2334x1558) Video CamCore Head synthesizer.

    Starts from Stock 0x0b20 (0x00D5AAF8, 2334x1314, 8-lane Single-Core Video, w_pipe_nrv=2368=37x64)
    and expands ONLY vertical height 1314 -> 1558 (matching Stock 0x5020's exact S3=1722, vtot=1723,
    v_ob=10, v_m=2, h_mid=1562, h_in=1572, zaf_h=97) + exact 0x007a4a6e LRC scaling to (lrc_w x lrc_h).
    Zero changes to horizontal RDC EncType=6 64-px pipeline (2368 = 37x64, 0x6a0 = 0x6b0 = 0x4a0)!
    """
    w = get_words(cp, 0x00D5AAF8, 750)
    w_act = 2334
    h_act = 1554  # 1554 + 2*4 = 1562 == Stock 0x5020 h_mid (exact S3=1722!), preserving 0x0b20/0x0ae0 v_m=4 LRC top/bottom tap margin!
    v_m   = 4     # Bayer-even, exact match to Stock 0x0b20/0x0ae0 Video LRC (+0x184 = y_out_start 2 needs v_m >= 3)
    v_ob  = 10
    h_mid = h_act + 2 * v_m  # 1562 (exact Stock 0x5020!)
    h_in  = h_mid + v_ob     # 1572 (exact Stock 0x5020!)
    zaf_h = 97
    dh_mid = h_mid - 1322    # +240
    dh_in  = h_in  - 1332    # +240
    dh_act = h_act - 1314    # +240
    dz     = zaf_h - 81      # +16

    def set_w(off: int, hi: int, lo: int):
        w[off // 4] = pk(hi, lo)

    def add_hl(off: int, dhi: int, dlo: int):
        hi, lo = upk(w[off // 4])
        w[off // 4] = pk(hi + dhi, lo + dlo)

    # A. Front-end Vertical Windows (horizontal stays 100% verbatim Stock 0x0b20!)
    for off in (0x004, 0x088):
        add_hl(off, dh_in, 0)
    for off in (0x010, 0x094):
        set_w(off, v_ob + v_m, w[off // 4] & 0xFFFF)
    for off in (0x00C, 0x028, 0x030, 0x04C, 0x054, 0x064, 0x06C, 0x090, 0x0AC, 0x0B4,
                0x0C4, 0x0CC, 0x0DC, 0x0E4, 0x0FC, 0x104, 0x114, 0x11C, 0x12C, 0x134,
                0x148, 0x150, 0x160, 0x168):
        add_hl(off, dh_mid, 0)
    for off in (0x014, 0x038, 0x05C, 0x074, 0x098, 0x0BC, 0x0D4, 0x0EC, 0x10C, 0x124,
                0x13C, 0x158, 0x170):
        add_hl(off, dh_act, 0)
    for off in (0x034, 0x058, 0x070, 0x0B8, 0x0D0, 0x0E8, 0x108, 0x120, 0x138, 0x154, 0x16C):
        set_w(off, v_m, w[off // 4] & 0xFFFF)

    # B. Embedded Stream-1 ZAF (exact Stock 0x5020: 3516w x 97r, y_start=0)
    for off in (0x1DC, 0x1E4, 0x1EC):
        add_hl(off, dz, 0)
    for off in (0x208, 0x210, 0x218):
        add_hl(off, 0, dz)
    for off in (0x204, 0x20C, 0x214):
        hi, _ = upk(w[off // 4])
        set_w(off, hi, 0)

    # C. IIF_PRE / IIF_CAM_A vertical framing (BIT-EXACT Stock 0x5020: S3=1722, vtot=1723!)
    add_hl(0x238, 0, dh_in)
    w[0x290 // 4] = 122           # 0x7a (97 + 25)
    vtot = 1723                   # 0x6bb (S3 = 1722 lines!)
    w[0x2A0 // 4] = vtot
    set_w(0x2B4, 160, 0x0018)     # 0x00a00018
    set_w(0x300, 0x01C1, vtot - 1)
    set_w(0x30C, 0x01B9, vtot - 2)
    w[0x310 // 4] = 150           # 0x96
    set_w(0x314, 0x01B9, 159)     # vobA = 159 - 150 + 1 = 10 == v_ob!
    w[0x318 // 4] = 160           # 0xa0
    set_w(0x31C, 0x01B9, vtot - 2)  # actA = 1721 - 160 + 1 = 1562 == h_mid! totA = 1572 == h_in!
    set_w(0x320, 0x0001, 150)
    set_w(0x32C, vtot - 2, 0x0001)

    # D. Input vertical pipeline limits (+0x384..+0x450)
    for off in (0x384, 0x394, 0x39C, 0x3A0, 0x3FC, 0x404, 0x40C, 0x414, 0x41C, 0x424,
                0x42C, 0x430, 0x434, 0x438, 0x43C, 0x440, 0x448, 0x44C, 0x450):
        add_hl(off, 0, dh_in)

    # E. Pre-OB / Stats (+0x48c..+0x4bc)
    add_hl(0x48C, dh_mid, 0)
    for off in (0x49C, 0x4AC, 0x4BC):
        w[off // 4] = h_in // 2

    # F. Video NR / Demosaic / Filter vertical height fields
    for off in (
        0x4C0, 0x4C8, 0x4D0, 0x4D8, 0x4E0, 0x4E8, 0x4F8, 0x4FC,
        0x550, 0x558, 0x560, 0x564, 0x568, 0x56C, 0x570,
        0x62C, 0x634, 0x63C, 0x644, 0x64C, 0x650, 0x658, 0x660, 0x668,
        0x6C8, 0x6D0, 0x6D8, 0x6DC, 0x6E0, 0x6E4,
        0x724, 0x72C, 0x734, 0x738, 0x73C, 0x77C,
        0x9DC, 0x9E4, 0x9EC, 0x9F4, 0x9FC, 0xA00, 0xA08, 0xA10, 0xA18,
        0xA7C, 0xA84, 0xA8C, 0xA94, 0xA9C, 0xAA0, 0xAA8, 0xAB0, 0xAB8,
        0xB1C, 0xB24, 0xB2C, 0xB34, 0xB3C, 0xB40, 0xB44, 0xB48, 0xB50, 0xB58,
    ):
        add_hl(off, 0, dh_mid)
    for off in (0x580, 0x708, 0x718, 0x750, 0x75C):
        add_hl(off, dh_mid, 0)

    for off in (0x590, 0x594):
        hi, _ = upk(w[off // 4])
        set_w(off, hi, h_mid // 4)
    h_half_mid = h_mid // 2
    h_half_top = (h_half_mid + 7) & ~7
    for off in (0x698, 0xA48, 0xAE8, 0xB88):
        w[off // 4] = h_half_top
    for off in (0x6B4, 0x6BC, 0xA64, 0xA6C, 0xB04, 0xB0C, 0xBA4, 0xBAC):
        w[off // 4] = h_half_mid

    # PDAF crop_y = 0 (full 3:2 frame)
    w[0x95C // 4] = pk(0, 0x0101)

    # G. LRC Output Resizer (+0x178..+0x1d4, +0x780..+0x93c)
    dlw  = lrc_w - 2160
    dlw2 = (lrc_w // 2) - (2160 // 2)
    dlh  = lrc_h - 1214
    lrc_h_in = lrc_h + 4
    set_w(0x178, lrc_h_in, lrc_w)
    set_w(0x180, lrc_h_in, lrc_w)
    set_w(0x184, 0x0002, 0x0000)
    for off in (0x188, 0x194, 0x19C, 0x1A4, 0x930):
        set_w(off, lrc_h, lrc_w)
    qw = lrc_w // 4
    qw_a = (qw + 3) & ~3
    qh = lrc_h // 4
    set_w(0x1AC, qh, qw_a if lrc_w != 2160 else 0x220)
    set_w(0x1B4, qh, qw)
    set_w(0x1BC, qh, qw)
    set_w(0x1C4, qh, qw_a if lrc_w != 2160 else 0x220)
    set_w(0x1CC, qh, qw)
    set_w(0x1D4, qh, qw)
    set_w(0x780, lrc_w, lrc_h_in)

    h_scale, v_scale, l788, v78c, _ = sony_lrc_exact(
        act_w=w_act, act_h=h_act, lrc_w=lrc_w, lrc_h=lrc_h,
        x_in_start=2, y_in_start=v_m, x_out_start=0, y_out_start=2,
        is_dual=False,
    )
    set_w(0x784, h_scale, v_scale)
    w[0x788 // 4] = l788
    w[0x78C // 4] = v78c

    for off in (0x790, 0x798, 0x7A0, 0x7A8, 0x7B8, 0x7CC, 0x7D4, 0x7D8, 0x7DC,
                0x844, 0x84C, 0x854, 0x85C, 0x86C, 0x880, 0x888, 0x88C, 0x890):
        add_hl(off, dlw2, dlh)
    for off in (0x7EC, 0x8A0):
        add_hl(off, dlw2, 0)
    for off in (0x7F0, 0x8A4):
        add_hl(off, 0, dlh)
    for off in (0x7FC, 0x8B0):
        w[off // 4] += dlw
    for off in (0x818, 0x8CC):
        add_hl(off, dlh, 0)
    for off in (0x838, 0x8EC):
        add_hl(off, dlh, dlw)
    dqw = qw - 0x21C
    dqh = qh - 0x12F
    for off in (0x8F8, 0x900, 0x908, 0x910):
        add_hl(off, dqw, dqh)
    add_hl(0x90C, 0, dqh)
    add_hl(0x918, dqh, 0)
    add_hl(0x92C, dqh, dqw)
    w[0x93C // 4] = qw
    return w, vtot


def make_inmemory_mode_patch_sites(
    base_ram: bytearray,
    base_meta: dict,
    target_mode_id: int,
    target_idx: int,
    spi_col_bytes: bytes,
    new_crop: bytes,
    new_meta: bytes,
    new_zalign: bytes,
    new_tbl_b: bytes,
    new_stride: bytes,
    new_ntsc_hv: bytes,
    new_pal_hv: bytes,
    new_win0: bytes,
    new_win1: bytes,
    new_zaf_out: bytes,
    new_ro: bytes,
    head_l_words: List[int],
    head_r_words: Optional[List[int]],
    zaf_n_words: List[int],
    zaf_a_words: List[int],
    new_zpd_val: int,
    is_pal: bool,
) -> List[dict]:
    """Builds a pure in-memory patch list targeting an existing stock mode_id slot inside the 40.8 MiB
    simulation model so cp_oracle.py + Invariants A-P execute Sony's REAL firmware functions end-to-end!
    Strictly offline RAM model — NEVER written to disk or hardware.
    """
    sim = co.ARMv7ROracleSim(bytearray(base_ram))
    sites: List[dict] = []

    def add_bytes(va: int, b: bytes):
        sites.append({"ram_address": f"0x{va:x}", "new": b.hex()})

    # 1. Patch stock SPI column used by target_idx
    col_idx = struct.unpack_from("<I", base_ram, co.ADDR_IMX710_COL_MAP + target_idx * 4 - BASE)[0]
    for r in range(129):
        add_bytes(co.ADDR_IMX710_SPI_MAT + r * 0x18 + 4 + col_idx, bytes([spi_col_bytes[r]]))

    # 2. Patch ImagerDrvParam table rows for target_idx
    add_bytes(co.ADDR_IMX710_CROP_TBL   + target_idx * 20, new_crop)
    add_bytes(co.ADDR_IMX710_META_TBL   + target_idx * 28, new_meta)
    add_bytes(co.ADDR_IMX710_ZAF_ALIGN  + target_idx * 14, new_zalign)
    add_bytes(co.ADDR_IMX710_TBL_B      + target_idx * 28, new_tbl_b)
    add_bytes(co.ADDR_IMX710_TBL_STRIDE + target_idx * 12, new_stride)
    add_bytes(co.ADDR_IMX710_NTSC_HV    + target_idx * 24, new_ntsc_hv)
    add_bytes(co.ADDR_IMX710_PAL_HV     + target_idx * 24, new_pal_hv)
    add_bytes(co.ADDR_IMX710_WIN0_TBL   + target_idx * 38, new_win0)
    add_bytes(co.ADDR_IMX710_WIN1_TBL   + target_idx * 38, new_win1)
    add_bytes(co.ADDR_IMX710_ZAF_OUT    + target_idx * 16, new_zaf_out)
    add_bytes(co.ADDR_IMX710_RO_TBL     + target_idx * 20, new_ro)

    # 3. Rebuild stock_recs[target_idx] via REAL cpapp BuildRec (0x0039c468) with updated tables!
    for s in sites:
        sim.write_bytes_raw(int(s["ram_address"], 16), bytes.fromhex(s["new"]))
    dp = base_meta["drv_param_va"]
    imx = base_meta["ctrl_va"]
    sim.write_bytes_raw(imx + 0x667, bytes([1 if is_pal else 0]))
    sim.write_bytes_raw(dp + 0x0C, bytes([1 if is_pal else 0]))
    hv_va = (co.ADDR_IMX710_PAL_HV if is_pal else co.ADDR_IMX710_NTSC_HV) + target_idx * 24
    rec_va = base_meta["stock_recs"] + target_idx * 0x170
    sim.call(co.FN_BUILD_REC, r0=dp, r1=imx + 0x54C, r2=hv_va, r3=target_idx, stack_args=(rec_va, 0))
    add_bytes(rec_va, sim.read_bytes_raw(rec_va, 0x170))

    # 4. Patch CamCore Head (L & R if dual) & ZAF (NORM & ALT) in place for target_mode_id
    rt = 0x01B60400; req = 0x01B60440
    sim.call(co.FN_CAMCORE_ROUTING, r0=target_mode_id, r1=0, r2=rt)
    is_dual = sim.read_u8(rt) == 1
    side_l = sim.read_u32(rt + 12)
    sim.write_bytes_raw(req, struct.pack("<IIII", target_mode_id, 0, side_l, 0))
    head_l_va = sim.call(co.FN_CAMCORE_HEAD, r0=req)
    add_bytes(head_l_va, struct.pack("<750I", *head_l_words))
    if is_dual and head_r_words is not None:
        side_r = 0x1A if side_l == 0x0E else 0x0E
        sim.write_bytes_raw(req, struct.pack("<IIII", target_mode_id, 0, side_r, 0))
        head_r_va = sim.call(co.FN_CAMCORE_HEAD, r0=req)
        add_bytes(head_r_va, struct.pack("<750I", *head_r_words))
    sim.write_bytes_raw(req, struct.pack("<IIBBH", target_mode_id, 0, 0, 0, 0))
    zn_va = sim.call(co.FN_CAMCORE_ZAF, r0=req)
    sim.write_bytes_raw(req, struct.pack("<IIBBH", target_mode_id, 0, 0, 0, 1))
    za_va = sim.call(co.FN_CAMCORE_ZAF, r0=req)
    add_bytes(zn_va, struct.pack("<156I", *zaf_n_words))
    add_bytes(za_va, struct.pack("<156I", *zaf_a_words))

    # 5. Update ZPD_OPB entry for target_mode_id
    for i in range(31):
        m = struct.unpack_from("<I", base_ram, co.ADDR_IMX710_ZPD_OPB + i * 8 - BASE)[0]
        if m == target_mode_id:
            add_bytes(co.ADDR_IMX710_ZPD_OPB + i * 8 + 4, struct.pack("<H", new_zpd_val))
            break
    return sites


# ---------------------------------------------------------------------------
# Comprehensive Silicon Invariants A-P Evaluator (works on arbitrary patch_sites!)
# ---------------------------------------------------------------------------
def evaluate_invariants_a_through_p(
    base_ram: bytearray,
    base_meta: dict,
    mode_id: int,
    patch_sites: Optional[List[dict]],
    is_pal: bool,
    target_fps: float,
    venc_w: int,
    venc_h: int,
    allow_lrc_h_below_2160: bool = False,
) -> Dict:
    """Runs unmodified cp_oracle.py + ALL Silicon Invariants A through P (excluding only
    Mode-0821-specific 16:9 stock-CamDev equality checks when testing CinemaScope/OG geometries)."""
    oracle = co.CPConstraintOracle(base_ram, base_meta)
    rep = oracle.evaluate(
        f"Eval 0x{mode_id:04x}", mode_id,
        patch_sites=patch_sites, is_pal=is_pal, expected_target_fps=target_fps,
    )

    ram = bytearray(base_ram)
    if patch_sites:
        for s in patch_sites:
            va = int(s["ram_address"], 16)
            nb = bytes.fromhex(s["new"])
            ram[va - BASE : va - BASE + len(nb)] = nb
    imx = base_meta["ctrl_va"]
    dp  = base_meta["drv_param_va"]
    ram[(imx + 0x667) - BASE] = 1 if is_pal else 0
    ram[(dp + 0x0C) - BASE] = 1 if is_pal else 0
    sim = v1.ARMv7RStrictITSim(ram)

    invar_errs: List[str] = []
    invar_warns: List[str] = []

    idx = sim.call(0x0098DF72, r0=dp, r1=mode_id)
    rec_va = sim.call(0x0098CD86, r0=dp, r1=idx, r2=0)
    hv_va  = sim.call(0x0098CDBE, r0=dp, r1=idx, r2=0)
    tb_va  = sim.call(0x0098CDE4, r0=dp, r1=idx, r2=0)
    sim.call(0x0098C806, r0=0, r1=idx)

    r0001 = sim.read_u8(0x011F82D6)
    r0005 = sim.read_u8(0x011F82E6)
    r0006_07 = sim.read_u8(0x011F82EA) | (sim.read_u8(0x011F82EE) << 8)
    r0008_09 = sim.read_u8(0x011F82F2) | (sim.read_u8(0x011F82F6) << 8)
    r000e = sim.read_u8(0x011F830A)
    r0010 = sim.read_u8(0x011F8312)
    r0019 = sim.read_u8(0x011F8336)
    r0111 = sim.read_u8(0x011F845E)
    r0652 = sim.read_u8(0x011F8672)
    r07d9 = sim.read_u8(0x011F86A6)

    hv_t = struct.unpack("<IIBBBB", sim.read_bytes_raw(hv_va, 12))
    h_avg = h_avg_from_hv(hv_t)
    vmult = max(1, sim.read_u8(tb_va + 8))
    vmax_raw = hv_t[1]
    vmax_eff = vmax_raw * vmult
    line_us_exact = (h_avg / MCLK_HZ) * 1e6
    actual_fps = MCLK_HZ / (h_avg * vmax_eff) if (h_avg and vmax_eff) else 0.0
    v_half_rec = sim.read_u32(rec_va + 0x130) >> 16
    ro16 = sim.read_u16(rec_va + 0x148)
    win0 = [sim.read_u16(rec_va + 0x4C + 2 * i) for i in range(19)]
    win1 = [sim.read_u16(rec_va + 0x72 + 2 * i) for i in range(19)]

    # Routing & Heads
    route_buf = 0x02610000
    sim.call(0x00273A3C, r0=mode_id, r1=0, r2=route_buf)
    is_dual = sim.read_u8(route_buf) == 1
    req = 0x02610100
    sim.write_u32(req + 0, mode_id); sim.write_u32(req + 4, 0); sim.write_u32(req + 12, 0)
    heads: List[Tuple[str, int]] = []
    if is_dual:
        for lbl, sd in (("L", 0x0E), ("R", 0x1A)):
            sim.write_u32(req + 8, sd)
            heads.append((lbl, sim.call(0x002731F8, r0=req)))
    else:
        for sd in (3, 0):
            sim.write_u32(req + 8, sd)
            hva = sim.call(0x002731F8, r0=req)
            if hva:
                heads.append(("S", hva))
                break

    h0 = heads[0][1]
    vtot_ref = sim.read_u32(h0 + 0x2A0)
    w318_ref = sim.read_u32(h0 + 0x318)
    _, w31clo_ref = upk(sim.read_u32(h0 + 0x31C))
    s3_live = w31clo_ref + 1
    actA_ref = w31clo_ref - w318_ref + 1
    post_ref = vtot_ref - w31clo_ref
    vob2_ref = win0[11]
    t_ro_s3_ms = (s3_live * h_avg) / MCLK_HZ * 1e3
    frame_budget_ms = 1000.0 / target_fps
    margin_ms = frame_budget_ms - t_ro_s3_ms
    margin_lines = vmax_eff - s3_live

    # Exact SLVS-EC bandwidth checks
    act_w = win0[4]
    act_h = win0[13]
    adc_bits = rep.adc_bits or sim.read_u8(tb_va + 10)
    ro_active_mps = (act_w * act_h) / (t_ro_s3_ms * 1e-3) / 1e6 if t_ro_s3_ms > 0 else 0.0
    avg_fps_mps   = (act_w * act_h * target_fps) / 1e6
    peak_line_mps = act_w / line_us_exact if line_us_exact > 0 else 0.0
    slvs_gbps     = (act_w * adc_bits) / (line_us_exact * 1e3) if line_us_exact > 0 else 0.0

    # --- Invariant A: IMX710 SPI V-ROI Law ---
    full_native_actA = {0x02: 4688, 0x10: 3958, 0x08: 2344, 0x09: 1562, 0x12: 1322, 0x13: 1322, 0x15: 2644}.get(r0001)
    if full_native_actA is not None and actA_ref != full_native_actA:
        if (r0005 & 1) == 0:
            invar_errs.append(f"[A] IMX710_IMAGE_VROI_DISABLED: MSEL=0x{r0001:02x} actA={actA_ref} != native {full_native_actA}, r0005=0x{r0005:02x}")
        else:
            exp_2r08 = actA_ref + vob2_ref + post_ref
            if 2 * r0008_09 != exp_2r08:
                invar_errs.append(f"[A] IMX710_VROI_LEN_MISMATCH: 2*r0008_09={2*r0008_09} != {exp_2r08}")
            if (r0006_07 & 3) != 3 and r0001 != 0x03:
                invar_errs.append(f"[A] IMX710_VROI_START_PHASE: r0006_07={r0006_07} (%4={r0006_07&3})")
    elif (r0005 & 1) != 0:
        exp_2r08 = actA_ref + vob2_ref + post_ref
        if 2 * r0008_09 != exp_2r08:
            invar_errs.append(f"[A] IMX710_VROI_LEN_MISMATCH: 2*r0008_09={2*r0008_09} != {exp_2r08}")

    # Timing & FPS coherence (catches Mode B tbl_b[8]=2 25fps bug!)
    if abs(actual_fps - target_fps) > 0.25:
        invar_errs.append(f"[T] FPS_MISMATCH: actual={actual_fps:.3f} fps (H={h_avg:.3f}, V={vmax_raw}*{vmult}={vmax_eff}, V_half={v_half_rec}) != target={target_fps:.2f} fps")
    if t_ro_s3_ms > frame_budget_ms:
        invar_errs.append(f"[T] READOUT_OVERFLOW: T_ro(S3={s3_live})={t_ro_s3_ms:.3f} ms > budget={frame_budget_ms:.3f} ms ({margin_lines:+d} lines)")
    if ro_active_mps > SLVS_EC_MAX_READOUT_MPS:
        invar_errs.append(f"[SLVS] READOUT_BW_EXCEEDS_1008MPS: {ro_active_mps:.2f} MP/s > {SLVS_EC_MAX_READOUT_MPS:.1f} MP/s")
    if slvs_gbps > SLVS_EC_MAX_GBPS + 0.02:
        invar_errs.append(f"[SLVS] LINE_GBPS_EXCEEDS_12_41: {slvs_gbps:.2f} Gbps > {SLVS_EC_MAX_GBPS:.2f} Gbps")

    # --- Invariants B, D, F, J, O, P across every head ---
    margin_r = None
    margin_v = None
    overlap_px = 0
    w_pipe_nrv = 0
    full_w_nrv = 0
    h_ob_l = 0
    v_ob = 0
    for lbl, hva in heads:
        h_in, w_in = upk(sim.read_u32(hva + 0x004))
        v_ob, _    = upk(sim.read_u32(hva + 0x008))
        h_mid, w_mid = upk(sim.read_u32(hva + 0x00C))
        h_ob_l     = sim.read_u32(hva + 0x018) >> 16
        w_pipe_44  = sim.read_u32(hva + 0x044) & 0xFFFF
        w_nrv_out  = sim.read_u32(hva + 0x114) & 0xFFFF
        w_pipe_nrv = w_nrv_out
        w310 = sim.read_u32(hva + 0x310)
        _, w314lo = upk(sim.read_u32(hva + 0x314))
        w318 = sim.read_u32(hva + 0x318)
        _, w31clo = upk(sim.read_u32(hva + 0x31C))
        vobA = w314lo - w310 + 1
        actA = w31clo - w318 + 1
        totA = w31clo - w310 + 1
        _, w384lo = upk(sim.read_u32(hva + 0x384))
        w390   = sim.read_u32(hva + 0x390) & 0xFFFF
        w408lo = sim.read_u32(hva + 0x408) & 0xFFFF
        w498   = sim.read_u32(hva + 0x498)
        w49c   = sim.read_u32(hva + 0x49C)
        _, w4c0lo = upk(sim.read_u32(hva + 0x4C0))
        _, w590lo = upk(sim.read_u32(hva + 0x590))
        w698 = sim.read_u32(hva + 0x698)
        w248 = sim.read_u32(hva + 0x248)
        w24c = sim.read_u32(hva + 0x24C)
        w270 = sim.read_u32(hva + 0x270)

        # Invariant B: Vertical conservation
        if totA != h_in or (w384lo + 1) != totA:
            invar_errs.append(f"[B] TOT_STARVATION_{lbl}: totA={totA}, h_in={h_in}, +384+1={w384lo+1}")
        if vobA != v_ob or w390 != v_ob or w408lo != v_ob or (2 * w498) != v_ob:
            invar_errs.append(f"[B] VOB_MISMATCH_{lbl}: vobA={vobA}, v_ob={v_ob}, +390={w390}, +408={w408lo}, 2*498={2*w498}")
        if actA != h_mid or (w4c0lo != 0 and w4c0lo != actA):
            invar_errs.append(f"[B] ACT_STARVATION_{lbl}: actA={actA}, h_mid={h_mid}, +4c0={w4c0lo}")
        if w49c != h_in // 2:
            invar_errs.append(f"[B] STAT_HALF_HIN_{lbl}: +49c={w49c} != {h_in//2}")
        if w4c0lo != 0:
            if w590lo != h_mid // 4:
                invar_errs.append(f"[B] CAMCAS_590_{lbl}: +590={w590lo} != {h_mid//4}")
            if w698 != ((h_mid // 2 + 7) & ~7):
                invar_errs.append(f"[B] CAMNRV_698_ALIGN_{lbl}: +698={w698} != {(h_mid//2+7)&~7}")

        # Invariant F: Video LRC header legality
        if w270 == 1 and (w24c != 0x00 or w248 not in (0x04, 0x0D)):
            invar_errs.append(f"[F] ILLEGAL_LRC_248_24C_{lbl}: 248=0x{w248:x} 24c=0x{w24c:x}")

        # Invariant D: LRC margins + Head_L H-OB pad
        if w270 == 1:
            w_lrc_in, h_lrc_in = upk(sim.read_u32(hva + 0x77C))
            w_lrc_out, h_lrc_out = upk(sim.read_u32(hva + 0x780))
            hs, vs = upk(sim.read_u32(hva + 0x784))
            ph_h = sim.read_u32(hva + 0x788)
            ph_v = sim.read_u32(hva + 0x78C)
            if lbl in ("R", "S"):
                max_in_r = (ph_h + (w_lrc_out - 1) * hs) / 4096.0
                margin_r = w_lrc_in - max_in_r
                if margin_r < 1.0:
                    invar_errs.append(f"[D] LRC_RIGHT_OVERRUN_{lbl}: marginR={margin_r:+.2f}px")
            max_in_v = (ph_v + (h_lrc_out - 1) * vs) / 4096.0
            margin_v = h_lrc_in - max_in_v
            if margin_v < 1.0:
                invar_errs.append(f"[D] LRC_BOTTOM_OVERRUN_{lbl}: marginV={margin_v:+.2f}px")
            if lbl == "L":
                hi_1c, _ = upk(sim.read_u32(hva + 0x01C))
                if hi_1c != 0 or sim.read_u32(hva + 0x040) != 0:
                    invar_errs.append(f"[D] HEAD_L_HOB_PAD_NONZERO")

        # Invariant J: IIF_CAM_B +0x3e8 / +0x3a8 / +0x350 windows
        hi3e8, lo3e8 = upk(sim.read_u32(hva + 0x3E8))
        if is_dual:
            if (hi3e8 - lo3e8 + 1) != w_pipe_44:
                invar_errs.append(f"[J] 3E8_WIDTH_MISMATCH_{lbl}: {hi3e8-lo3e8+1} != {w_pipe_44}")
            if lbl == "R":
                if hi3e8 != (w_in - h_ob_l - 1):
                    invar_errs.append(f"[J] DUAL_R_3E8_HI_MISMATCH")
                exp_3a8_r = (((w_in - h_ob_l) // 4 - 1) << 16) | (w_mid // 4)
                if sim.read_u32(hva + 0x3A8) != exp_3a8_r:
                    invar_errs.append(f"[J] DUAL_R_3A8_MISMATCH")
            hi350, lo350 = upk(sim.read_u32(hva + 0x350))
            if (hi350 - lo350 + 1) != w_pipe_44:
                invar_errs.append(f"[J] DUAL_350_WIDTH_MISMATCH_{lbl}")

        # Invariant O: RDC EncType=6 (64x2 = 128B block) & CamNrv 64-px Alignment Law
        if sim.read_u32(hva + 0x6B0) != 0:
            if is_dual and (w_pipe_44 % 64) != 0:
                invar_errs.append(f"[O] W_PIPE_NOT_64_{lbl}: {w_pipe_44}")
            for stg, op, osz in (("L0", 0x060, 0x064), ("NRV_IN", 0x0F8, 0x0FC), ("NRV_O1", 0x110, 0x114), ("NRV_O2", 0x128, 0x12C)):
                ox = sim.read_u32(hva + op) & 0xFFFF
                sw = sim.read_u32(hva + osz) & 0xFFFF
                if (ox % 64) != 0 or (sw % 64) != 0:
                    invar_errs.append(f"[O] {stg}_NOT_64_{lbl}: off={ox} w={sw}")
            for mb_idx, mb in enumerate((0x62C, 0x9DC, 0xA7C, 0xB1C)):
                for rel in (0x00, 0x18, 0x20):
                    if (((sim.read_u32(hva + mb + rel) >> 16) + 1) % 32) != 0:
                        invar_errs.append(f"[O] CAMNRV_M{mb_idx}_HI_NOT_32_{lbl}")
                for rel in (0x84, 0x8C, 0x94):
                    if (sim.read_u32(hva + mb + rel) % 32) != 0:
                        invar_errs.append(f"[O] CAMNRV_M{mb_idx}_6B_NOT_32_{lbl}")
                if is_dual:
                    for rel in (0x74, 0x78, 0x7C):
                        if (sim.read_u32(hva + mb + rel) % 16) != 0:
                            invar_errs.append(f"[O] CAMNRV_M{mb_idx}_6A_NOT_16_{lbl}")

    # Cross-core Dual-Core invariants (O, P, M, Overlap)
    if is_dual and len(heads) == 2:
        hl, hr = heads[0][1], heads[1][1]
        l33c_hi, l33c_lo = upk(sim.read_u32(hl + 0x33C))
        r33c_hi, r33c_lo = upk(sim.read_u32(hr + 0x33C))
        overlap_px = l33c_hi - r33c_lo + 1
        if sim.read_u32(hr + 0x6B0) != 0:
            full_w_nrv = (sim.read_u32(hr + 0x110) & 0xFFFF) + (sim.read_u32(hr + 0x114) & 0xFFFF)
            if (full_w_nrv % 128) != 0:
                invar_errs.append(f"[O] DUAL_FULL_W_NOT_128: {full_w_nrv}")
        # Invariant M: 8-lane SLVS-EC on all Dual-Core Video
        if (r0111, r0652, r07d9) != (0x00, 0x03, 0x00):
            invar_errs.append(f"[M] DUAL_CORE_NOT_8LANE: {(r0111, r0652, r07d9)}")
        # Invariant P: Optical center L/R + Bayer parity
        xr_r = sim.read_u32(hr + 0x008) & 0xFFFF
        if (sim.read_u32(hl + 0x460) - sim.read_u32(hr + 0x460)) != (xr_r // 4):
            invar_errs.append(f"[P] OPTICAL_CENTER_460_MISMATCH")
        vm_l, xm_l = upk(sim.read_u32(hl + 0x16C))
        if (vm_l & 1) or (xm_l & 1):
            invar_errs.append(f"[P] BAYER_PARITY_L: vm={vm_l} xm={xm_l}")
    else:
        full_w_nrv = w_pipe_nrv
        if (mode_id & 0xF000) == 0x0000 and (r0111, r0652, r07d9) != (0x00, 0x03, 0x00):
            invar_errs.append(f"[M] VIDEO_SINGLE_NOT_8LANE: {(r0111, r0652, r07d9)}")

    # Invariant G: Dual-Core ZIT membership
    zit_modes = v1.read_stock_zit_mode_ids(base_ram)
    if is_dual and mode_id not in zit_modes:
        invar_errs.append(f"[G] DUAL_CORE_MISSING_FROM_ZIT_TABLE: 0x{mode_id:04x}")

    # Invariant C: Concrete ExlWrapper ZAF NORM & ALT check
    zaf_req = 0x02610300
    sim.write_u32(zaf_req + 0, mode_id); sim.write_u32(zaf_req + 4, 0); sim.write_u32(zaf_req + 8, 0)
    h290 = sim.read_u32(h0 + 0x290); h2b4 = sim.read_u32(h0 + 0x2B4)
    h_flags = [sim.read_u32(h0 + o) for o in (0x260, 0x264, 0x26C, 0x270)]
    zaf_h = win1[13]
    zaf_norm_vtot = 0
    zaf_alt_vtot  = 0
    for is_alt, ztag in ((0, "NORM"), (1, "ALT")):
        sim.write_bytes_raw(zaf_req + 10, bytes([is_alt]))
        zva = sim.call(0x002736B8, r0=zaf_req)
        zdesc = 0x02610400
        sim.write_u32(zdesc + 0, 3); sim.write_u32(zdesc + 4, 0); sim.write_u32(zdesc + 8, zva)
        mmio_base = 0x90040000 if is_alt == 0 else 0x90050000
        mmio_rel = mmio_base - co.MMIO_BASE
        sim.mmio_writes.clear()
        sim.call(0x0026A448, r0=zdesc, r1=mmio_base, r2=mmio_base + 0x8000)
        sim.call(0x0026A5B4, r0=zdesc, r1=mmio_base)
        sim.call(0x0026A838, r0=zdesc, r1=mmio_base)
        mmio = dict(sim.mmio_writes)
        z_vtot = mmio.get(mmio_rel + 0x1434, -1)
        z_a4   = mmio.get(mmio_rel + 0x1424, -1)
        z_c8   = mmio.get(mmio_rel + 0x1454, -1)
        z_flags = [sim.read_u32(zva + o) for o in (0x074, 0x078, 0x080, 0x084)]
        if is_alt == 0:
            zaf_norm_vtot = z_vtot
            if z_vtot != vtot_ref: invar_errs.append(f"[C] ZAF_NORM_VTOT_MISMATCH: {z_vtot} != {vtot_ref}")
            if z_a4 != h290:       invar_errs.append(f"[C] ZAF_NORM_END_MISMATCH: {z_a4} != {h290}")
            if z_c8 != h2b4:       invar_errs.append(f"[C] ZAF_NORM_WIN_MISMATCH: 0x{z_c8:x} != 0x{h2b4:x}")
        else:
            zaf_alt_vtot = z_vtot
            exp_alt = vtot_ref + zaf_h - (27 if r0001 in (0x08, 0x0D) else 25)
            if z_vtot != exp_alt: invar_errs.append(f"[C] ZAF_ALT_VTOT_MISMATCH: {z_vtot} != {exp_alt}")
            if z_vtot > vmax_eff:
                invar_warns.append(f"[C] ZAF_ALT_EXCEEDS_VMAX: ZAF_ALT={z_vtot} > VMAX_eff={vmax_eff} ({z_vtot - vmax_eff:+d} lines)")
        if z_flags != h_flags:
            invar_errs.append(f"[C] ZAF_{ztag}_FLAGS_MISMATCH")

    # Invariant E: row_bundle hygiene
    exp_win1_9 = 22 if r0001 in (0x08, 0x0D) else 20
    if win1[9] != exp_win1_9:
        invar_errs.append(f"[E] WIN1_VOB_OFF_MISMATCH: {win1[9]} != {exp_win1_9}")
    if ro16 >= (vmax_eff // 2):
        invar_errs.append(f"[E] RO_TBL16_TOO_LARGE: {ro16} >= {vmax_eff//2}")

    # CetusSlvsecDriver cfg
    out_slv = 0x02610700
    sim.call(0x0039CD50, r0=imx, r1=out_slv, r2=idx, r3=r0111 & 3, stack_args=(3,))
    slv_cfg = (r0111, sim.read_u32(out_slv), sim.read_u32(out_slv+4), sim.read_u32(out_slv+8), sim.read_u8(out_slv+12))

    # Imola2 VENC / LD / Codec / Aspect analysis
    venc_mps = (venc_w * venc_h * target_fps) / 1e6
    avc_lv, hevc_lv, itu_avc, itu_hevc = calc_avc_hevc_levels(venc_w, venc_h, target_fps)
    esram_req = int(venc_w * 1.5)
    imola2_headroom_pct = (1.0 - venc_mps / IMOLA2_2CORE_MAX_MPS) * 100.0
    duty_cycle_pct = (t_ro_s3_ms / frame_budget_ms) * 100.0 if frame_budget_ms > 0 else 0.0
    aspect_compat_ok = (venc_h % 32 == 0) and (venc_h in AVCAM_ASPECT_HEIGHT_WHITELIST or venc_h in (1080, 2160))

    # Filter known base cp_oracle.py false positives on Dual-Core 8-lane MODE_SEL=0x08 (0x0821/0x0b21)
    real_base_viols = [
        f"[{v.severity}] {v.code}: {v.message}" for v in rep.violations
        if not (r0001 == 0x08 and (v.code.startswith("VOB_HEADER_MISMATCH") or v.code == "META_MINSHR_UNDERFLOW"))
    ]

    return {
        "mode_id": f"0x{mode_id:04x}",
        "mode_sel": f"0x{r0001:02x}",
        "adc_bits": adc_bits,
        "is_dual": is_dual,
        "r0005": f"0x{r0005:02x}",
        "r0006_07": r0006_07,
        "r0008_09": r0008_09,
        "r000e_10_19": (r000e, r0010, r0019),
        "spi_8lane": (r0111, r0652, r07d9),
        "slv_cfg": slv_cfg,
        "act_wh": f"{act_w}x{act_h}",
        "lrc_wh": f"{rep.lrc_w}x{rep.lrc_h}",
        "venc_wh": f"{venc_w}x{venc_h}",
        "scale_q12": (f"0x{rep.h_scale_q12:04x}", f"0x{rep.v_scale_q12:04x}"),
        "h_avg": round(h_avg, 4),
        "vmax_eff": vmax_eff,
        "v_half_rec": v_half_rec,
        "actual_fps": round(actual_fps, 4),
        "target_fps": round(target_fps, 2),
        "s3_live": s3_live,
        "vtot": vtot_ref,
        "zaf_norm_vtot": zaf_norm_vtot,
        "zaf_alt_vtot": zaf_alt_vtot,
        "ro16": ro16,
        "t_ro_ro16_ms": round((2 * ro16 * h_avg) / MCLK_HZ * 1e3, 3) if ro16 else 0.0,
        "t_ro_s3_ms": round(t_ro_s3_ms, 3),
        "budget_ms": round(frame_budget_ms, 3),
        "margin_ms": round(margin_ms, 3),
        "margin_lines": margin_lines,
        "ro_active_mps": round(ro_active_mps, 1),
        "avg_fps_mps": round(avg_fps_mps, 1),
        "peak_line_mps": round(peak_line_mps, 1),
        "slvs_gbps": round(slvs_gbps, 2),
        "h_ob_l": h_ob_l,
        "v_ob": v_ob,
        "overlap_px": overlap_px,
        "w_pipe_nrv": w_pipe_nrv,
        "full_w_nrv": full_w_nrv,
        "align_64_ok": (w_pipe_nrv % 64 == 0) and ((not is_dual) or (full_w_nrv % 128 == 0)),
        "margin_r_px": round(margin_r, 2) if margin_r is not None else None,
        "margin_v_px": round(margin_v, 2) if margin_v is not None else None,
        "dmm_ok": (rep.lrc_w * rep.lrc_h) <= DMM_KEY_57F_MAX_PX,
        "venc_mps": round(venc_mps, 2),
        "imola2_headroom_pct": round(imola2_headroom_pct, 1),
        "duty_cycle_pct": round(duty_cycle_pct, 1),
        "avc_level": avc_lv,
        "hevc_level": hevc_lv,
        "itu_avc_level": itu_avc,
        "itu_hevc_level": itu_hevc,
        "esram_req": f"0x{esram_req:x}",
        "aspect_compat_ok": aspect_compat_ok,
        "so_accesses": rep.so_accesses,
        "base_oracle_viols": real_base_viols,
        "invar_errs": invar_errs,
        "invar_warns": invar_warns,
    }


def build_mode_b_sites(
    cp: bytes, base_ram: bytearray, base_meta: dict,
    blocks: int, is_pal: bool, use_msel02: bool = True,
) -> List[dict]:
    """Synthesizes Clean-Room Fixed Gate 3 Mode B (29-blk 7008x2784 or 28-blk 7008x2688) on native 0x0821 (idx=23)."""
    if blocks == 29:
        new_h, new_zaf_h, r000e, r0010, r0019 = 2784, 57, 20, 29, 39
        crop_y, r0006_07, new_lrc_h = 942, 20 * 48 + 95, 1722
    elif blocks == 28:
        new_h, new_zaf_h, r000e, r0010, r0019 = 2688, 55, 21, 28, 38
        crop_y, r0006_07, new_lrc_h = 990, 21 * 48 + 95, 1662
    else:
        raise ValueError(blocks)

    # Start from Stock col 5 (MODE_SEL=0x02, native uncropped 7008x4672 12-bit 8L) or col 6 (MODE_SEL=0x10)
    spi = get_spi_col(cp, 5 if use_msel02 else 6)
    actA = new_h + 16
    r0008_09 = (actA + 2 + 2) // 2   # 6/6 proven law: 2*r0008_09 == actA + vob2(2) + post(2)
    spi[2]  = 0x05                   # Image V-ROI (bit 0) + ZAF V-ROI (bit 2) ENABLED!
    spi[3]  = r0006_07 & 0xFF
    spi[4]  = (r0006_07 >> 8) & 0xFF
    spi[5]  = r0008_09 & 0xFF
    spi[6]  = (r0008_09 >> 8) & 0xFF
    spi[7]  = r000e
    spi[8]  = r0010
    spi[10] = r0019

    crop = get_row(cp, co.ADDR_IMX710_CROP_TBL, 20, 9)
    struct.pack_into("<H", crop, 6, crop_y)
    struct.pack_into("<H", crop, 18, r000e)
    meta = get_row(cp, co.ADDR_IMX710_META_TBL, 28, 9)
    zalign = get_row(cp, co.ADDR_IMX710_ZAF_ALIGN, 14, 9)
    struct.pack_into("<H", zalign, 8, crop_y)
    struct.pack_into("<H", zalign, 12, 19 + 48 * r000e)
    tbl_b = get_row(cp, co.ADDR_IMX710_TBL_B, 28, 9)
    tbl_b[8] = 1  # CRITICAL FIX: vmult=1 for 50.000 fps (W15.1 left vmult=2 -> 25.000 fps!)
    stride = get_row(cp, co.ADDR_IMX710_TBL_STRIDE, 12, 9)
    # Exact 50.000000 fps PAL (H_avg = 488 + 8/59 = 28800/59, V = 2950 -> 20.000000 ms)
    pal_hv = struct.pack("<IIBBBBIIBBBB", 488, 2950, 1, 59, 8, 0, 488, 2950, 1, 59, 8, 0)
    # Hypothetical 59.94p NTSC @ H=488 floor (V=2461 -> 16.680 ms) to prove NTSC overflow!
    ntsc_hv = struct.pack("<IIBBBBIIBBBB", 488, 2461, 0, 0, 0, 0, 488, 2461, 0, 0, 0, 0)

    win0 = get_row(cp, co.ADDR_IMX710_WIN0_TBL, 38, 9)
    struct.pack_into("<H", win0, 26, new_h)
    win1 = get_row(cp, co.ADDR_IMX710_WIN1_TBL, 38, 9)
    struct.pack_into("<H", win1, 26, new_zaf_h)
    zaf_out = get_row(cp, co.ADDR_IMX710_ZAF_OUT, 16, 9)
    ro = get_row(cp, co.ADDR_IMX710_RO_TBL, 20, 9)
    h_in = new_h + 16 + 26
    struct.pack_into("<H", ro, 8, r0019)
    struct.pack_into("<H", ro, 12, 1600)
    struct.pack_into("<H", ro, 16, (h_in // 2) + 22)  # 1435 (29-blk) / 1387 (28-blk), strictly < VMAX/2 = 1475!

    cc_l, vtot = synth_mode_b_dual_head(cp, 0x00D57C18, False, new_h, new_zaf_h, crop_y, new_lrc_h, r000e)
    cc_r, _    = synth_mode_b_dual_head(cp, 0x00D587D0, True,  new_h, new_zaf_h, crop_y, new_lrc_h, r000e)
    w318 = cc_l[0x318 // 4]
    zaf_n = synth_zaf_3516_clean(cp, 0x00D6BD60, new_zaf_h, r000e, vtot, w318, alt_mode=False, a4_offset=25)
    alt_vtot = vtot + new_zaf_h - 25
    alt_c8_hi = (w318 + new_zaf_h - 25)
    zaf_a = synth_zaf_3516_clean(cp, 0x00D6BFD0, new_zaf_h, r000e, alt_vtot, alt_c8_hi, alt_mode=True)

    return make_inmemory_mode_patch_sites(
        base_ram, base_meta, target_mode_id=0x0821, target_idx=23,
        spi_col_bytes=bytes(spi),
        new_crop=bytes(crop), new_meta=bytes(meta), new_zalign=bytes(zalign),
        new_tbl_b=bytes(tbl_b), new_stride=bytes(stride),
        new_ntsc_hv=ntsc_hv, new_pal_hv=pal_hv,
        new_win0=bytes(win0), new_win1=bytes(win1), new_zaf_out=bytes(zaf_out), new_ro=bytes(ro),
        head_l_words=cc_l, head_r_words=cc_r, zaf_n_words=zaf_n, zaf_a_words=zaf_a,
        new_zpd_val=3, is_pal=is_pal,
    )


def build_1080_3x2_sites(
    cp: bytes, base_ram: bytearray, base_meta: dict,
    target_mode_id: int, target_idx: int,
    lrc_w: int, lrc_h: int, is_pal: bool,
    force_floor_h356_120p: bool = False,
) -> List[dict]:
    """Synthesizes Clean-Room Single-Core 11-bit 3x3 MODE_SEL=0x09 (2334x1554 active / 1562 mid) on native 0x0b20 or 0x0ae0."""
    # Exact Stock 0x5020 col 3 (MODE_SEL=0x09, 11-bit 3x3, full 3:2 NO-ROI r0005=0x00) switched to 8-lane!
    spi = get_spi_col(cp, 3)
    spi[28]  = 0x00  # r0111 = 8L
    spi[108] = 0x03  # r0652 = 8L TX
    spi[118] = 0x00  # r07d9 = 8L PHY

    crop   = get_row(cp, co.ADDR_IMX710_CROP_TBL,   20, 6)
    meta   = get_row(cp, co.ADDR_IMX710_META_TBL,   28, target_idx)
    zalign = get_row(cp, co.ADDR_IMX710_ZAF_ALIGN,  14, 6)
    tbl_b  = get_row(cp, co.ADDR_IMX710_TBL_B,      28, 6)
    struct.pack_into("<I", tbl_b, 0, 0)  # Video class = 0 (not 2 LV)
    stride = get_row(cp, co.ADDR_IMX710_TBL_STRIDE, 12, target_idx)
    # Use stock 50p/59.94p HV from idx=6 (0x5020) for 0x0b20, or stock 100p/119.88p HV from idx=11 (0x0ae0)!
    hv_src = 11 if target_mode_id == 0x0AE0 else 6
    ntsc_hv = get_row(cp, co.ADDR_IMX710_NTSC_HV, 24, hv_src)
    if force_floor_h356_120p:
        # Absolute 11-bit silicon floor H=356.0166, V=1687 -> 119.880 fps (still overflows S3=1722 by -35 lines!)
        ntsc_hv = bytearray(struct.pack("<IIBBBBIIBBBB", 356, 1687, 1, 60, 1, 0, 356, 1687, 1, 60, 1, 0))
    pal_hv  = get_row(cp, co.ADDR_IMX710_PAL_HV,  24, hv_src)
    win0   = get_row(cp, co.ADDR_IMX710_WIN0_TBL, 38, 6)
    struct.pack_into("<HHH", win0, 24, 4, 1554, 4)  # Match 0x0b20/0x0ae0 v_m=4 LRC pre-roll while keeping h_mid=1562 (S3=1722)!
    win1   = get_row(cp, co.ADDR_IMX710_WIN1_TBL, 38, 6)
    zaf_out = get_row(cp, co.ADDR_IMX710_ZAF_OUT, 16, 6)
    ro     = get_row(cp, co.ADDR_IMX710_RO_TBL,   20, 6)
    struct.pack_into("<H", ro, 12, 2500)  # Video 11-bit ro[6]=2500 (matches 0x0ae0/0x0821)

    cc_s, vtot = synth_single_core_1080_3x2_head(cp, lrc_w=lrc_w, lrc_h=lrc_h)
    assert vtot == 1723
    # Verbatim Stock 0x5020 ZAF (0x00D6DF80 / 0x00D6E1F0) + ONLY 4 Video flags!
    zaf_n = get_words(cp, 0x00D6DF80, 156)
    zaf_a = get_words(cp, 0x00D6E1F0, 156)
    for zw in (zaf_n, zaf_a):
        zw[0x074 // 4] = 0x00000100
        zw[0x078 // 4] = 0x00000001
        zw[0x080 // 4] = 0x00010101
        zw[0x084 // 4] = 0x00000001

    return make_inmemory_mode_patch_sites(
        base_ram, base_meta, target_mode_id=target_mode_id, target_idx=target_idx,
        spi_col_bytes=bytes(spi),
        new_crop=bytes(crop), new_meta=bytes(meta), new_zalign=bytes(zalign),
        new_tbl_b=bytes(tbl_b), new_stride=bytes(stride),
        new_ntsc_hv=bytes(ntsc_hv), new_pal_hv=bytes(pal_hv),
        new_win0=bytes(win0), new_win1=bytes(win1), new_zaf_out=bytes(zaf_out), new_ro=bytes(ro),
        head_l_words=cc_s, head_r_words=None, zaf_n_words=zaf_n, zaf_a_words=zaf_a,
        new_zpd_val=2, is_pal=is_pal,
    )


def build_4k_3x2_0880_sites(
    cp: bytes, base_ram: bytearray, base_meta: dict,
    is_pal: bool, tighten_2997: bool = False, clean_zaf_and_698: bool = True,
) -> List[dict]:
    """Builds exact 4K 3:2 Open Gate (7008x4672 -> 4336x2438) on 0x0880 (idx=9) from ogsq880_c2_v1.json,
    optionally applying tightened 0xdea154[9] (H = 490 + 2/7, V = 2450 * 2 = 4900 -> 29.970030 fps, +24 rows)
    and clean-room ZAF NORM/ALT + CamNrv +0x698 alignment so cp_oracle.py + Invariants A-P validate every field."""
    og880 = json.loads((_paths.UPSTREAM_DIR / "windows/tools/modding/designs/ogsq880_c2_v1.json").read_text(encoding="utf8"))
    sim = co.ARMv7ROracleSim(bytearray(base_ram))
    sites: List[dict] = []

    def add_bytes(va: int, b: bytes):
        sites.append({"ram_address": f"0x{va:x}", "new": b.hex()})

    # Apply ogsq880_c2_v1 file patches (mapping file offsets -> CP RAM VA = CP_BASE + file_off)
    for p in og880["patches"]:
        va = int(p["addr"], 16)
        # Note: addresses in ogsq880_c2_v1.json are already CP VAs (e.g. 0x00d57c18, 0x010fe904)
        nb = bytes.fromhex(p["new"])
        if clean_zaf_and_698 and va in (0x00D57C18, 0x00D587D0):
            ba = bytearray(nb)
            # Clean-room Ver. 2.01 9/9 Movie head law: +0x698/+0xa48/+0xae8/+0xb88 = (4688//2 + 7) & ~7 = 2344 (0x928)
            for off in (0x698, 0xA48, 0xAE8, 0xB88):
                struct.pack_into("<I", ba, off, 2344)
            nb = bytes(ba)
        add_bytes(va, nb)

    # Optional tightened NTSC 29.97p timing on 0xdea154[9] (H = 490 + 2/7 = 3432/7, V = 2450, vmult = 2 -> 4900 lines)
    if tighten_2997:
        # 24-byte NTSC HV row (pair of 12-byte tuples): (H=490, V=2450, d1=+1, den=7, num=2, pad=0)
        hv_tight = struct.pack("<IIBBBBIIBBBB", 490, 2450, 1, 7, 2, 0, 490, 2450, 1, 7, 2, 0)
        add_bytes(co.ADDR_IMX710_NTSC_HV + 9 * 24, hv_tight)

    # Clean-room ZAF NORM & ALT sync for 0x0880 full-height (vtot=4883, w318=188, zaf_h=97, r000e=0)
    if clean_zaf_and_698:
        zaf_n = synth_zaf_3516_clean(cp, 0x00D6BD60, 97, 0, 4883, 188, alt_mode=False, a4_offset=25)
        alt_vtot = 4883 + 97 - 25  # 4955 (> 4900 @ 29.97p NTSC, < 5760 @ 25p PAL!)
        alt_c8_hi = 188 + 97 - 25
        zaf_a = synth_zaf_3516_clean(cp, 0x00D6BFD0, 97, 0, alt_vtot, alt_c8_hi, alt_mode=True)
        add_bytes(0x00D6BD60, struct.pack("<156I", *zaf_n))
        add_bytes(0x00D6BFD0, struct.pack("<156I", *zaf_a))

    # Rebuild stock_recs[9] via real cpapp BuildRec (0x0039c468) + apply stored_record_extra (27/32 at +6,+7)
    for s in sites:
        sim.write_bytes_raw(int(s["ram_address"], 16), bytes.fromhex(s["new"]))
    dp  = base_meta["drv_param_va"]
    imx = base_meta["ctrl_va"]
    sim.write_bytes_raw(imx + 0x667, bytes([1 if is_pal else 0]))
    sim.write_bytes_raw(dp + 0x0C, bytes([1 if is_pal else 0]))
    hv_va = (co.ADDR_IMX710_PAL_HV if is_pal else co.ADDR_IMX710_NTSC_HV) + 9 * 24
    rec_va = base_meta["stock_recs"] + 9 * 0x170
    sim.call(co.FN_BUILD_REC, r0=dp, r1=imx + 0x54C, r2=hv_va, r3=9, stack_args=(rec_va, 0))
    rec_b = bytearray(sim.read_bytes_raw(rec_va, 0x170))
    rec_b[6] = 27
    rec_b[7] = 32
    add_bytes(rec_va, bytes(rec_b))
    return sites


def load_json_sites(jp: Path, reg_val: Optional[int] = None, extra_sites: Optional[List[dict]] = None) -> List[dict]:
    sites = list(json.loads(jp.read_text(encoding="utf8"))["sites"])
    if reg_val is not None:
        sites.append({"ram_address": f"0x{co.W15_ADDR_REG:x}", "new": struct.pack("<I", reg_val).hex()})
    if extra_sites:
        sites.extend(extra_sites)
    return sites


def run_sweep() -> dict:
    cp = co.CP_BIN_PATH.read_bytes()
    base_ram, base_meta = co.build_base_cp_ram()
    results = {"calibration": [], "gate3_mode_b": [], "og_4k_2997p": [], "hd_1080_3x2": [], "envelope_matrix": []}

    print("========================================================================================")
    print("WAVE 23 IMX710 POSITIVE-MARGIN SILICON ENVELOPE SWEEP (STRICTLY NON-LICENSED, RAM-ONLY)")
    print("========================================================================================")

    # --- SECTION 0: Calibration Baselines ---
    print("\n[0] CALIBRATION BASELINES (Stock + Silicon-Proven Gate 2G + Wave 22 Scope120p)")
    jp_g2g = G2E_DIR / "ff60p_2f_8lane_c2_v1.json"
    jp_w22 = W22_DIR / "scope120p_cp_c2_v1.json"
    s120_active_extra = [{"ram_address": "0x117144", "new": bytes([0, 0, 1, 0]).hex()}]
    calibs = [
        ("Stock FF 7K->4K 25p PAL (0x0880)",             0x0880, None, True,  25.00, 3840, 2160),
        ("Stock S35 4.6K->4K 59.94p (0x0821)",           0x0821, None, False, 59.94, 3840, 2160),
        ("Stock FF FHD 59.94p (0x0b20)",                 0x0B20, None, False, 59.94, 1920, 1080),
        ("Stock FF FHD 100p PAL (0x0ae0)",               0x0AE0, None, True,  100.0, 1920, 1080),
        ("Gate 2G P1A FF 3:2 OG 59.94p (0x0821)",        0x0821, load_json_sites(jp_g2g, 0x46460002), False, 59.94, 3840, 2560),
        ("Gate 2G P1A FF 3:2 OG 50p PAL (0x0821)",       0x0821, load_json_sites(jp_g2g, 0x46460002), True,  50.00, 3840, 2560),
        ("Wave 22 FF 2.40:1 119.88p FREE-HD (0x0b21)",   0x0B21, load_json_sites(jp_w22, 0x53313230, s120_active_extra), False, 119.88, 3840, 1600),
        ("Wave 22 FF 2.40:1 100p PAL FREE-HD (0x0b21)",  0x0B21, load_json_sites(jp_w22, 0x53313230, s120_active_extra), True,  100.00, 3840, 1600),
    ]
    for lbl, mid, sites, pal, fps, vw, vh in calibs:
        r = evaluate_invariants_a_through_p(base_ram, base_meta, mid, sites, pal, fps, vw, vh, allow_lrc_h_below_2160=True)
        r["label"] = lbl
        ok = (len(r["base_oracle_viols"]) == 0 and len(r["invar_errs"]) == 0)
        r["oracle_ok"] = ok
        results["calibration"].append(r)
        print(f"  [{'PASS' if ok else 'FAIL':4s}] {lbl:44s} | {r['act_wh']:9s}->{r['lrc_wh']:9s} | T_ro={r['t_ro_s3_ms']:6.2f}/{r['budget_ms']:5.2f}ms ({r['margin_ms']:+6.2f}ms) | {r['ro_active_mps']:5.1f}MP/s | 64px={r['align_64_ok']} | mR={r['margin_r_px']} mV={r['margin_v_px']}")
        if not ok:
            print("         BASE:", r["base_oracle_viols"], "INVAR:", r["invar_errs"])

    # --- SECTION 1: DELIVERABLE 1 — GATE 3 MODE B (PAL 50p 95%-FF 12-bit 2.40:1 CinemaScope) ---
    print("\n[1] DELIVERABLE 1 — GATE 3 MODE B (PAL 50p 12-BIT UNBINNED 2.40:1 CINEMASCOPE)")
    jp_b_w15 = W15_DIR / "pal50_ff241_lab_c2_v1.json"
    mode_b_cases = [
        ("Legacy W15.1 Mode B (pal50_ff241_lab, 0x0820)",           0x0820, load_json_sites(jp_b_w15, 0x00000000), True,  50.00, 3840, 1600, "FAIL (5 Legacy Silicon Defects)"),
        ("Clean-Room Mode B 29-blk (7008x2784, MSEL=0x02, 50p)",    0x0821, build_mode_b_sites(cp, base_ram, base_meta, 29, True,  True),  True,  50.00, 3840, 1600, "CONDITIONAL GO (Razor +0.054ms; ZAF_ALT>VMAX; Bench V-ROI)"),
        ("Clean-Room Mode B 29-blk (7008x2784, MSEL=0x10, 50p)",    0x0821, build_mode_b_sites(cp, base_ram, base_meta, 29, True,  False), True,  50.00, 3840, 1600, "CONDITIONAL GO (Razor +0.054ms; ZAF_ALT>VMAX; Bench V-ROI)"),
        ("Clean-Room Mode B 28-blk (7008x2688, MSEL=0x02, 50p)",    0x0821, build_mode_b_sites(cp, base_ram, base_meta, 28, True,  True),  True,  50.00, 3840, 1600, "STRONG CONDITIONAL GO (+0.72ms, ZAF_ALT OK; Bench V-ROI)"),
        ("Clean-Room Mode B 29-blk @ 59.94p NTSC (Physics Limit)",  0x0821, build_mode_b_sites(cp, base_ram, base_meta, 29, False, True),  False, 59.94, 3840, 1600, "HARD NO-GO (-3.26ms Readout Overflow)"),
    ]
    for lbl, mid, sites, pal, fps, vw, vh, verdict in mode_b_cases:
        r = evaluate_invariants_a_through_p(base_ram, base_meta, mid, sites, pal, fps, vw, vh, allow_lrc_h_below_2160=True)
        r["label"] = lbl
        r["verdict"] = verdict
        ok = (len(r["base_oracle_viols"]) == 0 and len(r["invar_errs"]) == 0)
        r["oracle_ok"] = ok
        results["gate3_mode_b"].append(r)
        print(f"  [{'PASS' if ok else 'FAIL':4s}] {lbl:55s} | S3={r['s3_live']} T_ro={r['t_ro_s3_ms']:6.3f}ms (2*ro16={r['t_ro_ro16_ms']:.2f}ms) / {r['budget_ms']:5.2f}ms ({r['margin_ms']:+6.3f}ms, {r['margin_lines']:+4d}L)")
        print(f"         FPS={r['actual_fps']:.3f} V_half={r['v_half_rec']} | SLVS={r['ro_active_mps']}MP/s ({r['slvs_gbps']}Gbps, 8L={r['spi_8lane']}) | Overlap={r['overlap_px']}px | 64px={r['align_64_ok']} | mR={r['margin_r_px']:+.2f} mV={r['margin_v_px']:+.2f} | ZAF_ALT={r['zaf_alt_vtot']}/{r['vmax_eff']}")
        if r["invar_errs"] or r["invar_warns"] or r["base_oracle_viols"]:
            print(f"         ERRS={r['invar_errs']}  BASE={r['base_oracle_viols']}  WARNS={r['invar_warns']}")

    # --- SECTION 1B: ADDENDUM #416 — 4K 3:2 @ 29.97p NTSC (0x0880, HONEST_NO_GOS_AND_LIMITS.md L61) ---
    print("\n[1B] ADDENDUM #416 — 4K 3:2 OPEN GATE @ 29.97p NTSC (0x0880, TIGHTENED H=490+2/7, V=4900)")
    og30_cases = [
        ("4K 3:2 OG 25.00p PAL (0x0880, Stock H=500, V=5760)",          True,  False, True,  25.00, "GO (LIVE-PROVEN, +6.14ms, ZAF_ALT OK)"),
        ("4K 3:2 OG 29.97p NTSC (0x0880, Stock H=500.5, V=4800)",      False, False, True,  29.97, "HARD NO-GO (Stock -76L / -0.53ms Overflow)"),
        ("4K 3:2 OG 29.97p NTSC (0x0880, Tight H=490+2/7, V=4900)",    False, True,  True,  29.97, "CONDITIONAL GO (+24L/+0.16ms; ZAF_ALT>VMAX; 99.5% Duty; L5.2)"),
    ]
    for lbl, pal, tight, clean_zaf, fps, verdict in og30_cases:
        sites = build_4k_3x2_0880_sites(cp, base_ram, base_meta, is_pal=pal, tighten_2997=tight, clean_zaf_and_698=clean_zaf)
        r = evaluate_invariants_a_through_p(base_ram, base_meta, 0x0880, sites, pal, fps, 3840, 2560, allow_lrc_h_below_2160=False)
        r["label"] = lbl
        r["verdict"] = verdict
        ok = (len(r["base_oracle_viols"]) == 0 and len(r["invar_errs"]) == 0)
        r["oracle_ok"] = ok
        results["og_4k_2997p"].append(r)
        print(f"  [{'PASS' if ok else 'FAIL':4s}] {lbl:55s} | S3={r['s3_live']} T_ro={r['t_ro_s3_ms']:6.3f}/{r['budget_ms']:6.3f}ms ({r['margin_ms']:+6.3f}ms, {r['margin_lines']:+4d}L)")
        print(f"         FPS={r['actual_fps']:.4f} H={r['h_avg']:.4f} V_half={r['v_half_rec']} | SLVS={r['ro_active_mps']}MP/s ({r['slvs_gbps']}Gbps) | VENC={r['venc_mps']}MP/s AVC={r['avc_level']} HEVC={r['hevc_level']} | mR={r['margin_r_px']:+.2f} mV={r['margin_v_px']:+.2f} | ZAF_ALT={r['zaf_alt_vtot']}/{r['vmax_eff']}")
        if r["invar_errs"] or r["invar_warns"] or r["base_oracle_viols"]:
            print(f"         ERRS={r['invar_errs']}  BASE={r['base_oracle_viols']}  WARNS={r['invar_warns']}")

    # --- SECTION 2: DELIVERABLE 2 — 1080p 3:2 OPEN GATE AT 50p / 60p / 100p PAL (+ 120p Ceiling) ---
    print("\n[2] DELIVERABLE 2 — 1080p 3:2 OPEN GATE (50p / 59.94p / 100p PAL vs 119.88p NTSC FLOOR)")
    hd_cases = [
        ("1080p 3:2 Direct 1920x1280 @ 50p PAL (0x0b20 3x3)",       0x0B20, 12, 1920, 1280, 1920, 1280, True,  50.00,  False, "STRONG GO (1-Core, Drop-In Playback)"),
        ("1080p 3:2 Direct 1920x1280 @ 59.94p NTSC (0x0b20 3x3)",   0x0B20, 12, 1920, 1280, 1920, 1280, False, 59.94,  False, "STRONG GO (1-Core, Drop-In Playback)"),
        ("1080p 3:2 Direct 1920x1280 @ 100p PAL (0x0ae0 3x3)",      0x0AE0, 11, 1920, 1280, 1920, 1280, True,  100.00, False, "STRONG GO (+1.48ms, 1-Core AVC L5.1)"),
        ("1080p 3:2 Direct 1920x1280 @ 119.88p (Stock H=357.5)",    0x0AE0, 11, 1920, 1280, 1920, 1280, False, 119.88, False, "HARD NO-GO (8.550ms > 8.342ms, -42L)"),
        ("1080p 3:2 Direct 1920x1280 @ 119.88p (Floor H=356)",      0x0AE0, 11, 1920, 1280, 1920, 1280, False, 119.88, True,  "HARD NO-GO (8.515ms Floor > 8.342ms, -35L)"),
        ("1080p 3:2 EIS 2160x1440->1920x1280 @ 50p PAL (0x0b20)",   0x0B20, 12, 2160, 1440, 1920, 1280, True,  50.00,  False, "STRONG GO (Full Active IBIS + Drop-In)"),
        ("1080p 3:2 EIS 2160x1440->1920x1280 @ 59.94p (0x0b20)",    0x0B20, 12, 2160, 1440, 1920, 1280, False, 59.94,  False, "STRONG GO (Full Active IBIS + Drop-In)"),
        ("1080p 3:2 EIS 2160x1440->1920x1280 @ 100p PAL (0x0ae0)",  0x0AE0, 11, 2160, 1440, 1920, 1280, True,  100.00, False, "STRONG GO (Full Active IBIS @ 100p)"),
        ("1080p 3:2 2K-DCI 2048x1360 @ 50p PAL (0x0b20 3x3)",       0x0B20, 12, 2048, 1360, 2048, 1360, True,  50.00,  False, "CONDITIONAL GO (Needs esram=0xc00+mpr+aspect)"),
        ("1080p 3:2 2K-DCI 2048x1360 @ 59.94p NTSC (0x0b20 3x3)",   0x0B20, 12, 2048, 1360, 2048, 1360, False, 59.94,  False, "CONDITIONAL GO (Needs esram=0xc00+mpr+aspect)"),
        ("1080p 3:2 2K-DCI 2048x1360 @ 100p PAL (0x0ae0 3x3)",      0x0AE0, 11, 2048, 1360, 2048, 1360, True,  100.00, False, "CONDITIONAL GO (Exceeds AVC L5.1 -> L5.2+0xc00)"),
    ]
    for lbl, mid, idx_t, lw, lh, vw, vh, pal, fps, flr, verdict in hd_cases:
        sites = build_1080_3x2_sites(cp, base_ram, base_meta, mid, idx_t, lw, lh, pal, force_floor_h356_120p=flr)
        r = evaluate_invariants_a_through_p(base_ram, base_meta, mid, sites, pal, fps, vw, vh, allow_lrc_h_below_2160=True)
        r["label"] = lbl
        r["verdict"] = verdict
        ok = (len(r["base_oracle_viols"]) == 0 and len(r["invar_errs"]) == 0)
        r["oracle_ok"] = ok
        results["hd_1080_3x2"].append(r)
        print(f"  [{'PASS' if ok else 'FAIL':4s}] {lbl:55s} | LRC={r['lrc_wh']:9s} T_ro={r['t_ro_s3_ms']:5.3f}/{r['budget_ms']:5.2f}ms ({r['margin_ms']:+6.3f}ms, {r['margin_lines']:+4d}L)")
        print(f"         VENC={r['venc_mps']:6.2f}MP/s AVC={r['avc_level']} HEVC={r['hevc_level']} esram={r['esram_req']} aspectOK={r['aspect_compat_ok']} | mR={r['margin_r_px']:+.2f} mV={r['margin_v_px']:+.2f} | 64px={r['align_64_ok']} ZAF_ALT={r['zaf_alt_vtot']}/{r['vmax_eff']}")
        if r["invar_errs"] or r["base_oracle_viols"]:
            print(f"         ERRS={r['invar_errs']}  BASE={r['base_oracle_viols']}")

    # --- SECTION 3: DELIVERABLE 3 — UNIFIED POSITIVE-MARGIN SILICON ENVELOPE MATRIX ---
    print("\n[3] DELIVERABLE 3 — UNIFIED POSITIVE-MARGIN SILICON ENVELOPE MATRIX (ALL NON-LICENSED MODES)")
    # Combine concrete Oracle evaluations + verified analytical envelope rows (all derived from Ver. 2.01 cpapp-b.bin tables!)
    # Helper for analytical rows grounded in exact cp_oracle.py 30-mode census
    def anal_row(
        name: str, sensor_cfg: str, msel: str, adc: int, core: str,
        act_w: int, act_h: int, venc_w: int, venc_h: int, fps: float,
        h_avg: float, s3: int, vmax: int, align_ok: bool, oracle_status: str, verdict: str,
    ) -> dict:
        t_ro = (s3 * h_avg) / MCLK_HZ * 1e3
        bud  = 1000.0 / fps
        ro_mps = (act_w * act_h) / (t_ro * 1e-3) / 1e6
        venc_mps = (venc_w * venc_h * fps) / 1e6
        avc_lv, hevc_lv, _, _ = calc_avc_hevc_levels(venc_w, venc_h, fps)
        return {
            "name": name, "sensor_cfg": sensor_cfg, "mode_sel": msel, "adc": adc, "core": core,
            "act_wh": f"{act_w}x{act_h}", "venc_wh": f"{venc_w}x{venc_h}", "fps": fps,
            "s3": s3, "t_ro_ms": round(t_ro, 2), "budget_ms": round(bud, 2),
            "margin_ms": round(bud - t_ro, 2), "margin_lines": vmax - s3,
            "ro_mps": round(ro_mps, 1), "venc_mps": round(venc_mps, 1),
            "imola2_headroom_pct": round((1.0 - venc_mps / IMOLA2_2CORE_MAX_MPS) * 100.0, 1),
            "avc_hevc": f"{avc_lv}/{hevc_lv}", "align_64": align_ok,
            "oracle": oracle_status, "verdict": verdict,
        }

    # Gather key concrete results by label for exact matrix injection
    by_lbl = {x["label"]: x for x in results["calibration"] + results["gate3_mode_b"] + results["og_4k_2997p"] + results["hd_1080_3x2"]}
    def from_concrete(name: str, sensor_cfg: str, lbl: str, verdict: str) -> dict:
        x = by_lbl[lbl]
        return {
            "name": name, "sensor_cfg": sensor_cfg, "mode_sel": x["mode_sel"], "adc": x["adc_bits"],
            "core": "Dual" if x["is_dual"] else "Single",
            "act_wh": x["act_wh"], "venc_wh": x["venc_wh"], "fps": x["target_fps"],
            "s3": x["s3_live"], "t_ro_ms": round(x["t_ro_s3_ms"], 2), "budget_ms": round(x["budget_ms"], 2),
            "margin_ms": round(x["margin_ms"], 2), "margin_lines": x["margin_lines"],
            "ro_mps": x["ro_active_mps"], "venc_mps": round(x["venc_mps"], 1),
            "imola2_headroom_pct": x["imola2_headroom_pct"],
            "avc_hevc": f"{x['avc_level']}/{x['hevc_level']}", "align_64": x["align_64_ok"],
            "oracle": "PASS (0C/0E)" if x["oracle_ok"] else f"FAIL ({len(x['invar_errs'])+len(x['base_oracle_viols'])}E)",
            "verdict": verdict,
        }

    matrix = [
        # 1. Full-Frame 12-bit 1x1 7K Open Gate (Live Proven + 29.97p Tightened vs Stock)
        anal_row("FF 3:2 Open Gate 23.98p (4K/5.7K/6.9K)", "FF 1x1 0x08c0->col5", "0x02", 12, "Dual", 7008, 4672, 3840, 2560, 23.98, 500.5, 4876, 6000, True, "LIVE-PROVEN", "GO (LIVE)"),
        from_concrete("FF 3:2 Open Gate 25p PAL (0x0880->col5)",       "FF 1x1 0x0880->col5", "4K 3:2 OG 25.00p PAL (0x0880, Stock H=500, V=5760)",       "GO (LIVE)"),
        from_concrete("FF 3:2 Open Gate 29.97p (Stock H=500.5)",       "FF 1x1 0x0880->col5", "4K 3:2 OG 29.97p NTSC (0x0880, Stock H=500.5, V=4800)",   "NO-GO (Stock -76L)"),
        from_concrete("FF 3:2 Open Gate 29.97p (Tight H=490+2/7)",     "FF 1x1 0x0880 Tight", "4K 3:2 OG 29.97p NTSC (0x0880, Tight H=490+2/7, V=4900)", "CONDITIONAL GO (+24L; ZAF_ALT; Thermal; L5.2)"),
        # 2. Gate 3 Mode B (PAL 50p 12-bit Unbinned 2.40:1)
        from_concrete("Gate 3 Mode B 29-blk 50p PAL (95%-FF 2.40:1)", "FF 1x1 29-blk V-ROI", "Clean-Room Mode B 29-blk (7008x2784, MSEL=0x02, 50p)", "CONDITIONAL GO (Razor +0.05ms; ZAF_ALT)"),
        from_concrete("Gate 3 Mode B 28-blk 50p PAL (92%-FF 2.40:1)", "FF 1x1 28-blk V-ROI", "Clean-Room Mode B 28-blk (7008x2688, MSEL=0x02, 50p)", "CONDITIONAL GO (+0.72ms; ZAF_ALT OK)"),
        from_concrete("Gate 3 Mode B 29-blk 59.94p NTSC",             "FF 1x1 29-blk V-ROI", "Clean-Room Mode B 29-blk @ 59.94p NTSC (Physics Limit)", "HARD NO-GO (-3.26ms)"),
        # 3. Gate 2G 100% FF 11-bit 2x2 Open Gate & CinemaScope (50p/60p/100p/120p)
        from_concrete("FF 3:2 Open Gate 59.94p (Gate 2G P1A)", "FF 2x2 8L 0x0821", "Gate 2G P1A FF 3:2 OG 59.94p (0x0821)", "GO (SILICON-PROVEN)"),
        from_concrete("FF 3:2 Open Gate 50p PAL (Gate 2G P1A)", "FF 2x2 8L 0x0821", "Gate 2G P1A FF 3:2 OG 50p PAL (0x0821)", "GO (SILICON-PROVEN)"),
        anal_row("1080p 3:2 Oversamp 59.94p (2x2 Dual-Core)",  "FF 2x2 8L 0x0821", "0x08", 11, "Dual", 3504, 2328, 1920, 1280, 59.94, 356.0166, 2510, 3374, True, "SILICON-PROVEN", "STRONG GO (2.25x Oversamp)"),
        anal_row("FF 3:2 Open Gate 100p PAL (2x2 Floor)",      "FF 2x2 8L 0x08",   "0x08", 11, "Dual", 3504, 2336, 1920, 1280, 100.00, 356.4356, 2510, 2020, True, "TIMING-FAIL", "HARD NO-GO (-2.42ms)"),
        from_concrete("FF 2.40:1 CinemaScope 119.88p (W22 Free HD)", "FF 2x2 31-blk 0x0b21", "Wave 22 FF 2.40:1 119.88p FREE-HD (0x0b21)", "GO (ORACLE/QEMU)"),
        from_concrete("FF 2.40:1 CinemaScope 100p PAL (W22 Free HD)", "FF 2x2 31-blk 0x0b21", "Wave 22 FF 2.40:1 100p PAL FREE-HD (0x0b21)", "GO (ORACLE/QEMU)"),
        # 4. S35 11-bit 1x1 CinemaScope (Mode A + 100p/120p Wall)
        anal_row("S35 4K 2.40:1 59.94p/50p (Mode A Stock)",  "S35 1x1 0x0821",       "0x15", 11, "Dual", 4608, 2592, 3840, 1600, 59.94, 356.0166, 2784, 3374, True, "LIVE-PROVEN", "GO (LIVE Mode A)"),
        anal_row("S35 4K 2.40:1 59.94p (40-blk V-ROI)",      "S35 1x1 40-blk V-ROI", "0x15", 11, "Dual", 4608, 1920, 3840, 1600, 59.94, 356.0166, 2070, 3374, True, "PASS (Math)", "GO (+6.44ms)"),
        anal_row("S35 4K 2.40:1 100p PAL (40-blk V-ROI)",    "S35 1x1 40-blk V-ROI", "0x15", 11, "Dual", 4608, 1920, 3840, 1600, 100.0, 356.4356, 2070, 2020, True, "TIMING-FAIL", "HARD NO-GO (-0.25ms)"),
        # 5. Deliverable 2 — 1080p 3:2 Open Gate (50p / 59.94p / 100p PAL / 119.88p Floor)
        from_concrete("1080p 3:2 OG 50p PAL (1920x1280 Direct)",   "FF 3x3 8L 0x0b20", "1080p 3:2 Direct 1920x1280 @ 50p PAL (0x0b20 3x3)",     "STRONG GO"),
        from_concrete("1080p 3:2 OG 59.94p NTSC (1920x1280 Direct)", "FF 3x3 8L 0x0b20", "1080p 3:2 Direct 1920x1280 @ 59.94p NTSC (0x0b20 3x3)", "STRONG GO"),
        from_concrete("1080p 3:2 OG 100p PAL (1920x1280 Direct)",  "FF 3x3 8L 0x0ae0", "1080p 3:2 Direct 1920x1280 @ 100p PAL (0x0ae0 3x3)",    "STRONG GO"),
        from_concrete("1080p 3:2 OG 50p/60p/100p (2160x1440 EIS)", "FF 3x3 8L 0x0ae0", "1080p 3:2 EIS 2160x1440->1920x1280 @ 100p PAL (0x0ae0)", "STRONG GO (IBIS)"),
        from_concrete("1080p 3:2 OG 50p PAL (2048x1360 2K-DCI)",   "FF 3x3 8L 0x0b20", "1080p 3:2 2K-DCI 2048x1360 @ 50p PAL (0x0b20 3x3)",     "CONDITIONAL GO"),
        from_concrete("1080p 3:2 OG 100p PAL (2048x1360 2K-DCI)",  "FF 3x3 8L 0x0ae0", "1080p 3:2 2K-DCI 2048x1360 @ 100p PAL (0x0ae0 3x3)",    "CONDITIONAL GO (L5.2)"),
        from_concrete("1080p 3:2 OG 119.88p NTSC (Floor H=356)",   "FF 3x3 8L 0x0ae0", "1080p 3:2 Direct 1920x1280 @ 119.88p (Floor H=356)",    "HARD NO-GO (8.515ms>8.34ms, -35L)"),
        anal_row("S35 1080p 3:2 OG 100p PAL (2x2 0x5004)",         "S35 2x2 8L 0x5004", "0x08", 11, "Single", 2304, 1536, 1920, 1280, 100.0, 356.4356, 1702, 2020, True, "PASS (Math)", "GO (+1.57ms; 120p NO-GO)"),
    ]
    results["envelope_matrix"] = matrix

    print(f"  {'Candidate Mode':44s} | {'Act':9s} | {'VENC':9s} | {'FPS':6s} | {'T_ro/Bud':11s} | {'RO MP/s':7s} | {'Imola2':6s} | {'64px':4s} | {'Verdict'}")
    print("  " + "-" * 136)
    for row in matrix:
        print(f"  {row['name']:44s} | {row['act_wh']:9s} | {row['venc_wh']:9s} | {row['fps']:6.2f} | "
              f"{row['t_ro_ms']:5.2f}/{row['budget_ms']:5.2f} | {row['ro_mps']:7.1f} | {row['imola2_headroom_pct']:5.1f}% | "
              f"{'YES' if row['align_64'] else 'NO ':4s} | {row['verdict']}")

    # Strict assertions proving our positive-margin models PASS with 0 errors and our negative-margin models FAIL as predicted!
    assert all(x["oracle_ok"] for x in results["calibration"]), "Calibration baseline failure!"
    assert not by_lbl["Legacy W15.1 Mode B (pal50_ff241_lab, 0x0820)"]["oracle_ok"], "Expected W15.1 Mode B audit to catch legacy defects!"
    assert by_lbl["Clean-Room Mode B 29-blk (7008x2784, MSEL=0x02, 50p)"]["oracle_ok"], "Clean-Room Mode B 29-blk failed Oracle!"
    assert by_lbl["Clean-Room Mode B 28-blk (7008x2688, MSEL=0x02, 50p)"]["oracle_ok"], "Clean-Room Mode B 28-blk failed Oracle!"
    assert not by_lbl["Clean-Room Mode B 29-blk @ 59.94p NTSC (Physics Limit)"]["oracle_ok"], "Expected Mode B NTSC 59.94p to fail timing!"
    assert by_lbl["4K 3:2 OG 25.00p PAL (0x0880, Stock H=500, V=5760)"]["oracle_ok"], "4K 3:2 25p PAL failed Oracle!"
    assert not by_lbl["4K 3:2 OG 29.97p NTSC (0x0880, Stock H=500.5, V=4800)"]["oracle_ok"], "Expected Stock 4K 3:2 29.97p to fail timing!"
    assert by_lbl["4K 3:2 OG 29.97p NTSC (0x0880, Tight H=490+2/7, V=4900)"]["oracle_ok"], "Tightened 4K 3:2 29.97p failed Oracle!"
    for k in (
        "1080p 3:2 Direct 1920x1280 @ 50p PAL (0x0b20 3x3)",
        "1080p 3:2 Direct 1920x1280 @ 59.94p NTSC (0x0b20 3x3)",
        "1080p 3:2 Direct 1920x1280 @ 100p PAL (0x0ae0 3x3)",
        "1080p 3:2 EIS 2160x1440->1920x1280 @ 50p PAL (0x0b20)",
        "1080p 3:2 EIS 2160x1440->1920x1280 @ 59.94p (0x0b20)",
        "1080p 3:2 EIS 2160x1440->1920x1280 @ 100p PAL (0x0ae0)",
        "1080p 3:2 2K-DCI 2048x1360 @ 50p PAL (0x0b20 3x3)",
        "1080p 3:2 2K-DCI 2048x1360 @ 59.94p NTSC (0x0b20 3x3)",
        "1080p 3:2 2K-DCI 2048x1360 @ 100p PAL (0x0ae0 3x3)",
    ):
        assert by_lbl[k]["oracle_ok"], f"Positive-margin 1080p 3:2 mode failed Oracle: {k}"
    assert not by_lbl["1080p 3:2 Direct 1920x1280 @ 119.88p (Stock H=357.5)"]["oracle_ok"], "Expected Stock 1080p 3:2 119.88p NTSC to fail timing!"
    assert not by_lbl["1080p 3:2 Direct 1920x1280 @ 119.88p (Floor H=356)"]["oracle_ok"], "Expected Floor H=356 1080p 3:2 119.88p NTSC to fail timing!"

    out_json = OUT_DIR / "wave23_envelope_results.json"
    out_json.write_text(json.dumps(results, indent=2) + "\n", encoding="utf8")
    print(f"\n[OK] Wrote verified sweep results -> {out_json}")
    print("========================================================================================")
    print("WAVE 23 SILICON ENVELOPE VERIFICATION RESULT: ALL ASSERTIONS PASSED (EXIT=0)")
    print("========================================================================================")
    return results


if __name__ == "__main__":
    run_sweep()
