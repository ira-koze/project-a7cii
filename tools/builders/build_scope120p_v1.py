"""Clean-Room Builder for Wave 22 Opt-In Lab R&D:
Non-Licensed 100.00% Full-Frame 2x2-Binned 2.40:1 CinemaScope @ 119.88p (NTSC) / 100.00p (PAL).

Strictly volatile RAM-only (0 NAND, 0 NVRAM, 0 appFw.so, 0 LICENSE_TYPE_* bypasses, <= 65,520 B, DT_SONAME=libJit.so).
NEVER touches USB or connected hardware.

Builds BOTH paired modules:
  1. scope120p_cp_c2_v1   (Level 16/17, cpapp-b.bin):
     - Hooks ONLY Sony's stock FREE XAVC S HD 120p/100p path (0x00b29cba -> 0x0ae0), redirecting it to
       Native Dual-Core 0x0b21 (idx=26, already Dual-Core in boot ZIT & CamCore_Routing) with 8-lane
       MODE_SEL=0x08 + IMX710 V-ROI (r0005=0x05, r0006/07=947, r0008/09=739, r000e=18, r0010=31, r0019=41,
       r0111=0, r0652=3, r07d9=0 -> literal 100.00% FF 3504x1460 active, zaf_h=61, T_ro=7.95 ms < 8.34 ms NTSC /
       7.93 ms < 10.00 ms PAL!).
     - Dual-Core CamCore HEAD_L/R: w_pipe=1792 (28x64), full_w=3584 (28x128, 100% RDC6/CamNrv aligned),
       1:1 square-pixel LRC (h_scale=3310, v_scale=3311) -> Stock 0x0880 tight (6,4) CamDev scaled by
       dlh=-632 (dqh=-158) -> 4336x1806 DMM output -> SyncRCCalc 3840x1600 + Stage-2 Aspect 12:5!
     - Strictly isolated via st->in_120p: ALL 3 Stock S35 HD 60p/30p selectors (0x00b29b84, 0x004c01fa, 0x004c071c)
       clear in_120p=0 so Stills, 24p/30p/60p, and S35 HD 60p stay 100% Stock!
     - Fits contiguously inside 0x00c2f400..0x00c2fe20 (zero collision with evffill_c2_v1 @ 0x00c2fe30, xpan_cp_c2_v1,
       focusmap_og_c2_v1, film_rolls_c2_v1, wake_heal_c2_v1!).
  2. scope120p_file_c2_v1 (Level 19/20, av-cam.bin + libmpr.so):
     - Upgrades ONLY the 4 stock FREE XAVC S HD 120p/100p descriptors (idx=10..13, shared=False, 0 LICENSE_TYPE_4K120P,
       60M/100M 4:2:0 8-bit AVC bitrates untouched) to Imola2 2CORE_ESRAM_SPEED 3840x1600 AVC High Level 6.0 (0x3c).
     - PIC AArch64 libmpr.so resolver (0x2e4700..0x2e4ab0, 0 ADRP, 0 B .data/.bss, stock elst) rewriting ONLY
       HD main stream (fr in {8, 9} = 100p PAL / 119.88p NTSC, sq_mode == 0, is_sub == 0) to 3840x1600.
"""
from __future__ import annotations

import sys as _sys_p
from pathlib import Path as _Path_p
if str(_Path_p(__file__).resolve().parent) not in _sys_p.path:
    _sys_p.path.insert(0, str(_Path_p(__file__).resolve().parent))
import _paths  # noqa: E402
_paths.ensure_sys_paths()


import hashlib
import json
import os
import struct
import subprocess
from pathlib import Path

import capstone


def _resolve_mod_root() -> Path:
    return _paths.MOD_ROOT


MOD_ROOT = _paths.MOD_ROOT
W22_DIR  = _paths.work_dir("build_scope120p_v1")
OUT_SO   = W22_DIR / "out_so"
PY       = _paths.PY
DEV_DIR  = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev"
CPAPP    = DEV_DIR / "nflasha8_unpacked" / "cpapp-b.bin"
AVCAM    = DEV_DIR / "nflasha3_unpacked" / "av-cam.bin"
LIBMPR   = DEV_DIR / "nflasha15_unpacked" / "lib" / "libmpr.so"
LIBSC_P  = DEV_DIR / "nflasha15_unpacked" / "lib" / "libsencore.so"
KIT_CT6  = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
KIT_HLP  = KIT_CT6 / "helper"

BASE                  = 0x00108000
DRV_RX_BASE           = 0x00C2F400
DRV_RX_LIMIT          = 0x00C2FE20   # Strictly < evffill_c2_v1 @ 0x00c2fe30 (16 B safety guard!)
S120_ADDR_REG         = 0x00117000
S120_REG_ON           = 0x53313230   # 'S120' armed for XAVC S HD 120p/100p
S120_REG_OFF          = 0x46460000
S120_ADDR_CFG         = 0x00117040
S120_ADDR_STATE       = 0x00117140
S120_ADDR_SPI_BASE    = 0x00117200   # STATE + 0xc0 (129 B 8-lane V-ROI SPI)
S120_ADDR_JOBS        = 0x00117300   # 4 x 16 B unpack jobs
S120_ADDR_ZPD_OPB     = 0x00117400   # Relocated RW copy of 0x00dee6b4 (31 x 8 B)
S120_ADDR_ZPD_0B21    = 0x001174DC   # Entry [27] (0x0b21) + 4
S120_ADDR_BUNDLE      = 0x00117500   # 264 B row bundle + 72 B shadow_dp template @ +264
S120_ADDR_SHADOW_TMPL = S120_ADDR_BUNDLE + 264
S120_ADDR_REC_FF      = 0x0011A800 + 30 * 0x170
S120_ADDR_CC_HEAD_L   = 0x0011D800
S120_ADDR_CC_ZAF_NORM = 0x0011F800
S120_ADDR_DELTAS      = 0x00120800
S120_ADDR_DELTAS_LIM  = 0x00123000

MPR_CAVE_BASE         = 0x2E4700
MPR_CAVE_LIMIT        = 0x2E4AB0     # Strictly < play57proxy_c2_v2 @ 0x2e4ac0

cp   = CPAPP.read_bytes()
av   = AVCAM.read_bytes()
mpr  = LIBMPR.read_bytes()
mdt  = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB)
md64 = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)


def rd(va: int, n: int) -> bytes:
    return cp[va - BASE : va - BASE + n]


def get_words(va: int, n: int) -> list[int]:
    return list(struct.unpack_from(f"<{n}I", cp, va - BASE))


def pk(hi: int, lo: int) -> int:
    return ((hi & 0xFFFF) << 16) | (lo & 0xFFFF)


def upk(w: int) -> tuple[int, int]:
    return (w >> 16) & 0xFFFF, w & 0xFFFF


def hx(b: bytes) -> str:
    return ", ".join(f"0x{x:02x}" for x in b)


def fmt16(b: bytes) -> str:
    return hx(b + b"\x00" * (16 - len(b)))


def get_spi_col(col: int) -> bytearray:
    return bytearray(rd(0x010FDCB0 + r * 0x18 + 4 + col, 1)[0] for r in range(129))


def get_spi_scope120p_8lane() -> bytearray:
    """Exact 8-lane MODE_SEL=0x08 + IMX710 V-ROI SPI (129 bytes).

    Cloned from Stock 0x5004 col 10 (proven MODE_SEL=0x08 + r0005=0x05 + full 3536px SLVS-EC width!)
    with exact -96 raw-row V-ROI step (2.000 ZAF blocks, active 3504x1460, v11_15=1478=2*739, zaf_h=61)
    and exact 8-lane SLVS-EC triplet (r0111=0x00, r0652=0x03, r07d9=0x00).
    """
    col = get_spi_col(10)
    # Prove exact register addresses before patching
    reg_checks = [
        (0,   0x011F82D6, 0x08),  # r0001 MODE_SEL
        (2,   0x011F82E6, 0x05),  # r0005 V-ROI enable
        (3,   0x011F82EA, 0x53),  # r0006 V-start lo (851 = 0x0353)
        (4,   0x011F82EE, 0x03),  # r0007 V-start hi
        (5,   0x011F82F2, 0x13),  # r0008 V-count/2 lo (787 = 0x0313)
        (6,   0x011F82F6, 0x03),  # r0009 V-count/2 hi
        (7,   0x011F830A, 0x10),  # r000e ZAF V-start blocks (16)
        (8,   0x011F8312, 0x21),  # r0010 ZAF V-count blocks (33 -> zaf_h=65)
        (10,  0x011F8336, 0x2B),  # r0019 ZAF V-end complement (59-16=43)
        (28,  0x011F845E, 0x01),  # r0111 6L->8L
        (108, 0x011F8672, 0x00),  # r0652 6L->8L TX enable
        (118, 0x011F86A6, 0x08),  # r07d9 6L->8L PHY config
    ]
    for row, exp_va, exp_stock in reg_checks:
        got_va = struct.unpack_from("<I", rd(0x010FDCB0 + row * 0x18, 4))[0]
        assert got_va == exp_va, f"SPI row {row} VA mismatch: 0x{got_va:08x} != 0x{exp_va:08x}"
        assert col[row] == exp_stock, f"SPI col 10 row {row} stock mismatch: 0x{col[row]:02x} != 0x{exp_stock:02x}"

    # Step down -96 raw rows (= -48 binned rows top/bottom, exactly 2 ZAF blocks) from Stock 0x5004:
    #   r0006/07: 851 + 96 = 947 (0x03b3; odd, mod 4 == 3, 947 - 18*48 == 83 == Stock 0x5004!)
    #   r0008/09: 787 - 48 = 739 (0x02e3; 2*739 = 1478 = 4+6+1460+6+2)
    #   r000e:    16 + 2   = 18  (0x12)
    #   r0010:    33 - 2   = 31  (0x1f; 18+31=49, zaf_h = 2*31-1 = 61)
    #   r0019:    43 - 2   = 41  (0x29; 18+41=59)
    col[3]   = 0xB3  # r0006 = 947 lo
    col[4]   = 0x03  # r0007 = 947 hi
    col[5]   = 0xE3  # r0008 = 739 lo
    col[6]   = 0x02  # r0009 = 739 hi
    col[7]   = 0x12  # r000e = 18
    col[8]   = 0x1F  # r0010 = 31 (zaf_h = 61)
    col[10]  = 0x29  # r0019 = 41
    # Exact 8-lane SLVS-EC triplet (matches 100% of Stock Video & Dual-Core columns!)
    col[28]  = 0x00  # r0111 = 8 lanes
    col[108] = 0x03  # r0652 = 8 lanes TX enable
    col[118] = 0x00  # r07d9 = 8 lanes PHY config
    return col


def get_row(tva: int, stride: int, idx: int) -> bytearray:
    return bytearray(rd(tva + idx * stride, stride))


def pack_row_bundle(crop, meta, zalign, tbl_b, stride, ntsc_hv, pal_hv, win0, win1, zaf_out, ro) -> bytes:
    b = (bytes(crop) + bytes(meta) + bytes(tbl_b) + bytes(stride) +
         bytes(ntsc_hv) + bytes(pal_hv) + bytes(zaf_out) + bytes(ro) +
         bytes(zalign) + bytes(win0) + bytes(win1) + b"\x00\x00")
    assert len(b) == 0x108 == 264
    return b


def make_delta_stream(src_words: list[int], dst_words: list[int]) -> bytes:
    assert len(src_words) == len(dst_words)
    diffs = [(i, w) for i, (s, w) in enumerate(zip(src_words, dst_words)) if s != w]
    out = bytearray(struct.pack("<I", len(diffs)))
    for idx, val in diffs:
        out += struct.pack("<II", idx, val)
    assert (len(out) & 3) == 0
    return bytes(out)


def sony_lrc_scale_and_phases(
    act_w: int, act_h: int,
    lrc_w: int, lrc_h: int,
    x_in_start: int, y_in_start: int,
    x_out_start: int, y_out_start: int,
    r174: int, r15c: int,
):
    """Exact Ver. 2.01 0x007a4a6e / 0x007a4bb2 / 0x007a110a equations."""
    h_scale = (((act_w << 13) // lrc_w) + 1) >> 1
    v_scale = (((act_h << 13) // lrc_h) + 1) >> 1
    l788 = (x_in_start * 4096 + (((act_w << 12) - 0xFFF) >> 1)) - ((lrc_w // 2) * h_scale - (h_scale >> 1)) - x_out_start * h_scale
    v78c = (y_in_start * 4096 + (((act_h << 12) - 0xFFF) >> 1)) - ((lrc_h // 2) * v_scale - (v_scale >> 1)) - y_out_start * v_scale
    r788 = l788 + h_scale * r174 - (r15c << 12)
    assert 0 <= l788 <= 0xFFFF, f"l788 out of range: 0x{l788:x}"
    assert 0 <= v78c <= 0x00FFFFFF, f"v78c out of range: 0x{v78c:x}"
    assert 0x4000 <= r788 <= 0xFFFF, f"r788=0x{r788:x} violates [4.0..16.0px]"
    return h_scale, v_scale, l788, v78c, r788


def synth_dual_core_scope120p(is_right: bool) -> tuple[list[int], int]:
    """Synthesizes Dual-Core HEAD_L / HEAD_R for 100.00% FF 2.40:1 CinemaScope @ 119.88p / 100p.

    Horizontal: Gate 2G silicon-proven 100.00% FF 3504px active geometry
                (w_pipe=1792=28x64, full_w=3584=28x128, padR=56, r15c=1744, x_in_m=12).
    Vertical:   IMX710 V-ROI active_h=1460, v_m=6 (Bayer-even), h_mid=1472 (1472%16==0),
                v_ob=14 (v_ob_cl=10), h_in=1486, zaf_h=61, vtot=1603 (s3_live=1602 -> T_ro=7.95 ms NTSC / 7.93 ms PAL).
    CamDev:     Stock 0x0880 tight (6,4) CamDev scaled by dlh=-632 (dqh=-158) -> 4336x1806 1:1 square-pixel LRC
                (h_scale=3310=0x0cee, v_scale=3311=0x0cef -> ratio 0.9997x!).
    """
    src_va   = 0x00D57060 if is_right else 0x00D564A8   # Stock 0x0821 11-bit Dual-Core base
    ref80_va = 0x00D587D0 if is_right else 0x00D57C18   # Stock 0x0880 tight (6,4) CamDev reference
    w   = get_words(src_va, 750)
    w80 = get_words(ref80_va, 750)

    v_ob     = 14
    v_ob_cl  = 10
    zaf_h    = 61
    r000e    = 18
    h_act    = 1460
    v_m      = 6
    h_mid    = h_act + 2 * v_m   # 1472 (1472 % 16 == 0, h_half_mid = 736 % 8 == 0!)
    h_in     = h_mid + v_ob      # 1486
    assert h_mid == 1472 and h_in == 1486 and (v_m & 1) == 0

    dh_in  = h_in  - 2670        # -1184
    dh_mid = h_mid - 2644        # -1172
    dh_act = h_act - 2592        # -1132
    dv_top = v_ob  - 26          # -12

    dw       = -576              # 2368 -> 1792 (-9 x 64)
    dw2      = dw // 2           # -288
    dw4      = dw // 4           # -144
    d_padR   = 16
    dw_mid_r = dw - d_padR       # -592
    h_ob_l   = 8
    x_in_m   = 12
    act_w    = 3504
    w_pipe   = 1792
    w_mid    = (2768 + dw_mid_r) if is_right else (2664 + dw)               # R=2176, L=2088
    w_in     = (h_ob_l + 0x1B8 + w_pipe) if is_right else (w_mid + 0x50)    # R=2240, L=2168
    dw_in    = w_in - (2824 if is_right else 2744)                          # R=-584, L=-576
    dw4_in   = dw_in // 4                                                   # R=-146, L=-144
    pad_r    = w_in - w_mid - h_ob_l if is_right else 0                     # R=56, L=0

    x_right    = 0x07D8 + dw     # 1432
    d_r15      = -8
    r15c       = (0x0918 + dw) + d_r15   # 1744
    span       = 2 * w_pipe - 56         # 3528 ([8..3535])
    w_lrc_in_r = span - r15c             # 1784
    d_w_lrc_r  = w_lrc_in_r - 2368       # -584
    r174       = 0x0870                  # 2160 (Stock 0x0880)
    lrc_w, lrc_h = 4336, 1806
    dlh        = lrc_h - 2438            # -632 (exact multiple of 4!)
    dqh        = dlh // 4                # -158
    assert dlh == -632 and dqh == -158
    x_out_start, y_out_start = 6, 4

    def set_w(off: int, hi: int, lo: int):
        w[off // 4] = pk(hi, lo)

    def add_hl(off: int, dhi: int, dlo: int):
        hi, lo = upk(w[off // 4])
        w[off // 4] = pk(hi + dhi, lo + dlo)

    # Transplant Stock 0x0880 tight (6,4) CamDev block & scale vertically by dlh=-632 (dqh=-158)
    for off in list(range(0x174, 0x1D8, 4)) + [0x780] + list(range(0x790, 0x940, 4)):
        w[off // 4] = w80[off // 4]
    for off in (0x178, 0x180, 0x188, 0x194, 0x19C, 0x1A4, 0x818, 0x838, 0x8CC, 0x8EC, 0x930):
        add_hl(off, dlh, 0)
    for off in (0x780, 0x790, 0x798, 0x7A0, 0x7A8, 0x7B8, 0x7CC, 0x7D4, 0x7D8, 0x7DC, 0x7F0,
                0x844, 0x84C, 0x854, 0x85C, 0x86C, 0x880, 0x888, 0x88C, 0x890, 0x8A4):
        add_hl(off, 0, dlh)
    for off in (0x1AC, 0x1B4, 0x1BC, 0x1C4, 0x1CC, 0x1D4, 0x918, 0x92C):
        add_hl(off, dqh, 0)
    for off in (0x8F8, 0x900, 0x908, 0x90C, 0x910):
        add_hl(off, 0, dqh)

    if is_right:
        for off in (0x000, 0x024, 0x02C, 0x048, 0x050, 0x060, 0x068, 0x084,
                    0x0A8, 0x0B0, 0x0C0, 0x0C8, 0x0D8, 0x0E0, 0x0F8, 0x100, 0x110, 0x118,
                    0x128, 0x130):
            add_hl(off, 0, dw)
        for off in (0x144, 0x14C, 0x15C, 0x164):
            set_w(off, 0, r15c)

    for off in (0x004, 0x088):
        add_hl(off, dh_in, dw_in)
    for off in (0x008, 0x08C):
        set_w(off, v_ob, x_right if is_right else 0x50)
    if is_right:
        set_w(0x08C, v_ob, 0x0798 + dw)
        set_w(0x094, v_ob + v_m, 0x0798 + dw)
        set_w(0x010, v_ob + v_m, x_right)
    else:
        set_w(0x010, v_ob + v_m, 0x50 + x_in_m)
        set_w(0x094, v_ob + v_m, 0x50 + x_in_m)

    dx_act = 44 - x_in_m
    if not is_right:
        for off in (0x00C, 0x028, 0x030, 0x04C, 0x054, 0x064, 0x06C, 0x090, 0x0AC, 0x0B4,
                    0x0C4, 0x0CC, 0x0DC, 0x0E4, 0x0FC, 0x104, 0x114, 0x11C, 0x12C, 0x134,
                    0x148, 0x150, 0x160, 0x168):
            add_hl(off, dh_mid, dw)
        for off in (0x014, 0x038, 0x05C, 0x074, 0x098, 0x0BC, 0x0D4, 0x0EC, 0x10C, 0x124, 0x13C,
                    0x158, 0x170):
            add_hl(off, dh_act, dw + dx_act)
    else:
        for off in (0x028, 0x064, 0x0AC, 0x0C4, 0x0DC, 0x0FC, 0x114, 0x12C):
            add_hl(off, dh_mid, dw)
        for off in (0x00C, 0x030, 0x04C, 0x054, 0x06C, 0x090, 0x0B4, 0x0CC, 0x0E4, 0x104, 0x11C, 0x134):
            add_hl(off, dh_mid, dw_mid_r)
        for off in (0x148, 0x150, 0x160, 0x168):
            add_hl(off, dh_mid, d_w_lrc_r)
        for off in (0x014, 0x038, 0x05C, 0x074, 0x098, 0x0BC, 0x0D4, 0x0EC, 0x10C, 0x124, 0x13C):
            add_hl(off, dh_act, dw_mid_r + dx_act)
        for off in (0x158, 0x170):
            add_hl(off, dh_act, d_w_lrc_r + dx_act)

    for off in (0x018, 0x09C):
        set_w(off, h_ob_l, 0)
    for off in (0x01C, 0x0A0):
        set_w(off, pad_r if is_right else 0x0000, 0 if is_right else (0x50 - h_ob_l))
    for off in (0x020, 0x0A4):
        set_w(off, v_ob_cl, w_pipe)
    for off in (0x040, 0x07C):
        set_w(off, pad_r if is_right else 0x0000, 0)
    for off in (0x044, 0x080):
        set_w(off, 0, w_pipe)

    if not is_right:
        for off in (0x034, 0x058, 0x070, 0x0B8, 0x0D0, 0x0E8, 0x108, 0x120, 0x138, 0x16C):
            set_w(off, v_m, x_in_m)
        set_w(0x154, v_m, x_in_m + 16)
    else:
        for off in (0x034, 0x058, 0x070, 0x0B8, 0x0D0, 0x0E8, 0x108, 0x120, 0x138):
            _, lo = upk(w[off // 4])
            set_w(off, v_m, lo + dw)
        for off in (0x154, 0x16C):
            set_w(off, v_m, r15c)

    # Embedded Stream-1 ZAF (exact 3516w x 61r matching r000e=18, zaf_h=61!)
    set_w(0x1DC, zaf_h + 4, 0x0DC8)
    set_w(0x1E4, zaf_h,     0x0DC0)
    set_w(0x1E8, 4,         0x000A)
    set_w(0x1EC, zaf_h,     0x0DBC)
    set_w(0x204, 0x0DC0,    r000e)
    w[0x208 // 4] = zaf_h
    set_w(0x20C, 0x0DC0,    r000e)
    w[0x210 // 4] = pk(2, zaf_h)
    set_w(0x214, 0x0DBC,    r000e)
    w[0x218 // 4] = zaf_h

    # OB / IIF_PRE / IIF_CAM_A (+0x248=0x04, +0x24c=0x00, +0x270=0x01 preserved!)
    assert w[0x248 // 4] == 0x0004 and w[0x24C // 4] == 0x0000 and w[0x270 // 4] == 0x0001
    set_w(0x230, pad_r if is_right else 0x0000, 0)
    set_w(0x238, x_right if is_right else 0x50, h_in)
    set_w(0x23C, w_mid, 0)
    w[0x240 // 4] = v_ob_cl
    w[0x274 // 4] = 0x000001BE
    w[0x278 // 4] = 0x01B901B9

    # Exact IIF_PRE vertical timing (exact parallel to Stock 0x5004 & 0x5002):
    #   zaf_h=61 -> w290 = zaf_h + 27 = 88 (0x58)
    #   w310 = 88 + 28 = 116 (0x74)
    #   w314lo = 116 + 13 = 129 (0x81)
    #   w318 = 116 + 14 = 130 (0x82)  (note: 130 + 1472 - 1 = 1601!)
    #   w31clo = 116 + 1486 - 1 = 1601 (0x641)
    #   vtot   = w31clo + 2 = 1603 (0x643)
    #   s3_live = w31clo + 1 = 1602 lines -> 7.954 ms @ NTSC H=357.5, 7.931 ms @ PAL H=356.44!
    w290   = zaf_h + 27          # 88  (0x0058)
    w310   = w290 + 28           # 116 (0x0074)
    w314lo = w310 + 13           # 129 (0x0081)
    w318   = w310 + 14           # 130 (0x0082)
    w31clo = w310 + h_in - 1     # 1601 (0x0641)
    vtot   = w31clo + 2          # 1603 (0x0643)
    assert (w290, w310, w314lo, w318, w31clo, vtot) == (88, 116, 129, 130, 1601, 1603)

    w[0x290 // 4] = w290
    w[0x2A0 // 4] = vtot
    set_w(0x2B4, w318, 0x001A)
    set_w(0x300, 0x01C1, vtot - 1)   # 0x01b9 + 8 = 0x01c1 (exact 8-lane MODE_SEL=0x08 packet count!)
    set_w(0x30C, 0x01B9, w31clo)
    w[0x310 // 4] = w310
    set_w(0x314, 0x01B9, w314lo)
    w[0x318 // 4] = w318
    set_w(0x31C, 0x01B9, w31clo)
    set_w(0x320, 0x0001, w310)
    set_w(0x32C, w31clo, 0x0001)

    set_w(0x338, h_ob_l - 1, 0)
    if not is_right:
        set_w(0x33C, 8 + w_mid - 1, 8)        # [8..2095] = 2088 px (0 H-OB intrusion!)
        set_w(0x348, 8, 0)
    else:
        set_w(0x33C, 3535, 3535 - w_mid + 1)  # [1360..3535] = 2176 px (736 px overlap!)
        set_w(0x348, 0x3FFF, 0)
    set_w(0x350, 876 + w_pipe - 1, 876)
    set_w(0x360, 0x3FFF, 876)

    for off in (0x384, 0x394, 0x39C, 0x3A0, 0x3FC, 0x404,
                0x42C, 0x430, 0x434, 0x438, 0x43C, 0x440):
        add_hl(off, dw4_in, dh_in)
    for off in (0x40C, 0x414, 0x41C, 0x448):
        add_hl(off, dw4, dh_in)
    add_hl(0x424, (dw_mid_r // 4) if is_right else dw4, dh_in)
    add_hl(0x38C, dw4_in, dv_top)
    add_hl(0x390, 0, dv_top)
    if not is_right:
        set_w(0x3A8, (0x50 // 4) - 1, h_ob_l // 4)
    else:
        set_w(0x3A8, ((w_in - h_ob_l) // 4) - 1, w_mid // 4)
    w[0x3AC // 4] = 0
    w[0x3B0 // 4] = 0
    set_w(0x3C4, h_ob_l, 0)
    w[0x3DC // 4] = 0x00000000
    if not is_right:
        set_w(0x3CC, h_ob_l - 1, 0)
        set_w(0x3D0, w_in - 1, 0x50)
        w[0x3E4 // 4] = 0x004F0000
        set_w(0x3E8, w_pipe + 0x4F, 0x50)
        add_hl(0x454, dw4_in, 0)
        w[0x460 // 4] = 444
    else:
        set_w(0x3CC, w_in - 1, w_in - h_ob_l)
        set_w(0x3D0, w_mid - 1, 0)
        w[0x3E4 // 4] = 0x01B70000
        set_w(0x3E8, 0x1B8 + w_pipe - 1, 0x1B8)
        add_hl(0x454, 0, dw4_in)
        w[0x460 // 4] = 444 - (x_right // 4)
    for off in (0x408, 0x410, 0x418, 0x420, 0x444):
        add_hl(off, 0, dv_top)
    for off in (0x44C, 0x450):
        add_hl(off, 0, dh_in)
    w[0x458 // 4] = (v_ob - 1) if is_right else v_ob

    add_hl(0x48C, dh_mid, 0)
    for off in (0x494, 0x4A4, 0x4B4):
        w[off // 4] += dw2
    for off in (0x498, 0x4A8, 0x4B8):
        w[off // 4] = v_ob // 2
    for off in (0x49C, 0x4AC, 0x4BC):
        w[off // 4] = h_in // 2

    for off in (0x4C0, 0x4C8, 0x4D0):
        add_hl(off, dw4, dh_mid)
    for off in (0x4D8, 0x4E0, 0x4E8, 0x550, 0x558, 0x560, 0x568, 0x56C, 0x570,
                0x62C, 0x634, 0x63C, 0x644, 0x64C, 0x650, 0x658, 0x660, 0x668,
                0x6C8, 0x6D0, 0x6D8, 0x6DC, 0x6E0, 0x6E4,
                0x9DC, 0x9E4, 0x9EC, 0x9F4, 0x9FC, 0xA00, 0xA08, 0xA10, 0xA18,
                0xA7C, 0xA84, 0xA8C, 0xA94, 0xA9C, 0xAA0, 0xAA8, 0xAB0, 0xAB8,
                0xB1C, 0xB24, 0xB2C, 0xB34, 0xB3C, 0xB40, 0xB48, 0xB50, 0xB58):
        add_hl(off, dw2, dh_mid)
    dw_lrc_side = d_w_lrc_r if is_right else dw
    for off in (0x724, 0x72C, 0x734, 0x738, 0x73C):
        add_hl(off, dw_lrc_side // 2, dh_mid)
    for off in (0x4F8, 0x4FC):
        add_hl(off, dw, dh_mid)
    for off in (0x564, 0xB44):
        add_hl(off, 0, dh_mid)
    for off in (0x580, 0x708, 0x718, 0x750, 0x75C):
        add_hl(off, dh_mid, 0)
    for off in (0x590, 0x594):
        set_w(off, span // 4, h_mid // 4)

    if is_right:
        w[0x57C // 4] = (w[0x0A8 // 4] & 0xFFFF) // 2
        set_w(0x6D4, (r15c - (w_pipe - 128)) // 2 - 8, 0)
    w_59c = w[0x0AC // 4] & 0xFFFF
    set_w(0x59C, w_59c, (w_59c * 7) // 2)
    w[0x5A8 // 4] += dw
    for off in (0x66C, 0x6F0):
        add_hl(off, dw2, 0)
    add_hl(0x748, dw_lrc_side // 2, 0)
    w[0x704 // 4] += dw
    w[0x74C // 4] += dw_lrc_side
    if not is_right:
        w[0x768 // 4] = r15c // 2
    add_hl(0x77C, dw_lrc_side, dh_mid)

    h_half_mid = h_mid // 2   # 736 (exact multiple of 8!)
    h_half_top = (h_half_mid + 7) & ~7
    for off in (0x698, 0xA48, 0xAE8, 0xB88):
        w[off // 4] = h_half_top
    for off in (0x6B4, 0x6BC, 0xA64, 0xA6C, 0xB04, 0xB0C, 0xBA4, 0xBAC):
        w[off // 4] = h_half_mid
    for off in (0x6A0, 0x6A4, 0x6A8, 0xA50, 0xA54, 0xA58, 0xAF0, 0xAF4, 0xAF8, 0xB90, 0xB94, 0xB98):
        w[off // 4] += dw4
    for off in (0x6B0, 0x6B8, 0x6C0, 0xA60, 0xA68, 0xA70, 0xB00, 0xB08, 0xB10, 0xBA0, 0xBA8, 0xBB0):
        w[off // 4] += dw2

    h_scale, v_scale, l788, v78c, r788 = sony_lrc_scale_and_phases(
        act_w=act_w, act_h=h_act, lrc_w=lrc_w, lrc_h=lrc_h,
        x_in_start=x_in_m, y_in_start=v_m, x_out_start=x_out_start, y_out_start=y_out_start,
        r174=r174, r15c=r15c,
    )
    assert (h_scale, v_scale) == (3310, 3311), f"Unexpected 1:1 LRC scale: {(h_scale, v_scale)}"
    set_w(0x784, h_scale, v_scale)
    w[0x788 // 4] = r788 if is_right else l788
    w[0x78C // 4] = v78c

    w_lrc_in, h_lrc_in = upk(w[0x77C // 4])
    w_lrc_out, h_lrc_out = upk(w[0x780 // 4])
    if is_right:
        max_in_r = (r788 + (w_lrc_out - 1) * h_scale) / 4096.0
        assert max_in_r <= w_lrc_in - 8.0, f"R LRC right margin too tight: {w_lrc_in - max_in_r:.2f}px"
    max_in_v = (v78c + (h_lrc_out - 1) * v_scale) / 4096.0
    assert max_in_v <= h_lrc_in - 2.0, f"V LRC bottom margin too tight: {h_lrc_in - max_in_v:.2f}px"

    w[0x948 // 4] = 0x00D6FB6C
    w[0x94C // 4] = 0x00D6FC94
    w[0x950 // 4] = 0x00D6FDBC
    w[0x958 // 4] = 0x4A
    # +0x95c hi = crop_y = (2336 - 1460) // 2 = 438 (0x01b6)
    crop_y = (2336 - h_act) // 2
    assert crop_y == 438
    w[0x95C // 4] = pk(crop_y, 0x0101)
    w[0x998 // 4] = 1
    w[0x99C // 4] = 0x0A
    return w, vtot


def synth_zaf_61r(is_alt: bool) -> list[int]:
    """Clones Stock 0x5004 ZAF (0x00D6DAA0 65r NORM / 0x00D6DD10 130r ALT) and steps cleanly
    to exact 3516w x 61r NORM / 3516w x 122r ALT (r000e=18, vtot=1603) + Video IIF_PRE flags."""
    src_va = 0x00D6DD10 if is_alt else 0x00D6DAA0
    w = get_words(src_va, 156)
    r000e, zaf_h, vtot, w318 = 18, 61, 1603, 130

    # Video IIF_PRE flags (matching Stock 0x0ae0 / 0x0880 / 0x0821)
    w[0x074 // 4] = 0x00000100
    w[0x078 // 4] = 0x00000001
    w[0x080 // 4] = 0x00010101
    w[0x084 // 4] = 0x00000001

    if not is_alt:
        w[0x004 // 4] = pk(zaf_h + 4, 0x0DC8)
        w[0x00C // 4] = pk(zaf_h,     0x0DC0)
        w[0x014 // 4] = pk(zaf_h,     0x0DBC)
        w[0x034 // 4] = pk(0x0DC0, r000e)
        w[0x038 // 4] = pk(2,      zaf_h)
        w[0x03C // 4] = pk(0x0DBC, r000e)
        w[0x040 // 4] = pk(0,      zaf_h)
        w[0x0A4 // 4] = zaf_h + 27               # 88 (Oracle checks abs(a4 - (zh+26)) <= 2)
        w[0x0B4 // 4] = vtot                     # 1603
        w[0x0C8 // 4] = pk(w318, 26)             # pk(130, 26)
        w[0x114 // 4] = pk(450, zaf_h + 26)      # pk(450, 87) == a4 - 1
        w[0x120 // 4] = pk(441, zaf_h + 25)      # pk(441, 86)
        w[0x130 // 4] = pk(441, zaf_h + 25)      # pk(441, 86)
        w[0x140 // 4] = pk(zaf_h + 25, 1)        # pk(86, 1)
        w[0x168 // 4] = zaf_h + 25               # 86
        w[0x170 // 4] = pk(452, zaf_h + 3)       # pk(452, 64) == zh + 3
        w[0x180 // 4] = pk(440, zaf_h + 3)
        w[0x188 // 4] = pk(440, zaf_h + 3)
        w[0x18C // 4] = pk(442, zaf_h + 3)
        w[0x1C0 // 4] = pk(zaf_h + 3, 4)
        w[0x1CC // 4] = pk(zaf_h + 3, 4)
        w[0x1DC // 4] = pk(447, zaf_h + 5)
        w[0x1E4 // 4] = pk(440, zaf_h + 3)
    else:
        h2 = 2 * zaf_h                           # 122
        w[0x004 // 4] = pk(h2, 0x0DC0)
        w[0x00C // 4] = pk(h2, 0x0DC0)
        w[0x014 // 4] = pk(h2, 0x0DC0)
        for off in (0x034, 0x03C, 0x050, 0x058):
            w[off // 4] = pk(0x0DC0, r000e)
        for off in (0x038, 0x040, 0x054, 0x05C):
            w[off // 4] = zaf_h
        w[0x0A4 // 4] = h2                       # 122
        w[0x0B4 // 4] = vtot + (zaf_h - 27)      # 1637 (exact formula: 5004: 1703+38=1741, 5002: 2511+70=2581)
        w[0x0C8 // 4] = pk(h2 + 42, 0)           # pk(164, 0) (exact formula: 5004: 130+42=172, 5002: 194+42=236)
        w[0x114 // 4] = pk(450, h2)
        w[0x120 // 4] = pk(441, h2 - 1)
        w[0x130 // 4] = pk(441, h2 - 1)
        w[0x140 // 4] = pk(h2 - 1, 1)
        w[0x168 // 4] = h2 - 1
        w[0x170 // 4] = pk(451, h2 - 1)
        w[0x180 // 4] = pk(439, h2 - 1)
        w[0x188 // 4] = pk(439, h2 - 1)
        w[0x18C // 4] = pk(441, h2 - 1)
        w[0x1C0 // 4] = pk(h2 - 1, 0)
        w[0x1CC // 4] = pk(h2 - 1, 0)
        w[0x1D4 // 4] = pk(h2 - 1, 0)
        w[0x1DC // 4] = pk(446, h2 + 1)
        w[0x1E4 // 4] = pk(439, h2 - 1)
    return w


def make_scope120p_row_bundle() -> bytes:
    """264-byte row bundle for 0x0b21 100.00% FF 3504x1460 @ 119.88p (NTSC) / 100.00p (PAL)."""
    act_w, act_h = 3504, 1460
    v_ob, v_m    = 14, 6
    h_in         = act_h + 2 * v_m + v_ob       # 1486
    crop_x, crop_y = 0, (2336 - act_h) // 2     # (0, 438)
    assert h_in == 1486 and crop_y == 438

    crop = bytearray(20)
    struct.pack_into("<IHHHH", crop, 0, 4, crop_x, crop_y, 0, 0)
    struct.pack_into("<HH", crop, 16, 0xFFFF, 0)

    # Clone Stock 0x0ae0 (idx=11) meta_tbl & enforce MODE_SEL=0x08 MinSHR=3, V_margin=3 floor!
    meta = get_row(0x00DEA8D4, 28, 11)
    struct.pack_into("<HH", meta, 6, 3, 3)

    # Exact zalign from Stock 0x5002 with +96 raw-row V-ROI shift from Stock 0x5004:
    #   zalign[3]=0 (full-frame H), zalign[4]=873 (777+96 = 2*436+1), zalign[6]=883 (787+96 = 19+48*18)
    zalign = get_row(0x00EE0ABE, 14, 5)
    struct.pack_into("<HHH", zalign, 6, 0, 873, 1)
    struct.pack_into("<H",   zalign, 12, 883)

    # Video class (0) + 2x2 binning + 11-bit ADC from Stock 0x5002 tbl_b
    tbl_b = get_row(0x00DE9CA4, 28, 5)
    struct.pack_into("<I", tbl_b, 0, 0)

    stride  = struct.pack("<III", 0, 2, 1760)
    # Exact Stock 0x0ae0 (idx=11) 119.8801p NTSC & 100.0000p PAL HMAX/VMAX!
    ntsc_hv = get_row(0x00DEA154, 24, 11)  # H=357, V=1680, frac=(+1, 1/2) -> 119.880120 fps!
    pal_hv  = get_row(0x00DEA424, 24, 11)  # H=356, V=2020, frac=(+1, 44/101) -> 100.000000 fps!

    # Exact 3536w x 1478 (v11_15 = 2 * r0008_09 = 2 * 739) win0!
    win0 = get_row(0x00EE01D6, 38, 5)
    struct.pack_into("<HHH", win0, 24, v_m, act_h, v_m)
    w0_t = struct.unpack("<19H", win0)
    assert sum(w0_t[1:8]) == 3536 and sum(w0_t[11:16]) == 1478

    # Exact 3516w x 61r ZAF win1!
    win1 = get_row(0x00EE064A, 38, 5)
    struct.pack_into("<H", win1, 26, 61)

    zafout = get_row(0x00DEA6F4, 16, 5)

    # Readout descriptor: r0019=41, SHR floor=6, max=2500, s3=(h_in//2)+32=775 (775*2=1550 < 1680!)
    ro = get_row(0x00EE0C62, 20, 11)
    struct.pack_into("<HHHHH", ro, 8, 41, 6, 2500, 0, 775)
    return pack_row_bundle(crop, meta, zalign, tbl_b, stride, ntsc_hv, pal_hv, win0, win1, zafout, ro)


def enc_t32(hw1, hw2): return struct.pack("<HH", hw1, hw2)
def enc_t16(hw):       return struct.pack("<H", hw)

def enc_movw_t3(rd_reg, imm16):
    return enc_t32(0xF240 | (((imm16 >> 11) & 1) << 10) | ((imm16 >> 12) & 0xF),
                   (((imm16 >> 8) & 7) << 12) | (rd_reg << 8) | (imm16 & 0xFF))

def enc_movt_t1(rd_reg, imm16):
    return enc_t32(0xF2C0 | (((imm16 >> 11) & 1) << 10) | ((imm16 >> 12) & 0xF),
                   (((imm16 >> 8) & 7) << 12) | (rd_reg << 8) | (imm16 & 0xFF))

def enc_b_w_t4(pc, target):
    diff = target - (pc + 4)
    assert -(1 << 24) <= diff < (1 << 24) and (diff & 1) == 0
    S, I1, I2 = (diff >> 24) & 1, (diff >> 23) & 1, (diff >> 22) & 1
    J1, J2 = (~I1 ^ S) & 1, (~I2 ^ S) & 1
    return enc_t32(0xF000 | (S << 10) | ((diff >> 12) & 0x3FF), 0x9000 | (J1 << 13) | (J2 << 11) | ((diff >> 1) & 0x7FF))

def enc_bl_t1(pc, target):
    diff = target - (pc + 4)
    assert -(1 << 24) <= diff < (1 << 24) and (diff & 1) == 0
    S, I1, I2 = (diff >> 24) & 1, (diff >> 23) & 1, (diff >> 22) & 1
    J1, J2 = (~I1 ^ S) & 1, (~I2 ^ S) & 1
    return enc_t32(0xF000 | (S << 10) | ((diff >> 12) & 0x3FF), 0xD000 | (J1 << 13) | (J2 << 11) | ((diff >> 1) & 0x7FF))

def enc_a64_b(pc, target):
    diff = (target - pc) // 4
    assert -(1 << 25) <= diff < (1 << 25)
    return struct.pack("<I", 0x14000000 | (diff & 0x03FFFFFF))


def parse_elf32_syms(elf_bytes: bytes, names):
    e_shoff = struct.unpack_from("<I", elf_bytes, 0x20)[0]
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", elf_bytes, 0x2E)
    shstr_off = struct.unpack_from("<I", elf_bytes, e_shoff + e_shstr * e_shent + 16)[0]
    syms = {}
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, sh_type, _, _, sh_off, sh_sz, sh_link = struct.unpack_from("<7I", elf_bytes, sh)
        nm = elf_bytes[shstr_off + sh_name : elf_bytes.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if nm in (".data", ".bss", ".rodata", ".got", ".got.plt"):
            assert sh_sz == 0, f"Forbidden non-empty ELF32 section {nm}: {sh_sz} B!"
        if sh_type == 2:
            str_off = struct.unpack_from("<I", elf_bytes, e_shoff + sh_link * e_shent + 16)[0]
            for off in range(sh_off, sh_off + sh_sz, 16):
                st_name, st_val = struct.unpack_from("<II", elf_bytes, off)
                snm = elf_bytes[str_off + st_name : elf_bytes.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
                if snm in names:
                    syms[snm] = st_val & ~1
    return syms


def parse_elf64_syms(elf_bytes: bytes, names):
    e_shoff = struct.unpack_from("<Q", elf_bytes, 0x28)[0]
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", elf_bytes, 0x3A)
    shstr_off = struct.unpack_from("<Q", elf_bytes, e_shoff + e_shstr * e_shent + 24)[0]
    syms = {}
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, sh_type = struct.unpack_from("<II", elf_bytes, sh)
        sh_off, sh_sz, sh_link = struct.unpack_from("<QQI", elf_bytes, sh + 24)
        nm = elf_bytes[shstr_off + sh_name : elf_bytes.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if nm in (".data", ".bss", ".rodata", ".got", ".got.plt"):
            assert sh_sz == 0, f"Forbidden non-empty ELF64 section {nm}: {sh_sz} B!"
        if sh_type == 2:
            str_off = struct.unpack_from("<Q", elf_bytes, e_shoff + sh_link * e_shent + 24)[0]
            for off in range(sh_off, sh_off + sh_sz, 24):
                st_name, _, _, _, st_val, _ = struct.unpack_from("<IBBHQQ", elf_bytes, off)
                snm = elf_bytes[str_off + st_name : elf_bytes.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
                if snm in names:
                    syms[snm] = st_val
    return syms


def compile_thumb_driver():
    tramp_syms = [
        "tramp_vt18", "tramp_vt1c", "tramp_vt20", "tramp_vt24",
        "tramp_otp_hv", "tramp_write_spi", "s120_is_col_changed",
        "s120_slvsec_hold", "s120_slvsec_restart", "tramp_is_apsc",
        "tramp_cc_head", "tramp_cc_zaf", "tramp_dfe_get", "tramp_dfe_ptr",
        "tramp_sel_120p", "tramp_sel_60p_a", "tramp_sel_60p_b", "tramp_sel_60p_c",
        "tramp_rate_cls", "tramp_conv1", "tramp_conv2", "tramp_chk4bea",
        "tramp_syncrc_120p", "tramp_yc_120p", "tramp_scaler_120p", "tramp_aspect_120p", "tramp_flow_120p",
    ]
    ld_drv  = W22_DIR / "_tmp_s120_drv.ld"
    drv_c_o = W22_DIR / "_tmp_s120_drv_c.o"
    drv_s_o = W22_DIR / "_tmp_s120_drv_s.o"
    drv_elf = W22_DIR / "_tmp_s120_drv.elf"
    drv_bin = W22_DIR / "_tmp_s120_drv.bin"
    ld_drv.write_text(f"""ENTRY(tramp_vt18)
sym_vt18_cont         = 0x0098cd8b;
sym_vt1c_cont         = 0x0098cda5;
sym_vt20_cont         = 0x0098cdc5;
sym_vt24_cont         = 0x0098cdeb;
sym_otp_hv_cont       = 0x0098d2bb;
sym_write_spi_cont    = 0x0098c80f;
sym_is_apsc_cont      = 0x0098b079;
sym_cc_head_cont      = 0x002731ff;
sym_cc_zaf_cont       = 0x002736bf;
sym_dfe_get_cont      = 0x00873fb5;
sym_dfe_ptr_cont      = 0x00874099;
sym_sel_120p_cont     = 0x00b29cc3;
sym_sel_60p_a_cont    = 0x00b29b8d;
sym_sel_60p_b_cont    = 0x004c0203;
sym_sel_60p_c_cont    = 0x004c0725;
sym_rate_cls_cont     = 0x00b2ae71;
sym_conv1_cont        = 0x004e7a61;
sym_conv2_cont        = 0x00b316bb;
sym_chk4bea_cont      = 0x004bea5f;
sym_syncrc_cont       = 0x004d4431;
sym_yc_4k_case        = 0x004be71d;
sym_yc_hd_cont        = 0x004be765;
sym_scaler_cont       = 0x004c0e1d;
sym_aspect_call       = 0x00b392a5;
sym_flow_120p_cont    = 0x004c098b;
SECTIONS {{
    . = 0x{DRV_RX_BASE:08x};
    .text : {{
        KEEP(*(.text.tramps))
        KEEP(*(.text.tramps_hi))
        KEEP(*(.text.s120_is_col_changed))
        KEEP(*(.text.s120_slvsec_hold))
        KEEP(*(.text.s120_slvsec_restart))
        *(.text*)
    }}
    /DISCARD/ : {{ *(.comment) *(.ARM.*) *(.note*) *(.eh_frame*) }}
}}
""", encoding="utf8")

    cc_thumb = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "thumb-freestanding-eabi", "-mcpu=cortex_r5",
        "-mno-unaligned-access", "-Oz", "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
        "-fno-unwind-tables", "-fno-asynchronous-unwind-tables", "-fno-jump-tables", "-ffunction-sections",
        "-Wall", "-Wextra", "-Werror", f"-I{W22_DIR}",
    ]
    try:
        for cmd in (
            cc_thumb + ["-c", str(_paths.find_file("scope120p_cp_drv.c")), "-o", str(drv_c_o)],
            cc_thumb + ["-c", str(_paths.find_file("scope120p_cp_tramps.S")), "-o", str(drv_s_o)],
            [str(PY), "-B", "-m", "ziglang", "cc", "-target", "thumb-freestanding-eabi", "-mcpu=cortex_r5", "-nostdlib",
             f"-Wl,-T,{ld_drv}", "-Wl,--gc-sections", "-Wl,--build-id=none", str(drv_s_o), str(drv_c_o), "-o", str(drv_elf)],
            [str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(drv_elf), str(drv_bin)],
        ):
            r = subprocess.run(cmd, capture_output=True, text=True)
            if r.returncode != 0:
                raise RuntimeError(f"Thumb compile failed:\n{r.stdout}\n{r.stderr}")
        syms = parse_elf32_syms(drv_elf.read_bytes(), set(tramp_syms))
        missing = [s for s in tramp_syms if s not in syms]
        assert not missing, f"Missing Thumb symbols: {missing}"
        drv_code = drv_bin.read_bytes()
        drv_padded = drv_code + b"\x00" * ((-len(drv_code)) & 3)
        assert DRV_RX_BASE + len(drv_padded) <= DRV_RX_LIMIT, (
            f"Driver cave overflow: {len(drv_padded)} B / {DRV_RX_LIMIT - DRV_RX_BASE} B"
        )
        assert all(b == 0 for b in cp[DRV_RX_BASE - BASE : DRV_RX_BASE - BASE + len(drv_padded)])
        insns = list(mdt.disasm(drv_code, DRV_RX_BASE))
        assert sum(i.size for i in insns) == len(drv_code), "Capstone Thumb decode gap!"
        bad_64 = [
            f"0x{i.address:08x}: {i.mnemonic} {i.op_str}"
            for i in insns
            if i.mnemonic.startswith(("ldrd", "strd")) and "[sp" not in i.op_str
        ]
        assert not bad_64, f"Strongly-Ordered unsafe non-stack ldrd/strd in Thumb driver: {bad_64}"
        return drv_padded, syms
    finally:
        for p in (ld_drv, drv_c_o, drv_s_o, drv_elf, drv_bin):
            p.unlink(missing_ok=True)


def diff_span(va0: int, new_bytes: bytes):
    a0 = va0 & ~3
    a1 = (va0 + len(new_bytes) + 3) & ~3
    orig = bytearray(rd(a0, a1 - a0))
    mod  = bytearray(orig)
    mod[va0 - a0 : va0 - a0 + len(new_bytes)] = new_bytes
    out = []
    for off in range(0, len(orig), 4):
        ow, nw = bytes(orig[off:off+4]), bytes(mod[off:off+4])
        if ow != nw:
            out.append((a0 + off, ow, nw))
    return out


def append_zero_blob(words, va0: int, blob: bytes):
    assert (va0 & 3) == 0
    pad = blob + b"\x00" * ((-len(blob)) & 3)
    for off in range(0, len(pad), 4):
        nw = pad[off:off+4]
        if nw != b"\x00\x00\x00\x00":
            va = va0 + off
            assert rd(va, 4) == b"\x00\x00\x00\x00", f"Expected zero RAM @ 0x{va:08x}!"
            words.append((va, b"\x00\x00\x00\x00", nw))


def build_cp_module() -> dict:
    print("=== [1/2] Building scope120p_cp_c2_v1 (Level 16/17, cpapp-b.bin) ===")
    drv_padded, syms = compile_thumb_driver()
    print(f"  [THUMB DRV] 0x{DRV_RX_BASE:08x}..0x{DRV_RX_BASE+len(drv_padded):08x} "
          f"({len(drv_padded)} B / {DRV_RX_LIMIT - DRV_RX_BASE} B, free {DRV_RX_LIMIT - DRV_RX_BASE - len(drv_padded)} B)")

    cc_l, vtot_l = synth_dual_core_scope120p(False)
    cc_r, vtot_r = synth_dual_core_scope120p(True)
    assert vtot_l == vtot_r == 1603

    zaf_n = synth_zaf_61r(False)
    zaf_a = synth_zaf_61r(True)

    dl_l  = make_delta_stream(get_words(0x00D564A8, 750), cc_l)
    dl_r  = make_delta_stream(get_words(0x00D57060, 750), cc_r)
    dl_zn = make_delta_stream(get_words(0x00D6DAA0, 156), zaf_n)
    dl_za = make_delta_stream(get_words(0x00D6DD10, 156), zaf_a)

    spi_120 = get_spi_scope120p_8lane()
    row_bundle = make_scope120p_row_bundle()

    words = []
    append_zero_blob(words, DRV_RX_BASE, drv_padded)
    # Armed for stock FREE XAVC S HD 120p/100p ONLY (S35 HD 60p & all other modes stay 100% stock!)
    append_zero_blob(words, S120_ADDR_REG, struct.pack("<I", S120_REG_ON))

    # Relocated RW copy of ZPD_OPB (0x00dee6b4, 31 x 8 B); entry [27] = (0x0b21, 7, 0)
    zpd_buf = bytearray(rd(0x00DEE6B4, 31 * 8))
    assert struct.unpack_from("<IHH", zpd_buf, 27 * 8) == (0x0B21, 7, 0)
    append_zero_blob(words, S120_ADDR_ZPD_OPB, bytes(zpd_buf))

    delta_cursor = S120_ADDR_DELTAS
    def place(blob: bytes) -> int:
        nonlocal delta_cursor
        va = delta_cursor
        append_zero_blob(words, va, blob)
        delta_cursor = (delta_cursor + len(blob) + 7) & ~7
        assert delta_cursor <= S120_ADDR_DELTAS_LIM, f"Delta overflow: 0x{delta_cursor:x}"
        return va

    append_zero_blob(words, S120_ADDR_SPI_BASE, bytes(spi_120))
    append_zero_blob(words, S120_ADDR_BUNDLE, row_bundle)

    # Precomputed 72 B shadow DrvParam template pointing all 11 table bases at (row_va - 26 * stride)
    tbl_specs = [
        (5,  20), (7,  28), (9,  28), (10, 12),
        (11, 24), (12, 24), (15, 16), (17, 20),
        (8,  14), (13, 38), (14, 38),
    ]
    tmpl = [0] * 18
    rb_va = S120_ADDR_BUNDLE
    for dp_idx, stride in tbl_specs:
        tmpl[dp_idx] = (rb_va - 26 * stride) & 0xFFFFFFFF
        rb_va += stride
    assert rb_va == S120_ADDR_BUNDLE + 262
    append_zero_blob(words, S120_ADDR_SHADOW_TMPL, struct.pack("<18I", *tmpl))

    va_dl = place(dl_l)
    va_dr = place(dl_r)
    va_zn = place(dl_zn)
    va_za = place(dl_za)

    # struct s120_unpack_job { uint32_t src_va, dst_va, len, delta_va; } x 4 @ S120_ADDR_JOBS
    jobs_blob = struct.pack(
        "<" + "4I" * 4,
        0x00D564A8, S120_ADDR_CC_HEAD_L,        3000, va_dl,
        0x00D57060, S120_ADDR_CC_HEAD_L + 3000, 3000, va_dr,
        0x00D6DAA0, S120_ADDR_CC_ZAF_NORM,       624, va_zn,
        0x00D6DD10, S120_ADDR_CC_ZAF_NORM + 624, 624, va_za,
    )
    assert len(jobs_blob) == 0x40
    append_zero_blob(words, S120_ADDR_JOBS, jobs_blob)

    # struct s120_drv_state @ S120_ADDR_STATE (+0x08..+0x3f = 14 u32, +0x48..+0x5f = dfe_entry_ff[6])
    state_ptrs_blob = struct.pack(
        "<14I",
        S120_ADDR_REG,             # +0x08: reg_va
        S120_REG_OFF,              # +0x0c: reg_off_magic
        0x018AEB8C,                # +0x10: live_imx_va
        0x01210F4A,                # +0x14: cc_nocache_va
        S120_ADDR_ZPD_0B21,        # +0x18: zpd_0b21_va
        0x010FDCB0,                # +0x1c: spi_tbl_va
        0x010FE8E0,                # +0x20: col_tbl_va
        0x0039C469,                # +0x24: build_rec_fn (Thumb)
        S120_ADDR_BUNDLE + 0x70,   # +0x28: hv_pal_va (NTSC at +0x58 = -24)
        S120_ADDR_SHADOW_TMPL,     # +0x2c: shadow_tmpl_va
        S120_ADDR_JOBS,            # +0x30: jobs_va
        S120_ADDR_CC_HEAD_L,       # +0x34: cc_head_l
        S120_ADDR_REC_FF,          # +0x38: rec_ff
        0,                         # +0x3c: pad_3c
    )
    assert len(state_ptrs_blob) == 0x38
    append_zero_blob(words, S120_ADDR_STATE + 0x08, state_ptrs_blob)

    dfe_blob = struct.pack(
        "<6I",
        S120_ADDR_REC_FF,
        S120_ADDR_REC_FF + 0x24,
        S120_ADDR_REC_FF + 0xF0,
        S120_ADDR_REC_FF + 0x15C,
        0x00ECB40A,
        0x01000000,
    )
    append_zero_blob(words, S120_ADDR_STATE + 0x48, dfe_blob)

    # Marker cfg @ S120_ADDR_CFG: kind=5 (distinct from Gate 2G kind=4 so ff60p_menu stays passive!)
    cfg_blob = struct.pack("<BBBBI", 5, 1, 26, 1, 0)
    append_zero_blob(words, S120_ADDR_CFG, cfg_blob)

    # Relocate ZPD_OPB consumers (0x003DD868 & 0x00A3BC52) to RW 0x00117400 (0 .rodata writes!)
    z1_orig = bytearray(rd(0x003DD868, 0x10)); z1_new = bytearray(z1_orig)
    z1_new[0x00:0x04] = enc_movw_t3(0, S120_ADDR_ZPD_OPB & 0xFFFF)
    z1_new[0x0A:0x0E] = enc_movt_t1(0, S120_ADDR_ZPD_OPB >> 16)
    words.extend(diff_span(0x003DD868, bytes(z1_new)))

    z2_orig = bytearray(rd(0x00A3BC52, 0x0C)); z2_new = bytearray(z2_orig)
    z2_new[0x00:0x04] = enc_movw_t3(1, S120_ADDR_ZPD_OPB & 0xFFFF)
    z2_new[0x06:0x0A] = enc_movt_t1(1, S120_ADDR_ZPD_OPB >> 16)
    words.extend(diff_span(0x00A3BC52, bytes(z2_new)))

    hook_specs = [
        # 14 Gate 2G core hooks (0x0b21 idx=26):
        (0x0098CD86, bytes.fromhex("03460020"),         enc_b_w_t4(0x0098CD86, syms["tramp_vt18"])),
        (0x0098CD9E, bytes.fromhex("03464af67c40"),     enc_b_w_t4(0x0098CD9E, syms["tramp_vt1c"]) + enc_t16(0xBF00)),
        (0x0098CDBE, bytes.fromhex("03464af65c70"),     enc_b_w_t4(0x0098CDBE, syms["tramp_vt20"]) + enc_t16(0xBF00)),
        (0x0098CDE4, bytes.fromhex("03464af68c70"),     enc_b_w_t4(0x0098CDE4, syms["tramp_vt24"]) + enc_t16(0xBF00)),
        (0x0098D2B6, bytes.fromhex("f0b503af"),         enc_b_w_t4(0x0098D2B6, syms["tramp_otp_hv"])),
        (0x0098C806, bytes.fromhex("4df6b040c0f20f10"), enc_b_w_t4(0x0098C806, syms["tramp_write_spi"]) + enc_t16(0xBF00) * 2),
        (0x0098CA4C, bytes.fromhex("10784ef6e002"),     enc_b_w_t4(0x0098CA4C, syms["s120_is_col_changed"]) + enc_t16(0xBF00)),
        (0x0098D6C6, bytes.fromhex("d0f83415"),         enc_b_w_t4(0x0098D6C6, syms["s120_slvsec_hold"])),
        (0x0098D6D8, bytes.fromhex("90f88116"),         enc_b_w_t4(0x0098D6D8, syms["s120_slvsec_restart"])),
        (0x0098B072, bytes.fromhex("0146b1f5804f"),     enc_b_w_t4(0x0098B072, syms["tramp_is_apsc"]) + enc_t16(0xBF00)),
        (0x002731F8, bytes.fromhex("016845f22002"),     enc_b_w_t4(0x002731F8, syms["tramp_cc_head"]) + enc_t16(0xBF00)),
        (0x002736B8, bytes.fromhex("016845f21f02"),     enc_b_w_t4(0x002736B8, syms["tramp_cc_zaf"]) + enc_t16(0xBF00)),
        (0x00873FB0, bytes.fromhex("b0b502af"),         enc_b_w_t4(0x00873FB0, syms["tramp_dfe_get"])),
        (0x00874094, bytes.fromhex("80b56f46"),         enc_b_w_t4(0x00874094, syms["tramp_dfe_ptr"])),
        # 10 Wave 22 120p->0x0b21 selector, 60p isolation, rate-class, SyncRCCalc & Aspect hooks:
        (0x00B29CBA, bytes.fromhex("4ff42e664ff42e61"), enc_b_w_t4(0x00B29CBA, syms["tramp_sel_120p"]) + enc_t16(0xBF00) * 2),
        (0x00B29B84, bytes.fromhex("40f6213140f62136"), enc_b_w_t4(0x00B29B84, syms["tramp_sel_60p_a"]) + enc_t16(0xBF00) * 2),
        (0x004C01FA, bytes.fromhex("40f6213140f62136"), enc_b_w_t4(0x004C01FA, syms["tramp_sel_60p_b"]) + enc_t16(0xBF00) * 2),
        (0x004C071C, bytes.fromhex("4ff43c624ff43261"), enc_b_w_t4(0x004C071C, syms["tramp_sel_60p_c"]) + enc_t16(0xBF00) * 2),
        (0x00B2AE6C, bytes.fromhex("b0f52e6f"),         enc_b_w_t4(0x00B2AE6C, syms["tramp_rate_cls"])),
        (0x004E7A5C, bytes.fromhex("a1f52e60"),         enc_b_w_t4(0x004E7A5C, syms["tramp_conv1"])),
        (0x00B316B6, bytes.fromhex("a1f52e60"),         enc_b_w_t4(0x00B316B6, syms["tramp_conv2"])),
        (0x004BEA5A, bytes.fromhex("a0f52e61"),         enc_b_w_t4(0x004BEA5A, syms["tramp_chk4bea"])),
        (0x004D442C, bytes.fromhex("aaf84800"),         enc_b_w_t4(0x004D442C, syms["tramp_syncrc_120p"])),
        (0x004BE75C, bytes.fromhex("43f23010c0f2a510"), enc_b_w_t4(0x004BE75C, syms["tramp_yc_120p"]) + enc_t16(0xBF00) * 2),
        (0x004C0E14, bytes.fromhex("43f2a432c0f2a512"), enc_b_w_t4(0x004C0E14, syms["tramp_scaler_120p"]) + enc_t16(0xBF00) * 2),
        (0x004D4DB6, bytes.fromhex("64f275f2"),         enc_bl_t1 (0x004D4DB6, syms["tramp_aspect_120p"])),
        (0x004C0986, bytes.fromhex("41f22913"),         enc_b_w_t4(0x004C0986, syms["tramp_flow_120p"])),
    ]

    word_map, word_order = {}, []
    for va, ob, nb in words:
        assert va not in word_map, f"Duplicate write @ 0x{va:08x}"
        word_map[va] = (ob, nb); word_order.append(va)
    for va, exp_old, new_b in hook_specs:
        assert rd(va, len(exp_old)) == exp_old, f"Stock mismatch @ 0x{va:08x}: got {rd(va, len(exp_old)).hex()}"
        for wva, wob, wnb in diff_span(va, new_b):
            if wva in word_map:
                pob, pnb = word_map[wva]
                word_map[wva] = (pob, bytes(nb_b if nb_b != ob_b else pnb_b for ob_b, pnb_b, nb_b in zip(pob, pnb, wnb)))
            else:
                word_map[wva] = (wob, wnb); word_order.append(wva)
    final_words = [(va, word_map[va][0], word_map[va][1]) for va in word_order]

    guards = [
        (0x0098CD8C, rd(0x0098CD8C, 16)), (0x0098C810, rd(0x0098C810, 16)),
        (0x0098CA58, rd(0x0098CA58, 16)), (0x0098D6E0, rd(0x0098D6E0, 16)),
        (0x0098B07C, rd(0x0098B07C, 16)), (0x00273200, rd(0x00273200, 16)),
        (0x002736C0, rd(0x002736C0, 16)), (0x00873FB8, rd(0x00873FB8, 16)),
        (0x0087409C, rd(0x0087409C, 16)), (0x00B29CC4, rd(0x00B29CC4, 16)),
        (0x004D4430, rd(0x004D4430, 16)), (0x004D4DBC, rd(0x004D4DBC, 16)),
        (0x004BE71C, rd(0x004BE71C, 16)), (0x004BE764, rd(0x004BE764, 16)),
        (0x004C0E04, rd(0x004C0E04, 16)), (0x004C0E1C, rd(0x004C0E1C, 16)),
        (0x004C098C, rd(0x004C098C, 16)),
        (0x00DE99D4, rd(0x00DE99D4, 16)), (0x00DEE6B4, rd(0x00DEE6B4, 16)),
        (0x00116FF0, b"\x00" * 16),       (0x00123000, b"\x00" * 16),
    ]
    for ga, gb in guards:
        for va, _, _ in final_words:
            assert not (ga < va + 4 and va < ga + len(gb)), f"Guard 0x{ga:08x} overlaps 0x{va:08x}"

    design = "scope120p_cp_c2_v1"
    doc = {
        "design": design,
        "build": "a7c2_201",
        "title": "Wave 22 Opt-In Lab R&D (Non-Licensed 100.00% FF 2x2-Binned 2.40:1 CinemaScope @ 119.88p / 100p CP): Stock FREE XAVC S HD 120p/100p -> Native Dual-Core 0x0b21 8L MODE_SEL=0x08 V-ROI (3504x1460 -> 4336x1806 1:1 LRC -> 3840x1600, T_ro=7.95 ms)",
        "kind": "ram_words",
        "artifact": "cpapp-b.bin, strictly volatile RAM-only (0 NAND, 0 NVRAM, 0 LICENSE_TYPE_* bypasses)",
        "generated_by": "wave22_scope120p/build_scope120p_v1.py",
        "s120_register": f"0x{S120_ADDR_REG:08x}",
        "native_mode_id": "0x0b21",
        "rx_cave": f"0x{DRV_RX_BASE:08x}..0x{DRV_RX_BASE+len(drv_padded):08x} ({len(drv_padded)} B)",
        "rw_ram": f"0x{S120_ADDR_REG:08x}..0x{delta_cursor:08x}",
        "meta": {
            "sensor": "3504x1460 active (MODE_SEL=0x08 + r0005=0x05 V-ROI r0006/07=947, r0008/09=739, r000e=18, r0010=31, r0019=41, 8L r0111=0/r0652=3/r07d9=0)",
            "lrc_out": "4336x1806 (1:1 square-pixel h_scale=3310, v_scale=3311, Stock 0x0880 tight (6,4) CamDev dlh=-632)",
            "venc_out": "3840x1600 (2.40:1 CinemaScope @ 119.88p NTSC / 100.00p PAL via Stock FREE XAVC S HD 120p/100p)",
            "vtot": 1603, "s3_live": 1602, "t_ro_ms_ntsc": 7.954, "t_ro_ms_pal": 7.931,
            "isolation": "st->in_120p cleared by ALL 3 S35 HD 60p/30p selectors (0x00b29b84, 0x004c01fa, 0x004c071c)",
        },
        "sites":  [{"ram_address": f"0x{va:x}", "old": ob.hex(), "new": nb.hex()} for va, ob, nb in final_words],
        "guards": [{"ram_address": f"0x{ga:x}", "len": len(gb), "bytes": gb.hex()} for ga, gb in guards],
    }
    (W22_DIR / f"{design}.json").write_text(json.dumps(doc, indent=1) + "\n", encoding="utf8")

    hdr_lines = [
        f"/* Generated by wave22_scope120p/build_scope120p_v1.py: {design}. Strictly volatile RAM-only. */",
        f'#define WORDS_DESIGN "{design}"',
        "struct ram_word { u32 address; u8 stock[4]; u8 changed[4]; };",
        "static const struct ram_word ram_words[] = {",
    ]
    for va, ob, nb in final_words:
        hdr_lines.append(f"    {{ 0x{va:08x}, {{ {hx(ob)} }}, {{ {hx(nb)} }} }},")
    hdr_lines += [
        "};",
        "struct ram_guard { u32 address; u32 len; u8 bytes[16]; };",
        "static const struct ram_guard ram_guards[] = {",
    ]
    for ga, gb in guards:
        hdr_lines.append(f"    {{ 0x{ga:08x}, {len(gb)}, {{ {fmt16(gb)} }} }},")
    hdr_lines.append("};")
    hdr_path = W22_DIR / f"expected_words_{design}.h"
    hdr_path.write_text("\n".join(hdr_lines) + "\n", encoding="utf8")
    print(f"  [BUILT] {design}: {len(final_words)} RAM words, deltas L={len(dl_l)}B R={len(dl_r)}B ZN={len(dl_zn)}B ZA={len(dl_za)}B -> 0x{delta_cursor:08x}")

    OUT_SO.mkdir(parents=True, exist_ok=True)
    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
        "-mcpu=cortex_a53", "-shared", "-fPIC", "-Os", "-nostdlib",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
        "-fno-asynchronous-unwind-tables", "-Wall", "-Wextra", "-Werror",
        "-Wl,-soname,libJit.so", "-Wl,-z,now", "-Wl,--build-id=none", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    pins = {}
    for lv in (16, 17):
        out_so = OUT_SO / f"libJit_c2_level{lv}_{design}.so"
        cmd = cc_so + [f"-DLEVEL={lv}", f'-DWORDS_H="{hdr_path.as_posix()}"', "readcheck.c", str(LIBSC_P), "-o", str(out_so)]
        r = subprocess.run(cmd, cwd=KIT_HLP, capture_output=True, text=True)
        if r.returncode != 0:
            raise RuntimeError(f"L{lv} .so build failed:\n{r.stdout}\n{r.stderr}")
        raw_so = out_so.read_bytes()
        sha = hashlib.sha256(raw_so).hexdigest()
        assert len(raw_so) <= 65520, f"{out_so.name} exceeded 65520 B: {len(raw_so)} B!"
        print(f"    [L{lv} SO] {out_so.name}: {len(raw_so):5d} B (free {65520 - len(raw_so):5d} B) SHA256={sha}")
        pins[lv] = (sha, len(raw_so))
    return pins


def collect_av_scope120p_writes():
    """Collect EXACT writes for Sony's 4 stock FREE XAVC S HD 120p/100p descriptors (idx=10..13, 0 LICENSE_TYPE_4K120P).
    Transforms 1920x1080 1CORE AVC L5.1 -> 3840x1600 Imola2 2CORE_ESRAM_SPEED AVC L6.0 (0x3c),
    preserving stock 100M / 60M 4:2:0 8-bit bitrates and zero overlap with any other profile."""
    prof_by_key = {}
    for poff in range(0x3A901C, 0x3D501C, 0x100):
        if poff + 0x100 > len(av):
            break
        k = struct.unpack_from("<I", av, poff + 0x20)[0]
        w, h = struct.unpack_from("<HH", av, poff + 0x04)
        if k and w in (1280, 1920, 3840, 4096):
            prof_by_key[k] = poff

    D0 = 0x39188C
    other_keys = set()
    for idx in range(700):
        base = D0 + idx * 0x90
        if base + 0x90 > len(av):
            break
        k = struct.unpack_from("<I", av, base + 0x28)[0]
        if k and idx not in (10, 11, 12, 13):
            other_keys.add(k)

    writes = []
    # Unused convert_ext_isp_clip_size table slot 0x38f740 ({1, 5760, 3240, 10}) -> {1, 3840, 1600, 23 (QFHD)}:
    # Without this entry, av-cam.bin:0x196a8c fails ENC_OPEN ("can't convert_ext_isp_clip_size") with uc_clipSize=0!
    clip_old = struct.pack("<III", 5760, 3240, 10)
    clip_new = struct.pack("<III", 3840, 1600, 23)
    assert av[0x38F744:0x38F750] == clip_old, f"Unexpected stock bytes at av-cam 0x38f744: {av[0x38F744:0x38F750].hex()}"
    writes.append((0x38F744, clip_old, clip_new))

    for idx in (10, 11, 12, 13):
        base = D0 + idx * 0x90
        f0, f4, f8 = struct.unpack_from("<III", av, base)
        key = struct.unpack_from("<I", av, base + 0x28)[0]
        assert f0 == 0x04 and f4 == 0 and f8 in (6, 8), f"Unexpected idx={idx} header: {(f0, f4, f8)}"
        assert key not in other_keys, f"idx={idx} key=0x{key:x} unexpectedly shared!"
        poff = prof_by_key[key]

        # Descriptor upgrades (byte-verified vs Stock 2CORE 120p idx=48, height=1600):
        desc_patches = [
            (base + 0x38, struct.pack("<I", 0),          struct.pack("<I", 2)),           # 2CORE_ESRAM_SPEED
            (base + 0x3C, struct.pack("<I", 1),          struct.pack("<I", 6)),           # 2CORE encoder class
            (base + 0x78, struct.pack("<I", 0x00010000), struct.pack("<I", 0x00010002)),  # 2CORE flag
            (base + 0x7E, struct.pack("<H", 1920),       struct.pack("<H", 3840)),        # width 3840
            (base + 0x80, struct.pack("<H", 1080),       struct.pack("<H", 1600)),        # height 1600
        ]
        # Profile upgrades (byte-verified vs Stock 2CORE 120p idx=48, height=1600, half-height=800, AVC L6.0 0x3c):
        prof_patches = [
            (poff + 0x04, struct.pack("<I", 0x04380780), struct.pack("<I", 0x06400F00)),  # 3840x1600
            (poff + 0x34, struct.pack("<I", 1920),       struct.pack("<I", 3840)),
            (poff + 0x38, struct.pack("<I", 1080),       struct.pack("<I", 1600)),
            (poff + 0x4C, struct.pack("<I", 0x00000B40), struct.pack("<I", 0x00001680)),  # 5760 ESRAM stride
            (poff + 0x54, struct.pack("<I", 0x00000101), struct.pack("<I", 0x03200101)),  # 2CORE split half-H = 800
            (poff + 0x60, struct.pack("<I", 0x13000001), struct.pack("<I", 0x14000001)),  # 2CORE profile mode
            (poff + 0x88, struct.pack("<I", 0x01000001), struct.pack("<I", 0x00000001)),  # 2CORE flag
            (poff + 0x8C, struct.pack("<I", 0x07800001), struct.pack("<I", 0x0F000000)),  # width 3840 + 2CORE
            (poff + 0x90, struct.pack("<I", 0x01000438), struct.pack("<I", 0x01000640)),  # height 1600
            (poff + 0xA4, struct.pack("<I", 0x33640108), struct.pack("<I", 0x3C640108)),  # AVC High L6.0 (0x3c)
        ]
        for fo, ob, nb in desc_patches + prof_patches:
            assert av[fo : fo + len(ob)] == ob, f"av-cam stock mismatch @ 0x{fo:x}: got {av[fo:fo+len(ob)].hex()}"
            writes.append((fo, ob, nb))

    writes.sort(key=lambda x: x[0])
    for (a, oa, _), (b, _, _) in zip(writes, writes[1:]):
        assert a + len(oa) <= b, f"av-cam overlap @ 0x{a:x}"
    assert len(writes) == 1 + 4 * 15 == 61
    return writes


def build_file_module() -> dict:
    print("=== [2/2] Building scope120p_file_c2_v1 (Level 19/20, av-cam.bin + libmpr.so) ===")
    design = "scope120p_file_c2_v1"
    ld_f  = W22_DIR / f"_tmp_{design}.ld"
    res_o = W22_DIR / f"_tmp_{design}_res.o"
    tr_o  = W22_DIR / f"_tmp_{design}_tr.o"
    elf_f = W22_DIR / f"_tmp_{design}.elf"
    bin_f = W22_DIR / f"_tmp_{design}.bin"

    ld_f.write_text(f"""ENTRY(s120_tramp_enc1)
libmpr_ret_enc1    = 0x0d2ccc;
libmpr_ret_enc2    = 0x0d2fac;
libmpr_ret_track   = 0x21f2fc;
SECTIONS {{
    . = 0x{MPR_CAVE_BASE:06x};
    .text : {{
        KEEP(*(.text.s120_tramp_enc1))
        KEEP(*(.text.s120_tramp_enc2))
        KEEP(*(.text.s120_tramp_track))
        *(.text*)
    }}
    /DISCARD/ : {{ *(.comment) *(.note*) *(.eh_frame*) }}
}}
""", encoding="utf8")

    cc_a64_cave = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
        "-mcpu=cortex_a53-fp_armv8-neon", "-mgeneral-regs-only", "-fno-vectorize", "-fno-slp-vectorize",
        "-mno-outline-atomics", "-Oz", "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
        "-fno-asynchronous-unwind-tables", "-fno-jump-tables", "-fomit-frame-pointer",
        "-ffunction-sections", "-Wall", "-Wextra", "-Werror",
    ]
    try:
        for cmd in (
            cc_a64_cave + ["-c", str(_paths.find_file("scope120p_file_resolver.c")), "-o", str(res_o)],
            [str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
             "-c", str(_paths.find_file("scope120p_file_tramps.S")), "-o", str(tr_o)],
            [str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib",
             f"-Wl,-T,{ld_f}", "-Wl,--gc-sections", "-Wl,--build-id=none", "-Wl,-z,max-page-size=4096",
             str(tr_o), str(res_o), "-o", str(elf_f)],
            [str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf_f), str(bin_f)],
        ):
            r = subprocess.run(cmd, capture_output=True, text=True)
            if r.returncode != 0:
                raise RuntimeError(f"A64 cave compile failed:\n{r.stdout}\n{r.stderr}")

        syms = parse_elf64_syms(elf_f.read_bytes(), {"s120_tramp_enc1", "s120_tramp_enc2", "s120_tramp_track"})
        assert syms["s120_tramp_enc1"] == MPR_CAVE_BASE
        code = bin_f.read_bytes()
        cave = code + b"\x00" * ((-len(code)) & 15)
        assert MPR_CAVE_BASE + len(cave) <= MPR_CAVE_LIMIT
        assert all(b == 0 for b in mpr[MPR_CAVE_BASE : MPR_CAVE_BASE + len(cave)])
        insns = list(md64.disasm(code, MPR_CAVE_BASE))
        assert len(insns) * 4 == len(code)
        for ins in insns:
            assert ins.mnemonic not in ("adr", "adrp"), f"Unexpected {ins.mnemonic} in libmpr cave @ 0x{ins.address:x}"
        print(f"  [A64 CAVE] 0x{MPR_CAVE_BASE:x}..0x{MPR_CAVE_BASE+len(cave):x} ({len(cave)} B, {len(insns)} insns, 0 ADRP, 0 B .data/.bss)")
    finally:
        for p in (ld_f, res_o, tr_o, elf_f, bin_f):
            p.unlink(missing_ok=True)

    hooks = [
        ("TrackSqModePass",  0x11E3B4, bytes.fromhex("a2724279"), bytes.fromhex("a23641b9")),
        ("SetEncOpenParam",  0x0D2CBC, bytes.fromhex("600b4079"), enc_a64_b(0x0D2CBC, syms["s120_tramp_enc1"])),
        ("SetEncOpenParam2", 0x0D2F9C, bytes.fromhex("600b4079"), enc_a64_b(0x0D2F9C, syms["s120_tramp_enc2"])),
        ("MP4TrackMerge",    0x21F2F8, bytes.fromhex("07840079"), enc_a64_b(0x21F2F8, syms["s120_tramp_track"])),
    ]
    for nm, va, ob, _ in hooks:
        assert mpr[va : va + 4] == ob, f"libmpr stock mismatch at {nm} @ 0x{va:x}"

    lm_entries = [
        (0x000000, 16, 0, mpr[0x000000:0x000010], b""),
        (0x0D2CB0, 12, 0, mpr[0x0D2CB0:0x0D2CBC], b""),
        (0x0D2F90, 12, 0, mpr[0x0D2F90:0x0D2F9C], b""),
        (0x11E3A4, 16, 0, mpr[0x11E3A4:0x11E3B4], b""),
        (0x11E3B8, 16, 0, mpr[0x11E3B8:0x11E3C8], b""),
        (0x21F2EC, 12, 0, mpr[0x21F2EC:0x21F2F8], b""),
        (0x2CDB08,  8, 0, mpr[0x2CDB08:0x2CDB10], b""),
    ]
    for off in range(0, len(cave), 16):
        lm_entries.append((MPR_CAVE_BASE + off, 16, 1, b"\x00" * 16, cave[off : off + 16]))
    for _, va, ob, nb in hooks:
        lm_entries.append((va, 4, 1, ob, nb))

    av_writes = collect_av_scope120p_writes()
    av_guards = [
        (0x38F760, av[0x38F760:0x38F770]),
        (0x39180C, av[0x39180C:0x39181C]),
        (0x3AA41C, av[0x3AA41C:0x3AA42C]),
        (0x3AA91C, av[0x3AA91C:0x3AA92C]),
    ]
    av_entries = [(fo, len(gb), 0, gb, b"") for fo, gb in av_guards] + [(fo, len(ob), 1, ob, nb) for fo, ob, nb in av_writes]
    av_entries.sort(key=lambda x: x[0])
    for (a, la, _, _, _), (b, _, _, _, _) in zip(av_entries, av_entries[1:]):
        assert a + la <= b, f"av-cam site overlap: 0x{a:x}+{la} vs 0x{b:x}"
    av_first = av_entries[0][0] & ~0xFFF
    av_bytes = ((av_entries[-1][0] + av_entries[-1][1] + 0xFFF) & ~0xFFF) - av_first

    mp_max = ((max(len(av_entries), len(lm_entries)) + 15) // 16) * 16
    hdr_lines = [
        f"/* Generated by wave22_scope120p/build_scope120p_v1.py: {design}. Strictly volatile RAM-only. */",
        f'#define MP_DESIGN "{design}"',
        '#define MP_LIB "libmpr.so"',
        "#define MP_LM_ORDERED 1",
        f"#define MP_AV_FIRST 0x{av_first:x}UL",
        f"#define MP_AV_BYTES 0x{av_bytes:x}UL",
        f"#define MP_MAX {mp_max}",
        "struct mp_site { u32 off; u8 len; u8 kind; u8 stock[16]; u8 changed[16]; };",
        "static const struct mp_site mp_av[] = {",
    ]
    for fo, ln, k, sb, cb in av_entries:
        hdr_lines.append(f"    {{ 0x{fo:x}, {ln}, {k}, {{ {fmt16(sb)} }}, {{ {fmt16(cb)} }} }},")
    hdr_lines += ["};", "static const struct mp_site mp_lm[] = {"]
    for va, ln, k, sb, cb in lm_entries:
        hdr_lines.append(f"    {{ 0x{va:x}, {ln}, {k}, {{ {fmt16(sb)} }}, {{ {fmt16(cb)} }} }},")
    hdr_lines.append("};")
    mp_hdr = W22_DIR / f"expected_mp_{design}.h"
    mp_hdr.write_text("\n".join(hdr_lines) + "\n", encoding="utf8")

    des = {
        "design": design,
        "camera": "ILCE-7CM2 (a7C II Ver. 2.01)",
        "label": "Wave 22 Opt-In Lab R&D (Non-Licensed 2.40:1 CinemaScope 3840x1600 @ 119.88p / 100p Encoder+Muxer: 4 Stock FREE XAVC S HD 120p/100p profiles -> 2CORE_ESRAM_SPEED AVC L6.0 0x3c, stock elst, 0 LICENSE_TYPE_4K120P)",
        "generated_by": "wave22_scope120p/build_scope120p_v1.py",
        "cave": f"0x{MPR_CAVE_BASE:x}..0x{MPR_CAVE_BASE+len(cave):x}",
        "cave_bytes": len(cave),
        "lm_hooks": [{"name": nm, "va": f"0x{va:x}", "old": ob.hex(), "new": nb.hex()} for nm, va, ob, nb in hooks],
        "av_profiles_patched": 4,
        "av_write_count": len(av_writes),
        "target_width": 3840,
        "target_height": 1600,
    }
    (W22_DIR / f"{design}.json").write_text(json.dumps(des, indent=2) + "\n", encoding="utf8")

    OUT_SO.mkdir(parents=True, exist_ok=True)
    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
        "-mcpu=cortex_a53-fp_armv8-neon", "-mgeneral-regs-only", "-fno-vectorize", "-fno-slp-vectorize",
        "-mno-outline-atomics", "-shared", "-fPIC", "-Os", "-nostdlib",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
        "-fno-asynchronous-unwind-tables", "-Wall", "-Wextra", "-Werror",
        "-Wl,-soname,libJit.so", "-Wl,-z,now", "-Wl,--build-id=none", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    pins = {}
    for lv in (19, 20):
        out_so = OUT_SO / f"libJit_c2_level{lv}_{design}.so"
        cmd = cc_so + [
            f"-DLEVEL={lv}", f'-DMP_H="{mp_hdr.as_posix()}"',
            "-DAVCAM_PHYS=0x401000000UL", "readcheck.c", "-o", str(out_so),
        ]
        r = subprocess.run(cmd, cwd=KIT_HLP, capture_output=True, text=True)
        if r.returncode != 0:
            raise RuntimeError(f"L{lv} .so build failed:\n{r.stdout}\n{r.stderr}")
        raw_so = out_so.read_bytes()
        sha = hashlib.sha256(raw_so).hexdigest()
        assert len(raw_so) <= 65520, f"{out_so.name} exceeded 65520 B: {len(raw_so)} B!"
        print(f"    [L{lv} SO] {out_so.name}: {len(raw_so):5d} B (free {65520 - len(raw_so):5d} B) SHA256={sha}")
        pins[lv] = (sha, len(raw_so))
    return pins


def main():
    cp_pins   = build_cp_module()
    file_pins = build_file_module()
    print("\n=== Wave 22 Build Summary (4 volatile RAM-only .so binaries) ===")
    for lv, (sha, sz) in sorted(cp_pins.items()):
        print(f"  L{lv} scope120p_cp_c2_v1   : {sz:5d} B  {sha}")
    for lv, (sha, sz) in sorted(file_pins.items()):
        print(f"  L{lv} scope120p_file_c2_v1 : {sz:5d} B  {sha}")


if __name__ == "__main__":
    main()
