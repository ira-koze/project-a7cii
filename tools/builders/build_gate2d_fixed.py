"""Clean-Room Builder for Gate 2D-Fixed (Hardware Root-Cause Remediation).

Strictly writes ONLY inside wave19_cp_oracle/fix_gate2d/. Strictly volatile RAM-only (0 NVRAM, 0 appFw.so).
NEVER touches USB or connected hardware.

Fixes ALL 6 proven silicon root causes identified in GATE2D_SILICON_ANALYSIS.md:
  1. True IMX710 Image+ZAF V-ROI SPI (r0005=0x05, r0006/0007=0x01D3 [467, %4==3],
     r0008/0009=0x03DE [990 -> 2*990=1980 == actA(1974)+vob2(4)+post(2)], r000e=0x08, r0010=0x29, r0019=0x33).
  2. Exact MODE_SEL=0x08 vertical conservation laws across IIF_CAM_A -> IIF_CAM_B -> CamHead_A -> CamArc/Cas/Nrv
     (v_ob=14 [10+4], v_ob_cl=10, v_m=6, h_mid=1974, h_in=1988, vtot=2125, +0x590/+0x594=h_mid//4, +0x698=(h_mid//2+7)&~7).
  3. Exact 156-word synthesized CamCore_ZAF NORM & ALT (0/156-verified from 0x5002 0x00D6D5C0/0x00D6D830,
     ZAF_NORM+0x0b4 == 2125 == head+0x2a0, ZAF_ALT+0x0b4 == 2179, r0111=1 exact ZPD framing, Video IIF_PRE flags).
  4. Symmetric 12px L/R horizontal margin (L=[16..2071], R=[1336..3527], 0 dummy px, 3488x1962 exact 16:9) ->
     strictly positive CamLrc right-edge (+6.99px / +6.85px) & bottom-edge (+3.02px / +3.60px) tap margins.
  5. Safe default-OFF at USB exit: W15_ADDR_REG (0x00117000) = 0x46460000 (W15_REG_OFF -> stock S35 0x0821
     until toggled ON in Cinema Lab via ff60p_menu_c2_v1).
  6. Driver/table/head hygiene: ro_tbl[16] = h_in//2 + 20 = 1014 (fixes FdBlmMinSHR_ZAF error),
     win1 cloned from idx 5 (r0111=1 -> win1[9]=22), head_L +0x01c/+0x040/+0x07c/+0x0a0 hi=0,
     defensive cbz r2/r3 null guards in tramp_dfe_get/tramp_dfe_ptr & req[8]|req[9] check in w15_get_camcore_zaf.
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
import struct
import subprocess
from pathlib import Path

import capstone

MOD_ROOT = _paths.MOD_ROOT
FIX_DIR  = _paths.work_dir("build_gate2d_fixed")
OUT_SO   = FIX_DIR / "out_so"
PY       = _paths.PY
DEV_DIR  = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev"
CPAPP    = DEV_DIR / "nflasha8_unpacked" / "cpapp-b.bin"
LIBSC_P  = DEV_DIR / "nflasha15_unpacked" / "lib" / "libsencore.so"
KIT_CT6  = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
KIT_HLP  = KIT_CT6 / "helper"

BASE                 = 0x00108000
DRV_RX_BASE          = 0x00C2F5C0
DRV_RX_LIMIT         = 0x00C2FC40
W15_ADDR_REG         = 0x00117000
W15_REG_OFF          = 0x46460000
W15_ADDR_CFG         = 0x00117040
W15_ADDR_STATE       = 0x00117140
W15_ADDR_DFE_ENTRY30 = W15_ADDR_STATE + 0x48
W15_ADDR_REC30       = 0x0011A800 + 30 * 0x170
W15_ADDR_SPI_BASE    = 0x00117200
W15_ADDR_ZPD_OPB     = 0x00117400
W15_ADDR_BUNDLES     = 0x00117500
W15_ADDR_DELTAS      = 0x00120800
W15_ADDR_DELTAS_LIM  = 0x00123000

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


def get_row(tva: int, stride: int, idx: int) -> bytearray:
    return bytearray(rd(tva + idx * stride, stride))


def pack_row_bundle(crop, meta, zalign, tbl_b, stride, ntsc_hv, pal_hv, win0, win1, zaf_out, ro) -> bytes:
    b = (bytes(crop) + bytes(meta) + bytes(zalign) +
         bytes(tbl_b) + bytes(stride) + bytes(ntsc_hv) + bytes(pal_hv) +
         bytes(win0) + bytes(win1) + bytes(zaf_out) + bytes(ro) + b"\x00\x00")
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
    """Exact Ver. 2.01 0x007a4a6e & 0x007a4bb2 equations."""
    h_scale = (((act_w << 13) // lrc_w) + 1) >> 1
    v_scale = (((act_h << 13) // lrc_h) + 1) >> 1
    l788 = (x_in_start * 4096 + (((act_w << 12) - 0xFFF) >> 1)) - ((lrc_w // 2) * h_scale - (h_scale >> 1)) - x_out_start * h_scale
    v78c = (y_in_start * 4096 + (((act_h << 12) - 0xFFF) >> 1)) - ((lrc_h // 2) * v_scale - (v_scale >> 1)) - y_out_start * v_scale
    r788 = l788 + h_scale * r174 - (r15c << 12)
    assert 0 <= l788 <= 0xFFFF, f"l788 out of range: 0x{l788:x}"
    assert 0 <= v78c <= 0xFFFF, f"v78c out of range: 0x{v78c:x}"
    assert 0x4000 <= r788 <= 0xFFFF, f"r788=0x{r788:x} violates [4.0..16.0px]"
    return h_scale, v_scale, l788, v78c, r788


def synth_dual_core_3488_fixed(
    is_right: bool,
    h_act: int = 1962,
    zaf_h: int = 81,
    crop_y: int = 186,
    lrc_w: int = 3440,
    lrc_h: int = 1934,
    l_out: int = 1728,
    r15c: int = 1736,
) -> tuple[list[int], int]:
    """Silicon-exact Dual-Core L/R CamCore Head (3000 B) for IMX710 MODE_SEL=0x08 (3488 x h_act).
    Returns (words_750, vtot).
    """
    src_va = 0x00D587D0 if is_right else 0x00D57C18
    w = get_words(src_va, 750)

    r_out = lrc_w - l_out
    assert (l_out % 64) == 0 and (r_out == l_out - 16)
    assert (r15c % 8) == 0

    # Exact MODE_SEL=0x08 vertical framing (matches 0x5002 & 0x5004: v_ob = 10+4 = 14, v_ob_cl = 10!)
    v_ob = 14
    v_ob_cl = 10
    v_m = 6
    x_in_m = 12                       # Symmetric 12px L & R margin (matches stock 0x0880!)
    h_ob_l = 8
    act_w = 3488                      # Exact centered [28..3515] inside 0x5002 active [20..3523], 0 dummy px!
    h_mid = h_act + 2 * v_m           # 1974
    h_in = h_mid + v_ob               # 1988
    dh_act = h_act - 3942
    dh_mid = h_mid - 3958
    dh_in = h_in - 3984
    dv_top = v_ob - 26                # -12
    dz = zaf_h - 81

    # Horizontal sensor geometry: pure dw = -1760 from 0x0880 (ZERO +4/+12 hacks!)
    dw = -1760
    dw2 = dw // 2                     # -880
    dw4 = dw // 4                     # -440
    w_pipe = 1760
    w_mid = (3952 if is_right else 3816) + dw   # R=2192, L=2056
    w_in  = (3976 if is_right else 3896) + dw   # R=2216, L=2136
    x_right = 0x0C58 + dw                       # 1400 (0x0578)
    d_seam = r15c - (0x0DA0 + dw)               # +8 for r15c=1736
    assert (d_seam % 2) == 0

    def set_w(off: int, hi: int, lo: int):
        w[off // 4] = pk(hi, lo)

    def add_hl(off: int, dhi: int, dlo: int):
        hi, lo = upk(w[off // 4])
        w[off // 4] = pk(hi + dhi, lo + dlo)

    # 1. Front-End Window Table (+0x000..+0x170)
    if is_right:
        for off in (0x000, 0x024, 0x02C, 0x048, 0x050, 0x060, 0x068, 0x084,
                    0x0A8, 0x0B0, 0x0C0, 0x0C8, 0x0D8, 0x0E0, 0x0F8, 0x100, 0x110, 0x118):
            add_hl(off, 0, dw)
        for off in (0x128, 0x130):
            add_hl(off, 0, dw)
        for off in (0x144, 0x14C, 0x15C, 0x164):
            add_hl(off, 0, dw + d_seam)

    for off in (0x004, 0x088):
        add_hl(off, dh_in, dw)
    for off in (0x008, 0x08C):
        set_w(off, v_ob, x_right if is_right else 0x50)
    if is_right:
        set_w(0x08C, v_ob, 0x0C18 + dw)
        set_w(0x094, v_ob + v_m, 0x0C18 + dw)
        set_w(0x010, v_ob + v_m, x_right)
    else:
        set_w(0x010, v_ob + v_m, 0x50 + x_in_m)
        set_w(0x094, v_ob + v_m, 0x50 + x_in_m)

    for off in (0x00C, 0x028, 0x030, 0x04C, 0x054, 0x064, 0x06C, 0x090, 0x0AC, 0x0B4,
                0x0C4, 0x0CC, 0x0DC, 0x0E4, 0x0FC, 0x104, 0x114, 0x11C, 0x12C, 0x134):
        add_hl(off, dh_mid, dw)
    # Pure dw (12px L margin, 12px R margin -> exact 3488 merged active width!)
    for off in (0x014, 0x038, 0x05C, 0x074, 0x098, 0x0BC, 0x0D4, 0x0EC, 0x10C, 0x124, 0x13C):
        add_hl(off, dh_act, dw)

    for off in (0x148, 0x150, 0x160, 0x168):
        add_hl(off, dh_mid, dw + (-d_seam if is_right else d_seam))
    for off in (0x158, 0x170):
        add_hl(off, dh_act, dw + (-d_seam if is_right else d_seam))

    # Exact Dual-Core H-OB padding (all 6 stock Dual-Core L heads have hi=0 because w_in_L - w_mid_L - 0x50 == 0!)
    for off in (0x018, 0x09C):
        set_w(off, h_ob_l, 0)
    for off in (0x01C, 0x0A0):
        set_w(off, 0x0010 if is_right else 0x0000, 0 if is_right else (0x50 - h_ob_l))
    for off in (0x020, 0x0A4):
        set_w(off, v_ob_cl, w_pipe)
    for off in (0x040, 0x07C):
        set_w(off, 0x0010 if is_right else 0x0000, 0)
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
            _, lo = upk(w[off // 4])
            set_w(off, v_m, lo + dw + d_seam)

    # 2. Embedded Stream-1 ZAF inside Head (+0x1dc..+0x218)
    for off in (0x1DC, 0x1E4, 0x1EC):
        add_hl(off, dz, 0)
    for off in (0x208, 0x210, 0x218):
        add_hl(off, 0, dz)

    # 3. OB / SLVS-EC IIF_PRE & IIF_CAM_A Receiver (+0x230..+0x364)
    set_w(0x230, 0x0010 if is_right else 0x0000, 0)
    set_w(0x238, x_right if is_right else 0x50, h_in)
    set_w(0x23C, w_mid, 0)
    w[0x240 // 4] = v_ob_cl
    w[0x248 // 4] = 0x000C
    w[0x24C // 4] = 0x0004
    w[0x274 // 4] = 0x000001BE
    w[0x278 // 4] = 0x01B901B9

    # Exact vertical conservation law:
    #   w310 = zaf_h + 55 (136)
    #   w314lo = w310 + v_ob - 1 (149)  -> vobA = 14 == v_ob!
    #   w318 = w314lo + 1 (150)         -> matches +0x2b4 hi!
    #   w31clo = w318 + h_mid - 1 (2123)-> actA = 1974 == h_mid, totA = 1988 == h_in!
    #   vtot = w31clo + 2 (2125)        -> matches 0x5002 (2509+2=2511) & 0x5004 (1701+2=1703)!
    w310 = zaf_h + 55
    w314lo = w310 + v_ob - 1
    w318 = w314lo + 1
    w31clo = w318 + h_mid - 1
    vtot = w31clo + 2

    w[0x290 // 4] = zaf_h + 27
    w[0x2A0 // 4] = vtot
    set_w(0x2B4, w318, 0x001A)
    set_w(0x300, 0x01D0 if zaf_h >= 81 else 0x01C3, vtot - 1)
    set_w(0x30C, 0x01B9, w31clo)
    w[0x310 // 4] = w310
    set_w(0x314, 0x01B9, w314lo)
    w[0x318 // 4] = w318
    set_w(0x31C, 0x01B9, w31clo)
    set_w(0x320, 0x0001, w310)
    set_w(0x32C, w31clo, 0x0001)

    # Exact centered MODE_SEL=0x08 slice strictly inside 0x5002 [14..3529] (0 dummy px!):
    #   L=[16..2071] (2056px, active starts at 16+12=28), R=[1336..3527] (2192px, active ends at 3527-12=3515)
    #   Overlap = 736px (exact 0x0880/0x0821), base_x_R = 1336 - 16 + 80 = 1400 (0x0578, %8==0)!
    set_w(0x338, h_ob_l - 1, 0)
    if not is_right:
        set_w(0x33C, 2071, 16)
        set_w(0x348, 16, 0)
    else:
        set_w(0x33C, 3527, 1336)
        set_w(0x348, 0x3FFF, 0)
    set_w(0x350, 2649, 892)
    set_w(0x360, 0x3FFF, 892)

    # 4. Input Pipeline 4-px Stage (+0x384..+0x460)
    for off in (0x384, 0x394, 0x39C, 0x3A0, 0x3FC, 0x404, 0x40C, 0x414, 0x41C, 0x424,
                0x42C, 0x430, 0x434, 0x438, 0x43C, 0x440, 0x448):
        add_hl(off, dw4, dh_in)
    add_hl(0x38C, dw4, dv_top)
    add_hl(0x390, 0, dv_top)
    if is_right:
        add_hl(0x3A8, dw4, dw4)
    w[0x3AC // 4] = 0
    w[0x3B0 // 4] = 0
    set_w(0x3C4, h_ob_l, 0)
    w[0x3DC // 4] = 0x00000000
    if not is_right:
        set_w(0x3CC, h_ob_l - 1, 0)
        set_w(0x3D0, w_in - 1, 0x50)
        w[0x3E4 // 4] = 0x004F0000
        set_w(0x3E8, w_pipe + 0x4F, 0x50)
        add_hl(0x454, dw4, 0)
        w[0x460 // 4] += dw4
    else:
        set_w(0x3CC, w_in - 1, w_in - h_ob_l)
        set_w(0x3D0, w_mid - 1, 0)
        w[0x3E4 // 4] = 0x01B70000
        set_w(0x3E8, w_mid + 7, 0x1B8)
        add_hl(0x454, 0, dw4)
    for off in (0x408, 0x410, 0x418, 0x420, 0x444):
        add_hl(off, 0, dv_top)
    for off in (0x44C, 0x450):
        add_hl(off, 0, dh_in)
    w[0x458 // 4] = (v_ob - 1) if is_right else v_ob

    # 5. Pre-OB / Stats / CamCas / CamNrv 4-Bank (+0x48c..+0x77c, +0x9dc..+0xbb0)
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
    ds2 = (-d_seam if is_right else d_seam) // 2
    for off in (0x724, 0x72C, 0x734, 0x738, 0x73C):
        add_hl(off, dw2 + ds2, dh_mid)
    for off in (0x4F8, 0x4FC):
        add_hl(off, dw, dh_mid)
    for off in (0x564, 0xB44):
        add_hl(off, 0, dh_mid)
    for off in (0x580, 0x708, 0x718, 0x750, 0x75C):
        add_hl(off, dh_mid, 0)
    # Exact floor(h_mid / 4) matching stock 0x0880 (3958//4=989), 0x0821 (2644//4=661), 0x0b20 (1322//4=330)
    for off in (0x590, 0x594):
        set_w(off, 1758 + dw2, h_mid // 4)

    if is_right:
        w[0x57C // 4] = (w[0x0A8 // 4] & 0xFFFF) // 2
        add_hl(0x6D4, d_seam // 2, 0)
    w_59c = w[0x0AC // 4] & 0xFFFF
    set_w(0x59C, w_59c, (w_59c * 7) // 2)
    w[0x5A8 // 4] += dw
    for off in (0x66C, 0x6F0):
        add_hl(off, dw2, 0)
    add_hl(0x748, dw2 + ds2, 0)
    w[0x704 // 4] += dw
    w[0x74C // 4] += dw + (-d_seam if is_right else d_seam)
    if not is_right:
        w[0x768 // 4] = r15c // 2
    add_hl(0x77C, dw + (-d_seam if is_right else d_seam), dh_mid)

    # Exact 8-aligned ceiling matching stock 0x0880 (1979->1984), 0x0821 (1322->1328), 0x0b20 (661->664)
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

    # 6. Dual-Core LRC Output & CamDev (+0x174..+0x1d4, +0x780..+0x93c)
    dlw = l_out - 2176
    dlw2 = dlw // 2
    dlw4 = dlw // 4
    dlh = lrc_h - 2438
    dqh = (lrc_h // 4) - 609

    if dlw != 0 or dlh != 0:
        if is_right:
            for off in (0x174, 0x17C, 0x184, 0x190, 0x198, 0x1A0):
                add_hl(off, 0, dlw)
            for off in (0x1A8, 0x1B0, 0x1B8, 0x1C0, 0x1C8, 0x1D0):
                add_hl(off, 0, dlw4)
        for off in (0x178, 0x180, 0x188, 0x194, 0x19C, 0x1A4, 0x930):
            add_hl(off, dlh, dlw)
        for off in (0x1AC, 0x1B4, 0x1BC, 0x1C4, 0x1CC, 0x1D4, 0x92C):
            add_hl(off, dqh, dlw4)

        add_hl(0x780, dlw, dlh)

        for bank in (0, 0xB4):
            for off in (0x790, 0x798, 0x7A0, 0x7A8, 0x7B8, 0x7CC, 0x7D4, 0x7D8, 0x7DC):
                add_hl(off + bank, dlw2, dlh)
            add_hl(0x7EC + bank, dlw2, 0)
            add_hl(0x7F0 + bank, 0, dlh)
            add_hl(0x7FC + bank, 0, dlw)
            add_hl(0x818 + bank, dlh, 0)
            if is_right:
                for off in (0x804, 0x80C, 0x810):
                    add_hl(off + bank, 0, dlw2)
                add_hl(0x834 + bank, 0, dlw)
                add_hl(0x838 + bank, dlh, 2 * dlw)
            else:
                add_hl(0x824 + bank, dlw2, 0)
                add_hl(0x838 + bank, dlh, dlw)

        for off in (0x8F8, 0x900, 0x908, 0x910):
            add_hl(off, dlw4, dqh)
        add_hl(0x90C, 0, dqh)
        add_hl(0x918, dqh, 0)
        if is_right:
            add_hl(0x928, 0, dlw4)
        add_hl(0x93C, 0, dlw4)

    r174_val = 0x0870 + dlw
    h_scale, v_scale, l788, v78c, r788 = sony_lrc_scale_and_phases(
        act_w=act_w, act_h=h_act, lrc_w=lrc_w, lrc_h=lrc_h,
        x_in_start=x_in_m, y_in_start=v_m, x_out_start=6, y_out_start=4,
        r174=r174_val, r15c=r15c,
    )
    set_w(0x784, h_scale, v_scale)
    w[0x788 // 4] = r788 if is_right else l788
    w[0x78C // 4] = v78c

    # Hard assert positive LRC right-edge and bottom-edge input buffer tap margins!
    w_lrc_in, h_lrc_in = upk(w[0x77C // 4])
    w_lrc_out, h_lrc_out = upk(w[0x780 // 4])
    if is_right:
        max_in_r = (r788 + (w_lrc_out - 1) * h_scale) / 4096.0
        assert max_in_r <= w_lrc_in - 2.0, f"R LRC right overrun: max_in_r={max_in_r:.2f} vs w_lrc_in={w_lrc_in}"
    max_in_v = (v78c + (h_lrc_out - 1) * v_scale) / 4096.0
    assert max_in_v <= h_lrc_in - 2.0, f"V LRC bottom overrun: max_in_v={max_in_v:.2f} vs h_lrc_in={h_lrc_in}"

    # 7. Resident 2x2 PDAF Concealment Bitmaps
    w[0x948 // 4] = 0x00D6FB6C
    w[0x94C // 4] = 0x00D6FC94
    w[0x950 // 4] = 0x00D6FDBC
    w[0x958 // 4] = 0x4A
    w[0x95C // 4] = pk(crop_y, 0x0101)
    w[0x998 // 4] = 1
    w[0x99C // 4] = 0x0A
    return w, vtot


def synth_zaf_3516_exact(
    src_va: int,
    old_h: int,
    new_h: int,
    new_ystart_48r: int,
    new_vtot: int,
    is_alt: bool = False,
    force_video_flags: bool = True,
) -> list[int]:
    """Bit-exact 156-word 3516-wide ZAF synthesizer (0/156 mismatches on 0x5002->0x5004 NORM & ALT)."""
    w = get_words(src_va, 156)
    dz = new_h - old_h

    def add_hl(off: int, dhi: int, dlo: int):
        hi, lo = upk(w[off // 4])
        w[off // 4] = pk(hi + dhi, lo + dlo)

    if not is_alt:
        for off in (0x004, 0x00C, 0x014, 0x140, 0x1C0, 0x1CC):
            add_hl(off, dz, 0)
        for off in (0x038, 0x040, 0x0A4, 0x114, 0x120, 0x130, 0x168, 0x170, 0x180, 0x188, 0x18C, 0x1DC, 0x1E4):
            add_hl(off, 0, dz)
        for off in (0x034, 0x03C):
            hi, _ = upk(w[off // 4])
            w[off // 4] = pk(hi, new_ystart_48r)
        add_hl(0x0C8, dz, 0)
        w[0x0B4 // 4] = new_vtot
    else:
        dz2 = 2 * dz
        for off in (0x004, 0x00C, 0x014, 0x140, 0x1C0, 0x1CC, 0x1D4):
            add_hl(off, dz2, 0)
        for off in (0x0A4, 0x114, 0x120, 0x130, 0x168, 0x170, 0x180, 0x188, 0x18C, 0x1DC, 0x1E4):
            add_hl(off, 0, dz2)
        for off in (0x038, 0x040, 0x054, 0x05C):
            add_hl(off, 0, dz)
        for off in (0x034, 0x03C, 0x050, 0x058):
            hi, _ = upk(w[off // 4])
            w[off // 4] = pk(hi, new_ystart_48r)
        add_hl(0x0C8, dz2, 0)
        w[0x0B4 // 4] = new_vtot + new_h - 27

    if force_video_flags:
        w[0x074 // 4] = 0x00000100
        w[0x078 // 4] = 0x00000001
        w[0x080 // 4] = 0x00010101
        w[0x084 // 4] = 0x00000001
    return w


def self_verify_zaf_synthesizer():
    assert synth_zaf_3516_exact(0x00D6D5C0, 97, 65, 16, 0x06A7, is_alt=False, force_video_flags=False) == get_words(0x00D6DAA0, 156)
    assert synth_zaf_3516_exact(0x00D6D830, 97, 65, 16, 0x06A7, is_alt=True,  force_video_flags=False) == get_words(0x00D6DD10, 156)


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
        "tramp_find_idx", "tramp_vt18", "tramp_vt1c", "tramp_vt20", "tramp_vt24",
        "tramp_build_rec", "tramp_otp_hv", "tramp_gpio_find", "tramp_write_spi",
        "tramp_is_col_chg", "tramp_cc_route", "tramp_cc_head", "tramp_cc_zaf", "tramp_sel_4k60",
        "tramp_dfe_get", "tramp_dfe_ptr",
    ]
    ld_drv = FIX_DIR / "_tmp_fix_drv.ld"
    drv_c_o = FIX_DIR / "_tmp_fix_drv_c.o"
    drv_s_o = FIX_DIR / "_tmp_fix_drv_s.o"
    drv_elf = FIX_DIR / "_tmp_fix_drv.elf"
    drv_bin = FIX_DIR / "_tmp_fix_drv.bin"
    ld_drv.write_text(f"""ENTRY(tramp_find_idx)
sym_find_idx_entry    = 0x0098df73;
sym_find_idx_cont     = 0x0098df77;
sym_find_idx_notfound = 0x0098df8f;
sym_vt18_cont         = 0x0098cd8b;
sym_vt1c_cont         = 0x0098cda5;
sym_vt20_cont         = 0x0098cdc5;
sym_vt24_cont         = 0x0098cdeb;
sym_build_rec_cont    = 0x0039c46d;
sym_otp_hv_cont       = 0x0098d2bb;
sym_write_spi_cont    = 0x0098c80f;
sym_cc_route_dual     = 0x00273b53;
sym_cc_route_single   = 0x00273b63;
sym_cc_route_cont     = 0x00273a41;
sym_cc_head_cont      = 0x002731ff;
sym_cc_zaf_cont       = 0x002736bf;
sym_sel_4k60_cont     = 0x00b29ab5;
sym_dfe_get_cont      = 0x00873fb5;
sym_dfe_ptr_cont      = 0x00874099;
SECTIONS {{
    . = 0x{DRV_RX_BASE:08x};
    .text : {{
        KEEP(*(.text.tramp_find_idx))
        KEEP(*(.text.tramp_vt18))
        KEEP(*(.text.tramp_vt1c))
        KEEP(*(.text.tramp_vt20))
        KEEP(*(.text.tramp_vt24))
        KEEP(*(.text.tramp_build_rec))
        KEEP(*(.text.tramp_otp_hv))
        KEEP(*(.text.tramp_gpio_find))
        KEEP(*(.text.tramp_write_spi))
        KEEP(*(.text.tramp_is_col_chg))
        KEEP(*(.text.tramp_cc_route))
        KEEP(*(.text.tramp_cc_head))
        KEEP(*(.text.tramp_cc_zaf))
        KEEP(*(.text.tramp_sel_4k60))
        KEEP(*(.text.tramp_dfe_get))
        KEEP(*(.text.tramp_dfe_ptr))
        *(.text*)
    }}
    /DISCARD/ : {{ *(.comment) *(.ARM.*) *(.note*) *(.eh_frame*) }}
}}
""", encoding="utf8")

    cc_thumb = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "thumb-freestanding-eabi", "-mcpu=cortex_r5",
        "-mno-unaligned-access", "-Oz", "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
        "-fno-asynchronous-unwind-tables", "-fno-jump-tables", "-ffunction-sections",
        "-Wall", "-Wextra", "-Werror", f"-I{FIX_DIR}",
    ]
    try:
        for cmd in (
            cc_thumb + ["-c", str(_paths.find_file("ff60p_0820_fixed_drv.c")), "-o", str(drv_c_o)],
            cc_thumb + ["-c", str(_paths.find_file("ff60p_0820_fixed_tramps.S")), "-o", str(drv_s_o)],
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
        assert DRV_RX_BASE + len(drv_padded) <= DRV_RX_LIMIT, f"Driver cave overflow: {len(drv_padded)} B"
        assert all(b == 0 for b in cp[DRV_RX_BASE - BASE : DRV_RX_BASE - BASE + len(drv_padded)])
        insns = list(mdt.disasm(drv_code, DRV_RX_BASE))
        assert sum(i.size for i in insns) == len(drv_code)
        return drv_padded, syms
    finally:
        for p in (ld_drv, drv_c_o, drv_s_o, drv_elf, drv_bin):
            p.unlink(missing_ok=True)


def make_fixed_spi_col2_vroi(act_a: int, crop_y: int, v_m: int, y_start_blk: int, y_size_blk: int, zaf_2r: int) -> bytearray:
    """Stock IMX710 col 2 (MODE_SEL=0x08) + TRUE Image+ZAF V-ROI (6/6 stock-proven equation):
      r0005 = 0x05 (bit 0 = Image V-ROI enable | bit 2 = ZAF V-ROI enable, matching stock 0x5004 col 10!)
      r0006/r0007 = (crop_y - v_m)*2 + 107  (exact %4==3 Bayer+2x2 phase matching 0x5004=851 & 0x0821=1103)
      2 * r0008/r0009 == actA + vob2(4) + post(2)  (6/6 zero-error exact across 0x5004/5021/5001/0821/0ae1/8000!)
      r000e = y_start_blk, r0010 = y_size_blk, r0019 = zaf_2r
    """
    s = get_spi_col(2)
    assert s[0] == 0x08 and s[13] == 0x02 and s[28] == 0x01 and s[108] == 0x00 and s[118] == 0x08
    vob2 = 4
    post = 2
    assert ((act_a + vob2 + post) & 1) == 0
    r06_07 = (crop_y - v_m) * 2 + 107
    r08_09 = (act_a + vob2 + post) // 2
    assert (r06_07 & 3) == 3, f"Bayer/2x2 phase mismatch: r06_07={r06_07} (%4={r06_07&3})"
    s[2]  = 0x05
    s[3]  = r06_07 & 0xFF
    s[4]  = (r06_07 >> 8) & 0xFF
    s[5]  = r08_09 & 0xFF
    s[6]  = (r08_09 >> 8) & 0xFF
    s[7]  = y_start_blk
    s[8]  = y_size_blk
    s[10] = zaf_2r
    return s


def make_fixed_row_bundle(
    act_w: int, h_act: int, v_m: int, v_ob: int, zaf_h: int,
    crop_x: int, crop_y: int, y_start_48r: int, zaf_2r: int, ntsc_idx: int = 5,
) -> bytes:
    """Builds exact 264-byte row bundle fixing win0, win1 (r0111=1 -> win1[9]=22), and ro_tbl[16] (FdBlmMinSHR_ZAF)."""
    crop = bytearray(20)
    struct.pack_into("<IHHHH", crop, 0, 4, crop_x, crop_y, 0, 0)
    struct.pack_into("<HH", crop, 16, 0xFFFF, y_start_48r)

    meta = get_row(0x00DEA8D4, 28, 5)
    zalign = get_row(0x00EE0ABE, 14, 5)
    struct.pack_into("<H", zalign, 8, 2 * crop_y + 1)
    struct.pack_into("<H", zalign, 12, 19 + 48 * y_start_48r)

    tbl_b = get_row(0x00DE9CA4, 28, 5)
    struct.pack_into("<I", tbl_b, 0, 0)

    stride = struct.pack("<III", 0, 2, 1760)
    ntsc_hv = get_row(0x00DEA154, 24, ntsc_idx)
    pal_hv  = get_row(0x00DEA424, 24, ntsc_idx)

    # Exact centered 3488px MODE_SEL=0x08 win0: [0, 8, 8, 12, 3488, 12, 8, 0, 0, 28, 10, 4, v_m, h_act, v_m, 2, 0, 0, 0]
    win0 = get_row(0x00EE01D6, 38, 5)
    struct.pack_into("<HHHHH", win0, 4, 8, 12, act_w, 12, 8)
    struct.pack_into("<HHH", win0, 24, v_m, h_act, v_m)

    # CRITICAL FIX: clone win1 from idx 5 (0x5002, r0111=1 -> win1[9]=22!), NOT idx 12 (0x0b20, r0111=0 -> 20!)
    win1 = get_row(0x00EE064A, 38, 5)
    struct.pack_into("<H", win1, 26, zaf_h)
    zafout = get_row(0x00DEA6F4, 16, 5)

    # CRITICAL FIX: ro_tbl[16] = FdBlmMinSHR_ZAF (~h_in/2 + 20 = 1014), NOT full S3 (2126)!
    h_in = h_act + 2 * v_m + v_ob
    min_shr_zaf = (h_in // 2) + 20
    ro = get_row(0x00EE0C62, 20, 5)
    struct.pack_into("<H", ro, 8,  zaf_2r)
    struct.pack_into("<H", ro, 10, 8)
    struct.pack_into("<H", ro, 12, 2500)
    struct.pack_into("<H", ro, 16, min_shr_zaf)
    return pack_row_bundle(crop, meta, zalign, tbl_b, stride, ntsc_hv, pal_hv, win0, win1, zafout, ro)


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


def emit_design(
    drv_padded: bytes, syms: dict,
    design: str, title: str, alias_idx: int,
    spi_col: bytearray, row_bundle: bytes,
    cc_l: list[int], cc_r: list[int],
    zaf_base_norm: int, zaf_delta_norm: bytes,
    zaf_base_alt: int, zaf_delta_alt: bytes,
    zpd_opb_idx: int,
    extra_meta: dict,
    default_off: bool = True,
    drv_kind: int = 4,
    num_profiles: int = 1,
    build_l16_l17_so: bool = True,
):
    words = []
    append_zero_blob(words, DRV_RX_BASE, drv_padded)

    # Default Lab Mode OFF at USB exit: W15_ADDR_REG (0x00117000) = 0x46460000 (W15_REG_OFF)!
    if default_off:
        append_zero_blob(words, W15_ADDR_REG, struct.pack("<I", W15_REG_OFF))

    zpd_buf = bytearray(rd(0x00DEE6B4, 31 * 8)) + struct.pack("<IHH", 0x0820, zpd_opb_idx, 0)
    append_zero_blob(words, W15_ADDR_ZPD_OPB, bytes(zpd_buf))

    dl_l = make_delta_stream(get_words(0x00D57C18, 750), cc_l)
    dl_r = make_delta_stream(get_words(0x00D587D0, 750), cc_r)
    delta_cursor = W15_ADDR_DELTAS

    def place(blob: bytes) -> int:
        nonlocal delta_cursor
        if not blob:
            return 0
        va = delta_cursor
        append_zero_blob(words, va, blob)
        delta_cursor = (delta_cursor + len(blob) + 7) & ~7
        assert delta_cursor <= W15_ADDR_DELTAS_LIM, f"Delta overflow: 0x{delta_cursor:x}"
        return va

    append_zero_blob(words, W15_ADDR_SPI_BASE, bytes(spi_col))
    append_zero_blob(words, W15_ADDR_BUNDLES, row_bundle)
    va_dl = place(dl_l)
    va_dr = place(dl_r)
    va_zn = place(zaf_delta_norm)
    va_za = place(zaf_delta_alt)

    prof0 = struct.pack(
        "<10IHHI",
        W15_ADDR_SPI_BASE, W15_ADDR_BUNDLES,
        0x00D57C18, va_dl,
        0x00D587D0, va_dr,
        zaf_base_norm, va_zn,
        zaf_base_alt, va_za,
        zpd_opb_idx, 0, 0,
    )
    tbl_descs = b"".join(struct.pack("<HBB", off, dp_idx, stride) for off, dp_idx, stride in [
        (0x0080,  5, 20), (0x0300,  7, 28), (0x0680,  8, 14),
        (0x0840,  9, 28), (0x0BC0, 10, 12), (0x0D40, 11, 24),
        (0x1040, 12, 24), (0x1340, 13, 38), (0x1800, 14, 38),
        (0x1CC0, 15, 16), (0x1EC0, 17, 20),
    ])
    prof_table = prof0 + b"\x00" * 96
    cfg_blob = struct.pack("<BBBBI", drv_kind, 1, alias_idx, num_profiles, 0) + prof_table + tbl_descs
    assert len(cfg_blob) == 196
    append_zero_blob(words, W15_ADDR_CFG, cfg_blob)

    dfe_blob = struct.pack("<6I", W15_ADDR_REC30, W15_ADDR_REC30 + 0x24, W15_ADDR_REC30 + 0xF0, W15_ADDR_REC30 + 0x15C, 0x00ECB40A, 0x01000000)
    append_zero_blob(words, W15_ADDR_DFE_ENTRY30, dfe_blob)

    # Install 18 in-place branch/table hooks
    z1_orig = bytearray(rd(0x003DD868, 0x2C)); z1_new = bytearray(z1_orig)
    z1_new[0x00:0x04] = enc_movw_t3(0, W15_ADDR_ZPD_OPB & 0xFFFF)
    z1_new[0x0A:0x0E] = enc_movt_t1(0, W15_ADDR_ZPD_OPB >> 16)
    z1_new[0x20:0x22] = bytes.fromhex("202a"); z1_new[0x26:0x28] = bytes.fromhex("1f29")
    words.extend(diff_span(0x003DD868, bytes(z1_new)))

    z2_orig = bytearray(rd(0x00A3BC52, 0x26)); z2_new = bytearray(z2_orig)
    z2_new[0x00:0x04] = enc_movw_t3(1, W15_ADDR_ZPD_OPB & 0xFFFF)
    z2_new[0x06:0x0A] = enc_movt_t1(1, W15_ADDR_ZPD_OPB >> 16)
    z2_new[0x1C:0x1E] = bytes.fromhex("202b"); z2_new[0x22:0x24] = bytes.fromhex("1f2a")
    words.extend(diff_span(0x00A3BC52, bytes(z2_new)))

    hook_specs = [
        (0x0098DF72, bytes.fromhex("42685ab1"),         enc_b_w_t4(0x0098DF72, syms["tramp_find_idx"])),
        (0x0098CD86, bytes.fromhex("03460020"),         enc_b_w_t4(0x0098CD86, syms["tramp_vt18"])),
        (0x0098CD9E, bytes.fromhex("03464af67c40"),     enc_b_w_t4(0x0098CD9E, syms["tramp_vt1c"]) + enc_t16(0xBF00)),
        (0x0098CDBE, bytes.fromhex("03464af65c70"),     enc_b_w_t4(0x0098CDBE, syms["tramp_vt20"]) + enc_t16(0xBF00)),
        (0x0098CDE4, bytes.fromhex("03464af68c70"),     enc_b_w_t4(0x0098CDE4, syms["tramp_vt24"]) + enc_t16(0xBF00)),
        (0x0039C468, bytes.fromhex("f0b503af"),         enc_b_w_t4(0x0039C468, syms["tramp_build_rec"])),
        (0x0098D2B6, bytes.fromhex("f0b503af"),         enc_b_w_t4(0x0098D2B6, syms["tramp_otp_hv"])),
        (0x0098D7D4, bytes.fromhex("00f0cdfb"),         enc_bl_t1(0x0098D7D4,  syms["tramp_gpio_find"])),
        (0x0098C806, bytes.fromhex("4df6b040c0f20f10"), enc_b_w_t4(0x0098C806, syms["tramp_write_spi"]) + enc_t16(0xBF00) * 2),
        (0x0098CA4C, bytes.fromhex("10784ef6e002"),     enc_b_w_t4(0x0098CA4C, syms["tramp_is_col_chg"]) + enc_t16(0xBF00)),
        (0x00273A3C, bytes.fromhex("45f22001"),         enc_b_w_t4(0x00273A3C, syms["tramp_cc_route"])),
        (0x002731F8, bytes.fromhex("016845f22002"),     enc_b_w_t4(0x002731F8, syms["tramp_cc_head"]) + enc_t16(0xBF00)),
        (0x002736B8, bytes.fromhex("016845f21f02"),     enc_b_w_t4(0x002736B8, syms["tramp_cc_zaf"]) + enc_t16(0xBF00)),
        (0x00B29AB0, bytes.fromhex("f0b503af"),         enc_b_w_t4(0x00B29AB0, syms["tramp_sel_4k60"])),
        (0x00873FB0, bytes.fromhex("b0b502af"),         enc_b_w_t4(0x00873FB0, syms["tramp_dfe_get"])),
        (0x00874094, bytes.fromhex("80b56f46"),         enc_b_w_t4(0x00874094, syms["tramp_dfe_ptr"])),
    ]
    word_map, word_order = {}, []
    for va, ob, nb in words:
        assert va not in word_map
        word_map[va] = (ob, nb); word_order.append(va)
    for va, exp_old, new_b in hook_specs:
        assert rd(va, len(exp_old)) == exp_old, f"Stock mismatch @ 0x{va:08x}"
        for wva, wob, wnb in diff_span(va, new_b):
            if wva in word_map:
                pob, pnb = word_map[wva]
                word_map[wva] = (pob, bytes(nb_b if nb_b != ob_b else pnb_b for ob_b, pnb_b, nb_b in zip(pob, pnb, wnb)))
            else:
                word_map[wva] = (wob, wnb); word_order.append(wva)
    final_words = [(va, word_map[va][0], word_map[va][1]) for va in word_order]

    guards = [
        (0x0098DF80, rd(0x0098DF80, 16)), (0x0098CD8C, rd(0x0098CD8C, 16)),
        (0x0039C470, rd(0x0039C470, 16)), (0x0098C810, rd(0x0098C810, 16)),
        (0x0098CA58, rd(0x0098CA58, 16)), (0x00273A44, rd(0x00273A44, 16)),
        (0x00273200, rd(0x00273200, 16)), (0x002736C0, rd(0x002736C0, 16)),
        (0x00B29AB8, rd(0x00B29AB8, 16)), (0x00873FB8, rd(0x00873FB8, 16)),
        (0x0087409C, rd(0x0087409C, 16)), (0x00DE99D4, rd(0x00DE99D4, 16)),
        (0x00DEE6B4, rd(0x00DEE6B4, 16)),
        (0x00116FF0, b"\x00" * 16),       (0x00123000, b"\x00" * 16),
    ]
    for ga, gb in guards:
        for va, _, _ in final_words:
            assert not (ga < va + 4 and va < ga + len(gb)), f"Guard 0x{ga:08x} overlaps 0x{va:08x}"

    doc = {
        "design": design,
        "build": "a7c2_201",
        "title": title,
        "kind": "ram_words",
        "artifact": "cpapp-b.bin, strictly volatile RAM-only (0 NVRAM, 0 appFw.so, 0 live ImagerDrvParam mutation)",
        "generated_by": "wave19_cp_oracle/fix_gate2d/build_gate2d_fixed.py",
        "w15_ff60p_register": f"0x{W15_ADDR_REG:08x}",
        "default_off": default_off,
        "rx_cave": f"0x{DRV_RX_BASE:08x}..0x{DRV_RX_BASE+len(drv_padded):08x} ({len(drv_padded)} B)",
        "rw_ram": f"0x{W15_ADDR_REG:08x}..0x{delta_cursor:08x}",
        "meta": extra_meta,
        "sites": [{"ram_address": f"0x{va:x}", "old": ob.hex(), "new": nb.hex()} for va, ob, nb in final_words],
        "guards": [{"ram_address": f"0x{ga:x}", "len": len(gb), "bytes": gb.hex()} for ga, gb in guards],
    }
    json_path = FIX_DIR / f"{design}.json"
    json_path.write_text(json.dumps(doc, indent=1) + "\n", encoding="utf8")

    hx = lambda b: ", ".join(f"0x{x:02x}" for x in b)
    hdr_lines = [
        f"/* Generated by wave19_cp_oracle/fix_gate2d/build_gate2d_fixed.py: {design}. Strictly volatile RAM-only. */",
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
    hdr_path = FIX_DIR / f"expected_words_{design}.h"
    hdr_path.write_text("\n".join(hdr_lines) + "\n", encoding="utf8")
    print(f"  [BUILT] {design}: {len(final_words)} RAM words, delta L={len(dl_l)}B R={len(dl_r)}B ZN={len(zaf_delta_norm)}B ZA={len(zaf_delta_alt)}B -> 0x{delta_cursor:08x}")

    if build_l16_l17_so:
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
                raise RuntimeError(f"L{lv} .so build failed for {design}:\n{r.stdout}\n{r.stderr}")
            raw_so = out_so.read_bytes()
            sha = hashlib.sha256(raw_so).hexdigest()
            assert len(raw_so) <= 65520, f"{out_so.name} exceeded 65,520 B: {len(raw_so)} B!"
            print(f"    [L{lv} SO] {out_so.name}: {len(raw_so):5d} B (free {65520 - len(raw_so):5d} B) SHA256={sha}")
    return json_path


def main():
    print("=== Gate 2D-Fixed Clean-Room Builder ===")
    self_verify_zaf_synthesizer()
    print("[ZAF SELF-TEST] 0/156 mismatches on BOTH 0x5002->0x5004 NORM & ALT!")
    drv_padded, syms = compile_thumb_driver()
    print(f"[THUMB DRV] 0x{DRV_RX_BASE:08x}..0x{DRV_RX_BASE+len(drv_padded):08x} ({len(drv_padded)} B / {DRV_RX_LIMIT-DRV_RX_BASE} B)")

    h_act, v_m, v_ob, zaf_h, crop_x, crop_y = 1962, 6, 14, 81, 8, 186
    act_w = 3488
    h_mid = h_act + 2 * v_m  # 1974
    cc_l, vtot_l = synth_dual_core_3488_fixed(False, h_act=h_act, zaf_h=zaf_h, crop_y=crop_y, lrc_w=3440, lrc_h=1934, l_out=1728, r15c=1736)
    cc_r, vtot_r = synth_dual_core_3488_fixed(True,  h_act=h_act, zaf_h=zaf_h, crop_y=crop_y, lrc_w=3440, lrc_h=1934, l_out=1728, r15c=1736)
    assert vtot_l == vtot_r == 2125

    zaf_81_n = make_delta_stream(get_words(0x00D6D5C0, 156), synth_zaf_3516_exact(0x00D6D5C0, 97, 81, 8, vtot_l, is_alt=False, force_video_flags=True))
    zaf_81_a = make_delta_stream(get_words(0x00D6D830, 156), synth_zaf_3516_exact(0x00D6D830, 97, 81, 8, vtot_l, is_alt=True,  force_video_flags=True))

    spi_fixed = make_fixed_spi_col2_vroi(act_a=h_mid, crop_y=crop_y, v_m=v_m, y_start_blk=8, y_size_blk=41, zaf_2r=0x33)
    bundle_fixed = make_fixed_row_bundle(act_w, h_act, v_m, v_ob, zaf_h, crop_x, crop_y, 8, 0x33, ntsc_idx=5)

    # 1. Primary Flagship: ff60p_2d_fixed_c2_v1 (3488x1962 -> 3440x1934, default-OFF 0x46460000 at USB exit!)
    emit_design(
        drv_padded, syms,
        design="ff60p_2d_fixed_c2_v1",
        title="Gate 2D-Fixed (Primary, Default-OFF): Dual-Core FF 16:9 3488x1962->3440x1934 (r0005=0x05 true V-ROI, v_ob=14/v_m=6 exact A->B, synthesized 81r 0x5002 ZAF vtot=2125, +6.99px R margin, default 0x46460000 OFF)",
        alias_idx=5,
        spi_col=spi_fixed,
        row_bundle=bundle_fixed,
        cc_l=cc_l, cc_r=cc_r,
        zaf_base_norm=0x00D6D5C0, zaf_delta_norm=zaf_81_n,
        zaf_base_alt=0x00D6D830,  zaf_delta_alt=zaf_81_a,
        zpd_opb_idx=4,
        extra_meta={
            "sensor": "3488x1962", "lrc_out": "3440x1934", "vtot": vtot_l, "t_ro_ms": 10.50,
            "target_fps": 59.94, "zero_lrc_upscale": True, "default_reg": "0x46460000 (OFF)",
            "enable_via": "Cinema Lab -> FF 60p -> 16:9 (writes 0x00000000 to 0x00117000)",
        },
        default_off=True, drv_kind=4, num_profiles=1, build_l16_l17_so=True,
    )

    # 2. A/B Variant: ff60p_2d_fixed_4336_c2_v1 (3488x1962 -> stock 4336x2438 EIS overscan, default-OFF!)
    cc43_l, vtot43_l = synth_dual_core_3488_fixed(False, h_act=h_act, zaf_h=zaf_h, crop_y=crop_y, lrc_w=4336, lrc_h=2438, l_out=2176, r15c=1736)
    cc43_r, vtot43_r = synth_dual_core_3488_fixed(True,  h_act=h_act, zaf_h=zaf_h, crop_y=crop_y, lrc_w=4336, lrc_h=2438, l_out=2176, r15c=1736)
    assert vtot43_l == vtot43_r == 2125
    emit_design(
        drv_padded, syms,
        design="ff60p_2d_fixed_4336_c2_v1",
        title="Gate 2D-Fixed-4336 (A/B, Default-OFF): Dual-Core FF 16:9 3488x1962->4336x2438 (r0005=0x05 true V-ROI, v_ob=14/v_m=6 exact A->B, synthesized 81r 0x5002 ZAF vtot=2125, +6.85px R margin, default 0x46460000 OFF)",
        alias_idx=5,
        spi_col=spi_fixed,
        row_bundle=bundle_fixed,
        cc_l=cc43_l, cc_r=cc43_r,
        zaf_base_norm=0x00D6D5C0, zaf_delta_norm=zaf_81_n,
        zaf_base_alt=0x00D6D830,  zaf_delta_alt=zaf_81_a,
        zpd_opb_idx=4,
        extra_meta={
            "sensor": "3488x1962", "lrc_out": "4336x2438", "vtot": vtot43_l, "t_ro_ms": 10.50,
            "target_fps": 59.94, "zero_lrc_upscale": False, "default_reg": "0x46460000 (OFF)",
            "enable_via": "Cinema Lab -> FF 60p -> 16:9 (writes 0x00000000 to 0x00117000)",
        },
        default_off=True, drv_kind=4, num_profiles=1, build_l16_l17_so=True,
    )


if __name__ == "__main__":
    main()
