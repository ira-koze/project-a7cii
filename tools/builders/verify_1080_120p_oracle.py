#!/usr/bin/env python3
"""
verify_1080_120p_oracle.py — Wave 28 Concrete ARMv7-R Silicon Oracle Assault on 1080p 3:2 @ 119.88p NTSC / 100p PAL
Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, IMX710 + BIONZ XR + Imola2 VENC)

Clean-room portable module (uses `_paths.py` for firmware and sibling oracle imports).
Strictly offline RAM-model verification — ZERO hardware or kit/test mutations.
"""
from __future__ import annotations

import sys as _sys_p
from pathlib import Path as _Path_p
if str(_Path_p(__file__).resolve().parent) not in _sys_p.path:
    _sys_p.path.insert(0, str(_Path_p(__file__).resolve().parent))
import _paths  # noqa: E402
_paths.ensure_sys_paths()

import json
import struct

import cp_oracle as co  # noqa: E402
import verify_wave23_envelope as w23  # noqa: E402

OUT_DIR = _paths.work_dir("verify_1080_120p_oracle")
CPAPP_P = _paths.CPAPP
AVCAM_P = _paths.AVCAM

BASE    = co.CP_BASE
MCLK_HZ = co.MCLK_HZ
pk      = w23.pk
upk     = w23.upk


def synth_single_core_0ae0_head(
    cp: bytes,
    act_w: int,
    act_h: int,
    v_m: int,
    x_in_m: int,
    dw: int,
    x_crop_start: int,
    v_ob: int,
    v_ob_cl: int,
    h_ob_l: int,
    zaf_h: int,
    r000e: int,
    crop_y: int,
    lrc_w: int,
    lrc_h: int,
    is_msel08: bool = False,
) -> tuple[list[int], int, int]:
    """Synthesizes Single-Core Video CamCore Head from Stock 0x0ae0 (0x00D59388, 2334x1314, w_pipe=2368).
    Supports BOTH MSEL=0x09 (3x3 V-ROI + H-crop) and MSEL=0x08 (2x2 V-ROI + H-crop),
    calibrated directly against Stock 0x0ae0 vs Stock 0x0ae1 (dw=-768) and Stock 0x5004 (h_ob_l=8, v_ob=14).
    """
    w = w23.get_words(cp, 0x00D59388, 750)
    assert (dw % 64) == 0, f"dw={dw} must be multiple of 64 for RDC EncType=6!"
    assert (v_m & 1) == 0 and (x_in_m & 1) == 0, "Bayer parity violation!"
    dw2 = dw // 2
    dw4 = dw // 4
    w_pipe = 2368 + dw
    w_mid  = 2338 + dw
    assert w_pipe <= 2944 and (w_pipe % 64) == 0
    assert w_mid == act_w + 2 * x_in_m, f"w_mid={w_mid} != act_w({act_w}) + 2*x_in_m({x_in_m})"

    h_mid  = act_h + 2 * v_m
    h_in   = h_mid + v_ob
    dh_mid = h_mid - 1322
    dh_in  = h_in  - 1332
    dv_top = v_ob  - 10

    def set_w(off: int, hi: int, lo: int):
        w[off // 4] = pk(hi, lo)

    def add_hl(off: int, dhi: int, dlo: int):
        hi, lo = upk(w[off // 4])
        w[off // 4] = pk(hi + dhi, lo + dlo)

    for off in (0x004, 0x088):
        add_hl(off, dh_in, dw)
    for off in (0x008, 0x08C):
        set_w(off, v_ob, 0x0050)
    for off in (0x010, 0x094):
        set_w(off, v_ob + v_m, 0x0050 + x_in_m)
    for off in (0x00C, 0x028, 0x030, 0x04C, 0x054, 0x064, 0x06C, 0x090, 0x0AC, 0x0B4,
                0x0C4, 0x0CC, 0x0DC, 0x0E4, 0x0FC, 0x104, 0x114, 0x11C, 0x12C, 0x134,
                0x148, 0x150, 0x160, 0x168):
        add_hl(off, dh_mid, dw)
    for off in (0x014, 0x038, 0x05C, 0x074, 0x098, 0x0BC, 0x0D4, 0x0EC, 0x10C, 0x124,
                0x13C, 0x158, 0x170):
        set_w(off, act_h, act_w)
    for off in (0x034, 0x058, 0x070, 0x0B8, 0x0D0, 0x0E8, 0x108, 0x120, 0x138, 0x16C):
        set_w(off, v_m, x_in_m)
    set_w(0x154, v_m, x_in_m + 16)
    for off in (0x018, 0x09C):
        set_w(off, h_ob_l, 0)
    for off in (0x01C, 0x0A0):
        set_w(off, 0x0022, 0x0050 - h_ob_l)
    for off in (0x020, 0x0A4):
        set_w(off, v_ob_cl, w_mid)
    for off in (0x044, 0x080):
        set_w(off, 0, w_mid)

    set_w(0x1DC, zaf_h + 4, 0x0DC8)
    set_w(0x1E4, zaf_h,     0x0DC0)
    set_w(0x1EC, zaf_h,     0x0DBC)
    set_w(0x204, 0x0DC0,    r000e)
    w[0x208 // 4] = zaf_h
    set_w(0x20C, 0x0DC0,    r000e)
    w[0x210 // 4] = pk(2, zaf_h)
    set_w(0x214, 0x0DBC,    r000e)
    w[0x218 // 4] = zaf_h

    set_w(0x238, 0x0050, h_in)
    set_w(0x23C, w_mid,  0)
    w[0x240 // 4] = v_ob_cl
    w290   = zaf_h + (27 if is_msel08 else 25)
    w310   = w290 + 28
    w314lo = w310 + v_ob - 1
    w318   = w310 + v_ob
    w31clo = w310 + h_in - 1
    vtot   = w31clo + 2
    w[0x290 // 4] = w290
    w[0x2A0 // 4] = vtot
    set_w(0x2B4, w318, 0x001A if is_msel08 else 0x0018)
    set_w(0x300, 0x01C1, vtot - 1)
    set_w(0x30C, 0x01B9, w31clo)
    w[0x310 // 4] = w310
    set_w(0x314, 0x01B9, w314lo)
    w[0x318 // 4] = w318
    set_w(0x31C, 0x01B9, w31clo)
    set_w(0x320, 0x0001, w310)
    set_w(0x32C, w31clo, 0x0001)

    set_w(0x338, h_ob_l - 1, 0)
    x_crop_end = x_crop_start + w_mid - 1
    assert x_crop_start >= h_ob_l and x_crop_end <= 3535, f"H-crop [{x_crop_start}..{x_crop_end}] out of [h_ob_l..3535]!"
    set_w(0x33C, x_crop_end, x_crop_start)
    set_w(0x348, x_crop_start, 0)
    set_w(0x354, x_crop_end, x_crop_start)
    set_w(0x360, x_crop_start, 0)

    for off in (0x384, 0x394, 0x39C, 0x3A0, 0x3FC, 0x404, 0x40C, 0x414, 0x41C, 0x424,
                0x42C, 0x430, 0x434, 0x438, 0x43C, 0x440, 0x448):
        add_hl(off, dw4, dh_in)
    add_hl(0x38C, dw4, dv_top)
    w[0x390 // 4] = v_ob
    set_w(0x3A8, 0x0013, h_ob_l // 4)
    add_hl(0x3B0, dw4, dw4)
    set_w(0x3C4, h_ob_l, 0)
    set_w(0x3CC, h_ob_l - 1, 0)
    set_w(0x3E4, h_ob_l - 1, 0)
    add_hl(0x3D0, dw, 0)
    add_hl(0x3E8, dw, 0)
    for off in (0x408, 0x410, 0x418, 0x420, 0x444):
        add_hl(off, 0, dv_top)
    for off in (0x44C, 0x450):
        add_hl(off, 0, dh_in)
    w[0x458 // 4] = v_ob
    w[0x460 // 4] += (dw // 8)
    add_hl(0x48C, dh_mid, 0)
    for off in (0x494, 0x4A4, 0x4B4):
        w[off // 4] += dw2
    for off in (0x498, 0x4A8, 0x4B8):
        w[off // 4] = v_ob // 2
    for off in (0x49C, 0x4AC, 0x4BC):
        w[off // 4] = h_in // 2

    for off in (0x4C0, 0x4C8, 0x4D0):
        add_hl(off, dw4, dh_mid)
    for off in (
        0x4D8, 0x4E0, 0x4E8, 0x550, 0x558, 0x560, 0x568, 0x56C, 0x570,
        0x62C, 0x634, 0x63C, 0x644, 0x64C, 0x650, 0x658, 0x660, 0x668,
        0x6C8, 0x6D0, 0x6D8, 0x6DC, 0x6E0, 0x6E4,
        0x724, 0x72C, 0x734, 0x738, 0x73C,
        0x9DC, 0x9E4, 0x9EC, 0x9F4, 0x9FC, 0xA00, 0xA08, 0xA10, 0xA18,
        0xA7C, 0xA84, 0xA8C, 0xA94, 0xA9C, 0xAA0, 0xAA8, 0xAB0, 0xAB8,
        0xB1C, 0xB24, 0xB2C, 0xB34, 0xB3C, 0xB40, 0xB48, 0xB50, 0xB58,
    ):
        add_hl(off, dw2, dh_mid)
    for off in (0x4F8, 0x4FC):
        add_hl(off, dw, dh_mid)
    for off in (0x564, 0xB44):
        add_hl(off, 0, dh_mid)
    for off in (0x580, 0x708, 0x718, 0x750, 0x75C):
        add_hl(off, dh_mid, 0)
    for off in (0x590, 0x594):
        hi, _ = upk(w[off // 4])
        set_w(off, hi + dw4, h_mid // 4)
    set_w(0x59C, w_pipe, (w_pipe * 7) // 2)
    for off in (0x5A8, 0x6A0, 0x6A4, 0x6B0, 0x6B8, 0x6C0,
                0xA50, 0xA54, 0xA60, 0xA68, 0xA70,
                0xAF0, 0xAF4, 0xB00, 0xB08, 0xB10,
                0xB90, 0xB94, 0xBA0, 0xBA8, 0xBB0):
        w[off // 4] += dw2
    for off in (0x66C, 0x6F0, 0x748):
        add_hl(off, dw2, 0)
    for off in (0x704, 0x74C):
        w[off // 4] += dw
    add_hl(0x77C, dw, dh_mid)

    h_half_mid = h_mid // 2
    h_half_top = (h_half_mid + 7) & ~7
    for off in (0x698, 0xA48, 0xAE8, 0xB88):
        w[off // 4] = h_half_top
    for off in (0x6B4, 0x6BC, 0xA64, 0xA6C, 0xB04, 0xB0C, 0xBA4, 0xBAC):
        w[off // 4] = h_half_mid

    w[0x95C // 4] = pk(crop_y, 0x0101)

    dlw  = lrc_w - 1920
    dlw2 = (lrc_w // 2) - (1920 // 2)
    dlh  = lrc_h - 1080
    lrc_h_in = lrc_h + 4
    set_w(0x178, lrc_h_in, lrc_w)
    set_w(0x180, lrc_h_in, lrc_w)
    set_w(0x184, 0x0002, 0x0000)
    for off in (0x188, 0x194, 0x19C, 0x1A4, 0x930):
        set_w(off, lrc_h, lrc_w)
    qw = lrc_w // 4
    qh = lrc_h // 4
    qw_a = (qw + 3) & ~3
    for off in (0x1AC, 0x1C4):
        set_w(off, qh, qw_a)
    for off in (0x1B4, 0x1BC, 0x1CC, 0x1D4):
        set_w(off, qh, qw)
    set_w(0x780, lrc_w, lrc_h_in)

    h_scale, v_scale, l788, v78c, _ = w23.sony_lrc_exact(
        act_w=act_w, act_h=act_h, lrc_w=lrc_w, lrc_h=lrc_h,
        x_in_start=x_in_m, y_in_start=v_m, x_out_start=0, y_out_start=2,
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
    dqw = qw - 480
    dqh = qh - 270
    for off in (0x8F8, 0x900, 0x908, 0x910):
        add_hl(off, dqw, dqh)
    add_hl(0x90C, 0, dqh)
    add_hl(0x918, dqh, 0)
    add_hl(0x92C, dqh, dqw)
    w[0x93C // 4] = qw
    return w, vtot, w318


def build_cand_a_sites(
    cp: bytes, base_ram: bytearray, base_meta: dict,
    e_blk: int, act_w: int, act_h: int, dw: int, x_in_m: int,
    is_pal: bool, use_h356_floor: bool = False,
) -> list[dict]:
    v_m = 4
    v_ob = 10
    h_mid = act_h + 2 * v_m
    h_in  = h_mid + v_ob
    crop_y = 781 - v_m - (act_h // 2)
    za4 = 3 * crop_y + 1
    r0006_07 = za4 + 76
    assert (r0006_07 % 6) == 5 and (r0006_07 % 4) == 3, f"r0006_07={r0006_07} phase violation!"
    r0008_09 = (h_mid + 2 + 2) // 2
    r000e = e_blk
    r0010 = 49 - e_blk
    r0019 = 59 - e_blk
    zaf_h = 2 * r0010 - 1

    spi = w23.get_spi_col(cp, 3)
    spi[2]   = 0x05
    spi[3]   = r0006_07 & 0xFF
    spi[4]   = (r0006_07 >> 8) & 0xFF
    spi[5]   = r0008_09 & 0xFF
    spi[6]   = (r0008_09 >> 8) & 0xFF
    spi[7]   = r000e
    spi[8]   = r0010
    spi[10]  = r0019
    spi[28]  = 0x00
    spi[108] = 0x03
    spi[118] = 0x00

    x_crop_start = 12 + (-dw // 2)
    assert (x_crop_start & 1) == 0
    crop_x = (2334 - act_w) // 2
    assert (crop_x & 1) == 0

    crop = w23.get_row(cp, co.ADDR_IMX710_CROP_TBL, 20, 11)
    struct.pack_into("<IHHHH", crop, 0, 18, crop_x, crop_y, 0, 0)
    struct.pack_into("<H", crop, 18, r000e)
    meta = w23.get_row(cp, co.ADDR_IMX710_META_TBL, 28, 11)
    zalign = w23.get_row(cp, co.ADDR_IMX710_ZAF_ALIGN, 14, 11)
    struct.pack_into("<HHH", zalign, 6, 3 * crop_x + 4, za4, 1)
    struct.pack_into("<H", zalign, 12, 19 + 48 * r000e)
    tbl_b = w23.get_row(cp, co.ADDR_IMX710_TBL_B, 28, 6)
    struct.pack_into("<I", tbl_b, 0, 0)
    stride = w23.get_row(cp, co.ADDR_IMX710_TBL_STRIDE, 12, 11)

    if use_h356_floor:
        ntsc_hv = bytearray(struct.pack("<IIBBBBIIBBBB", 356, 1687, 1, 60, 1, 0, 356, 1687, 1, 60, 1, 0))
    else:
        ntsc_hv = w23.get_row(cp, co.ADDR_IMX710_NTSC_HV, 24, 11)
    pal_hv = w23.get_row(cp, co.ADDR_IMX710_PAL_HV, 24, 11)

    win0 = w23.get_row(cp, co.ADDR_IMX710_WIN0_TBL, 38, 11)
    left_pad = x_crop_start - 4
    right_pad = 3536 - (4 + left_pad + x_in_m + act_w + x_in_m)
    struct.pack_into("<HHHHHH", win0, 2, 4, left_pad, x_in_m, act_w, x_in_m, right_pad)
    struct.pack_into("<HHH", win0, 24, v_m, act_h, v_m)
    w0_t = struct.unpack("<19H", win0)
    assert sum(w0_t[1:8]) == 3536 and sum(w0_t[11:16]) == 2 * r0008_09

    win1 = w23.get_row(cp, co.ADDR_IMX710_WIN1_TBL, 38, 11)
    struct.pack_into("<H", win1, 26, zaf_h)
    zaf_out = w23.get_row(cp, co.ADDR_IMX710_ZAF_OUT, 16, 11)
    ro = w23.get_row(cp, co.ADDR_IMX710_RO_TBL, 20, 11)
    struct.pack_into("<HHHHH", ro, 8, r0019, 6, 2500, 0, (h_in // 2) + 24)

    cc_s, vtot, w318 = synth_single_core_0ae0_head(
        cp, act_w=act_w, act_h=act_h, v_m=v_m, x_in_m=x_in_m, dw=dw,
        x_crop_start=x_crop_start, v_ob=v_ob, v_ob_cl=8, h_ob_l=4,
        zaf_h=zaf_h, r000e=r000e, crop_y=crop_y, lrc_w=1920, lrc_h=1280, is_msel08=False,
    )
    zaf_n = w23.synth_zaf_3516_clean(cp, 0x00D6C240, zaf_h, r000e, vtot, w318, alt_mode=False, a4_offset=25)
    alt_vtot = vtot + zaf_h - 25
    alt_c8_hi = w318 + zaf_h - 25
    zaf_a = w23.synth_zaf_3516_clean(cp, 0x00D6C4B0, zaf_h, r000e, alt_vtot, alt_c8_hi, alt_mode=True)

    return w23.make_inmemory_mode_patch_sites(
        base_ram, base_meta, target_mode_id=0x0AE0, target_idx=11,
        spi_col_bytes=bytes(spi),
        new_crop=bytes(crop), new_meta=bytes(meta), new_zalign=bytes(zalign),
        new_tbl_b=bytes(tbl_b), new_stride=bytes(stride),
        new_ntsc_hv=bytes(ntsc_hv), new_pal_hv=bytes(pal_hv),
        new_win0=bytes(win0), new_win1=bytes(win1), new_zaf_out=bytes(zaf_out), new_ro=bytes(ro),
        head_l_words=cc_s, head_r_words=None, zaf_n_words=zaf_n, zaf_a_words=zaf_a,
        new_zpd_val=2, is_pal=is_pal,
    )


def build_cand_b_single_core_sites(
    cp: bytes, base_ram: bytearray, base_meta: dict, is_pal: bool,
) -> list[dict]:
    spi = w23.get_spi_col(cp, 10)
    spi[3], spi[4] = 0xB3, 0x03
    spi[5], spi[6] = 0xE3, 0x02
    spi[7], spi[8], spi[10] = 18, 31, 41
    spi[28], spi[108], spi[118] = 0x00, 0x03, 0x00

    act_w, act_h = 2190, 1460
    v_m, x_in_m  = 6, 10
    dw           = -128
    v_ob, v_ob_cl, h_ob_l = 14, 10, 8
    zaf_h, r000e = 61, 18
    crop_x = 656
    crop_y = (2336 - act_h) // 2
    x_crop_start = 666

    crop = bytearray(20)
    struct.pack_into("<IHHHH", crop, 0, 4, crop_x, crop_y, 0, 0)
    struct.pack_into("<HH", crop, 16, 0xFFFF, r000e)
    meta = w23.get_row(cp, co.ADDR_IMX710_META_TBL, 28, 11)
    struct.pack_into("<HH", meta, 6, 3, 3)
    zalign = w23.get_row(cp, co.ADDR_IMX710_ZAF_ALIGN, 14, 5)
    struct.pack_into("<HHH", zalign, 6, 2 * crop_x, 873, 1)
    struct.pack_into("<H", zalign, 12, 883)
    tbl_b = w23.get_row(cp, co.ADDR_IMX710_TBL_B, 28, 5)
    struct.pack_into("<I", tbl_b, 0, 0)
    stride = struct.pack("<III", 0, 2, 1120)
    ntsc_hv = w23.get_row(cp, co.ADDR_IMX710_NTSC_HV, 24, 11)
    pal_hv  = w23.get_row(cp, co.ADDR_IMX710_PAL_HV,  24, 11)

    win0 = w23.get_row(cp, co.ADDR_IMX710_WIN0_TBL, 38, 5)
    left_pad = x_crop_start - h_ob_l
    right_pad = 3536 - (h_ob_l + left_pad + x_in_m + act_w + x_in_m)
    struct.pack_into("<HHHHHH", win0, 2, h_ob_l, left_pad, x_in_m, act_w, x_in_m, right_pad)
    struct.pack_into("<HHH", win0, 24, v_m, act_h, v_m)
    w0_t = struct.unpack("<19H", win0)
    assert sum(w0_t[1:8]) == 3536 and sum(w0_t[11:16]) == 1478

    win1 = w23.get_row(cp, co.ADDR_IMX710_WIN1_TBL, 38, 5)
    struct.pack_into("<H", win1, 26, zaf_h)
    zaf_out = w23.get_row(cp, co.ADDR_IMX710_ZAF_OUT, 16, 5)
    ro = w23.get_row(cp, co.ADDR_IMX710_RO_TBL, 20, 11)
    struct.pack_into("<HHHHH", ro, 8, 41, 6, 2500, 0, 775)

    cc_s, vtot, w318 = synth_single_core_0ae0_head(
        cp, act_w=act_w, act_h=act_h, v_m=v_m, x_in_m=x_in_m, dw=dw,
        x_crop_start=x_crop_start, v_ob=v_ob, v_ob_cl=v_ob_cl, h_ob_l=h_ob_l,
        zaf_h=zaf_h, r000e=r000e, crop_y=crop_y, lrc_w=1920, lrc_h=1280, is_msel08=True,
    )
    zaf_n = w23.synth_zaf_3516_clean(cp, 0x00D6DAA0, zaf_h, r000e, vtot, w318, alt_mode=False, a4_offset=27)
    alt_vtot = vtot + zaf_h - 27
    alt_c8_hi = (2 * zaf_h) + 42
    zaf_a = w23.synth_zaf_3516_clean(cp, 0x00D6DD10, zaf_h, r000e, alt_vtot, alt_c8_hi, alt_mode=True)

    return w23.make_inmemory_mode_patch_sites(
        base_ram, base_meta, target_mode_id=0x0AE0, target_idx=11,
        spi_col_bytes=bytes(spi),
        new_crop=bytes(crop), new_meta=bytes(meta), new_zalign=bytes(zalign),
        new_tbl_b=bytes(tbl_b), new_stride=bytes(stride),
        new_ntsc_hv=bytes(ntsc_hv), new_pal_hv=bytes(pal_hv),
        new_win0=bytes(win0), new_win1=bytes(win1), new_zaf_out=bytes(zaf_out), new_ro=bytes(ro),
        head_l_words=cc_s, head_r_words=None, zaf_n_words=zaf_n, zaf_a_words=zaf_a,
        new_zpd_val=6, is_pal=is_pal,
    )


def inspect_avcam_120p_hd(av: bytes) -> dict:
    prof_by_key = {}
    for poff in range(0x3A901C, 0x3D501C, 0x100):
        if poff + 0x100 > len(av):
            break
        k = struct.unpack_from("<I", av, poff + 0x20)[0]
        w, h = struct.unpack_from("<HH", av, poff + 0x04)
        if k and w in (1280, 1920, 3840, 4096, 5760):
            prof_by_key[k] = poff
    D0 = 0x39188C
    key_users = {}
    for idx in range(700):
        base = D0 + idx * 0x90
        if base + 0x90 > len(av):
            break
        k = struct.unpack_from("<I", av, base + 0x28)[0]
        if k:
            key_users.setdefault(k, []).append(idx)
    xavc_s = []
    xavc_hs = []
    for idx in range(700):
        base = D0 + idx * 0x90
        if base + 0x90 > len(av):
            break
        f0, f4, f8 = struct.unpack_from("<III", av, base)
        w, h = struct.unpack_from("<HH", av, base + 0x7E)
        k = struct.unpack_from("<I", av, base + 0x28)[0]
        if f4 == 0 and f8 in (6, 8) and (w, h) == (1920, 1080):
            poff = prof_by_key[k]
            row = {
                "idx": idx, "f0": f"0x{f0:02x}", "f8": f8,
                "fps": 119.88 if f8 == 6 else 100.0,
                "c38": struct.unpack_from("<I", av, base + 0x38)[0],
                "c3c": struct.unpack_from("<I", av, base + 0x3C)[0],
                "esram": f"0x{struct.unpack_from('<I', av, poff + 0x4C)[0]:x}",
                "avc_lv": f"0x{av[poff + 0xA7]:02x}",
                "hevc_lv": f"0x{av[poff + 0x9E]:02x}",
                "key": f"0x{k:x}", "poff": f"0x{poff:x}",
                "exclusive": len(key_users[k]) == 1,
            }
            if f0 == 0x04:
                xavc_s.append(row)
            elif f0 == 0x0E:
                xavc_hs.append(row)
    return {
        "xavc_s_free_hd_120p_100p_count": len(xavc_s),
        "xavc_s_all_exclusive": all(r["exclusive"] for r in xavc_s),
        "xavc_s_all_1core": all(r["c38"] == 0 for r in xavc_s),
        "xavc_s_rows": xavc_s,
        "xavc_hs_hd_120p_100p_count": len(xavc_hs),
        "xavc_hs_all_exclusive": all(r["exclusive"] for r in xavc_hs),
        "stock_1core_max_mps_verified": 497.17,
        "target_1920x1280_11988p_mps": round(1920 * 1280 * (120000 / 1001) / 1e6, 2),
        "target_1920x1280_100p_mps": round(1920 * 1280 * 100.0 / 1e6, 2),
    }


def main():
    cp = CPAPP_P.read_bytes()
    av = AVCAM_P.read_bytes()
    base_ram, base_meta = co.build_base_cp_ram()

    print("=" * 116)
    print("WAVE 28 CONCRETE ARMv7-R SILICON ORACLE ASSAULT — 1080p 3:2 @ 119.88p NTSC / 100p PAL (Ver. 2.01)")
    print("=" * 116)

    cases = [
        ("S0",    "Stock 0x0ae0 16:9 FHD 119.88p (MSEL=0x13 2334x1314)",        0x0AE0, None, False, 120000/1001, 1920, 1080),
        ("F1",    "Prior No-Go Full 3x3 NO-ROI @ Stock H=357.5 (2334x1554)",   0x0AE0, w23.build_1080_3x2_sites(cp, base_ram, base_meta, 0x0AE0, 11, 1920, 1280, False, False), False, 120000/1001, 1920, 1280),
        ("F2",    "Prior No-Go Full 3x3 NO-ROI @ Floor H=356.017 (2334x1554)", 0x0AE0, w23.build_1080_3x2_sites(cp, base_ram, base_meta, 0x0AE0, 11, 1920, 1280, False, True),  False, 120000/1001, 1920, 1280),
        ("A1",    "Cand A 3x3 V-ROI E=2 (2230x1486, 95.5% FF) @ H=356.017",    0x0AE0, build_cand_a_sites(cp, base_ram, base_meta, 2, 2230, 1486, -64,  22, False, True),  False, 120000/1001, 1920, 1280),
        ("A2",    "Cand A 3x3 V-ROI E=3 (2182x1454, 93.5% FF) @ Stock H=357.5",0x0AE0, build_cand_a_sites(cp, base_ram, base_meta, 3, 2182, 1454, -128, 14, False, False), False, 120000/1001, 1920, 1280),
        ("A3",    "Cand A 3x3 V-ROI E=3 (2182x1454, 93.5% FF) @ H=356.017",    0x0AE0, build_cand_a_sites(cp, base_ram, base_meta, 3, 2182, 1454, -128, 14, False, True),  False, 120000/1001, 1920, 1280),
        ("A4",    "Cand A 3x3 V-ROI E=4 (2134x1422, 91.4% FF) @ Stock H=357.5",0x0AE0, build_cand_a_sites(cp, base_ram, base_meta, 4, 2134, 1422, -192,  6, False, False), False, 120000/1001, 1920, 1280),
        ("A4P",   "Cand A 3x3 V-ROI E=4 (2134x1422, 91.4% FF) @ PAL 100p",     0x0AE0, build_cand_a_sites(cp, base_ram, base_meta, 4, 2134, 1422, -192,  6, True,  False), True,  100.0,       1920, 1280),
        ("B1-SC", "Cand B 2x2 V-ROI 1460 SC 0x0ae0 (2190x1460, 62.5% FF) NTSC",0x0AE0, build_cand_b_single_core_sites(cp, base_ram, base_meta, False), False, 120000/1001, 1920, 1280),
        ("B1-P",  "Cand B 2x2 V-ROI 1460 SC 0x0ae0 (2190x1460, 62.5% FF) PAL", 0x0AE0, build_cand_b_single_core_sites(cp, base_ram, base_meta, True),  True,  100.0,       1920, 1280),
    ]

    out_rows = []
    for cid, label, mid, sites, is_pal, fps, vw, vh in cases:
        r = w23.evaluate_invariants_a_through_p(
            base_ram, base_meta, mid, sites, is_pal, fps, vw, vh, allow_lrc_h_below_2160=True,
        )
        n_err = len(r["base_oracle_viols"]) + len(r["invar_errs"])
        n_wrn = len(r["invar_warns"])
        status = "PASS (0E/0W)" if (n_err == 0 and n_wrn == 0) else (f"WARN (0E/{n_wrn}W)" if n_err == 0 else f"FAIL ({n_err}E/{n_wrn}W)")
        r["case_id"] = cid
        r["label"]   = label
        r["status"]  = status
        out_rows.append(r)
        print(f"  [{status:13s}] {cid:5s} {label:55s} | {r['act_wh']:9s}->{r['lrc_wh']:9s} | "
              f"S3={r['s3_live']:4d} T_ro={r['t_ro_s3_ms']:5.3f}/{r['budget_ms']:5.3f}ms ({r['margin_ms']:+6.3f}ms,{r['margin_lines']:+4d}L) | "
              f"ZAF_A={r['zaf_alt_vtot']}/{r['vmax_eff']} | sc={r['scale_q12']} mR={r['margin_r_px']} mV={r['margin_v_px']}")

    _, _, l788_b2a, _, _ = w23.sony_lrc_exact(
        act_w=2190, act_h=1460, lrc_w=1920, lrc_h=1280,
        x_in_start=12 + (3504 - 2190) // 2, y_in_start=6, x_out_start=0, y_out_start=2, is_dual=False,
    )
    av_audit = inspect_avcam_120p_hd(av)
    out_doc = {
        "target": "Sony ILCE-7CM2 (a7C II, Ver. 2.01)",
        "cases": out_rows,
        "lrc_only_hcrop_proof": {
            "act_w": 2190, "sensor_w": 3504, "x_in_start_needed": 669,
            "l788_q12": f"0x{l788_b2a:x}", "exceeds_16bit_l788_limit": l788_b2a > 0xFFFF,
        },
        "avcam_audit": av_audit,
    }
    out_p = OUT_DIR / "wave28_1080_120p_oracle.json"
    out_p.write_text(json.dumps(out_doc, indent=2) + "\n", encoding="utf8")
    print(f"\n[OK] Wrote {out_p}")


if __name__ == "__main__":
    main()
