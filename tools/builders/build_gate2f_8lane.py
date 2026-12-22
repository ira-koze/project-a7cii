"""Clean-Room Builder for Gate 2F (Native-0x0821 Dual-Core 8-Lane FF 4K 60p: ff60p_2f_8lane_c2_v1).

Strictly volatile RAM-only (0 NVRAM, 0 appFw.so, 0 LSE, <= 65,520 B, DT_SONAME=libJit.so).
NEVER touches USB or connected hardware.

Dual-Fix Breakthrough over Gate 2E v2 (CT6_20261218T131353Z / 132246Z / 132323Z):
  1. Native 8-Lane SLVS-EC on MODE_SEL=0x08 (3504x2336, 11-bit ADC, T_ro=12.41 ms):
     Starts from verbatim Stock 0x5002 col 2 SPI (129 bytes) and sets ONLY the exact 3 proven
     6L->8L lane-partition registers across all 129 rows of 0x010FDCB0:
       - Row  28 (0x011F845E, r0111): 0x01 (6L) -> 0x00 (8L)
       - Row 108 (0x011F8672, r0652): 0x00 (6L) -> 0x03 (8L)
       - Row 118 (0x011F86A6, r07d9): 0x08 (6L) -> 0x00 (8L)
     Matches 100% of Sony's Stock Video (6/6) & Dual-Core (8/8) modes (including 3516w Dual-Core 0xe000
     & 11-bit 3536w 0x0ae0); eliminates ALL 8L<->6L SLVS-EC lane-count switching!
  2. Live Same-Mode 0x0821->0x0821 WriteSpi(23) + CetusSlvsecDriver Synchronization inside MainTick:
     Because Sony's SetImagerMode/WriteSpi(23) is NOT called on a live Cinema Lab menu toggle
     (m534==m538==m53c==0x0821), w15_slvsec_hold() detects 0x00117000 != st->last_spi_ff BEFORE
     MainTick transmits 0x010FD8D0/0x010FD8B8, immediately loads all 129 SPI registers (8-lane
     MODE_SEL=0x08 if ON, Stock 0x0821 col 14 if OFF), holds SLVS-EC on Frame N while SPI transmits,
     and restarts CetusSlvsecDriver on Frame N+1 with exact 8-lane pad (0x40 ON / 0x80 OFF)!
  3. Gate 2G Literal 100.00% Full-Frame (1.000x Zero Crop!) + L1 CamNrv 3DNR RDC EncType=6 (64x2 = 128-Byte Block)
     & Bayer-Even Parity:
     Uses dw = -576 (-9 x 64) -> w_pipe=1792 (28x64), full_w=3584 (56x64 = 28x128, stride_B=7168 = 28x256),
     sensor span=[8..3535] (3528 px, 0 H-OB intrusion), active=[20..3523] = 3504 px (BIT-EXACT Stock 0x5002!),
     padR=56, r15c=1744 (w_pipe-48; Stock 0x0b21 uses w_pipe-52), Stock 0x0880 silicon-proven (x_out=6, y_out=4)
     CamDev (bit-identical 2176+2160=4336x2438 output to DMM/VENC!), Bayer-even v_m & crop_y on ALL profiles:
       - P0  16:9   : 3504x1972 (100.00% FF, 1.000x crop, v_m=186, crop_y=182, CamLrc=(3310,3313))
       - P1A 3:2 OG : 3504x2328 (100.00% FF width x 99.66% H, v_m=8, crop_y=4, CamLrc=(3310,3911))
       - P2A 2.40:1 : 3504x1972 -> 12:5 CinemaScope (100.00% FF width!)
  4. Preserves ALL 5 Gate 2E v2 hardware fixes (5-stage 0x01210F4A CamCore cache bypass, G2E_R
     w_in_R=2240 & +0x3e8=0x08b701b8, G2E_L +0x3a8=0x00130002, 3516w Stream-1 ZAF, +0x350=1792w).
"""
from __future__ import annotations

import hashlib
import json
import os
import struct
import subprocess
from pathlib import Path

import capstone


def _resolve_mod_root() -> Path:
    env = os.environ.get("A7CII_MOD_ROOT")
    if env:
        return Path(env).resolve()
    here = Path(__file__).resolve().parent
    for cand in (here, *here.parents):
        if (cand / "a7cii-open-gate-kit-v1").is_dir():
            return cand
    return here


MOD_ROOT  = _resolve_mod_root()
GATE_DIR  = Path(__file__).resolve().parent
OUT_SO    = GATE_DIR / "out_so_2f"
PY        = MOD_ROOT / "a7cii-open-gate-test" / "windows" / ".venv" / "Scripts" / "python.exe"
DEV_DIR   = MOD_ROOT / "unpacked_201" / "firmware.tar_unpacked" / "0700_part_image" / "dev"
CPAPP     = DEV_DIR / "nflasha8_unpacked" / "cpapp-b.bin"
LIBSC_P   = DEV_DIR / "nflasha15_unpacked" / "lib" / "libsencore.so"
KIT_CT6   = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
KIT_HLP   = KIT_CT6 / "helper"

BASE                  = 0x00108000
DRV_RX_BASE           = 0x00C2F5C0
DRV_RX_LIMIT          = 0x00C2FC40
W15_ADDR_REG          = 0x00117000
W15_REG_OFF           = 0x46460000
W15_ADDR_CFG          = 0x00117040
W15_ADDR_STATE        = 0x00117140
W15_ADDR_DFE_ENTRY_FF = W15_ADDR_STATE + 0x48
W15_ADDR_REC_FF       = 0x0011A800 + 30 * 0x170
W15_ADDR_SPI_BASE     = 0x00117200
W15_ADDR_ZPD_OPB      = 0x00117400
W15_ADDR_BUNDLES      = 0x00117500
W15_ADDR_DELTAS       = 0x00120800
W15_ADDR_DELTAS_LIM   = 0x00123000

cp = CPAPP.read_bytes()
mdt = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB)


def rd(va: int, n: int) -> bytes:
    return cp[va - BASE : va - BASE + n]


def get_words(va: int, n: int) -> list[int]:
    return list(struct.unpack_from(f"<{n}I", cp, va - BASE))


def pk(hi: int, lo: int) -> int:
    return ((hi & 0xFFFF) << 16) | (lo & 0xFFFF)


def upk(w: int) -> tuple[int, int]:
    return (w >> 16) & 0xFFFF, w & 0xFFFF


def get_spi_col(col: int) -> bytearray:
    return bytearray(rd(0x010FDCB0 + r * 0x18 + 4 + col, 1)[0] for r in range(129))


def get_spi_col2_8lane() -> bytearray:
    """Verbatim Stock 0x5002 col 2 (MODE_SEL=0x08, 3504x2336, 11-bit, 0 V-ROI) switched to
    exact 8-lane SLVS-EC triplet (r0111=0x00, r0652=0x03, r07d9=0x00)."""
    col = get_spi_col(2)
    # Prove exact register addresses at rows 28, 108, 118 before patching
    assert struct.unpack_from("<I", rd(0x010FDCB0 +  28 * 0x18, 4))[0] == 0x011F845E
    assert struct.unpack_from("<I", rd(0x010FDCB0 + 108 * 0x18, 4))[0] == 0x011F8672
    assert struct.unpack_from("<I", rd(0x010FDCB0 + 118 * 0x18, 4))[0] == 0x011F86A6
    assert (col[28], col[108], col[118]) == (0x01, 0x00, 0x08)
    col[28]  = 0x00  # r0111: 8-lane SLVS-EC (matches 11/11 8L cols)
    col[108] = 0x03  # r0652: 8-lane TX enable (matches 11/11 8L cols)
    col[118] = 0x00  # r07d9: 8-lane PHY config (matches 11/11 8L cols)
    return col


def get_row(tva: int, stride: int, idx: int) -> bytearray:
    return bytearray(rd(tva + idx * stride, stride))


def pack_row_bundle(crop, meta, zalign, tbl_b, stride, ntsc_hv, pal_hv, win0, win1, zaf_out, ro) -> bytes:
    # 4-byte-aligned tables first (+0..+171): crop(20), meta(28), tbl_b(28 @ +48), stride(12),
    # ntsc_hv(24 @ +88), pal_hv(24 @ +112), zaf_out(16 @ +136), ro(20 @ +152); then 2B-aligned
    # zalign(14 @ +172), win0(38 @ +186), win1(38 @ +224), 2B pad -> 264 B total.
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
    """Exact Ver. 2.01 0x007a4a6e / 0x007a4bb2 / 0x007a110a equations (32-bit v78c)."""
    h_scale = (((act_w << 13) // lrc_w) + 1) >> 1
    v_scale = (((act_h << 13) // lrc_h) + 1) >> 1
    l788 = (x_in_start * 4096 + (((act_w << 12) - 0xFFF) >> 1)) - ((lrc_w // 2) * h_scale - (h_scale >> 1)) - x_out_start * h_scale
    v78c = (y_in_start * 4096 + (((act_h << 12) - 0xFFF) >> 1)) - ((lrc_h // 2) * v_scale - (v_scale >> 1)) - y_out_start * v_scale
    r788 = l788 + h_scale * r174 - (r15c << 12)
    assert 0 <= l788 <= 0xFFFF, f"l788 out of range: 0x{l788:x}"
    assert 0 <= v78c <= 0x00FFFFFF, f"v78c out of 24-bit Q12 range: 0x{v78c:x}"
    assert 0x4000 <= r788 <= 0xFFFF, f"r788=0x{r788:x} violates [4.0..16.0px]"
    return h_scale, v_scale, l788, v78c, r788


def synth_dual_core_0821_gate2f(is_right: bool, h_act: int = 1972) -> tuple[list[int], int]:
    """Clones Stock 0x0821 (0x00D564A8 L / 0x00D57060 R, 11-bit Dual-Core 60p) + Stock 0x0880 silicon-proven
    (x_out=6, y_out=4) CamDev block (0x00D57C18 L / 0x00D587D0 R, bit-identical 2176+2160=4336x2438 DMM output)
    with literal 100.00% Full-Frame 3504px active geometry (w_pipe=1792=28x64, full_w=3584=28x128, padR=56).
    Parameterized by Bayer-even h_act: 1972 (P0 16:9 / P2A 2.40:1, v_m=186) or 2328 (P1A 3:2 Open Gate, v_m=8)."""
    src_va   = 0x00D57060 if is_right else 0x00D564A8
    ref80_va = 0x00D587D0 if is_right else 0x00D57C18
    w   = get_words(src_va, 750)
    w80 = get_words(ref80_va, 750)

    v_ob     = 14
    v_ob_cl  = 10
    zaf_h    = 97
    h_mid    = 2344
    h_in     = 2358
    v_m      = (h_mid - h_act) // 2
    assert h_act + 2 * v_m == h_mid and (v_m & 1) == 0, f"Bayer-even v_m violated: h_act={h_act}, v_m={v_m}"

    dh_in  = h_in  - 2670
    dh_mid = h_mid - 2644
    dh_act = h_act - 2592
    dv_top = v_ob  - 26

    # Gate 2G: w_pipe=1792 (28x64), full_w=3584 (28x128), span=[8..3535]=3528, active=[20..3523]=3504 (100.00% FF!)
    dw       = -576                # 2368 -> 1792 (-9 x 64)
    dw2      = dw // 2             # -288
    dw4      = dw // 4             # -144
    d_padR   = 16                  # padR 40 -> 56 on R (Stock padL goes up to 76)
    dw_mid_r = dw - d_padR         # -592 (R w_mid 2768 -> 2176)
    h_ob_l   = 8
    x_in_m   = 12                  # Exact Stock 0x5002 & Stock 0x0880 horizontal margin!
    act_w    = 3504                # LITERAL 100.00% FULL FRAME (1.000x crop)!
    w_pipe   = 1792
    w_mid    = (2768 + dw_mid_r) if is_right else (2664 + dw)               # R=2176, L=2088
    w_in     = (h_ob_l + 0x1B8 + w_pipe) if is_right else (w_mid + 0x50)    # R=2240, L=2168
    dw_in    = w_in - (2824 if is_right else 2744)                          # R=-584, L=-576
    dw4_in   = dw_in // 4                                                   # R=-146, L=-144
    pad_r    = w_in - w_mid - h_ob_l if is_right else 0                     # R=56, L=0
    assert (not is_right) or (pad_r == 56 and w_in == 2240 and w_mid == 2176 and dw_in == -584)
    assert is_right or (w_in == 2168 and w_mid == 2088 and dw_in == -576)

    x_right    = 0x07D8 + dw                                                # 1432
    d_r15      = -8                                                         # r15c = w_pipe - 48 = 1744 (Stock 0x0b21 uses -52)
    r15c       = (0x0918 + dw) + d_r15                                      # 1744
    span       = 2 * w_pipe - 56                                            # 3528 ([8..3535])
    w_lrc_in_r = span - r15c                                                # 1784 (d_w_lrc_r = -584)
    d_w_lrc_r  = w_lrc_in_r - 2368                                          # -584
    r174       = 0x0870                                                     # Stock 0x0880 exact r174 = 2160!
    lrc_w, lrc_h = 4336, 2438
    x_out_start, y_out_start = 6, 4                                         # Stock 0x0880 exact tight border!

    def set_w(off: int, hi: int, lo: int):
        w[off // 4] = pk(hi, lo)

    def add_hl(off: int, dhi: int, dlo: int):
        hi, lo = upk(w[off // 4])
        w[off // 4] = pk(hi + dhi, lo + dlo)

    # Transplant Stock 0x0880's silicon-proven (x_out=6, y_out=4) CamDev block (+0x174..+0x190, +0x780, +0x790..+0x940).
    # Downstream +0x190..+0x1D8 (2176+2160=4336x2438) is ALREADY 100% bit-identical between 0x0880 and 0x0821!
    for off in list(range(0x174, 0x190, 4)) + [0x780] + list(range(0x790, 0x940, 4)):
        w[off // 4] = w80[off // 4]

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

    dx_act = 44 - x_in_m  # Stock 0x0821 had x_in_m=44 -> x_in_m=12 gives +32 active width per side!
    if not is_right:
        for off in (0x00C, 0x028, 0x030, 0x04C, 0x054, 0x064, 0x06C, 0x090, 0x0AC, 0x0B4,
                    0x0C4, 0x0CC, 0x0DC, 0x0E4, 0x0FC, 0x104, 0x114, 0x11C, 0x12C, 0x134,
                    0x148, 0x150, 0x160, 0x168):
            add_hl(off, dh_mid, dw)
        for off in (0x014, 0x038, 0x05C, 0x074, 0x098, 0x0BC, 0x0D4, 0x0EC, 0x10C, 0x124, 0x13C,
                    0x158, 0x170):
            add_hl(off, dh_act, dw + dx_act)
    else:
        # Buffer widths track dw (-576); real-pixel mid widths track dw_mid_r (-592); LRC-in widths track d_w_lrc_r (-584)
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

    # Embedded Stream-1 ZAF (exact Stock 0x5002 3516w x 97r)
    set_w(0x1DC, zaf_h + 4, 0x0DC8)
    set_w(0x1E4, zaf_h,     0x0DC0)
    set_w(0x1E8, 4,         0x000A)
    set_w(0x1EC, zaf_h,     0x0DBC)
    set_w(0x204, 0x0DC0,    0x0000)
    w[0x208 // 4] = zaf_h
    set_w(0x20C, 0x0DC0,    0x0000)
    w[0x210 // 4] = pk(2, zaf_h)
    set_w(0x214, 0x0DBC,    0x0000)
    w[0x218 // 4] = zaf_h

    # OB / IIF_PRE / IIF_CAM_A (+0x248=0x04, +0x24c=0x00, +0x270=0x01 preserved!)
    assert w[0x248 // 4] == 0x0004 and w[0x24C // 4] == 0x0000 and w[0x270 // 4] == 0x0001
    set_w(0x230, pad_r if is_right else 0x0000, 0)
    set_w(0x238, x_right if is_right else 0x50, h_in)
    set_w(0x23C, w_mid, 0)
    w[0x240 // 4] = v_ob_cl
    w[0x274 // 4] = 0x000001BE
    w[0x278 // 4] = 0x01B901B9

    w310   = 0x0098
    w314lo = 0x00A5
    w318   = 0x00A6
    w31clo = 0x09CD
    vtot   = 0x09CF

    w[0x290 // 4] = 0x007C
    w[0x2A0 // 4] = vtot
    set_w(0x2B4, w318, 0x001A)
    set_w(0x300, 0x01D0, vtot - 1)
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
        set_w(0x33C, 3535, 3535 - w_mid + 1)  # [1360..3535] = 2176 px (736 px overlap = Stock!)
        set_w(0x348, 0x3FFF, 0)
    set_w(0x350, 876 + w_pipe - 1, 876)       # Centered 1792px window inside [8..3535]
    set_w(0x360, 0x3FFF, 876)

    for off in (0x384, 0x394, 0x39C, 0x3A0, 0x3FC, 0x404,
                0x42C, 0x430, 0x434, 0x438, 0x43C, 0x440):
        add_hl(off, dw4_in, dh_in)
    for off in (0x40C, 0x414, 0x41C, 0x448):
        add_hl(off, dw4, dh_in)
    # +0x424 tracks w_mid/4 - 1 on R (proven via linear-independence diff of Stock 0x0880 vs 0x0821!)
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
        w[0x460 // 4] = 444                   # Optical center L (within w_pipe/4 - 4 = 444; L - R == x_right/4 = 358!)
    else:
        set_w(0x3CC, w_in - 1, w_in - h_ob_l)
        set_w(0x3D0, w_mid - 1, 0)
        w[0x3E4 // 4] = 0x01B70000
        set_w(0x3E8, 0x1B8 + w_pipe - 1, 0x1B8)
        add_hl(0x454, 0, dw4_in)
        w[0x460 // 4] = 444 - (x_right // 4)  # 86 (exact L(+0x460) - R(+0x460) == x_right/4 across 0x0880 & 0x0821!)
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
    # +0x590/+0x594: exact (span // 4, h_mid // 4) verified across Stock 0x0880 & 0x0821!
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

    h_half_mid = h_mid // 2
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
    set_w(0x784, h_scale, v_scale)
    w[0x788 // 4] = r788 if is_right else l788
    w[0x78C // 4] = v78c

    w_lrc_in, h_lrc_in = upk(w[0x77C // 4])
    w_lrc_out, h_lrc_out = upk(w[0x780 // 4])
    if is_right:
        max_in_r = (r788 + (w_lrc_out - 1) * h_scale) / 4096.0
        assert max_in_r <= w_lrc_in - 8.0, f"R LRC right margin too tight: {w_lrc_in - max_in_r:.2f}px"
    max_in_v = (v78c + (h_lrc_out - 1) * v_scale) / 4096.0
    assert max_in_v <= h_lrc_in - 4.0, f"V LRC bottom margin too tight: {h_lrc_in - max_in_v:.2f}px"

    w[0x948 // 4] = 0x00D6FB6C
    w[0x94C // 4] = 0x00D6FC94
    w[0x950 // 4] = 0x00D6FDBC
    w[0x958 // 4] = 0x4A
    w[0x95C // 4] = pk(0, 0x0101)
    w[0x998 // 4] = 1
    w[0x99C // 4] = 0x0A
    return w, vtot


def make_stock_5002_zaf_video_flags(src_va: int) -> list[int]:
    """100% STOCK 0x5002 97r ZAF (0x00D6D5C0 NORM / 0x00D6D830 ALT) — ONLY 4 Video IIF_PRE flags updated!"""
    w = get_words(src_va, 156)
    w[0x074 // 4] = 0x00000100
    w[0x078 // 4] = 0x00000001
    w[0x080 // 4] = 0x00010101
    w[0x084 // 4] = 0x00000001
    return w


def make_gate2f_row_bundle(h_act: int = 1972) -> bytes:
    """264-byte row bundle for Gate 2G (Native-0x0821 8-lane MODE_SEL=0x08 + literal 100.00% FF 3504px, Bayer-even)."""
    act_w = 3504
    v_ob  = 14
    v_m   = (2344 - h_act) // 2
    h_in  = h_act + 2 * v_m + v_ob
    assert h_in == 2358 and (v_m & 1) == 0
    crop_x = (3504 - act_w) // 2
    crop_y = (2336 - h_act) // 2
    assert crop_x == 0 and (crop_y & 1) == 0

    crop = bytearray(20)
    struct.pack_into("<IHHHH", crop, 0, 4, crop_x, crop_y, 0, 0)
    struct.pack_into("<HH", crop, 16, 0xFFFF, 0)

    meta = get_row(0x00DEA8D4, 28, 23)
    struct.pack_into("<HH", meta, 6, 3, 3)

    zalign = get_row(0x00EE0ABE, 14, 5)
    struct.pack_into("<H", zalign, 8, 2 * crop_y + 1)

    tbl_b = get_row(0x00DE9CA4, 28, 5)
    struct.pack_into("<I", tbl_b, 0, 0)

    stride  = struct.pack("<III", 0, 2, 1760)
    ntsc_hv = get_row(0x00DEA154, 24, 5)
    pal_hv  = get_row(0x00DEA424, 24, 5)

    # Stock 0x5002 win0 already has exact 100% FF horizontal geometry (8, 6, 6, 3504, 6, 6, 0 -> sum=3536)!
    win0 = get_row(0x00EE01D6, 38, 5)
    struct.pack_into("<HHH", win0, 24, v_m, h_act, v_m)

    win1   = get_row(0x00EE064A, 38, 5)
    zafout = get_row(0x00DEA6F4, 16, 5)

    ro = get_row(0x00EE0C62, 20, 5)
    struct.pack_into("<H", ro, 16, (h_in // 2) + 20)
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


def compile_thumb_driver():
    tramp_syms = [
        "tramp_vt18", "tramp_vt1c", "tramp_vt20", "tramp_vt24",
        "tramp_otp_hv", "tramp_write_spi", "w15_is_col_changed",
        "w15_slvsec_hold", "w15_slvsec_restart", "tramp_is_apsc",
        "tramp_cc_head", "tramp_cc_zaf", "tramp_dfe_get", "tramp_dfe_ptr",
    ]
    ld_drv = GATE_DIR / "_tmp_g2f_drv.ld"
    drv_c_o = GATE_DIR / "_tmp_g2f_drv_c.o"
    drv_s_o = GATE_DIR / "_tmp_g2f_drv_s.o"
    drv_elf = GATE_DIR / "_tmp_g2f_drv.elf"
    drv_bin = GATE_DIR / "_tmp_g2f_drv.bin"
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
SECTIONS {{
    . = 0x{DRV_RX_BASE:08x};
    .text : {{
        KEEP(*(.text.tramps))
        KEEP(*(.text.w15_is_col_changed))
        KEEP(*(.text.w15_slvsec_hold))
        KEEP(*(.text.w15_slvsec_restart))
        *(.text*)
    }}
    /DISCARD/ : {{ *(.comment) *(.ARM.*) *(.note*) *(.eh_frame*) }}
}}
""", encoding="utf8")

    cc_thumb = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "thumb-freestanding-eabi", "-mcpu=cortex_r5",
        "-mno-unaligned-access", "-Oz", "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
        "-fno-unwind-tables", "-fno-asynchronous-unwind-tables", "-fno-jump-tables", "-ffunction-sections",
        "-Wall", "-Wextra", "-Werror", f"-I{GATE_DIR}",
    ]
    try:
        for cmd in (
            cc_thumb + ["-c", str(GATE_DIR / "ff60p_2f_8lane_drv.c"), "-o", str(drv_c_o)],
            cc_thumb + ["-c", str(GATE_DIR / "ff60p_2f_8lane_tramps.S"), "-o", str(drv_s_o)],
            [str(PY), "-B", "-m", "ziglang", "cc", "-target", "thumb-freestanding-eabi", "-mcpu=cortex_r5", "-nostdlib",
             f"-Wl,-T,{ld_drv}", "-Wl,--gc-sections", "-Wl,--build-id=none", str(drv_s_o), str(drv_c_o), "-o", str(drv_elf)],
            [str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(drv_elf), str(drv_bin)],
        ):
            r = subprocess.run(cmd, capture_output=True, text=True)
            if r.returncode != 0:
                raise RuntimeError(f"Compile failed:\n{r.stdout}\n{r.stderr}")
        syms = parse_elf32_syms(drv_elf.read_bytes(), set(tramp_syms))
        drv_code = drv_bin.read_bytes()
        drv_padded = drv_code + b"\x00" * ((-len(drv_code)) & 3)
        assert DRV_RX_BASE + len(drv_padded) <= DRV_RX_LIMIT, f"Driver cave overflow: {len(drv_padded)} B / {DRV_RX_LIMIT - DRV_RX_BASE} B"
        assert all(b == 0 for b in cp[DRV_RX_BASE - BASE : DRV_RX_BASE - BASE + len(drv_padded)])
        insns = list(mdt.disasm(drv_code, DRV_RX_BASE))
        assert sum(i.size for i in insns) == len(drv_code)
        bad_64 = [
            f"0x{i.address:08x}: {i.mnemonic} {i.op_str}"
            for i in insns
            if i.mnemonic.startswith(("ldrd", "strd")) and "[sp" not in i.op_str
        ]
        assert not bad_64, f"Strongly-Ordered unsafe non-stack 64-bit ldrd/strd in Thumb driver: {bad_64}"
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


def main():
    print("=== Gate 2F Native-0x0821 8-Lane + Live-SPI Clean-Room Builder ===")
    drv_padded, syms = compile_thumb_driver()
    print(f"[THUMB DRV] 0x{DRV_RX_BASE:08x}..0x{DRV_RX_BASE+len(drv_padded):08x} ({len(drv_padded)} B / {DRV_RX_LIMIT-DRV_RX_BASE} B, free {DRV_RX_LIMIT-DRV_RX_BASE-len(drv_padded)} B)")

    cc_l, vtot_l   = synth_dual_core_0821_gate2f(False, h_act=1972)
    cc_r, vtot_r   = synth_dual_core_0821_gate2f(True,  h_act=1972)
    cc1_l, vtot1_l = synth_dual_core_0821_gate2f(False, h_act=2328)
    cc1_r, vtot1_r = synth_dual_core_0821_gate2f(True,  h_act=2328)
    assert vtot_l == vtot_r == vtot1_l == vtot1_r == 2511

    dl_l  = make_delta_stream(get_words(0x00D564A8, 750), cc_l)
    dl_r  = make_delta_stream(get_words(0x00D57060, 750), cc_r)
    dl_zn = make_delta_stream(get_words(0x00D6D5C0, 156), make_stock_5002_zaf_video_flags(0x00D6D5C0))
    dl_za = make_delta_stream(get_words(0x00D6D830, 156), make_stock_5002_zaf_video_flags(0x00D6D830))
    dl_p1_ovl_l = make_delta_stream(cc_l,  cc1_l)
    dl_p1_ovl_r = make_delta_stream(cc_r,  cc1_r)
    dl_p0_rst_l = make_delta_stream(cc1_l, cc_l)
    dl_p0_rst_r = make_delta_stream(cc1_r, cc_r)
    assert len(dl_zn) == 4 + 4 * 8 and len(dl_za) == 4 + 4 * 8
    assert len(dl_p1_ovl_l) == 4 + 28 * 8 and len(dl_p1_ovl_r) == 4 + 28 * 8
    assert len(dl_p0_rst_l) == 4 + 28 * 8 and len(dl_p0_rst_r) == 4 + 28 * 8

    spi_8lane = get_spi_col2_8lane()
    assert spi_8lane[0] == 0x08 and spi_8lane[2] == 0x00 and spi_8lane[13] == 0x02
    assert (spi_8lane[28], spi_8lane[108], spi_8lane[118]) == (0x00, 0x03, 0x00)
    row_bundle0 = make_gate2f_row_bundle(1972)
    row_bundle1 = make_gate2f_row_bundle(2328)
    assert len(row_bundle0) == 264 and len(row_bundle1) == 264

    words = []
    append_zero_blob(words, DRV_RX_BASE, drv_padded)
    append_zero_blob(words, W15_ADDR_REG, struct.pack("<I", W15_REG_OFF))

    zpd_buf = bytearray(rd(0x00DEE6B4, 31 * 8))
    assert struct.unpack_from("<IHH", zpd_buf, 24 * 8) == (0x0821, 7, 0)
    append_zero_blob(words, W15_ADDR_ZPD_OPB, bytes(zpd_buf))

    delta_cursor = W15_ADDR_DELTAS
    def place(blob: bytes) -> int:
        nonlocal delta_cursor
        va = delta_cursor
        append_zero_blob(words, va, blob)
        delta_cursor = (delta_cursor + len(blob) + 7) & ~7
        assert delta_cursor <= W15_ADDR_DELTAS_LIM, f"Delta overflow: 0x{delta_cursor:x}"
        return va

    append_zero_blob(words, W15_ADDR_SPI_BASE, bytes(spi_8lane))
    append_zero_blob(words, W15_ADDR_BUNDLES, row_bundle0)
    append_zero_blob(words, W15_ADDR_BUNDLES + 264, row_bundle1)
    tbl_specs = [
        (0,  5, 20), (0,  7, 28), (0,  9, 28), (0, 10, 12),
        (0, 11, 24), (0, 12, 24), (0, 15, 16), (0, 17, 20),
        (0,  8, 14), (0, 13, 38), (0, 14, 38),
    ]
    for bidx in (0, 1):
        tmpl = [0] * 18
        rb_va = W15_ADDR_BUNDLES + bidx * 264
        for _, dp_idx, stride in tbl_specs:
            tmpl[dp_idx] = (rb_va - 23 * stride) & 0xFFFFFFFF
            rb_va += stride
        append_zero_blob(words, W15_ADDR_BUNDLES + 528 + bidx * 72, struct.pack("<18I", *tmpl))
    va_dl       = place(dl_l)
    va_dr       = place(dl_r)
    va_zn       = place(dl_zn)
    va_za       = place(dl_za)
    va_p1_ovl_l = place(dl_p1_ovl_l)
    va_p1_ovl_r = place(dl_p1_ovl_r)
    va_p0_rst_l = place(dl_p0_rst_l)
    va_p0_rst_r = place(dl_p0_rst_r)

    state_ptrs_blob = struct.pack(
        "<16I",
        W15_ADDR_REC_FF,                      # +0x08: rec_ff
        0x0011D800,                           # +0x0c: cc_head_l
        0x0011F800,                           # +0x10: cc_zaf_norm
        0x0039C469,                           # +0x14: build_rec_fn
        0x018AEB8C,                           # +0x18: live_imx_va
        0x010FDCB0,                           # +0x1c: spi_tbl_va
        0x010FE8E0,                           # +0x20: col_tbl_va
        0x01210F4A,                           # +0x24: cc_nocache_va
        W15_REG_OFF,                          # +0x28: reg_off_magic
        W15_ADDR_BUNDLES + 528,               # +0x2c: shadow_tmpl_va (2x72B precomputed shadow_dp)
        W15_ADDR_BUNDLES + 112,               # +0x30: hv_pal_va
        0,                                    # +0x34: nocache_ticks (0 at boot)
        0x00117300,                           # +0x38: jobs_va
        W15_ADDR_ZPD_OPB + 24 * 8 + 4,        # +0x3c: zpd_0821_va
        W15_ADDR_REG,                         # +0x40: reg_va
        W15_ADDR_BUNDLES,                     # +0x44: bundles_va
    )
    assert len(state_ptrs_blob) == 0x40
    append_zero_blob(words, W15_ADDR_STATE + 0x08, state_ptrs_blob)

    jobs_blob = struct.pack(
        "<" + "4I" * 4,
        0x0011D800, 0x00D564A8, va_dl, 3000,
        0x0011D800 + 3000, 0x00D57060, va_dr, 3000,
        0x0011F800, 0x00D6D5C0, va_zn, 624,
        0x0011F800 + 624, 0x00D6D830, va_za, 624,
    )
    assert len(jobs_blob) == 0x40
    append_zero_blob(words, 0x00117300, jobs_blob)

    prof0 = struct.pack(
        "<10IHHI",
        W15_ADDR_SPI_BASE, W15_ADDR_BUNDLES,
        0x00D564A8, va_dl,
        0x00D57060, va_dr,
        0x00D6D5C0, va_zn,
        0x00D6D830, va_za,
        2, 0, 0,
    )
    prof1 = struct.pack(
        "<10IHHI",
        W15_ADDR_SPI_BASE, W15_ADDR_BUNDLES + 264,
        0, va_p1_ovl_l,
        0, va_p1_ovl_r,
        0x00D6D5C0, va_zn,
        0x00D6D830, va_za,
        2, 0, 0,
    )
    prof2 = struct.pack(
        "<10IHHI",
        W15_ADDR_SPI_BASE, W15_ADDR_BUNDLES,
        0, va_p0_rst_l,
        0, va_p0_rst_r,
        0x00D6D5C0, va_zn,
        0x00D6D830, va_za,
        2, 0, 0,
    )
    tbl_descs = b"".join(struct.pack("<HBB", off, dp_idx, stride) for off, dp_idx, stride in [
        (0,  5, 20), (0,  7, 28), (0,  9, 28), (0, 10, 12),
        (0, 11, 24), (0, 12, 24), (0, 15, 16), (0, 17, 20),
        (0,  8, 14), (0, 13, 38), (0, 14, 38),
    ])
    cfg_blob = struct.pack("<BBBBI", 4, 1, 23, 3, 0) + prof0 + prof1 + prof2 + tbl_descs
    assert len(cfg_blob) == 196
    append_zero_blob(words, W15_ADDR_CFG, cfg_blob)

    dfe_blob = struct.pack("<6I", W15_ADDR_REC_FF, W15_ADDR_REC_FF + 0x24, W15_ADDR_REC_FF + 0xF0, W15_ADDR_REC_FF + 0x15C, 0x00ECB40A, 0x01000000)
    append_zero_blob(words, W15_ADDR_DFE_ENTRY_FF, dfe_blob)

    z1_orig = bytearray(rd(0x003DD868, 0x10)); z1_new = bytearray(z1_orig)
    z1_new[0x00:0x04] = enc_movw_t3(0, W15_ADDR_ZPD_OPB & 0xFFFF)
    z1_new[0x0A:0x0E] = enc_movt_t1(0, W15_ADDR_ZPD_OPB >> 16)
    words.extend(diff_span(0x003DD868, bytes(z1_new)))

    z2_orig = bytearray(rd(0x00A3BC52, 0x0C)); z2_new = bytearray(z2_orig)
    z2_new[0x00:0x04] = enc_movw_t3(1, W15_ADDR_ZPD_OPB & 0xFFFF)
    z2_new[0x06:0x0A] = enc_movt_t1(1, W15_ADDR_ZPD_OPB >> 16)
    words.extend(diff_span(0x00A3BC52, bytes(z2_new)))

    hook_specs = [
        (0x0098CD86, bytes.fromhex("03460020"),         enc_b_w_t4(0x0098CD86, syms["tramp_vt18"])),
        (0x0098CD9E, bytes.fromhex("03464af67c40"),     enc_b_w_t4(0x0098CD9E, syms["tramp_vt1c"]) + enc_t16(0xBF00)),
        (0x0098CDBE, bytes.fromhex("03464af65c70"),     enc_b_w_t4(0x0098CDBE, syms["tramp_vt20"]) + enc_t16(0xBF00)),
        (0x0098CDE4, bytes.fromhex("03464af68c70"),     enc_b_w_t4(0x0098CDE4, syms["tramp_vt24"]) + enc_t16(0xBF00)),
        (0x0098D2B6, bytes.fromhex("f0b503af"),         enc_b_w_t4(0x0098D2B6, syms["tramp_otp_hv"])),
        (0x0098C806, bytes.fromhex("4df6b040c0f20f10"), enc_b_w_t4(0x0098C806, syms["tramp_write_spi"]) + enc_t16(0xBF00) * 2),
        (0x0098CA4C, bytes.fromhex("10784ef6e002"),     enc_b_w_t4(0x0098CA4C, syms["w15_is_col_changed"]) + enc_t16(0xBF00)),
        (0x0098D6C6, bytes.fromhex("d0f83415"),         enc_b_w_t4(0x0098D6C6, syms["w15_slvsec_hold"])),
        (0x0098D6D8, bytes.fromhex("90f88116"),         enc_b_w_t4(0x0098D6D8, syms["w15_slvsec_restart"])),
        (0x0098B072, bytes.fromhex("0146b1f5804f"),     enc_b_w_t4(0x0098B072, syms["tramp_is_apsc"]) + enc_t16(0xBF00)),
        (0x002731F8, bytes.fromhex("016845f22002"),     enc_b_w_t4(0x002731F8, syms["tramp_cc_head"]) + enc_t16(0xBF00)),
        (0x002736B8, bytes.fromhex("016845f21f02"),     enc_b_w_t4(0x002736B8, syms["tramp_cc_zaf"]) + enc_t16(0xBF00)),
        (0x00873FB0, bytes.fromhex("b0b502af"),         enc_b_w_t4(0x00873FB0, syms["tramp_dfe_get"])),
        (0x00874094, bytes.fromhex("80b56f46"),         enc_b_w_t4(0x00874094, syms["tramp_dfe_ptr"])),
    ]

    word_map, word_order = {}, []
    for va, ob, nb in words:
        assert va not in word_map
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
        (0x0087409C, rd(0x0087409C, 16)), (0x00DE99D4, rd(0x00DE99D4, 16)),
        (0x00DEE6B4, rd(0x00DEE6B4, 16)),
        (0x00116FF0, b"\x00" * 16),       (0x00123000, b"\x00" * 16),
    ]
    for ga, gb in guards:
        for va, _, _ in final_words:
            assert not (ga < va + 4 and va < ga + len(gb)), f"Guard 0x{ga:08x} overlaps 0x{va:08x}"

    design = "ff60p_2f_8lane_c2_v1"
    doc = {
        "design": design,
        "build": "a7c2_201",
        "title": "Gate 2G (Literal 100.00% Full-Frame 1.000x Native-0x0821 Dual-Core 8-Lane + Monotonic Non-Starvation ON->OFF + nprof=3 [16:9 + 3:2 OG + 2.40:1] + dw=-576 RDC6/CamNrv 64-px Aligned + Stock 0x0880 Tight CamDev): MODE_SEL=0x08 8-lane + P0 3504x1972 / P1A 3504x2328 / P2A 12:5 on 4336x2438",
        "kind": "ram_words",
        "artifact": "cpapp-b.bin, strictly volatile RAM-only (0 NVRAM, 0 appFw.so, 0 live ImagerDrvParam mutation)",
        "generated_by": "wave19_cp_oracle/gate2e_0821/build_gate2f_8lane.py",
        "w15_ff60p_register": f"0x{W15_ADDR_REG:08x}",
        "default_off": True,
        "native_mode_id": "0x0821",
        "num_profiles": 3,
        "rx_cave": f"0x{DRV_RX_BASE:08x}..0x{DRV_RX_BASE+len(drv_padded):08x} ({len(drv_padded)} B)",
        "rw_ram": f"0x{W15_ADDR_REG:08x}..0x{delta_cursor:08x}",
        "meta": {
            "sensor": "3504x2336 (MODE_SEL=0x08 + 8-lane SLVS-EC r0111=0, r0652=3, r07d9=0, active [20..3523] = 100.00% FF)",
            "profiles": {
                "P0_16x9":  "0x00000000/0x46460001 -> 3504x1972 (100.00% FF, 1.000x) -> CamLrc(3310,3313) -> Stock 0x0880 CamDev 4336x2438 -> VENC 3840x2160",
                "P1A_3x2":  "0x46460002 -> 3504x2328 (100.00% FF W x 99.66% H) -> CamLrc(3310,3911) 32/27 squeeze -> Stock 0x0880 CamDev 4336x2438 -> VENC 3840x2560",
                "P2A_241":  "0x46460003 -> shares P0 3504x1972 (100.00% FF W) -> Stock 0x0880 CamDev 4336x2438 + 12:5 crop -> VENC 3840x1600",
            },
            "lrc_out": "4336x2438 (Stock 0x0880 tight (6,4) CamDev; +0x190..+0x1d8 bit-identical to Stock 0x0821 & 0x0880)",
            "slvsec": "8-lane (lane=0), fmt=3 (12b), mode=3, pad=0x40 (ON) / 0x80 (OFF) — ZERO 8L<->6L switching!",
            "vtot": 2511, "t_ro_ms": 12.41, "target_fps_ntsc": 59.94, "target_fps_pal": 50.00,
            "default_reg": "0x46460000 (OFF -> 100% Stock 0x0821)",
            "on_to_off_safety": "Monotonic 3-frame state machine (active_ff vs last_spi_ff + camcore_pending_sync 2->1->0) -> 0 IIF_CAM starvation!",
        },
        "sites": [{"ram_address": f"0x{va:x}", "old": ob.hex(), "new": nb.hex()} for va, ob, nb in final_words],
        "guards": [{"ram_address": f"0x{ga:x}", "len": len(gb), "bytes": gb.hex()} for ga, gb in guards],
    }
    json_path = GATE_DIR / f"{design}.json"
    json_path.write_text(json.dumps(doc, indent=1) + "\n", encoding="utf8")

    hx = lambda b: ", ".join(f"0x{x:02x}" for x in b)
    hdr_lines = [
        f"/* Generated by wave19_cp_oracle/gate2e_0821/build_gate2f_8lane.py: {design}. Strictly volatile RAM-only. */",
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
        hdr_lines.append(f"    {{ 0x{ga:08x}, {len(gb)}, {{ {hx(gb)} }} }},")
    hdr_lines.append("};")
    hdr_path = GATE_DIR / f"expected_words_{design}.h"
    hdr_path.write_text("\n".join(hdr_lines) + "\n", encoding="utf8")
    print(f"  [BUILT] {design}: {len(final_words)} RAM words, delta L={len(dl_l)}B R={len(dl_r)}B ZN={len(dl_zn)}B ZA={len(dl_za)}B -> 0x{delta_cursor:08x}")

    OUT_SO.mkdir(parents=True, exist_ok=True)
    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
        "-mcpu=cortex_a53", "-shared", "-fPIC", "-Os", "-nostdlib",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
        "-fno-asynchronous-unwind-tables", "-Wall", "-Wextra", "-Werror",
        "-Wl,-soname,libJit.so", "-Wl,-z,now", "-Wl,--build-id=none", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    for lv in (16, 17):
        out_so = OUT_SO / f"libJit_c2_level{lv}_{design}.so"
        cmd = cc_so + [
            f"-DLEVEL={lv}",
            f'-DWORDS_H="{hdr_path.as_posix()}"',
            "readcheck.c", str(LIBSC_P), "-o", str(out_so),
        ]
        r = subprocess.run(cmd, cwd=KIT_HLP, capture_output=True, text=True)
        if r.returncode != 0:
            raise RuntimeError(f"L{lv} .so build failed:\n{r.stdout}\n{r.stderr}")
        raw_so = out_so.read_bytes()
        sha = hashlib.sha256(raw_so).hexdigest()
        assert len(raw_so) <= 65520, f"{out_so.name} exceeded 65,520 B: {len(raw_so)} B!"
        print(f"    [L{lv} SO] {out_so.name}: {len(raw_so):5d} B (free {65520 - len(raw_so):5d} B) SHA256={sha}")


if __name__ == "__main__":
    main()
