#!/usr/bin/env python3
"""Clean-Room Builder for Wave 30 Track 1:
Unified All-FPS Open Gate Engine (--lab-allfps):
  1. og_allfps_cp_c2_v1   (Level 16/17, cpapp-b.bin)
  2. og_allfps_file_c2_v1 (Level 19/20, av-cam.bin + libmpr.so)

True 3:2 Open Gate across ALL FOUR disjoint frame-rate tiers in ONE live session
(0 reboots, 0 NAND, 0 NVRAM, 0 paid Sony commercial licenses, <= 65,520 B, DT_SONAME=libJit.so):
  - Tier 1A: NTSC 23.98p (0x08c0, idx=10, fr=0, f8=5)           -> 12-bit 7008x4672 -> 3840x2560 (+7.82 ms)
  - Tier 1B: PAL  25.00p (0x0880, idx=9,  pal==1, fr=2, f8=3)   -> 12-bit 7008x4672 -> 3840x2560 (+6.14 ms)
  - Tier 2 : NTSC 29.97p (0x0880, idx=9,  pal==0, fr=3, f8=2)   -> 11-bit 3504x2328 -> 3840x2560 (+20.96 ms)
  - Tier 3 : NTSC 59.94p & PAL 50p (0x0821, idx=23, fr=7/5)     -> 11-bit 3504x2328 -> 3840x2560 (+4.27/+7.59 ms, 2CORE)
  - Tier 4 : NTSC 119.88p & PAL 100p (0x0ae0, idx=11, fr=9/8)   -> A4 3x3 V-ROI 2134x1422 -> 1920x1280 (+0.49/+2.17 ms, FREE HD)

Strictly stages ALL outputs into the caller-specified --out-dir (default: wave30_allfps_silicon/out).
NEVER modifies upstream repo, kit, test trees, or touches USB hardware.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

import capstone

# Locate repo builders cleanly via _paths
_THIS = Path(__file__).resolve()
_HERE = _THIS.parent
if str(_HERE) not in sys.path:
    sys.path.insert(0, str(_HERE))

import _paths  # noqa: E402
_paths.ensure_sys_paths()

import cp_oracle as co  # noqa: E402
import verify_wave23_envelope as w23  # noqa: E402
import build_gate2f_8lane as g2f  # noqa: E402
import verify_1080_120p_oracle as w28o  # noqa: E402

PY       = _paths.PY
CPAPP    = _paths.CPAPP
AVCAM    = _paths.AVCAM
LIBMPR   = _paths.LIBMPR
LIBSC_P  = _paths.LIBSENCORE
KIT_CT6  = _paths.CT6_DIR
KIT_HLP  = _paths.HELPER_DIR
_DEFAULT_OUT = _paths.work_dir("build_og_allfps_v1") / "out"

BASE                  = 0x00108000
DRV_RX_BASE           = 0x00C2F400
DRV_RX_LIMIT          = 0x00C2FD80  # 2,432 B; strictly < af_spot_custom_cp @ 0x00C2FD98 & evffill @ 0x00C2FE30!

AFPS_REG_VA           = 0x00117000
AFPS_REG_ON           = 0x41465053  # 'AFPS'
AFPS_REG_OFF          = 0x46460000
AFPS_EVF_REG_VA       = 0x00115780
AFPS_ADDR_CFG         = 0x00117040
AFPS_ADDR_STATE       = 0x00117140
AFPS_ADDR_SPI_B       = 0x00117210
AFPS_ADDR_SPI_C       = 0x00117294
# 0x00117380..0x001173BF strictly RESERVED/FREE for Wake-Heal receipt!
AFPS_ADDR_ZPD_OPB     = 0x00117400
AFPS_ADDR_JOBS        = 0x00117500
AFPS_ADDR_BUNDLES     = 0x001175C0
AFPS_ADDR_DFE_BASE    = 0x00117CC0
AFPS_ADDR_REC_BASE    = 0x00117E00
AFPS_ADDR_CC_A        = 0x00118500
AFPS_ADDR_CC_B        = 0x0011A150
AFPS_ADDR_CC_C        = 0x0011BDA0
AFPS_ADDR_DELTAS      = 0x0011CF00
AFPS_ADDR_DELTAS_LIM  = 0x00123000

AFPS_BUNDLE_STRIDE    = 0x150
AFPS_REC_STRIDE       = 0x170

MPR_CAVE_BASE         = 0x2E4700
MPR_CAVE_LIMIT        = 0x2E4AB0    # 944 B; strictly < play57proxy_c2_v2 @ 0x2E4AC0!

# HEVC profiles whose +0x9e level byte is written by bitrate_4k_pro_c2_v1 -> skip +0x9e for 0-byte collision!
BITRATE_4K_PRO_SKIP_HEVC_LV = {
    0x3C331C, 0x3C341C, 0x3C351C, 0x3C481C, 0x3C491C,
    0x3C581C, 0x3C591C, 0x3C5F1C, 0x3C601C,
}

FORBIDDEN_LSE = (
    "cas", "casp", "swp", "ldadd", "ldclr", "ldeor", "ldset",
    "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
)
FP_SIMD_RE = re.compile(r"\b(?:[bhsdqv]\d+|fpcr|fpsr)\b")

cp   = CPAPP.read_bytes()
av   = AVCAM.read_bytes()
mpr  = LIBMPR.read_bytes()
mdt  = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB)
md64 = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)


def rd(va: int, n: int) -> bytes:
    return cp[va - BASE : va - BASE + n]


def get_words(va: int, n: int) -> list[int]:
    return list(struct.unpack_from(f"<{n}I", cp, va - BASE))


def get_row(tva: int, stride: int, idx: int) -> bytearray:
    return bytearray(rd(tva + idx * stride, stride))


def hx(b: bytes) -> str:
    return ", ".join(f"0x{x:02x}" for x in b)


def fmt16(b: bytes) -> str:
    return hx(b + b"\x00" * (16 - len(b)))


def enc_t32(hw1: int, hw2: int) -> bytes:
    return struct.pack("<HH", hw1, hw2)


def enc_t16(hw: int) -> bytes:
    return struct.pack("<H", hw)


def enc_movw_t3(rd_reg: int, imm16: int) -> bytes:
    return enc_t32(
        0xF240 | (((imm16 >> 11) & 1) << 10) | ((imm16 >> 12) & 0xF),
        (((imm16 >> 8) & 7) << 12) | (rd_reg << 8) | (imm16 & 0xFF),
    )


def enc_movt_t1(rd_reg: int, imm16: int) -> bytes:
    return enc_t32(
        0xF2C0 | (((imm16 >> 11) & 1) << 10) | ((imm16 >> 12) & 0xF),
        (((imm16 >> 8) & 7) << 12) | (rd_reg << 8) | (imm16 & 0xFF),
    )


def enc_b_w_t4(pc: int, target: int) -> bytes:
    diff = target - (pc + 4)
    assert -(1 << 24) <= diff < (1 << 24) and (diff & 1) == 0
    S, I1, I2 = (diff >> 24) & 1, (diff >> 23) & 1, (diff >> 22) & 1
    J1, J2 = (~I1 ^ S) & 1, (~I2 ^ S) & 1
    return enc_t32(0xF000 | (S << 10) | ((diff >> 12) & 0x3FF), 0x9000 | (J1 << 13) | (J2 << 11) | ((diff >> 1) & 0x7FF))


def enc_bl_t1(pc: int, target: int) -> bytes:
    diff = target - (pc + 4)
    assert -(1 << 24) <= diff < (1 << 24) and (diff & 1) == 0
    S, I1, I2 = (diff >> 24) & 1, (diff >> 23) & 1, (diff >> 22) & 1
    J1, J2 = (~I1 ^ S) & 1, (~I2 ^ S) & 1
    return enc_t32(0xF000 | (S << 10) | ((diff >> 12) & 0x3FF), 0xD000 | (J1 << 13) | (J2 << 11) | ((diff >> 1) & 0x7FF))


def enc_a64_b(pc: int, target: int) -> bytes:
    diff = (target - pc) // 4
    assert -(1 << 25) <= diff < (1 << 25)
    return struct.pack("<I", 0x14000000 | (diff & 0x03FFFFFF))


def pack_row_bundle(crop, meta, zalign, tbl_b, stride, ntsc_hv, pal_hv, win0, win1, zaf_out, ro) -> bytes:
    buf = bytes(crop + meta + tbl_b + stride + ntsc_hv + pal_hv + zaf_out + ro + zalign + win0 + win1)
    assert len(buf) == 262
    return buf + b"\x00\x00"


def make_shadow_tmpl(bundle_va: int, target_idx: int) -> bytes:
    tbl_specs = [
        (5,  20), (7,  28), (9,  28), (10, 12),
        (11, 24), (12, 24), (15, 16), (17, 20),
        (8,  14), (13, 38), (14, 38),
    ]
    tmpl = [0] * 18
    rb_va = bundle_va
    for dp_idx, stride in tbl_specs:
        tmpl[dp_idx] = (rb_va - target_idx * stride) & 0xFFFFFFFF
        rb_va += stride
    assert rb_va == bundle_va + 262
    return struct.pack("<18I", *tmpl)


def make_rle_delta_stream(src_words: list[int], dst_words: list[int]) -> bytes:
    """RLE 32-bit aligned delta stream: [hdr = (count << 16) | start_idx], count u32 values..., terminated by 0."""
    assert len(src_words) == len(dst_words)
    out = bytearray()
    n = len(src_words)
    i = 0
    while i < n:
        if src_words[i] == dst_words[i]:
            i += 1
            continue
        start = i
        while i < n and src_words[i] != dst_words[i]:
            i += 1
        cnt = i - start
        out += struct.pack("<I", (cnt << 16) | start)
        for j in range(start, i):
            out += struct.pack("<I", dst_words[j])
    out += struct.pack("<I", 0)
    assert (len(out) & 3) == 0
    return bytes(out)


def diff_span(va0: int, new_bytes: bytes):
    a0 = va0 & ~3
    a1 = (va0 + len(new_bytes) + 3) & ~3
    orig = bytearray(rd(a0, a1 - a0))
    mod  = bytearray(orig)
    mod[va0 - a0 : va0 - a0 + len(new_bytes)] = new_bytes
    out = []
    for off in range(0, len(orig), 4):
        ob, nb = bytes(orig[off : off + 4]), bytes(mod[off : off + 4])
        if ob != nb:
            out.append((a0 + off, ob, nb))
    return out


def append_zero_blob(words: list, va0: int, blob: bytes):
    assert (va0 & 3) == 0
    pad = blob + b"\x00" * ((-len(blob)) & 3)
    for off in range(0, len(pad), 4):
        nw = pad[off : off + 4]
        if nw != b"\x00\x00\x00\x00":
            va = va0 + off
            # Strictly protect Wake-Heal I-cache flush receipt cache line!
            assert not (0x00117380 <= va < 0x001173C0), f"Forbidden write into Wake-Heal receipt @ 0x{va:08x}!"
            assert rd(va, 4) == b"\x00\x00\x00\x00", f"Expected zero RAM @ 0x{va:08x}!"
            words.append((va, b"\x00\x00\x00\x00", nw))


def get_stock_dfe_tails() -> dict[int, tuple[int, int]]:
    """Query real firmware DfeCoreCtrl_GetPtr(mode_id) via ARMv7ROracleSim for all 4 stock modes."""
    base_ram, _ = co.build_base_cp_ram()
    sim = co.ARMv7ROracleSim(bytearray(base_ram))
    res = {}
    mva = 0x02610900
    for mid in (0x08C0, 0x0880, 0x0821, 0x0AE0):
        sim.write_u32(mva, mid)
        ptr = sim.call(0x00874094, r0=0, r1=0, r2=mva)
        assert ptr >= BASE, f"DfeCoreCtrl_GetPtr(0x{mid:04x}) returned invalid ptr 0x{ptr:x}"
        res[mid] = (sim.read_u32(ptr + 16), sim.read_u32(ptr + 20))
    return res


def build_engine_a_tables():
    """Engine A: 12-bit unbinned 7008x4672 full-sensor 3:2 Open Gate (0x08c0 NTSC 23.98p & 0x0880 PAL 25p).
    Derived directly from silicon-proven ogsq_c2_v1 + clean-room CamNrv 8px alignment (2344) + clean ZAF NORM/ALT!"""
    hdr_txt = (KIT_HLP / "expected_sites_ogsq_c2_v1.h").read_text(encoding="utf-8")

    def grab_arr(name: str) -> bytes:
        m = re.search(rf"{name}\[\d+\]\s*=\s*\{{(.*?)\}};", hdr_txt, re.S)
        assert m, f"Missing {name} in expected_sites_ogsq_c2_v1.h"
        return bytes(int(x, 16) for x in re.findall(r"0x[0-9a-fA-F]+", m.group(1)))

    head_l_b = bytearray(grab_arr("site0_new"))
    head_r_b = bytearray(grab_arr("site1_new"))
    assert len(head_l_b) == 3000 and len(head_r_b) == 3000
    # Clean-room Ver. 2.01 9/9 Movie head law: +0x698/+0xa48/+0xae8/+0xb88 = (4688//2 + 7) & ~7 = 2344 (0x928)
    for ba in (head_l_b, head_r_b):
        for off in (0x698, 0xA48, 0xAE8, 0xB88):
            struct.pack_into("<I", ba, off, 2344)
    cc_a_l = list(struct.unpack("<750I", head_l_b))
    cc_a_r = list(struct.unpack("<750I", head_r_b))

    # Clean-room ZAF NORM & ALT sync for 7008x4672 full-height (vtot=4883, w318=188, zaf_h=97, r000e=0)
    zaf_a_n = w23.synth_zaf_3516_clean(cp, 0x00D6BD60, 97, 0, 4883, 188, alt_mode=False, a4_offset=25)
    alt_vtot = 4883 + 97 - 25  # 4955 < 5760 (PAL 25p) & < 6000 (NTSC 23.98p)
    zaf_a_a = w23.synth_zaf_3516_clean(cp, 0x00D6BFD0, 97, 0, alt_vtot, 188 + 97 - 25, alt_mode=True)

    def make_12b_bundle(idx: int) -> bytes:
        crop = get_row(co.ADDR_IMX710_CROP_TBL, 20, idx)
        struct.pack_into("<H", crop, 6, 0)      # crop_y = 0
        struct.pack_into("<H", crop, 18, 0)     # r000e = 0 (NO-ROI)
        meta   = get_row(co.ADDR_IMX710_META_TBL, 28, idx)
        tbl_b  = get_row(co.ADDR_IMX710_TBL_B, 28, idx)
        stride = get_row(co.ADDR_IMX710_TBL_STRIDE, 12, idx)
        ntsc_hv = get_row(co.ADDR_IMX710_NTSC_HV, 24, idx)
        pal_hv  = get_row(co.ADDR_IMX710_PAL_HV, 24, idx)
        win0 = get_row(co.ADDR_IMX710_WIN0_TBL, 38, idx)
        struct.pack_into("<HHH", win0, 24, 8, 4672, 8)
        win1 = get_row(co.ADDR_IMX710_WIN1_TBL, 38, idx)
        struct.pack_into("<H", win1, 26, 97)
        zalign = get_row(co.ADDR_IMX710_ZAF_ALIGN, 14, idx)
        struct.pack_into("<H", zalign, 8, 0)
        struct.pack_into("<H", zalign, 12, 19)
        zaf_out = get_row(co.ADDR_IMX710_ZAF_OUT, 16, idx)
        ro = get_row(co.ADDR_IMX710_RO_TBL, 20, idx)
        struct.pack_into("<H", ro, 8, 59)       # 0x3b
        struct.pack_into("<H", ro, 16, 2382)    # 0x094e
        return pack_row_bundle(crop, meta, zalign, tbl_b, stride, ntsc_hv, pal_hv, win0, win1, zaf_out, ro)

    bundle_08c0     = make_12b_bundle(10)
    bundle_0880_pal = make_12b_bundle(9)
    return bundle_08c0, bundle_0880_pal, cc_a_l, cc_a_r, zaf_a_n, zaf_a_a


def build_engine_b_tables():
    """Engine B (SHARED!): 11-bit 8-lane MODE_SEL=0x08 3504x2328 NO-ROI -> 4336x2438 LRC -> 3840x2560.
    Shared verbatim by NTSC 29.97p (0x0880, pal==0) AND NTSC 59.94p / PAL 50p (0x0821)!"""
    spi_b = bytes(g2f.get_spi_col2_8lane())
    assert spi_b[0] == 0x08 and spi_b[2] == 0x00 and spi_b[13] == 0x02
    assert (spi_b[28], spi_b[108], spi_b[118]) == (0x00, 0x03, 0x00)

    h_act = 2328
    v_m = (2344 - h_act) // 2
    crop_y = (2336 - h_act) // 2

    # Bundle 2: 0x0880 NTSC 29.97p (exact Wave 27/29 og30p_4k bundle, +20.96 ms margin)
    crop = bytearray(20)
    struct.pack_into("<IHHHH", crop, 0, 4, 0, crop_y, 0, 0)
    struct.pack_into("<HH", crop, 16, 0xFFFF, 0)
    meta   = get_row(co.ADDR_IMX710_META_TBL, 28, 23)
    struct.pack_into("<HH", meta, 6, 3, 3)
    zalign = get_row(co.ADDR_IMX710_ZAF_ALIGN, 14, 5)
    struct.pack_into("<H", zalign, 8, 2 * crop_y + 1)
    tbl_b  = get_row(co.ADDR_IMX710_TBL_B, 28, 5)
    struct.pack_into("<I", tbl_b, 0, 0)
    tbl_b[8]  = 2
    tbl_b[10] = 11
    stride = struct.pack("<III", 0, 2, 1760)
    ntsc_hv = struct.pack("<IIBBBBIIBBBB", 356, 3374, 1, 60, 1, 0, 356, 3374, 1, 60, 1, 0)
    pal_hv  = struct.pack("<IIBBBBIIBBBB", 360, 4000, 0, 0, 0, 0, 360, 4000, 0, 0, 0, 0)
    win0 = get_row(co.ADDR_IMX710_WIN0_TBL, 38, 5)
    struct.pack_into("<HHH", win0, 24, v_m, h_act, v_m)
    win1 = get_row(co.ADDR_IMX710_WIN1_TBL, 38, 5)
    zaf_out = get_row(co.ADDR_IMX710_ZAF_OUT, 16, 5)
    ro = get_row(co.ADDR_IMX710_RO_TBL, 20, 5)
    struct.pack_into("<H", ro, 16, (2358 // 2) + 20)
    bundle_0880_ntsc = pack_row_bundle(crop, meta, zalign, tbl_b, stride, ntsc_hv, pal_hv, win0, win1, zaf_out, ro)

    # Bundle 3: 0x0821 NTSC 59.94p / PAL 50p (exact Gate 2F/2G P1A silicon-proven bundle)
    bundle_0821 = g2f.make_gate2f_row_bundle(2328)
    assert len(bundle_0821) == 264

    cc_b_l, vtot_l = g2f.synth_dual_core_0821_gate2f(False, h_act=h_act)
    cc_b_r, vtot_r = g2f.synth_dual_core_0821_gate2f(True,  h_act=h_act)
    assert vtot_l == vtot_r == 2511
    zaf_b_n = g2f.make_stock_5002_zaf_video_flags(0x00D6D5C0)
    zaf_b_a = g2f.make_stock_5002_zaf_video_flags(0x00D6D830)
    return spi_b, bundle_0880_ntsc, bundle_0821, cc_b_l, cc_b_r, zaf_b_n, zaf_b_a


def build_engine_c_tables():
    """Engine C: Winner A4 3x3 MODE_SEL=0x09 + E=4 V-ROI 2134x1422 -> 1920x1280 (0x0ae0 100p/119.88p)."""
    e_blk, act_w, act_h, dw, x_in_m = 4, 2134, 1422, -192, 6
    v_m, v_ob = 4, 10
    h_mid = act_h + 2 * v_m
    h_in  = h_mid + v_ob
    crop_y = 781 - v_m - (act_h // 2)
    za4 = 3 * crop_y + 1
    r0006_07 = za4 + 76
    r0008_09 = (h_mid + 2 + 2) // 2
    r000e = e_blk
    r0010 = 49 - e_blk
    r0019 = 59 - e_blk
    zaf_h = 2 * r0010 - 1
    assert (r0006_07 % 6) == 5 and (r0006_07 % 4) == 3 and (r0006_07 - 48 * r000e) == 83

    spi = bytearray(rd(0x010FDCB0 + r * 0x18 + 4 + 3, 1)[0] for r in range(129))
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
    crop_x = (2334 - act_w) // 2
    crop = get_row(co.ADDR_IMX710_CROP_TBL, 20, 11)
    struct.pack_into("<IHHHH", crop, 0, 18, crop_x, crop_y, 0, 0)
    struct.pack_into("<H", crop, 18, r000e)
    meta = get_row(co.ADDR_IMX710_META_TBL, 28, 11)
    zalign = get_row(co.ADDR_IMX710_ZAF_ALIGN, 14, 11)
    struct.pack_into("<HHH", zalign, 6, 3 * crop_x + 4, za4, 1)
    struct.pack_into("<H", zalign, 12, 19 + 48 * r000e)
    tbl_b = get_row(co.ADDR_IMX710_TBL_B, 28, 6)
    struct.pack_into("<I", tbl_b, 0, 0)
    stride  = get_row(co.ADDR_IMX710_TBL_STRIDE, 12, 11)
    ntsc_hv = get_row(co.ADDR_IMX710_NTSC_HV, 24, 11)
    pal_hv  = get_row(co.ADDR_IMX710_PAL_HV, 24, 11)
    win0 = get_row(co.ADDR_IMX710_WIN0_TBL, 38, 11)
    left_pad = x_crop_start - 4
    right_pad = 3536 - (4 + left_pad + x_in_m + act_w + x_in_m)
    struct.pack_into("<HHHHHH", win0, 2, 4, left_pad, x_in_m, act_w, x_in_m, right_pad)
    struct.pack_into("<HHH", win0, 24, v_m, act_h, v_m)
    win1 = get_row(co.ADDR_IMX710_WIN1_TBL, 38, 11)
    struct.pack_into("<H", win1, 26, zaf_h)
    zaf_out = get_row(co.ADDR_IMX710_ZAF_OUT, 16, 11)
    ro = get_row(co.ADDR_IMX710_RO_TBL, 20, 11)
    struct.pack_into("<HHHHH", ro, 8, r0019, 6, 2500, 0, (h_in // 2) + 24)
    bundle_0ae0 = pack_row_bundle(crop, meta, zalign, tbl_b, stride, ntsc_hv, pal_hv, win0, win1, zaf_out, ro)

    cc_c, vtot, w318 = w28o.synth_single_core_0ae0_head(
        cp, act_w=act_w, act_h=act_h, v_m=v_m, x_in_m=x_in_m, dw=dw,
        x_crop_start=x_crop_start, v_ob=v_ob, v_ob_cl=8, h_ob_l=4,
        zaf_h=zaf_h, r000e=r000e, crop_y=crop_y, lrc_w=1920, lrc_h=1280, is_msel08=False,
    )
    assert vtot == 1583
    zaf_c_n = w23.synth_zaf_3516_clean(cp, 0x00D6C240, zaf_h, r000e, vtot, w318, alt_mode=False, a4_offset=25)
    zaf_c_a = w23.synth_zaf_3516_clean(cp, 0x00D6C4B0, zaf_h, r000e, vtot + zaf_h - 25, w318 + zaf_h - 25, alt_mode=True)
    return bytes(spi), bundle_0ae0, cc_c, zaf_c_n, zaf_c_a


def parse_elf32_syms(elf_bytes: bytes, names: set[str]) -> dict[str, int]:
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


def parse_elf64_syms(elf_bytes: bytes, names: set[str]) -> dict[str, int]:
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


def compile_thumb_driver(src_dir: Path, tmp_root: Path):
    tramp_syms = [
        "tramp_vt18", "tramp_vt1c", "tramp_vt20", "tramp_vt24",
        "tramp_otp_hv", "tramp_write_spi", "afps_is_col_changed",
        "afps_slvsec_hold", "afps_slvsec_restart", "tramp_is_apsc",
        "tramp_cc_head", "tramp_cc_zaf", "tramp_dfe_get", "tramp_dfe_ptr",
        "tramp_sel_50p_a", "tramp_sel_50p_b", "tramp_sel_25p_a", "tramp_sel_25p_b",
        "tramp_syncrc_allfps", "tramp_aspect_allfps", "tramp_yc_allfps",
    ]
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    with tempfile.TemporaryDirectory(dir=tmp_root, prefix="_afps_cp_") as td_s:
        td = Path(td_s)
        ld_drv  = td / "afps_drv.ld"
        drv_c_o = td / "afps_drv_c.o"
        drv_s_o = td / "afps_drv_s.o"
        drv_elf = td / "afps_drv.elf"
        drv_bin = td / "afps_drv.bin"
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
sym_sel_50p_a_cont    = 0x00b29b65;
sym_sel_50p_b_cont    = 0x00b29b79;
sym_sel_25p_a_cont    = 0x004c01d5;
sym_sel_25p_b_cont    = 0x004c02ad;
sym_syncrc_cont       = 0x004d4431;
sym_aspect_call       = 0x00b392a5;
sym_yc_hd_cont        = 0x004be765;
sym_yc_295_case       = 0x004be893;
SECTIONS {{
    . = 0x{DRV_RX_BASE:08x};
    .text : {{
        KEEP(*(.text.tramps))
        KEEP(*(.text.tramps_hi))
        KEEP(*(.text.afps_is_col_changed))
        KEEP(*(.text.afps_slvsec_hold))
        KEEP(*(.text.afps_slvsec_restart))
        *(.text*)
    }}
    /DISCARD/ : {{ *(.comment) *(.ARM.*) *(.note*) *(.eh_frame*) }}
}}
""", encoding="utf8")

        cc_thumb = [
            str(PY), "-B", "-m", "ziglang", "cc", "-target", "thumb-freestanding-eabi", "-mcpu=cortex_r5",
            "-mno-unaligned-access", "-Oz", "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
            "-fno-unwind-tables", "-fno-asynchronous-unwind-tables", "-fno-jump-tables", "-ffunction-sections",
            "-Wall", "-Wextra", "-Werror", f"-I{src_dir}",
        ]
        for cmd in (
            cc_thumb + ["-c", str(src_dir / "og_allfps_cp_drv.c"), "-o", str(drv_c_o)],
            cc_thumb + ["-c", str(src_dir / "og_allfps_cp_tramps.S"), "-o", str(drv_s_o)],
            [str(PY), "-B", "-m", "ziglang", "cc", "-target", "thumb-freestanding-eabi", "-mcpu=cortex_r5", "-nostdlib",
             f"-Wl,-T,{ld_drv}", "-Wl,--gc-sections", "-Wl,--build-id=none", str(drv_s_o), str(drv_c_o), "-o", str(drv_elf)],
            [str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(drv_elf), str(drv_bin)],
        ):
            r = subprocess.run(cmd, capture_output=True, text=True, env=env)
            if r.returncode != 0:
                raise RuntimeError(f"Thumb compile failed:\n{r.stdout}\n{r.stderr}")

        syms = parse_elf32_syms(drv_elf.read_bytes(), set(tramp_syms))
        missing = [s for s in tramp_syms if s not in syms]
        assert not missing, f"Missing Thumb symbols: {missing}"
        drv_code = drv_bin.read_bytes()
        drv_padded = drv_code + b"\x00" * ((-len(drv_code)) & 3)
        assert DRV_RX_BASE + len(drv_padded) <= DRV_RX_LIMIT, (
            f"Driver RX cave overflow: {len(drv_padded)} B / {DRV_RX_LIMIT - DRV_RX_BASE} B"
        )
        assert all(b == 0 for b in cp[DRV_RX_BASE - BASE : DRV_RX_BASE - BASE + len(drv_padded)])
        insns = list(mdt.disasm(drv_code, DRV_RX_BASE))
        assert sum(i.size for i in insns) == len(drv_code), "Capstone Thumb decode gap!"
        bad_64 = [
            f"0x{i.address:08x}: {i.mnemonic} {i.op_str}"
            for i in insns
            if i.mnemonic.startswith(("ldrd", "strd")) and "[sp" not in i.op_str
        ]
        assert not bad_64, f"Forbidden non-stack ldrd/strd: {bad_64}"
        bad_fp = [f"0x{i.address:08x}: {i.mnemonic} {i.op_str}" for i in insns if i.mnemonic.startswith("v")]
        assert not bad_fp, f"Forbidden VFP/FP instruction: {bad_fp}"
        return drv_padded, syms


def build_cp_module(out_dir: Path, src_dir: Path) -> dict:
    print("=== [1/2] Building og_allfps_cp_c2_v1 (Level 16/17, cpapp-b.bin) ===")
    (out_dir / "helper_c2").mkdir(parents=True, exist_ok=True)
    (out_dir / "helper").mkdir(parents=True, exist_ok=True)
    (out_dir / "designs").mkdir(parents=True, exist_ok=True)

    drv_padded, syms = compile_thumb_driver(src_dir, out_dir)
    print(f"  [THUMB DRV] 0x{DRV_RX_BASE:08x}..0x{DRV_RX_BASE+len(drv_padded):08x} "
          f"({len(drv_padded)} B / {DRV_RX_LIMIT - DRV_RX_BASE} B, free {DRV_RX_LIMIT - DRV_RX_BASE - len(drv_padded)} B)")

    dfe_tails = get_stock_dfe_tails()
    print("  [DFE TAILS] " + ", ".join(f"0x{m:04x}=({w4:#x},{w5:#x})" for m, (w4, w5) in dfe_tails.items()))

    b_08c0, b_0880_pal, cc_a_l, cc_a_r, zaf_a_n, zaf_a_a = build_engine_a_tables()
    spi_b, b_0880_ntsc, b_0821, cc_b_l, cc_b_r, zaf_b_n, zaf_b_a = build_engine_b_tables()
    spi_c, b_0ae0, cc_c, zaf_c_n, zaf_c_a = build_engine_c_tables()

    dl_a_l  = make_rle_delta_stream(get_words(0x00D57C18, 750), cc_a_l)
    dl_a_r  = make_rle_delta_stream(get_words(0x00D587D0, 750), cc_a_r)
    dl_a_zn = make_rle_delta_stream(get_words(0x00D6BD60, 156), zaf_a_n)
    dl_a_za = make_rle_delta_stream(get_words(0x00D6BFD0, 156), zaf_a_a)

    dl_b_l  = make_rle_delta_stream(get_words(0x00D564A8, 750), cc_b_l)
    dl_b_r  = make_rle_delta_stream(get_words(0x00D57060, 750), cc_b_r)
    dl_b_zn = make_rle_delta_stream(get_words(0x00D6D5C0, 156), zaf_b_n)
    dl_b_za = make_rle_delta_stream(get_words(0x00D6D830, 156), zaf_b_a)

    dl_c_h  = make_rle_delta_stream(get_words(0x00D59388, 750), cc_c)
    dl_c_zn = make_rle_delta_stream(get_words(0x00D6C240, 156), zaf_c_n)
    dl_c_za = make_rle_delta_stream(get_words(0x00D6C4B0, 156), zaf_c_a)

    words = []
    append_zero_blob(words, DRV_RX_BASE, drv_padded)
    append_zero_blob(words, AFPS_REG_VA, struct.pack("<I", AFPS_REG_ON))
    append_zero_blob(words, AFPS_ADDR_CFG, struct.pack("<BBBB I", 30, 4, 0, 0, AFPS_REG_ON))

    # Relocated RW ZPD_OPB (0x00117400): stock 31 x 8 B copy with active defaults for 0x0821 & 0x0ae0
    zpd_buf = bytearray(rd(0x00DEE6B4, 31 * 8))
    assert struct.unpack_from("<IHH", zpd_buf, 10 * 8) == (0x0880, 3, 0)
    assert struct.unpack_from("<IHH", zpd_buf, 11 * 8) == (0x08C0, 3, 0)
    assert struct.unpack_from("<IHH", zpd_buf, 12 * 8) == (0x0AE0, 4, 0)
    assert struct.unpack_from("<IHH", zpd_buf, 24 * 8) == (0x0821, 7, 0)
    append_zero_blob(words, AFPS_ADDR_ZPD_OPB, bytes(zpd_buf))

    append_zero_blob(words, AFPS_ADDR_SPI_B, spi_b)
    append_zero_blob(words, AFPS_ADDR_SPI_C, spi_c)

    # 5 Row Bundles + Shadow DP Templates @ AFPS_ADDR_BUNDLES (stride 0x150 = 336 B)
    bundle_defs = [
        (0, b_08c0,      10),
        (1, b_0880_pal,   9),
        (2, b_0880_ntsc,  9),
        (3, b_0821,      23),
        (4, b_0ae0,      11),
    ]
    for bi, bbytes, tidx in bundle_defs:
        bva = AFPS_ADDR_BUNDLES + bi * AFPS_BUNDLE_STRIDE
        assert len(bbytes) == 264
        append_zero_blob(words, bva, bbytes)
        append_zero_blob(words, bva + 0x108, make_shadow_tmpl(bva, tidx))

    # 4 Per-Slot DFE descriptors @ AFPS_ADDR_DFE_BASE (slots 0..3: 0x0880, 0x08c0, 0x0ae0, 0x0821)
    for slot, mid in enumerate((0x0880, 0x08C0, 0x0AE0, 0x0821)):
        rec_va = AFPS_ADDR_REC_BASE + slot * AFPS_REC_STRIDE
        w4, w5 = dfe_tails[mid]
        dfe_b = struct.pack("<6I", rec_va, rec_va + 0x24, rec_va + 0xF0, rec_va + 0x15C, w4, w5)
        append_zero_blob(words, AFPS_ADDR_DFE_BASE + slot * 24, dfe_b)

    # Place all 11 RLE delta streams contiguously inside AFPS_ADDR_DELTAS..AFPS_ADDR_DELTAS_LIM
    delta_cursor = AFPS_ADDR_DELTAS
    def place(blob: bytes) -> int:
        nonlocal delta_cursor
        va = delta_cursor
        append_zero_blob(words, va, blob)
        delta_cursor = (delta_cursor + len(blob) + 7) & ~7
        assert delta_cursor <= AFPS_ADDR_DELTAS_LIM, f"Delta RAM overflow: 0x{delta_cursor:x}"
        return va

    va_d = [place(b) for b in (dl_a_l, dl_a_r, dl_a_zn, dl_a_za, dl_b_l, dl_b_r, dl_b_zn, dl_b_za, dl_c_h, dl_c_zn, dl_c_za)]
    print(f"  [RLE DELTAS] 0x{AFPS_ADDR_DELTAS:08x}..0x{delta_cursor:08x} ({delta_cursor - AFPS_ADDR_DELTAS} B / {AFPS_ADDR_DELTAS_LIM - AFPS_ADDR_DELTAS} B)")

    jobs_blob = struct.pack(
        "<" + "4I" * 11,
        # Engine A (7248 B @ AFPS_ADDR_CC_A)
        0x00D57C18, AFPS_ADDR_CC_A,        3000, va_d[0],
        0x00D587D0, AFPS_ADDR_CC_A + 3000, 3000, va_d[1],
        0x00D6BD60, AFPS_ADDR_CC_A + 6000,  624, va_d[2],
        0x00D6BFD0, AFPS_ADDR_CC_A + 6624,  624, va_d[3],
        # Engine B (7248 B @ AFPS_ADDR_CC_B)
        0x00D564A8, AFPS_ADDR_CC_B,        3000, va_d[4],
        0x00D57060, AFPS_ADDR_CC_B + 3000, 3000, va_d[5],
        0x00D6D5C0, AFPS_ADDR_CC_B + 6000,  624, va_d[6],
        0x00D6D830, AFPS_ADDR_CC_B + 6624,  624, va_d[7],
        # Engine C (4248 B @ AFPS_ADDR_CC_C)
        0x00D59388, AFPS_ADDR_CC_C,        3000, va_d[8],
        0x00D6C240, AFPS_ADDR_CC_C + 3000,  624, va_d[9],
        0x00D6C4B0, AFPS_ADDR_CC_C + 3624,  624, va_d[10],
    )
    assert len(jobs_blob) == 11 * 16 == 0xB0
    append_zero_blob(words, AFPS_ADDR_JOBS, jobs_blob)

    # struct allfps_drv_state @ AFPS_ADDR_STATE (0x00117140, 0xc4 B -> 0x00117204? Wait: move SPI_B to 0x00117210!)
    state_blob = (
        struct.pack(
            "<19I",
            AFPS_REG_VA,          # +0x00 reg_va
            AFPS_REG_OFF,         # +0x04 reg_off_magic
            0x018AEB8C,           # +0x08 live_imx_va
            0x01210F4A,           # +0x0c cc_nocache_va
            AFPS_ADDR_ZPD_OPB,    # +0x10 zpd_base_va
            0x010FDCB0,           # +0x14 spi_tbl_va
            0x010FE8E0,           # +0x18 col_tbl_va
            0x0039C469,           # +0x1c build_rec_fn
            AFPS_ADDR_BUNDLES,    # +0x20 bundles_va
            AFPS_ADDR_DFE_BASE,   # +0x24 dfe_base_va
            AFPS_ADDR_REC_BASE,   # +0x28 rec_base_va
            AFPS_ADDR_JOBS,       # +0x2c jobs_va
            0,                    # +0x30 cc_va[0]
            AFPS_ADDR_CC_A,       # +0x34 cc_va[1]
            AFPS_ADDR_CC_B,       # +0x38 cc_va[2]
            AFPS_ADDR_CC_C,       # +0x3c cc_va[3]
            AFPS_ADDR_SPI_B,      # +0x40 spi_b_va
            AFPS_ADDR_SPI_C,      # +0x44 spi_c_va
            AFPS_EVF_REG_VA,      # +0x48 evf_reg_va
        )
        + struct.pack("<4H", 0, 4672, 2328, 1422)            # +0x4c eng_exp_h[4]
        + struct.pack("<4H", 0, 0x201B, 0x101B, 0)           # +0x54 eng_par[4]
        + struct.pack("<4H", 0x0880, 0x08C0, 0x0AE0, 0x0821) # +0x5c slot_mode[4]
        + struct.pack("<4B", 9, 10, 11, 23)                  # +0x64 slot_idx[4]
        + struct.pack("<4B", 0x54, 0x5C, 0x64, 0xC4)         # +0x68 zpd_off[4]
        + struct.pack("<4B", 3, 3, 4, 7)                     # +0x6c zpd_stock[4]
        + (b"\x00" * 72)                                     # +0x70 shadow_dp[18]
        + struct.pack("<12B", 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)  # +0xb8 in_5060p=1!
    )
    assert len(state_blob) == 0xC4
    append_zero_blob(words, AFPS_ADDR_STATE, state_blob)

    # Relocate ZPD_OPB consumers (0x003DD868 & 0x00A3BC52) to RW AFPS_ADDR_ZPD_OPB (0 .rodata writes!)
    z1_orig = bytearray(rd(0x003DD868, 0x10)); z1_new = bytearray(z1_orig)
    z1_new[0x00:0x04] = enc_movw_t3(0, AFPS_ADDR_ZPD_OPB & 0xFFFF)
    z1_new[0x0A:0x0E] = enc_movt_t1(0, AFPS_ADDR_ZPD_OPB >> 16)
    words.extend(diff_span(0x003DD868, bytes(z1_new)))

    z2_orig = bytearray(rd(0x00A3BC52, 0x0C)); z2_new = bytearray(z2_orig)
    z2_new[0x00:0x04] = enc_movw_t3(1, AFPS_ADDR_ZPD_OPB & 0xFFFF)
    z2_new[0x06:0x0A] = enc_movt_t1(1, AFPS_ADDR_ZPD_OPB >> 16)
    words.extend(diff_span(0x00A3BC52, bytes(z2_new)))

    # ZIT table crop_y=0 for 0x0880 (0x00D9958E) & 0x08c0 (0x00D9959A): BOTH 7008x4672 and 3504x2328 have crop_y==0!
    assert rd(0x00D9958E, 2) == b"\x6e\x01" and rd(0x00D9959A, 2) == b"\x6e\x01"
    words.extend(diff_span(0x00D9958E, b"\x00\x00"))
    words.extend(diff_span(0x00D9959A, b"\x00\x00"))

    hook_specs = [
        (0x0098CD86, bytes.fromhex("03460020"),         enc_b_w_t4(0x0098CD86, syms["tramp_vt18"])),
        (0x0098CD9E, bytes.fromhex("03464af67c40"),     enc_b_w_t4(0x0098CD9E, syms["tramp_vt1c"]) + enc_t16(0xBF00)),
        (0x0098CDBE, bytes.fromhex("03464af65c70"),     enc_b_w_t4(0x0098CDBE, syms["tramp_vt20"]) + enc_t16(0xBF00)),
        (0x0098CDE4, bytes.fromhex("03464af68c70"),     enc_b_w_t4(0x0098CDE4, syms["tramp_vt24"]) + enc_t16(0xBF00)),
        (0x0098D2B6, bytes.fromhex("f0b503af"),         enc_b_w_t4(0x0098D2B6, syms["tramp_otp_hv"])),
        (0x0098C806, bytes.fromhex("4df6b040c0f20f10"), enc_b_w_t4(0x0098C806, syms["tramp_write_spi"]) + enc_t16(0xBF00) * 2),
        (0x0098CA4C, bytes.fromhex("10784ef6e002"),     enc_b_w_t4(0x0098CA4C, syms["afps_is_col_changed"]) + enc_t16(0xBF00)),
        (0x0098D6C6, bytes.fromhex("d0f83415"),         enc_b_w_t4(0x0098D6C6, syms["afps_slvsec_hold"])),
        (0x0098D6D8, bytes.fromhex("90f88116"),         enc_b_w_t4(0x0098D6D8, syms["afps_slvsec_restart"])),
        (0x0098B072, bytes.fromhex("0146b1f5804f"),     enc_b_w_t4(0x0098B072, syms["tramp_is_apsc"]) + enc_t16(0xBF00)),
        (0x002731F8, bytes.fromhex("016845f22002"),     enc_b_w_t4(0x002731F8, syms["tramp_cc_head"]) + enc_t16(0xBF00)),
        (0x002736B8, bytes.fromhex("016845f21f02"),     enc_b_w_t4(0x002736B8, syms["tramp_cc_zaf"]) + enc_t16(0xBF00)),
        (0x00873FB0, bytes.fromhex("b0b502af"),         enc_b_w_t4(0x00873FB0, syms["tramp_dfe_get"])),
        (0x00874094, bytes.fromhex("80b56f46"),         enc_b_w_t4(0x00874094, syms["tramp_dfe_ptr"])),
        (0x00B29B5C, bytes.fromhex("40f6210140f62106"), enc_b_w_t4(0x00B29B5C, syms["tramp_sel_50p_a"]) + enc_t16(0xBF00) * 2),
        (0x00B29B70, bytes.fromhex("40f6210140f62106"), enc_b_w_t4(0x00B29B70, syms["tramp_sel_50p_b"]) + enc_t16(0xBF00) * 2),
        (0x004C01CC, bytes.fromhex("40f6210140f62106"), enc_b_w_t4(0x004C01CC, syms["tramp_sel_25p_a"]) + enc_t16(0xBF00) * 2),
        (0x004C02A4, bytes.fromhex("40f6210140f62106"), enc_b_w_t4(0x004C02A4, syms["tramp_sel_25p_b"]) + enc_t16(0xBF00) * 2),
        (0x004D442C, bytes.fromhex("aaf84800"),         enc_b_w_t4(0x004D442C, syms["tramp_syncrc_allfps"])),
        (0x004D4DB6, bytes.fromhex("64f275f2"),         enc_bl_t1 (0x004D4DB6, syms["tramp_aspect_allfps"])),
        (0x004BE75C, bytes.fromhex("43f23010c0f2a510"), enc_b_w_t4(0x004BE75C, syms["tramp_yc_allfps"]) + enc_t16(0xBF00) * 2),
    ]

    word_map, word_order = {}, []
    for va, ob, nb in words:
        assert va not in word_map, f"Duplicate RAM word @ 0x{va:08x}"
        word_map[va] = (ob, nb); word_order.append(va)
    for va, exp_old, new_b in hook_specs:
        got = rd(va, len(exp_old))
        assert got == exp_old, f"Hook stock mismatch @ 0x{va:08x}: got {got.hex()} != {exp_old.hex()}"
        for wva, wob, wnb in diff_span(va, new_b):
            if wva in word_map:
                pob, pnb = word_map[wva]
                word_map[wva] = (pob, bytes(nb_b if nb_b != ob_b else pnb_b for ob_b, pnb_b, nb_b in zip(pob, pnb, wnb)))
            else:
                word_map[wva] = (wob, wnb); word_order.append(wva)
    final_words = [(va, word_map[va][0], word_map[va][1]) for va in word_order]
    print(f"  [CP WORDS] total={len(final_words)} words ({len(final_words)*12} B table)")

    guards = [
        (0x0098CD8C, rd(0x0098CD8C, 16)), (0x0098C810, rd(0x0098C810, 16)),
        (0x0098CA58, rd(0x0098CA58, 16)), (0x0098D6E0, rd(0x0098D6E0, 16)),
        (0x0098B07C, rd(0x0098B07C, 16)), (0x00273200, rd(0x00273200, 16)),
        (0x002736C0, rd(0x002736C0, 16)), (0x00873FB8, rd(0x00873FB8, 16)),
        (0x0087409C, rd(0x0087409C, 16)), (0x004D4430, rd(0x004D4430, 16)),
        (0x004D4DBC, rd(0x004D4DBC, 16)), (0x004BE764, rd(0x004BE764, 16)),
        (0x004BE892, rd(0x004BE892, 16)), (0x00DE99D4, rd(0x00DE99D4, 16)),
        (0x00DEE6B4, rd(0x00DEE6B4, 16)), (0x00116FF0, b"\x00" * 16),
        (0x00117380, b"\x00" * 16),       (0x00123000, b"\x00" * 16),
    ]
    for ga, gb in guards:
        for va, _, _ in final_words:
            assert not (ga < va + 4 and va < ga + len(gb)), f"Guard 0x{ga:x} overlaps site 0x{va:x}"

    design = "og_allfps_cp_c2_v1"
    doc = {
        "design": design,
        "build": "a7c2_201",
        "title": "Wave 30 Unified All-FPS Open Gate CP Engine (23.98p/25p 12-bit 7008x4672 + 29.97p/50p/59.94p 11-bit 3504x2328 + 100p/119.88p A4 2134x1422 + Dynamic EVF 3:2)",
        "kind": "ram_words",
        "artifact": "cpapp-b.bin, strictly volatile RAM-only (0 NAND, 0 NVRAM, 0 paid licenses)",
        "generated_by": "tools/builders/build_og_allfps_v1.py",
        "afps_register": f"0x{AFPS_REG_VA:08x}",
        "evf_og_reg": f"0x{AFPS_EVF_REG_VA:08x}",
        "native_mode_ids": ["0x08c0", "0x0880", "0x0821", "0x0ae0"],
        "rx_cave": f"0x{DRV_RX_BASE:08x}..0x{DRV_RX_BASE+len(drv_padded):08x} ({len(drv_padded)} B / {DRV_RX_LIMIT - DRV_RX_BASE} B)",
        "rw_ram": f"0x{AFPS_REG_VA:08x}..0x{delta_cursor:08x}",
        "wake_heal_receipt_reserved": "0x00117380..0x001173bf (64 B free)",
        "companion_dmm_for_12b_24p_25p": "dmmwb4688_c2_v1 (L13/14, 0 collisions)",
        "sites":  [{"ram_address": f"0x{va:x}", "old": ob.hex(), "new": nb.hex()} for va, ob, nb in final_words],
        "guards": [{"ram_address": f"0x{ga:x}", "len": len(gb), "bytes": gb.hex()} for ga, gb in guards],
    }
    (out_dir / "designs" / f"{design}.json").write_text(json.dumps(doc, indent=1) + "\n", encoding="utf8")

    hdr_lines = [
        f"/* Generated by tools/builders/build_og_allfps_v1.py: {design}. Strictly volatile RAM-only. */",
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
    hdr_path = out_dir / "helper" / f"expected_words_{design}.h"
    hdr_path.write_text("\n".join(hdr_lines) + "\n", encoding="utf8")

    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
        "-mcpu=cortex_a53-fp_armv8-neon", "-mgeneral-regs-only", "-fno-vectorize", "-fno-slp-vectorize",
        "-mno-outline-atomics", "-shared", "-fPIC", "-Os", "-nostdlib",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
        "-fno-asynchronous-unwind-tables", "-Wall", "-Wextra", "-Werror",
        "-Wl,-soname,libJit.so", "-Wl,-z,now", "-Wl,--build-id=none", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    embed_sig = struct.pack("<I", AFPS_REG_VA) + b"\x00\x00\x00\x00" + struct.pack("<I", AFPS_REG_ON)
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    pins = {}
    for lv in (16, 17):
        out_so = out_dir / "helper_c2" / f"libJit_c2_level{lv}_{design}.so"
        cmd = cc_so + [f"-DLEVEL={lv}", f'-DWORDS_H="{hdr_path.as_posix()}"', "readcheck.c", str(LIBSC_P), "-o", str(out_so)]
        r = subprocess.run(cmd, cwd=KIT_HLP, capture_output=True, text=True, env=env)
        if r.returncode != 0:
            raise RuntimeError(f"L{lv} .so build failed:\n{r.stdout}\n{r.stderr}")
        raw_so = out_so.read_bytes()
        assert design.encode("ascii") in raw_so and embed_sig in raw_so
        assert len(raw_so) <= 65520, f"L{lv} .so exceeds 65520 B: {len(raw_so)} B"
        sha = hashlib.sha256(raw_so).hexdigest()
        print(f"    [L{lv} SO] {out_so.name}: {len(raw_so):5d} B (free {65520 - len(raw_so):5d} B) SHA256={sha}")
        pins[lv] = {"bytes": len(raw_so), "sha256": sha}
    return {"pins": pins, "rx_bytes": len(drv_padded), "rx_limit": DRV_RX_LIMIT - DRV_RX_BASE,
            "delta_bytes": delta_cursor - AFPS_ADDR_DELTAS, "word_count": len(final_words)}


def _vcd_ld_bytes(w: int, h: int, chroma: int, pred: int, use_core: int) -> int:
    if pred == 0:
        return 0
    fp = 3 if pred == 4 else 2
    mb_w = (w + 15) // 16
    mb_h = (h + 15) // 16
    mb_area = ((mb_w + 3) & ~3) * mb_h * 256
    y_ld = ((mb_area >> 1) + 0x1FF) & ~0x1FF
    c_ld = y_ld if chroma == 1 else (((mb_area >> 2) + 0x1FF) & ~0x1FF)
    return 2 * fp * (y_ld + c_ld) + 0x8000 + (0x2000 if use_core == 2 else 0)


def coalesce_av_writes(raw_writes: list[tuple[int, bytes, bytes]], forbidden_bytes: set[int]) -> list[tuple[int, bytes, bytes]]:
    """Coalesce nearby single-profile writes into <=16B spans without touching any forbidden byte!"""
    byte_map: dict[int, tuple[int, int]] = {}
    for fo, ob, nb in raw_writes:
        assert len(ob) == len(nb) and av[fo : fo + len(ob)] == ob and ob != nb
        for i in range(len(ob)):
            off = fo + i
            assert off >= 0x1000, f"Forbidden Page-0 write @ 0x{off:x}"
            assert off not in byte_map, f"Duplicate av-cam byte @ 0x{off:x}"
            assert off not in forbidden_bytes, f"Collision with peer byte @ 0x{off:x}"
            byte_map[off] = (ob[i], nb[i])

    offs = sorted(byte_map)
    out = []
    i = 0
    while i < len(offs):
        start = offs[i]
        end = start
        j = i + 1
        while j < len(offs) and (offs[j] - start) < 16:
            cand_end = offs[j]
            # Do not span across any forbidden peer byte
            if any(b in forbidden_bytes for b in range(end + 1, cand_end + 1)):
                break
            # Only bridge small gaps (<= 11 B) within same record
            if cand_end - end <= 11:
                end = cand_end
                j += 1
            else:
                break
        ln = end - start + 1
        assert 1 <= ln <= 16
        ob = av[start : start + ln]
        nb = bytearray(ob)
        for k in range(start, end + 1):
            if k in byte_map:
                nb[k - start] = byte_map[k][1]
        out.append((start, ob, bytes(nb)))
        i = j
    return out


def collect_av_allfps_writes():
    # Gather ALL peer av-cam.bin write byte offsets for ironclad 0-collision proof
    peer_av_bytes = set()
    for fn in (
        "expected_mp_bitrate_4k_pro_c2_v1.h",
        "expected_mp_imola_cinema_master_c2_v1.h",
        "expected_mp_avcam_bt_audio_c2_v1.h",
        "expected_mp_play2560_c2_v2.h",
        "expected_mp_avdec_og_c2_v2.h",
        "expected_mp_avcam_aspect_compat_c2_v1.h",
        "expected_mp_play_cinema_compat_c2_v1.h",
    ):
        txt = (KIT_HLP / fn).read_text(encoding="utf-8").split("mp_lm")[0]
        for mm in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,\s*(\d+)\s*,\s*1\s*,", txt):
            o, l = int(mm.group(1), 16), int(mm.group(2))
            for b in range(o, o + l):
                peer_av_bytes.add(b)

    prof_by_key = {}
    for poff in range(0x3A901C, 0x3D501C, 0x100):
        if poff + 0x100 > len(av):
            break
        k = struct.unpack_from("<I", av, poff + 0x20)[0]
        w, _ = struct.unpack_from("<HH", av, poff + 0x04)
        if k and w in (1280, 1920, 3840, 4096):
            prof_by_key[k] = poff

    D0 = 0x39188C
    descs_4k_low = []   # f8 in {5 (23.98p), 3 (25p), 2 (29.97p)}
    descs_4k_hi  = []   # f8 in {0 (59.94p), 1 (50p)}
    descs_hd_120 = []   # f8 in {6 (119.88p), 8 (100p)} FREE XAVC S HD (f0==0x04)
    other_keys   = set()

    for idx in range(700):
        base = D0 + idx * 0x90
        if base + 0x90 > 0x3A901C:
            break
        f0, f4, f8 = struct.unpack_from("<III", av, base)
        w, h = struct.unpack_from("<HH", av, base + 0x7E)
        key = struct.unpack_from("<I", av, base + 0x28)[0]
        if key == 0:
            continue
        if f4 == 0 and f0 in (0x04, 0x0E, 0x18) and (w, h) == (3840, 2160) and f8 in (2, 3, 5):
            descs_4k_low.append((idx, base, f0, f8, key))
        elif f4 == 0 and f0 in (0x04, 0x0E, 0x18) and (w, h) == (3840, 2160) and f8 in (0, 1):
            descs_4k_hi.append((idx, base, f0, f8, key))
        elif f4 == 0 and f0 == 0x04 and (w, h) == (1920, 1080) and f8 in (6, 8):
            descs_hd_120.append((idx, base, f0, f8, key))
        else:
            other_keys.add(key)

    assert len(descs_4k_low) == 64, f"Expected 64 4K 24/25/30p descs, got {len(descs_4k_low)}"
    assert len(descs_4k_hi)  == 36, f"Expected 36 4K 50/60p descs, got {len(descs_4k_hi)}"
    assert len(descs_hd_120) == 4,  f"Expected 4 FREE HD 100/120p descs, got {len(descs_hd_120)}"

    raw = []
    # convert_ext_isp_clip_size unused slots: 0x38F724 -> (3840, 2560, 23) & 0x38F734 -> (1920, 1280, 26)
    raw.append((0x38F724, struct.pack("<III", 8192, 4320, 3), struct.pack("<III", 3840, 2560, 23)))
    raw.append((0x38F734, struct.pack("<III", 7680, 4320, 4), struct.pack("<III", 1920, 1280, 26)))
    # FrmBuf/DMM mapping for 2560p Open Gate (matches ogfile2560_hs_s_c2_v2 & og30p_4k_file_c2_v1)
    raw.append((0x39181C, struct.pack("<4I", 0, 0x473, 0x476, 0x479), struct.pack("<4I", 0x486, 0x474, 0x477, 0x47A)))

    seen_profs = set()
    # 1. 4K 23.98p / 25p / 29.97p (64 descriptors -> 3840x2560)
    for idx, base, f0, f8, key in descs_4k_low:
        assert key not in other_keys
        poff = prof_by_key[key]
        assert poff not in seen_profs
        seen_profs.add(poff)
        raw.append((base + 0x80, struct.pack("<H", 2160), struct.pack("<H", 2560)))
        raw.append((poff + 0x06, struct.pack("<H", 2160), struct.pack("<H", 2560)))
        raw.append((poff + 0x38, struct.pack("<I", 2160), struct.pack("<I", 2560)))
        if f0 == 0x18:
            assert struct.unpack_from("<H", av, poff + 0x56)[0] == 1072
            raw.append((poff + 0x56, struct.pack("<H", 1072), struct.pack("<H", 1280)))
        if f0 == 0x0E:
            raw.append((poff + 0x8C, struct.pack("<H", 2160), struct.pack("<H", 2560)))
            if av[poff + 0x9E] == 0x96 and poff not in BITRATE_4K_PRO_SKIP_HEVC_LV:
                raw.append((poff + 0x9E, b"\x96", b"\x99"))
        else:
            raw.append((poff + 0x90, struct.pack("<H", 2160), struct.pack("<H", 2560)))
            if av[poff + 0xA7] == 0x33:
                raw.append((poff + 0xA7, b"\x33", b"\x34"))

    # 2. 4K 50p / 59.94p (36 descriptors -> 3840x2560 + Imola2 2CORE_ESRAM_SPEED + PredMode=3 + L6.0)
    for idx, base, f0, f8, key in descs_4k_hi:
        assert key not in other_keys
        poff = prof_by_key[key]
        assert poff not in seen_profs
        seen_profs.add(poff)
        raw.append((base + 0x80, struct.pack("<H", 2160), struct.pack("<H", 2560)))
        raw.append((poff + 0x06, struct.pack("<H", 2160), struct.pack("<H", 2560)))
        raw.append((poff + 0x38, struct.pack("<I", 2160), struct.pack("<I", 2560)))

        u38_s, uc_s = struct.unpack_from("<II", av, base + 0x38)
        core_s, esr_s = struct.unpack_from("<HH", av, base + 0x78)
        p56_s = struct.unpack_from("<H", av, poff + 0x56)[0]
        if f0 in (0x04, 0x0E):
            assert (u38_s, uc_s, core_s, esr_s, p56_s) == (0, 1, 0, 1, 0)
            raw.append((base + 0x38, struct.pack("<II", 0, 1), struct.pack("<II", 2, 6)))
            raw.append((base + 0x78, struct.pack("<H", 0), struct.pack("<H", 2)))
            raw.append((poff + 0x56, struct.pack("<H", 0), struct.pack("<H", 1280)))
        elif f0 == 0x18:
            assert p56_s == 1072
            raw.append((poff + 0x56, struct.pack("<H", 1072), struct.pack("<H", 1280)))
            if core_s == 0:
                assert (u38_s, uc_s, core_s, esr_s) == (0, 3, 0, 0)
                raw.append((base + 0x38, struct.pack("<II", 0, 3), struct.pack("<II", 2, 7)))
                raw.append((base + 0x78, struct.pack("<H", 0), struct.pack("<H", 2)))

        if f0 == 0x0E:
            raw.append((poff + 0x8C, struct.pack("<H", 2160), struct.pack("<H", 2560)))
            assert av[base + 0x85] == 4 and av[poff + 0x91] == 4 and av[poff + 0x97] == 4
            assert av[poff + 0xC8] == 0x80 and av[poff + 0xCC] == 0x01
            raw.append((base + 0x85, b"\x04", b"\x03"))
            raw.append((poff + 0x91, b"\x04", b"\x03"))
            raw.append((poff + 0x97, b"\x04", b"\x03"))
            raw.append((poff + 0xC8, b"\x80", b"\x00"))
            raw.append((poff + 0xCC, b"\x01", b"\x00"))
            if poff not in BITRATE_4K_PRO_SKIP_HEVC_LV:
                assert av[poff + 0x9E] == 0x99
                raw.append((poff + 0x9E, b"\x99", b"\xb4"))
        else:
            raw.append((poff + 0x90, struct.pack("<H", 2160), struct.pack("<H", 2560)))
            assert av[poff + 0xA7] == 0x34
            raw.append((poff + 0xA7, b"\x34", b"\x3c"))

        # Build-time Imola2 VCD LD pool proof on every 50p/60p descriptor!
        chr_f = av[base + 0x82]
        pred_m = 3 if f0 == 0x0E else av[base + 0x85]
        ld_est = _vcd_ld_bytes(3840, 2560, chr_f, pred_m, 2)
        assert ld_est <= 0x03070000, f"VCD LD overflow @ 0x{base:x}: 0x{ld_est:x}"

    # 3. HEVC Proxy 50p/60p 2CORE_ESRAM_SPEED compat[4] 10 -> 6 (idx 651, 653, 661, 663)
    for pidx in (651, 653, 661, 663):
        pbase = D0 + pidx * 0x90
        pf0, pf4, pf8 = struct.unpack_from("<III", av, pbase)
        pcomp = struct.unpack_from("<8I", av, pbase + 0x40)
        assert pf0 == 0x13 and pf4 == 0 and pf8 in (0, 1) and pcomp == (1, 0, 3, 2, 10, 10, 10, 256)
        raw.append((pbase + 0x50, struct.pack("<I", 10), struct.pack("<I", 6)))

    # 4. FREE XAVC S HD 100p / 119.88p (4 descriptors ONLY -> 1920x1280, 0 paid commercial license touches!)
    for idx, base, f0, f8, key in descs_hd_120:
        assert key not in other_keys
        poff = prof_by_key[key]
        assert poff not in seen_profs
        seen_profs.add(poff)
        assert struct.unpack_from("<I", av, poff + 0x4C)[0] == 0xB40
        raw.append((base + 0x80, struct.pack("<H", 1080), struct.pack("<H", 1280)))
        raw.append((poff + 0x06, struct.pack("<H", 1080), struct.pack("<H", 1280)))
        raw.append((poff + 0x38, struct.pack("<I", 1080), struct.pack("<I", 1280)))
        raw.append((poff + 0x90, struct.pack("<H", 1080), struct.pack("<H", 1280)))
        if f8 == 6:
            assert av[poff + 0xA7] == 0x33
            raw.append((poff + 0xA7, b"\x33", b"\x34"))

    coalesced = coalesce_av_writes(raw, peer_av_bytes)
    print(f"  [AV-CAM] 104 descriptors (64x 4K 24/25/30p + 36x 4K 50/60p 2CORE + 4x FREE HD 100/120p) + 4x HEVC proxy: "
          f"{len(raw)} raw -> {len(coalesced)} coalesced spans (0 peer collisions, 0 Page-0!)")
    return coalesced, {"4k_24_25_30": len(descs_4k_low), "4k_50_60": len(descs_4k_hi), "hd_100_120": len(descs_hd_120)}


def build_file_module(out_dir: Path, src_dir: Path) -> dict:
    print("=== [2/2] Building og_allfps_file_c2_v1 (Level 19/20, av-cam.bin + libmpr.so) ===")
    design = "og_allfps_file_c2_v1"
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    with tempfile.TemporaryDirectory(dir=out_dir, prefix="_afps_file_") as td_s:
        td = Path(td_s)
        ld_f  = td / f"{design}.ld"
        res_o = td / f"{design}_res.o"
        tr_o  = td / f"{design}_tr.o"
        elf_f = td / f"{design}.elf"
        bin_f = td / f"{design}.bin"

        ld_f.write_text(f"""ENTRY(afps_tramp_enc1)
libmpr_ret_enc1    = 0x0d2ccc;
libmpr_ret_enc2    = 0x0d2fac;
libmpr_ret_track   = 0x21f2fc;
SECTIONS {{
    . = 0x{MPR_CAVE_BASE:06x};
    .text : {{
        KEEP(*(.text.afps_tramp_enc1))
        KEEP(*(.text.afps_tramp_enc2))
        KEEP(*(.text.afps_tramp_track))
        *(.text*)
    }}
    /DISCARD/ : {{ *(.comment) *(.note*) *(.eh_frame*) }}
}}
""", encoding="utf8")

        cc_a64_cave = [
            str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
            "-mcpu=cortex_a53-fp_armv8-neon", "-mgeneral-regs-only", "-fno-vectorize", "-fno-slp-vectorize",
            "-mno-outline-atomics", "-Oz", "-ffreestanding", "-fno-stack-protector",
            "-fno-builtin", "-fno-asynchronous-unwind-tables", "-fno-jump-tables", "-fomit-frame-pointer",
            "-ffunction-sections", "-Wall", "-Wextra", "-Werror",
        ]
        for cmd in (
            cc_a64_cave + ["-c", str(src_dir / "og_allfps_file_resolver.c"), "-o", str(res_o)],
            [str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
             "-c", str(src_dir / "og_allfps_file_tramps.S"), "-o", str(tr_o)],
            [str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib",
             f"-Wl,-T,{ld_f}", "-Wl,--gc-sections", "-Wl,--build-id=none", "-Wl,-z,max-page-size=4096",
             str(tr_o), str(res_o), "-o", str(elf_f)],
            [str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf_f), str(bin_f)],
        ):
            r = subprocess.run(cmd, capture_output=True, text=True, env=env)
            if r.returncode != 0:
                raise RuntimeError(f"A64 cave compile failed:\n{r.stdout}\n{r.stderr}")

        syms = parse_elf64_syms(elf_f.read_bytes(), {"afps_tramp_enc1", "afps_tramp_enc2", "afps_tramp_track"})
        assert syms["afps_tramp_enc1"] == MPR_CAVE_BASE
        code = bin_f.read_bytes()
        cave = code + b"\x00" * ((-len(code)) & 15)
        assert MPR_CAVE_BASE + len(cave) <= MPR_CAVE_LIMIT, f"libmpr cave overflow: {len(cave)} B / {MPR_CAVE_LIMIT - MPR_CAVE_BASE} B"
        assert all(b == 0 for b in mpr[MPR_CAVE_BASE : MPR_CAVE_BASE + len(cave)])
        insns = list(md64.disasm(code, MPR_CAVE_BASE))
        assert len(insns) * 4 == len(code)
        for ins in insns:
            assert ins.mnemonic not in ("adr", "adrp"), f"Forbidden {ins.mnemonic} @ 0x{ins.address:x}"
            assert not ins.mnemonic.startswith(FORBIDDEN_LSE), f"Forbidden LSE {ins.mnemonic} @ 0x{ins.address:x}"
            assert not FP_SIMD_RE.search(ins.op_str), f"Forbidden FP/SIMD {ins.mnemonic} {ins.op_str} @ 0x{ins.address:x}"
        print(f"  [A64 CAVE] 0x{MPR_CAVE_BASE:x}..0x{MPR_CAVE_BASE+len(cave):x} "
              f"({len(cave)} B / {MPR_CAVE_LIMIT - MPR_CAVE_BASE} B, {len(insns)} insns, 0 ADRP, 0 LSE, 0 FP/SIMD)")

    hooks = [
        ("TrackSqModePass",  0x11E3B4, bytes.fromhex("a2724279"), bytes.fromhex("a23641b9")),
        ("SetEncOpenParam",  0x0D2CBC, bytes.fromhex("600b4079"), enc_a64_b(0x0D2CBC, syms["afps_tramp_enc1"])),
        ("SetEncOpenParam2", 0x0D2F9C, bytes.fromhex("600b4079"), enc_a64_b(0x0D2F9C, syms["afps_tramp_enc2"])),
        ("MP4TrackMerge",    0x21F2F8, bytes.fromhex("07840079"), enc_a64_b(0x21F2F8, syms["afps_tramp_track"])),
    ]
    for nm, va, ob, _ in hooks:
        assert mpr[va : va + 4] == ob, f"libmpr hook mismatch {nm} @ 0x{va:x}"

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

    av_writes, desc_counts = collect_av_allfps_writes()
    av_guards = [
        (0x38F760, av[0x38F760:0x38F770]),
        (0x39180C, av[0x39180C:0x39181C]),
        (0x3A901C, av[0x3A901C:0x3A902C]),
        (0x3AA91C, av[0x3AA91C:0x3AA92C]),
    ]
    av_entries = [(fo, len(gb), 0, gb, b"") for fo, gb in av_guards] + [(fo, len(ob), 1, ob, nb) for fo, ob, nb in av_writes]
    av_entries.sort(key=lambda x: x[0])
    for (a, la, _, _, _), (b, _, _, _, _) in zip(av_entries, av_entries[1:]):
        assert a + la <= b, f"av-cam entry overlap: 0x{a:x}+{la} > 0x{b:x}"
    av_first = av_entries[0][0] & ~0xFFF
    av_bytes = ((av_entries[-1][0] + av_entries[-1][1] + 0xFFF) & ~0xFFF) - av_first

    mp_max = ((max(len(av_entries), len(lm_entries)) + 15) // 16) * 16
    hdr_lines = [
        f"/* Generated by tools/builders/build_og_allfps_v1.py: {design}. Strictly volatile RAM-only. */",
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
    mp_hdr = out_dir / "helper" / f"expected_mp_{design}.h"
    mp_hdr.write_text("\n".join(hdr_lines) + "\n", encoding="utf8")

    des = {
        "design": design,
        "camera": "ILCE-7CM2 (a7C II Ver. 2.01)",
        "label": "Wave 30 Unified All-FPS Open Gate Encoder+Muxer (4K 3840x2560 @ 23.98p/25p/29.97p/50p/59.94p + FREE HD 1920x1280 @ 100p/119.88p)",
        "generated_by": "tools/builders/build_og_allfps_v1.py",
        "cave": f"0x{MPR_CAVE_BASE:x}..0x{MPR_CAVE_BASE+len(cave):x}",
        "cave_bytes": len(cave),
        "lm_hooks": [{"name": nm, "va": f"0x{va:x}", "old": ob.hex(), "new": nb.hex()} for nm, va, ob, nb in hooks],
        "av_descriptor_counts": desc_counts,
        "av_write_spans": len(av_writes),
        "av_total_entries": len(av_entries),
        "target_4k_wh": [3840, 2560],
        "target_4k_fr": [0, 2, 3, 5, 7],
        "target_hd_wh": [1920, 1280],
        "target_hd_fr": [8, 9],
    }
    (out_dir / "designs" / f"{design}.json").write_text(json.dumps(des, indent=2) + "\n", encoding="utf8")

    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
        "-mcpu=cortex_a53-fp_armv8-neon", "-mgeneral-regs-only", "-fno-vectorize", "-fno-slp-vectorize",
        "-mno-outline-atomics", "-shared", "-fPIC", "-Os", "-nostdlib",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
        "-fno-asynchronous-unwind-tables", "-Wall", "-Wextra", "-Werror",
        "-Wl,-soname,libJit.so", "-Wl,-z,now", "-Wl,--build-id=none", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    embed_4k = struct.pack("<III", 3840, 2560, 23)
    embed_hd = struct.pack("<III", 1920, 1280, 26)
    pins = {}
    for lv in (19, 20):
        out_so = out_dir / "helper_c2" / f"libJit_c2_level{lv}_{design}.so"
        cmd = cc_so + [
            f"-DLEVEL={lv}", f'-DMP_H="{mp_hdr.as_posix()}"',
            "-DAVCAM_PHYS=0x401000000UL", "readcheck.c", "-o", str(out_so),
        ]
        r = subprocess.run(cmd, cwd=KIT_HLP, capture_output=True, text=True, env=env)
        if r.returncode != 0:
            raise RuntimeError(f"L{lv} .so build failed:\n{r.stdout}\n{r.stderr}")
        raw_so = out_so.read_bytes()
        assert design.encode("ascii") in raw_so and embed_4k in raw_so and embed_hd in raw_so and cave[:16] in raw_so
        assert len(raw_so) <= 65520, f"L{lv} .so exceeds 65520 B: {len(raw_so)} B"
        sha = hashlib.sha256(raw_so).hexdigest()
        print(f"    [L{lv} SO] {out_so.name}: {len(raw_so):5d} B (free {65520 - len(raw_so):5d} B) SHA256={sha}")
        pins[lv] = {"bytes": len(raw_so), "sha256": sha}
    return {"pins": pins, "cave_bytes": len(cave), "cave_limit": MPR_CAVE_LIMIT - MPR_CAVE_BASE,
            "av_spans": len(av_writes), "desc_counts": desc_counts}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out-dir", type=Path, default=_DEFAULT_OUT)
    args = ap.parse_args()
    out_dir = args.out_dir.resolve()
    src_dir = _paths.SRC_DIR

    cp_info   = build_cp_module(out_dir, src_dir)
    file_info = build_file_module(out_dir, src_dir)

    summary = {"og_allfps_cp_c2_v1": cp_info, "og_allfps_file_c2_v1": file_info}
    (out_dir / "og_allfps_build_summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf8")
    print("\n=== Wave 30 Unified All-FPS Open Gate Build Summary ===")
    for name, info in summary.items():
        for lv, p in sorted(info["pins"].items()):
            print(f"  L{lv} {name:24s}: {p['bytes']:5d} B  {p['sha256']}")


if __name__ == "__main__":
    main()
