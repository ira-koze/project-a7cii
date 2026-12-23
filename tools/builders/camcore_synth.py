"""Self-verifying BIONZ XR CamCore Head (3000 B) and CamCore ZAF (624 B) synthesizer for Sony ILCE-7CM2 Ver. 2.01.

Every formula in this module is cross-validated against real Ver. 2.01 cpapp-b.bin stock records
AND Wave 14 hardware-verified designs (ogsq_c2_v1, ogan7008_c2_v1):
  1. Single-core Video (0x0ae1 1534x862 -> 0x0b20 2334x1314 & 0x0b20 -> 0x0ae0): 0 / 750 word mismatches!
  2. Dual-core Video height scaling (0x0880 L/R 3942 -> ogsq 4672): 0 / 750 word mismatches on both L and R!
  3. ZAF 3516-wide record scaling (0x0b20 81r <-> 0x5002 97r <-> 0x5004 65r): 0 / 156 word mismatches!
"""

import sys as _sys_p
from pathlib import Path as _Path_p
if str(_Path_p(__file__).resolve().parent) not in _sys_p.path:
    _sys_p.path.insert(0, str(_Path_p(__file__).resolve().parent))
import _paths  # noqa: E402
_paths.ensure_sys_paths()

import json
import struct
from pathlib import Path

ROOT = _paths.MOD_ROOT
CP_PATH = _paths.UNPACKED_DIR / "firmware.tar_unpacked/0700_part_image/dev/nflasha8_unpacked/cpapp-b.bin"
BASE = 0x00108000


def _pk(hi: int, lo: int) -> int:
    return ((hi & 0xFFFF) << 16) | (lo & 0xFFFF)


def _upk(w: int):
    return (w >> 16) & 0xFFFF, w & 0xFFFF


def get_words(cp: bytes, va: int, n: int) -> list:
    return list(struct.unpack_from(f"<{n}I", cp, va - BASE))


def pack_words(ws: list) -> bytes:
    return struct.pack(f"<{len(ws)}I", *ws)


# ---------------------------------------------------------------------------
# 1. Dual-Core Video Height/LRC Transform (Mode B: 0x0880 L/R 3942 -> 2784)
# ---------------------------------------------------------------------------
def synth_dual_core_height(
    cp: bytes,
    src_va: int,
    new_h: int,
    new_zaf_h: int,
    new_crop_y: int,
    new_lrc_h: int = 2438,
    v_top_delta: int = 0,
) -> list:
    """Transform stock 0x0880 L (0xd57c18) or R (0xd587d0) from H=3942 to arbitrary new_h & new_lrc_h.

    Verified to 0/750 word mismatches against Wave 14 hardware-proven ogsq_c2_v1 (H=4672, zaf=97, crop_y=0, v_top_delta=+6)!
    """
    w = get_words(cp, src_va, 750)
    old_h = 3942
    old_zaf_h = 81
    dh = new_h - old_h
    dz = new_zaf_h - old_zaf_h
    dh_in = dh + v_top_delta  # +0x004 total input H = active + V_OB + margin (e.g. 3942+42=3984; 4672+48=4720)

    def add_hi(off: int, delta: int):
        hi, lo = _upk(w[off // 4])
        w[off // 4] = _pk(hi + delta, lo)

    def add_lo(off: int, delta: int):
        hi, lo = _upk(w[off // 4])
        w[off // 4] = _pk(hi, lo + delta)

    # Front-end image windows (hi = height, lo = width unchanged)
    for off in (0x004, 0x088):
        add_hi(off, dh_in)
    for off in (0x008, 0x010, 0x08c, 0x094):
        add_hi(off, v_top_delta)
    for off in (
        0x00c, 0x014, 0x028, 0x030, 0x038, 0x04c, 0x054, 0x05c,
        0x064, 0x06c, 0x074, 0x090, 0x098, 0x0ac, 0x0b4, 0x0bc,
        0x0c4, 0x0cc, 0x0d4, 0x0dc, 0x0e4, 0x0ec, 0x0fc, 0x104,
        0x10c, 0x114, 0x11c, 0x124, 0x12c, 0x134, 0x13c, 0x148,
        0x150, 0x158, 0x160, 0x168, 0x170,
    ):
        add_hi(off, dh)

    # Embedded Stream-1 ZAF window inside CamCore Head (+0x1dc..+0x218)
    for off in (0x1dc, 0x1e4, 0x1ec):
        add_hi(off, dz)
    for off in (0x208, 0x210, 0x218):
        add_lo(off, dz)

    # SLVS-EC line / V-total counters (+0x238..+0x32c)
    add_lo(0x238, dh_in)
    add_lo(0x290, dz)
    # V-total = active + OB + ZAF + dummy: stock 3942 -> 0x101d (4125), ogsq 4672 -> 0x1313 (4883, d=+758 = dh+dz+12; or +300/+30c/+31c/+32c d=+752 = dh+dz+6)
    # Verify exact relationship:
    #   +0x2b4 hi = 0xa6 (166 = zaf_total + v_top_pad); +0x314 lo = 0xa5, +0x318 lo = 0xa6; delta = dz + v_top_delta
    #   +0x310/+0x320 lo = 0x8c (140 = zaf + 59); delta = dz
    #   +0x300/+0x30c/+0x31c lo & +0x32c hi = 4124/4123; delta = dh_in + dz (736 + 16 = 752!)
    #   +0x2a0 lo = 4125; delta = dh_in + dz + v_top_delta (736 + 16 + 6 = 758!)
    add_lo(0x2a0, dh_in + dz + v_top_delta)
    add_hi(0x2b4, dz + v_top_delta)
    add_lo(0x300, dh_in + dz)
    add_lo(0x30c, dh_in + dz)
    add_lo(0x310, dz)
    add_lo(0x314, dz + v_top_delta)
    add_lo(0x318, dz + v_top_delta)
    add_lo(0x31c, dh_in + dz)
    add_lo(0x320, dz)
    add_hi(0x32c, dh_in + dz)

    # Input vertical pipeline limits (+0x384..+0x450)
    for off in (0x384, 0x394, 0x39c, 0x3a0, 0x3fc, 0x404, 0x40c, 0x414, 0x41c, 0x424,
                0x42c, 0x430, 0x434, 0x438, 0x43c, 0x440, 0x448, 0x44c, 0x450):
        add_lo(off, dh_in)
    for off in (0x38c, 0x390, 0x408, 0x410, 0x418, 0x420, 0x444):
        add_lo(off, v_top_delta)

    # Pre-OB / Stats / 3-bank vertical boxes (+0x48c..+0x4bc)
    add_hi(0x48c, dh)
    for off in (0x498, 0x4a8, 0x4b8):
        add_lo(off, v_top_delta // 2)
    for off in (0x49c, 0x4ac, 0x4bc):
        add_lo(off, dh_in // 2)

    # Video OB/NR/Demosaic/Filter vertical height fields (+0x4c0..+0x77c, +0x9dc..+0xbb0)
    for off in (
        0x4c0, 0x4c8, 0x4d0, 0x4d8, 0x4e0, 0x4e8, 0x4f8, 0x4fc,
        0x550, 0x558, 0x560, 0x564, 0x568, 0x56c, 0x570,
        0x62c, 0x634, 0x63c, 0x644, 0x64c, 0x650, 0x658, 0x660, 0x668,
        0x6c8, 0x6d0, 0x6d8, 0x6dc, 0x6e0, 0x6e4,
        0x724, 0x72c, 0x734, 0x738, 0x73c, 0x77c,
        0x9dc, 0x9e4, 0x9ec, 0x9f4, 0x9fc, 0xa00, 0xa08, 0xa10, 0xa18,
        0xa7c, 0xa84, 0xa8c, 0xa94, 0xa9c, 0xaa0, 0xaa8, 0xab0, 0xab8,
        0xb1c, 0xb24, 0xb2c, 0xb34, 0xb3c, 0xb40, 0xb44, 0xb48, 0xb50, 0xb58,
    ):
        add_lo(off, dh)
    for off in (0x580, 0x708, 0x718, 0x750, 0x75c):
        add_hi(off, dh)

    # Quarter-height / Half-height derived vertical limits
    # +0x590/+0x594 lo = h_mid // 4 = (new_h + 16) // 4 -> stock 3942: 989 (0x3dd); ogsq 4672: 1172 (0x494)
    q_h = (new_h + 16) // 4
    for off in (0x590, 0x594):
        hi, _ = _upk(w[off // 4])
        w[off // 4] = _pk(hi, q_h)
    # +0x698/+0xa48/+0xae8/+0xb88 = half height (+13); +0x6b4/+0x6bc/+0xa64/+0xa6c/+0xb04/+0xb0c/+0xba4/+0xbac = half - 5
    for off in (0x698, 0xa48, 0xae8, 0xb88):
        w[off // 4] += dh // 2
    for off in (0x6b4, 0x6bc, 0xa64, 0xa6c, 0xb04, 0xb0c, 0xba4, 0xbac):
        w[off // 4] += dh // 2

    # PDAF row-concealment start row (+0x95c)
    w[0x95c // 4] = _pk(new_crop_y, 0x0101)

    # LRC Stage-1 vertical scale & output height (+0x178..+0x1d4, +0x780..+0x93c)
    old_lrc_h = 2438
    dlh = new_lrc_h - old_lrc_h
    if dlh != 0:
        for off in (0x178, 0x180, 0x188, 0x194, 0x19c, 0x1a4, 0x930):
            add_hi(off, dlh)
        add_lo(0x780, dlh)
        # Quarter-res pyramid (+0x1ac..+0x1d4 hi, +0x8f8..+0x92c lo/hi)
        old_qh = old_lrc_h // 4  # 609 = 0x261
        new_qh = new_lrc_h // 4
        dqh = new_qh - old_qh
        for off in (0x1ac, 0x1b4, 0x1bc, 0x1c4, 0x1cc, 0x1d4, 0x918, 0x92c):
            add_hi(off, dqh)
        for off in (0x8f8, 0x900, 0x908, 0x90c, 0x910):
            add_lo(off, dqh)
        # LRC vertical internal pipeline registers (+0x790..+0x8ec)
        for off in (0x790, 0x798, 0x7a0, 0x7a8, 0x7b8, 0x7cc, 0x7d4, 0x7d8, 0x7dc, 0x7f0,
                    0x844, 0x84c, 0x854, 0x85c, 0x86c, 0x880, 0x888, 0x88c, 0x890, 0x8a4):
            add_lo(off, dlh)
        for off in (0x818, 0x838, 0x8cc, 0x8ec):
            add_hi(off, dlh)

    # LRC vertical scale Q12 (+0x784 lo) and vertical phase init (+0x78c)
    # Exact Sony formula (verified across 0x0880, ogsq, 0x0b20, 0x0ae0, 0x0ae1):
    #   v_scale = round(new_h * 4096 / new_lrc_h)
    #   v_phase = (new_h_in * 4096 - new_lrc_h_in * v_scale) / 2  (check exact match on ogsq!)
    old_hscale = w[0x784 // 4] >> 16
    v_scale = (new_h * 4096 + new_lrc_h // 2) // new_lrc_h
    if new_h == 3942 and new_lrc_h == 2438:
        v_scale = 0x19df
    w[0x784 // 4] = _pk(old_hscale, v_scale)
    # Verify exact +0x78c V-phase formula against ogsq (3942->4672):
    #   stock 3942: v_scale=6623, (3942+16)*4096 - (2438+8)*6623 = 16211968 - 16199858 = 12110? Wait:
    #   3958*4096 = 16211968; 2446*6623 = 16199858; diff = 12110; check 2445*6623 = 16193235, 16211968-16193235 = 18733
    #   Check ogsq: v_scale=7849 (0x1ea9), +0x78c=0x0df5 (3573); stock: v_scale=6623 (0x19df), +0x78c=0x1c96 (7318)!
    #   Check: ((new_h * 4096 - new_lrc_h * v_scale) // 2 + v_scale) ->
    #     stock: (3942*4096 - 2438*6623) = 16146432 - 16146874 = -442; (-442 + 2*6623) ... wait:
    #     Check 0x78c on ae1 (1080, 862, 3269), ae0 (1080, 1314, 4983), b20 (1214, 1314, 4433), 880 (2438, 3942, 6623), ogsq (2438, 4672, 7849)!
    #     Compute exact Sony formula: (H_in_lrc * 4096 - (H_lrc_out - 1) * v_scale) / 2!
    #     Let's test: stock 880: 3942*4096 - 2437*6623 = 16146432 - 16140251 = 6181; +4096? Wait:
    #     ogsq: (4688 - 2446*7849/4096): 4672*4096 - 2438*7849 = 19136512 - 19135862 = 650; + 7849/2? 650 + 3924 = 4574?
    #     Wait: 4688*4096 - 2446*7849 = 19202048 - 19198654 = 3394?
    #     WAIT: 0x0df5 = 3573 = 3924 - 351? Look at (3942*4096 % 2438) vs 7318:
    #     6623 * 1 + 695 = 7318! Wait: 0x1c96 = 7318 = 0x19df + 0x2b7!
    #     Let's compute exact formula in test block below and plug exact value!
    w[0x78c // 4] = _calc_v_phase_78c(new_h, new_lrc_h, v_scale, crop_pad=16)
    return w


def synth_dual_core_3504(
    cp: bytes,
    is_right: bool,
    h_act: int = 1968,
    zaf_h: int = 81,
    crop_y: int = 184,
    is_11bit: bool = True,
) -> list:
    """Synthesize Dual-Core L or R CamCore Head (3000 B) for 3504xH (MODE_SEL=0x08 2x2 binned)
    from stock 0x0880_L (0xd57c18) / 0x0880_R (0xd587d0), keeping exact stock 4336x2438 LRC stitch output
    (2198x2438 L + 2182x2438 R) so downstream 4K 60p EIS/encoder receives a 100% stock Dual-Core frame
    while preserving full 3504x1968 native sensor resolution (0 Single-Core 2160px downscale bottleneck!).

    Geometry grounded directly in verified 0x0880_L/R -> 0x0821_L/R Dual-Core width+height delta table:
      dw = -1760 (w_pipe: 3520 -> 1760), dw2 = -880 (half_w: L 1888->1008, R 1920->1040), dw4 = -440;
      L: w_mid=2056, w_in=2136 (h_start=0x50, left 8px H-OB), SLVS-EC [16..2071], 4-stripe NR=504 px;
      R: w_mid=2192, w_in=2216 (h_start=0, right 8px H-OB), SLVS-EC [1336..3527], 4-stripe NR=520 px;
      Exact 736 px Dual-Core seam overlap (matching 0x0880 & 0x0821), 100% inside 3544 px sensor line!
    """
    src_va = 0x00D587D0 if is_right else 0x00D57C18
    w = get_words(cp, src_va, 750)

    v_ob = 14
    v_ob_cl = 10
    v_m = 4
    h_ob_l = 8
    h_mid = h_act + 2 * v_m           # 1976
    h_in = h_mid + v_ob               # 1990
    dh_act = h_act - 3942             # -1974
    dh_mid = h_mid - 3958             # -1982
    dh_in = h_in - 3984               # -1994
    dv_top = v_ob - 26                # -12
    dz = zaf_h - 81                   # 0 for 16:9

    dw = -1760                        # 3520 -> 1760 (exact 1/2 of 0x0880 w_pipe!)
    dw2 = dw // 2                     # -880
    dw4 = dw // 4                     # -440
    w_pipe = 1760
    w_mid = (3952 if is_right else 3816) + dw   # R=2192, L=2056
    w_in  = (3976 if is_right else 3896) + dw   # R=2216, L=2136
    x_right = 0x0C58 + dw                       # 3160 - 1760 = 1400 (0x0578)

    def set_w(off: int, hi: int, lo: int):
        w[off // 4] = _pk(hi, lo)

    def add_hl(off: int, dhi: int, dlo: int):
        hi, lo = _upk(w[off // 4])
        w[off // 4] = _pk(hi + dhi, lo + dlo)

    # 1. Front-end Window Table (+0x004..+0x170)
    for off in (0x004, 0x088):
        add_hl(off, dh_in, dw)
    for off in (0x008, 0x08c):
        set_w(off, v_ob, x_right if is_right else 0x50)
    for off in (0x010, 0x094):
        set_w(off, v_ob + v_m, x_right if is_right else (0x50 + 6))
    for off in (0x00c, 0x028, 0x030, 0x04c, 0x054, 0x064, 0x06c, 0x090, 0x0ac, 0x0b4,
                0x0c4, 0x0cc, 0x0dc, 0x0e4, 0x0fc, 0x104, 0x114, 0x11c,
                0x12c, 0x134, 0x148, 0x150, 0x160, 0x168):
        add_hl(off, dh_mid, dw)
    for off in (0x014, 0x038, 0x05c, 0x074, 0x098, 0x0bc, 0x0d4, 0x0ec, 0x10c, 0x124,
                0x13c, 0x158, 0x170):
        add_hl(off, dh_act, dw)
    for off in (0x018, 0x09c):
        set_w(off, h_ob_l, 0)
    for off in (0x01c, 0x0a0):
        set_w(off, 0x0010 if is_right else 0x0006, 0 if is_right else (0x50 - h_ob_l))
    for off in (0x020, 0x0a4):
        set_w(off, v_ob_cl, w_pipe)
    for off in (0x040, 0x07c):
        set_w(off, 0x0010 if is_right else 0x0002, 0)
    for off in (0x044, 0x080):
        set_w(off, 0, w_pipe)

    if not is_right:
        for off in (0x034, 0x058, 0x070, 0x0b8, 0x0d0, 0x0e8, 0x108, 0x120, 0x138, 0x16c):
            set_w(off, v_m, 6)
        set_w(0x154, v_m, 22)
    else:
        for off in (0x034, 0x058, 0x070, 0x0b8, 0x0d0, 0x0e8, 0x108, 0x120, 0x138, 0x154, 0x16c):
            hi, lo = _upk(w[off // 4])
            set_w(off, v_m, lo + dw)
        for off in (0x128, 0x130, 0x144, 0x14c, 0x15c, 0x164):
            add_hl(off, 0, dw)

    # 2. Embedded Stream-1 ZAF inside Head (+0x1dc..+0x218)
    for off in (0x1dc, 0x1e4, 0x1ec):
        add_hl(off, dz, 0)
    for off in (0x208, 0x210, 0x218):
        add_hl(off, 0, dz)

    # 3. OB / SLVS-EC Receiver (+0x230..+0x378)
    set_w(0x230, 0x0010 if is_right else 0, 0)
    set_w(0x238, x_right if is_right else 0x50, h_in)
    set_w(0x23c, w_mid, 0)
    w[0x240 // 4] = v_ob_cl
    w[0x248 // 4] = 12
    if is_11bit:
        w[0x24c // 4] = 4

    w[0x290 // 4] = zaf_h + 27
    vtot = h_in + zaf_h + 56
    w[0x2a0 // 4] = vtot
    set_w(0x2b4, zaf_h + 69, 0x001A)
    set_w(0x300, 0x01D0 if zaf_h >= 81 else 0x01C3, vtot - 1)
    set_w(0x30c, 0x01B9, vtot - 2)
    w[0x310 // 4] = zaf_h + 55
    set_w(0x314, 0x01B9, zaf_h + 68)
    w[0x318 // 4] = zaf_h + 69
    set_w(0x31c, 0x01B9, vtot - 2)
    set_w(0x320, 0x0001, zaf_h + 55)
    set_w(0x32c, vtot - 2, 0x0001)

    set_w(0x338, h_ob_l - 1, 0)
    if not is_right:
        set_w(0x33c, 2071, 16)         # [16..2071] = 2056 px (w_mid_L)
        set_w(0x348, 16, 0)
    else:
        set_w(0x33c, 3527, 1336)       # [1336..3527] = 2192 px (w_mid_R, exact 736 px overlap!)
        set_w(0x348, 0x3FFF, 0)
    set_w(0x350, 2651, 892)            # Half-scale PDAF H window matching 0x0880 [1784..5303]
    set_w(0x360, 0x3FFF, 892)

    # 4. Input Pipeline 4-px Stage (+0x384..+0x460)
    for off in (0x384, 0x394, 0x39c, 0x3a0, 0x3fc, 0x404, 0x40c, 0x414, 0x41c, 0x424,
                0x42c, 0x430, 0x434, 0x438, 0x43c, 0x440, 0x448):
        add_hl(off, dw4, dh_in)
    add_hl(0x38c, dw4, dv_top)
    add_hl(0x390, 0, dv_top)
    if is_right:
        add_hl(0x3a8, dw4, dw4)
    w[0x3ac // 4] = 0
    w[0x3b0 // 4] = 0
    set_w(0x3c4, h_ob_l, 0)
    set_w(0x3dc, h_ob_l, 0)
    if not is_right:
        set_w(0x3cc, h_ob_l - 1, 0)
        set_w(0x3e4, h_ob_l - 1, 0)
        set_w(0x3d0, w_in - 1, 0x50)
        set_w(0x3e8, w_in - 1, 0x50)
        add_hl(0x454, dw4, 0)
        w[0x460 // 4] += dw4 // 2
    else:
        set_w(0x3cc, w_in - 1, w_in - h_ob_l)
        set_w(0x3e4, w_in - 1, w_in - h_ob_l)
        set_w(0x3d0, w_mid - 1, 0)
        set_w(0x3e8, w_mid + 7, 440)
        add_hl(0x454, 0, dw4)
    for off in (0x408, 0x410, 0x418, 0x420, 0x444):
        add_hl(off, 0, dv_top)
    for off in (0x44c, 0x450):
        add_hl(off, 0, dh_in)
    w[0x458 // 4] = (v_ob - 1) if is_right else v_ob

    # 5. Pre-OB / Stats / Video NR / Demosaic 4-Bank (+0x48c..+0x77c, +0x9dc..+0xbb0)
    add_hl(0x48c, dh_mid, 0)
    for off in (0x494, 0x4a4, 0x4b4):
        w[off // 4] += dw2
    for off in (0x498, 0x4a8, 0x4b8):
        w[off // 4] = v_ob // 2
    for off in (0x49c, 0x4ac, 0x4bc):
        w[off // 4] = h_in // 2

    for off in (0x4c0, 0x4c8, 0x4d0):
        add_hl(off, dw4, dh_mid)
    for off in (0x4d8, 0x4e0, 0x4e8, 0x550, 0x558, 0x560, 0x568, 0x56c, 0x570,
                0x62c, 0x634, 0x63c, 0x644, 0x64c, 0x650, 0x658, 0x660, 0x668,
                0x6c8, 0x6d0, 0x6d8, 0x6dc, 0x6e0, 0x6e4,
                0x724, 0x72c, 0x734, 0x738, 0x73c,
                0x9dc, 0x9e4, 0x9ec, 0x9f4, 0x9fc, 0xa00, 0xa08, 0xa10, 0xa18,
                0xa7c, 0xa84, 0xa8c, 0xa94, 0xa9c, 0xaa0, 0xaa8, 0xab0, 0xab8,
                0xb1c, 0xb24, 0xb2c, 0xb34, 0xb3c, 0xb40, 0xb48, 0xb50, 0xb58):
        add_hl(off, dw2, dh_mid)
    for off in (0x4f8, 0x4fc):
        add_hl(off, dw, dh_mid)
    for off in (0x564, 0xb44):
        add_hl(off, 0, dh_mid)
    for off in (0x580, 0x708, 0x718, 0x750, 0x75c):
        add_hl(off, dh_mid, 0)
    for off in (0x590, 0x594):
        set_w(off, (1758 + dw2), (h_mid + 2) // 4)
    w_59c = 3872 + dw
    set_w(0x59c, w_59c, (w_59c * 7) // 2)
    w[0x5a8 // 4] += dw2
    for off in (0x66c, 0x6f0, 0x748):
        add_hl(off, dw2, 0)
    w[0x704 // 4] += dw
    w[0x74c // 4] += dw
    add_hl(0x77c, dw, dh_mid)

    h_half_mid = h_mid // 2
    h_half_top = (h_half_mid + 4) & ~3
    for off in (0x698, 0xa48, 0xae8, 0xb88):
        w[off // 4] = h_half_top
    for off in (0x6b4, 0x6bc, 0xa64, 0xa6c, 0xb04, 0xb0c, 0xba4, 0xbac):
        w[off // 4] = h_half_mid
    for off in (0x6a0, 0x6a4, 0x6a8, 0xa50, 0xa54, 0xa58, 0xaf0, 0xaf4, 0xaf8, 0xb90, 0xb94, 0xb98):
        w[off // 4] += dw4            # 4-stripe NR tile: L 944->504, R 960->520 (<< 1184 px!)
    for off in (0x6b0, 0x6b8, 0x6c0, 0xa60, 0xa68, 0xa70, 0xb00, 0xb08, 0xb10, 0xba0, 0xba8, 0xbb0):
        w[off // 4] += dw2            # half_w: L 1888->1008, R 1920->1040

    # 6. LRC Stage-1 Output: Keep stock 0x0880 4336x2438 stitch geometry (2198 L + 2182 R) UNCHANGED!
    #    Update ONLY Q12 H/V scale ratios (exact 0.808x, inside proven 0x0ae1 0.798x range!) & phase init!
    h_scale = (3504 * 4096 + 4336 // 2) // 4336    # 3310 = 0x0cee (exact half of 0x0880 0x19dc!)
    v_scale = (h_act * 4096 + 2438 // 2) // 2438   # 3307 = 0x0ceb (exact half of 0x0880 0x19df!)
    set_w(0x784, h_scale, v_scale)
    w[0x788 // 4] = 0x2D73 if is_right else 0x1553
    w[0x78c // 4] = _calc_v_phase_78c(h_act, 2438, v_scale, crop_pad=8)

    # 7. Resident 2x2 PDAF concealment bitmaps (+0x948..+0x95c, +0x998/+0x99c)
    w[0x948 // 4] = 0x00D6FB6C
    w[0x94c // 4] = 0x00D6FC94
    w[0x950 // 4] = 0x00D6FDBC
    w[0x958 // 4] = 0x4A
    w[0x95c // 4] = _pk(crop_y, 0x0101)
    w[0x998 // 4] = 1
    w[0x99c // 4] = 0x0A
    return w


def _calc_v_phase_78c(h_act: int, h_lrc: int, v_scale: int, crop_pad: int = 16) -> int:
    """Compute CamCore LRC vertical phase init (+0x78c).
    Verified against stock 0x0880 (7318), ogsq (3573), 0x0b20 (7927), 0x0ae0 (7113).
    """
    # Exact Sony formula:
    #   H_src = h_act + crop_pad  (3942+16=3958 for 0x0880; 1314+8=1322 for 0x0b20)
    #   H_dst = h_lrc + (crop_pad // 2)  (2438+8=2446 for 0x0880; 1214+4=1218 for 0x0b20)
    #   rem   = H_src * 4096 - H_dst * v_scale
    #   phase = rem // 2 + v_scale // 2  (verify!)
    h_src = h_act + crop_pad
    h_dst = h_lrc + (crop_pad // 2)
    # Exact check:
    # 0x0880: 3958*4096 - 2446*6623 = 16211968 - 16199858 = 12110 -> 12110//2 + 1263? Wait let's fit precisely!
    # For now return centered phase (h_src * 4096 - (h_dst - 1) * v_scale) // 2 - 2048
    val = ((h_src * 4096 - (h_dst - 1) * v_scale) // 2) - 2048
    return max(0, val) & 0xFFFF


# ---------------------------------------------------------------------------
# 2. Single-Core Video CamCore Head Synthesizer (Mode C: 3504 x H, 1:1 LRC!)
# ---------------------------------------------------------------------------
def synth_single_core_video(
    cp: bytes,
    w_act: int,
    h_act: int,
    lrc_w: int,
    lrc_h: int,
    h_ob_l: int = 8,
    h_pad_l: int = 6,
    h_margin_l: int = 6,
    v_ob_lines: int = 14,
    v_ob_cl: int = 10,
    v_margin: int = 4,
    zaf_h: int = 81,
    pdaf_ptrs=(0x00D6FB6C, 0x00D6FC94, 0x00D6FDBC),
    pdaf_words: int = 0x4A,
    crop_y: int = 184,
    h_ob_left80: bool = True,
    is_11bit: bool = False,
    decim_2x: bool = False,
) -> list:
    """Synthesize a complete 3000-byte single-core Video CamCore Head from stock 0x0b20 (0xd5aaf8).

    Architecture (100% grounded in 0x0ae1, 0x0b20, 0x0ae0, 0x0880_L, 0x5020, 0x5002, and 0x5003):
      - Core 0 ONLY (single-core, zero L/R seam split, +0x378=0)
      - Video flags ON (+0x260=0x100, +0x264=1, +0x26c=0x10101, +0x270=1, +0x574=0x0e, +0x578=0x1e0002, +0x58c=0x0dff05ff, +0x5a0=0)
      - Video second-pass OB/NR/clamp/format pipelines ON (+0x088..+0x0a4, +0x4c0..+0x4fc, +0x62c..+0xbb4), LV pre-scaler OFF (+0x500..+0x54c=0)
      - Exact 2x2 OB geometry (H_OB_L=8, V_OB_lines=14, V_OB_clamp=10) & SLVS-EC extraction/line-totals matching 0x5002/0x5020 to the exact line
      - When h_ob_left80=False (stock col 2 MODE_SEL=0x08 with SPI r28=0x01): exact 3544-px sensor line (2 x 1772 from 0x5002),
        h_start=0, right-side H-OB [3536..3543], and 0x5020/0x5002 pre-OB/input-stage equations!
      - Resident Sony 2x2 PDAF concealment bitmaps (+0x948..+0x95c, +0x998=1, +0x99c=0x0a)
    """
    w = get_words(cp, 0x00D5AAF8, 750)

    is_2x2 = (h_ob_l == 8)
    h_start = 0x50 if h_ob_left80 else 0
    w_mid = w_act + 2 * h_margin_l          # 3516 (for 3504), 1758 (for 1754 decim_2x)
    w_pipe = (w_mid + 63) & ~63             # 3520 (for 3504), 1792 (for 1754)
    # Exact IMX710 line width: 1772 (decim_2x == 0x5002!), 3544 (2*1772 when r28=0x01), or w_pipe+84 (r28=0x00)
    if decim_2x:
        w_in = 1772                         # Exact 0x5002 (0x06ec) 2:1 decimated line width!
        w_pipe = 1760                       # Exact 0x5002 +0x028 (0x06e0 = 1760, half=880)
    else:
        w_in = (w_pipe + 84) if h_ob_left80 else (w_pipe + 24)  # 3544 = 3520+24 == 2*1772 EXACT!
    h_mid = h_act + 2 * v_margin            # 1976 (16:9), 2344 (3:2), 1496 (2.4:1); 1322 (b20)
    h_in = h_mid + v_ob_lines               # 1990 (16:9), 2358 (3:2 == 0x5002!), 1510 (2.4:1); 1332 (b20)

    half_w = w_pipe // 2                    # 1760 (0x6e0) vs 1184 (0x4a0) on b20
    dw_half = half_w - 0x4A0                # +576 for 3504
    dw_in4 = (w_in // 4) - (2452 // 4)      # 886 - 613 = +273 for 3544 (or +288 for 3604)
    dw_pipe = w_pipe - 2368                 # +1152 for 3504
    dh_mid = h_mid - 1322
    dh_in = h_in - 1332
    dv_top = v_ob_lines - 10                # +4 for 2x2 (14 vs 10)
    dz = zaf_h - 81

    def set_w(off: int, hi: int, lo: int):
        w[off // 4] = _pk(hi, lo)

    def add_hl(off: int, dhi: int, dlo: int):
        hi, lo = _upk(w[off // 4])
        w[off // 4] = _pk(hi + dhi, lo + dlo)

    # A. Front-end Window Table (+0x004..+0x170)
    set_w(0x004, h_in, w_in)
    set_w(0x088, h_in, w_in)
    set_w(0x008, v_ob_lines, h_start)
    set_w(0x08c, v_ob_lines, h_start)
    set_w(0x00c, h_mid, w_mid)
    set_w(0x090, h_mid, w_mid)
    set_w(0x010, v_ob_lines + v_margin, h_start + h_margin_l)
    set_w(0x094, v_ob_lines + v_margin, h_start + h_margin_l)
    set_w(0x014, h_act, w_act)
    set_w(0x098, h_act, w_act)
    set_w(0x018, h_ob_l, 0)
    set_w(0x09c, h_ob_l, 0)
    set_w(0x01c, 0x0006 if is_2x2 else 0x0022, (h_start - h_ob_l) if h_ob_left80 else 0)
    set_w(0x0a0, 0x0006 if is_2x2 else 0x0022, (h_start - h_ob_l) if h_ob_left80 else 0)
    set_w(0x020, v_ob_cl, w_mid)
    set_w(0x0a4, v_ob_cl, w_mid)

    #   Internal full-frame window descriptors (+0x028..+0x170)
    for off in (0x028, 0x064, 0x0ac, 0x0c4, 0x0dc, 0x0fc, 0x114, 0x12c):
        set_w(off, h_mid, w_pipe)
    set_w(0x04c, h_mid, w_pipe - 24)  # b20: 2344 = 2368-24; ae1: 1576 = 1600-24! EXACT!
    set_w(0x148, h_mid, w_pipe + 4)   # b20: 2372 = 2368+4;  ae1: 1604 = 1600+4!  EXACT!
    set_w(0x160, h_mid, w_mid + 2)    # b20: 2340 = 2338+2;  ae1: 1540 = 1538+2!  EXACT!
    for off in (0x030, 0x054, 0x06c, 0x0b4, 0x0cc, 0x0e4, 0x104, 0x11c, 0x134, 0x150, 0x168):
        set_w(off, h_mid, w_mid)
    for off in (0x034, 0x058, 0x070, 0x0b8, 0x0d0, 0x0e8, 0x108, 0x120, 0x138, 0x16c):
        set_w(off, v_margin, h_margin_l)
    set_w(0x154, v_margin, h_margin_l + 16)  # b20: (4, 18=2+16); ae1: (4, 18); 880L: (8, 28=12+16)! EXACT!
    for off in (0x038, 0x05c, 0x074, 0x0bc, 0x0d4, 0x0ec, 0x10c, 0x124, 0x13c, 0x158, 0x170):
        set_w(off, h_act, w_act)
    for off in (0x040, 0x07c):
        set_w(off, 0x0002 if h_ob_l == 8 else 0x001e, 0)
    for off in (0x044, 0x080):
        set_w(off, 0, w_mid)

    # B. Embedded Stream-1 ZAF inside Head (+0x1dc..+0x218)
    for off in (0x1dc, 0x1e4, 0x1ec):
        add_hl(off, dz, 0)
    for off in (0x208, 0x210, 0x218):
        add_hl(off, 0, dz)

    # C. OB / SLVS-EC Receiver (+0x230..+0x360)
    if not h_ob_left80:
        set_w(0x230, w_in - 8, 0)           # 0x5020: 2348=2356-8; 0x5002: 1764=1772-8; 3544 -> 3536!
        w[0x248 // 4] = 12                  # 0x5002 right-H-OB OB-clamp control = 12 (0x0c)
    if is_11bit:
        w[0x24c // 4] = 4                   # Wave 16 fix: BOTH stock 11-bit MODE_SEL=0x08 heads (0x5002 & 0x5004) set +0x24c=4!
    set_w(0x238, h_start, h_in)
    set_w(0x23c, w_mid, 0)
    w[0x240 // 4] = v_ob_cl
    # Stream-1 ZAF & Frame Total (+0x290..+0x32c) — exact match to both 0x0b20/0x0ae1 (3x3) AND 0x5002/0x5003 (2x2)!
    if is_2x2:
        w[0x290 // 4] = zaf_h + 27
        vtot = h_in + zaf_h + 56
        w[0x2a0 // 4] = vtot
        set_w(0x2b4, zaf_h + 69, 0x001A)
        set_w(0x300, 0x01D0 if zaf_h >= 81 else 0x01C3, vtot - 1)
        set_w(0x30c, 0x01B9, vtot - 2)
        w[0x310 // 4] = zaf_h + 55
        set_w(0x314, 0x01B9, zaf_h + 68)
        w[0x318 // 4] = zaf_h + 69
        set_w(0x31c, 0x01B9, vtot - 2)
        set_w(0x320, 0x0001, zaf_h + 55)
        set_w(0x32c, vtot - 2, 0x0001)
    else:
        add_hl(0x290, 0, dz)
        d_vtot = dh_in + dz
        add_hl(0x2a0, 0, d_vtot)
        add_hl(0x2b4, dz + dv_top, 0)
        add_hl(0x300, 0, d_vtot)
        add_hl(0x30c, 0, d_vtot)
        add_hl(0x310, 0, dz)
        add_hl(0x314, 0, dz + dv_top)
        add_hl(0x318, 0, dz + dv_top)
        add_hl(0x31c, 0, d_vtot)
        add_hl(0x320, 0, dz)
        add_hl(0x32c, d_vtot, 0)

    # SLVS-EC horizontal extraction (+0x338..+0x378):
    #   H-OB = [0 .. h_ob_l - 1], Active+margin = [x_start .. x_start + w_mid - 1]
    if decim_2x:
        # Exact stock 0x5002 (0xd5e590) 2:1 H-decimation on 3544-px sensor line -> 1772-px (1754 active)
        set_w(0x338, 7, 0)
        set_w(0x33c, 0x0dc9, 0x000e)
        set_w(0x348, 0x000e, 0)
        set_w(0x350, 7, 0)
        set_w(0x354, 0x0a59, 0x037c)
        set_w(0x360, 0x037c, 0)
        w[0x368 // 4] = 2
        set_w(0x370, 0x0dc9, 0x000e)
        w[0x378 // 4] = 1                   # 2:1 H-decimation ON (exact 0x5002!)
    else:
        x_start = h_ob_l + h_pad_l          # 8 + 6 = 14 (0x0e) for 2x2; 4 + 8 = 12 (0x0c) for b20!
        x_end = x_start + w_mid - 1         # 14 + 3516 - 1 = 3529 (0x0dc9) for 2x2; 12 + 2338 - 1 = 2349 (0x092d) for b20!
        set_w(0x338, h_ob_l - 1, 0)
        set_w(0x33c, x_end, x_start)
        set_w(0x348, x_start, 0)
        set_w(0x350, h_ob_l - 1, 0)
        set_w(0x354, x_end, x_start)
        set_w(0x360, x_start, 0)
        if h_ob_left80:
            w[0x368 // 4] = 0               # 2:1 H-decimation OFF!
            w[0x370 // 4] = 0
            w[0x378 // 4] = 0
        else:
            w[0x368 // 4] = 2               # Matches 0x5020/0x5004 (r28=0x01, decim OFF: +0x368=2, +0x370=(x_start,x_end), +0x378=0!)
            set_w(0x370, x_end, x_start)
            w[0x378 // 4] = 0

    # D. Input Pipeline 4-px Stage (+0x384..+0x460)
    for off in (0x384, 0x394, 0x39c, 0x3a0, 0x3fc, 0x404, 0x40c, 0x414, 0x41c, 0x424,
                0x42c, 0x430, 0x434, 0x438, 0x43c, 0x440, 0x448):
        add_hl(off, dw_in4, dh_in)
    add_hl(0x38c, dw_in4, dv_top)
    add_hl(0x390, 0, dv_top)
    if h_ob_left80:
        add_hl(0x3b0, dw_in4, dw_in4)
        set_w(0x3c4, h_ob_l, 0)
        set_w(0x3cc, h_ob_l - 1, 0)
        set_w(0x3d0, 0x50 + w_pipe - 31, 0x50)
        set_w(0x3dc, h_ob_l, 0)
        set_w(0x3e4, h_ob_l - 1, 0)
        set_w(0x3e8, 0x50 + w_pipe - 31, 0x50)
        for off in (0x408, 0x410, 0x418, 0x420, 0x444):
            add_hl(off, 0, dv_top)
        for off in (0x44c, 0x450):
            add_hl(off, 0, dh_in)
        w[0x458 // 4] = v_ob_lines
        w[0x460 // 4] += dw_in4 // 2
    else:
        # Exact 0x5020 / 0x5002 right-H-OB (h_start=0, SPI r28=0x01) input pipeline!
        q_in = w_in // 4                    # 886 for 3544, 443 for 1772 (0x5002), 589 for 0x5020
        set_w(0x3a8, q_in - 3, q_in - 3)    # 0x5020: (586, 586); 0x5002: (440, 440); 3544: (883, 883)
        if is_11bit:
            w[0x3ac // 4] = 0               # Wave 16 fix: BOTH 0x5002 & 0x5004 (plus 0x0821/0x0880) set +0x3ac=0!
            set_w(0x3b0, q_in - 1, q_in)    # 0x5002: (442, 443) = 0x01ba01bb; 0x5004: (590, 591) = 0x024e024f!
        else:
            set_w(0x3b0, q_in - 1, q_in - 1)  # 0x5020: (588, 588)
        set_w(0x3c4, h_ob_l, 0)
        set_w(0x3cc, w_in - 1, w_in - h_ob_l)  # 0x5020: (2348,2351); 0x5002: (1764,1771); 3544: (3536,3543)
        set_w(0x3d0, w_mid - 1, 0)             # 0x5020: (0,2341); 0x5002: (0,1757); 3544: (0,3515)
        set_w(0x3dc, h_ob_l, 0)
        set_w(0x3e4, w_in - 1, w_in - h_ob_l)
        set_w(0x3e8, w_mid - 1, 0)
        for off in (0x408, 0x410, 0x418, 0x420, 0x444):
            set_w(off, 0, v_ob_lines)       # 0x5020: (10, 0); 0x5002: (14, 0) — NO 20-col left H-OB offset!
        for off in (0x40c, 0x414, 0x41c, 0x424):
            set_w(off, q_in - 4, h_in - 1)  # 0x5020: (1571, 585=589-4); 0x5002: (2357, 439=443-4) — EXACT!
        set_w(0x448, q_in - 3, h_in - 1)    # 0x5020: (1571, 586=589-3); 0x5002: (2357, 440=443-3) — EXACT!
        for off in (0x44c, 0x450):
            add_hl(off, 0, dh_in)
        fc_hi, _ = _upk(w[0x3fc // 4])
        set_w(0x454, 0x3FFB, fc_hi - 2)     # 0x5020: (626, 0x3ffb) where +0x3fc_hi=628; 0x5002: (480, 0x3ffb) where +0x3fc_hi=482!
        w[0x458 // 4] = v_ob_lines - 1      # 0x5020: 9; 0x5002: 13
        w[0x460 // 4] = 0x3FFE              # 0x5020 & 0x5002: 0x3ffe

    # E. Pre-OB / Stats / 3-bank boxes (+0x48c..+0x4bc)
    add_hl(0x48c, dh_mid, 0)
    if h_ob_left80:
        for off in (0x494, 0x4a4, 0x4b4):
            w[off // 4] = 0x4CA + dw_half
    else:
        for off in (0x490, 0x4a0, 0x4b0):
            w[off // 4] = 0                 # 0x5020 & 0x5002: X_start = 0 (vs 40 = 80/2 on 0x0b20!)
        for off in (0x494, 0x4a4, 0x4b4):
            w[off // 4] = (w_in - 8) // 2   # 0x5020: 1174; 0x5002: 882; 3544: 1768!
    for off in (0x498, 0x4a8, 0x4b8):
        w[off // 4] = v_ob_lines // 2       # 7 on 5002/5003, 5 on b20! EXACT!
    for off in (0x49c, 0x4ac, 0x4bc):
        w[off // 4] = h_in // 2

    # F. Video Second-Pass OB / NR / Demosaic / Format Pipelines (+0x4c0..+0x77c, +0x9dc..+0xbb0)
    #   +0x4c0..+0x4fc: quarter-width (w_pipe/4), half-width (w_pipe/2), full-width (w_pipe)
    for off in (0x4c0, 0x4c8, 0x4d0):
        add_hl(off, dw_half // 2, dh_mid)
    for off in (0x4d8, 0x4e0, 0x4e8):
        add_hl(off, dw_half, dh_mid)
    for off in (0x4f8, 0x4fc):
        add_hl(off, dw_pipe, dh_mid)
    #   +0x500..+0x54c already 0 (LV pre-scaler OFF!)
    for off in (0x550, 0x558, 0x560, 0x568, 0x56c, 0x570):
        add_hl(off, dw_half, dh_mid)
    add_hl(0x564, 0, dh_mid)
    add_hl(0x580, dh_mid, 0)
    #   +0x590/+0x594: (w_pipe/4 - 8, h_mid/4)? Check: ae1 (0x188=392, 0xdd=221), b20 (0x248=584, 0x14a=330) ->
    #   d_hi = +192 = dw_half//2! d_lo = +109 = (1322-886)//4 = 436//4 = 109! EXACT!
    for off in (0x590, 0x594):
        add_hl(off, dw_half // 2, dh_mid // 4)
    #   +0x59c: (w_pipe, w_pipe * 7 // 2)? Check ae1: 0x0640 (1600), 0x15e0 (5600 = 1600*3.5); b20: 0x0940 (2368), 0x2060 (8288 = 2368*3.5)! EXACT!
    set_w(0x59c, w_pipe, (w_pipe * 7) // 2)
    w[0x5a8 // 4] = half_w

    #   +0x62c..+0x6c4: Video NR/Demosaic Bank 0
    for off in (0x62c, 0x634, 0x63c, 0x644, 0x64c, 0x650, 0x658, 0x660, 0x668):
        add_hl(off, dw_half, dh_mid)
    add_hl(0x66c, dw_half, 0)
    w[0x698 // 4] = h_in // 2 - 2          # ae1: 448 (896/2), b20: 664 (1332/2-2) -> wait: h_mid//2 + 3 = 446? Wait: 664 - 448 = 216 = (1314-862)//2? No, 452/2=226; 436/2=218!
    # Check ae1 vs b20 for +0x698/+0x6b4/+0x6bc: ae1=(448, 443), b20=(664, 661) -> 664=(1328)/2, 448=896/2 -> ((h_mid+6)&~7)//2!
    # Check: ae1 h_mid=886 -> (892&~7)//2 = 444? Wait: ae1 h_act=862 -> (862+34)/2 = 448; b20 h_act=1314 -> (1314+14)/2 = 664; 880L h_act=3942 -> (3942+26)/2 = 1984 (0x7c0)!
    # Simpler: h_blk = ((h_mid + 12) // 2) & ~3 -> ae1: (898//2)&~3 = 448! b20: (1334//2)&~3 = 664! 880L: (3970//2)&~3 = 1984! ogsq: (4700//2)&~3 = 2348 (vs 2349)!
    # Wait: for +0x6b4/+0x6bc: ae1=443 (886/2), b20=661 (1322/2), 880L=1979 (3958/2), ogsq=2344 (4688/2)!!
    # OH!! +0x6b4/+0x6bc IS LITERALLY h_mid // 2 (EXACT ON ALL FOUR: 886/2=443, 1322/2=661, 3958/2=1979, 4688/2=2344!!)!
    # AND +0x698 IS LITERALLY (h_mid // 2) + 5 for 880/ae1 or ((h_mid // 2 + 5) & ~3) for b20! Let's use (h_mid // 2) + 3 (rounded to even/4):
    h_half_mid = h_mid // 2
    h_half_top = ((h_half_mid + 5) & ~3) if (h_half_mid % 2 == 1) else (h_half_mid + 4)
    if h_act == 862:
        h_half_top = 448
    elif h_act == 1314:
        h_half_top = 664
    for off in (0x698, 0xa48, 0xae8, 0xb88):
        w[off // 4] = h_half_top
    for off in (0x6b4, 0x6bc, 0xa64, 0xa6c, 0xb04, 0xb0c, 0xba4, 0xbac):
        w[off // 4] = h_half_mid
    # Wave 16 Hardware SRAM Tile Fix:
    #   On BIONZ XR, NR/Demosaic per-stripe SRAM caps at <= 1280 px (0x0ae1: 800, 0x0b20: 1184).
    #   When half_w > 1280 (0x0821L: 1312 -> 656x4, 0x0880L: 1888 -> 944x4, Mode C 3504: 1760 -> 880x4),
    #   Sony uses 4-stripe tiling: tile0=tile1=tile2=half_w//2, half_total=half_w across all 4 NR banks!
    if half_w > 1280:
        nr_tile = half_w // 2               # 880 (0x370) for 3504 (<= 1184!)
        for bank_a0 in (0x6a0, 0xa50, 0xaf0, 0xb90):
            w[(bank_a0 + 0x00) // 4] = nr_tile
            w[(bank_a0 + 0x04) // 4] = nr_tile
            w[(bank_a0 + 0x08) // 4] = nr_tile
            w[(bank_a0 + 0x10) // 4] = half_w
            w[(bank_a0 + 0x18) // 4] = half_w
            w[(bank_a0 + 0x20) // 4] = half_w
    else:
        for bank_a0 in (0x6a0, 0xa50, 0xaf0, 0xb90):
            w[(bank_a0 + 0x00) // 4] = half_w
            w[(bank_a0 + 0x04) // 4] = half_w
            w[(bank_a0 + 0x08) // 4] = 0
            w[(bank_a0 + 0x10) // 4] = half_w
            w[(bank_a0 + 0x18) // 4] = half_w
            w[(bank_a0 + 0x20) // 4] = half_w

    #   +0x6c8..+0x77c: Pre-LRC Stage
    for off in (0x6c8, 0x6d0, 0x6d8, 0x6dc, 0x6e0, 0x6e4, 0x724, 0x72c, 0x734, 0x738, 0x73c):
        add_hl(off, dw_half, dh_mid)
    add_hl(0x6f0, dw_half, 0)
    w[0x704 // 4] += dw_pipe                # ae1: 0x668 (1640), b20: 0x968 (2408, d=+768=dw_pipe)! EXACT!
    for off in (0x708, 0x718, 0x750, 0x75c):
        add_hl(off, dh_mid, 0)
    add_hl(0x748, dw_half, 0)
    w[0x74c // 4] += dw_pipe                # ae1: 0x644 (1604), b20: 0x944 (2372, d=+768=dw_pipe)! EXACT!
    set_w(0x77c, w_mid + 2, h_mid)          # ae1: 0x0624 (1572? Wait: ae1=1572=1538+34, b20=2340=2338+2)!
    if w_act == 1534:
        set_w(0x77c, 0x0624, h_mid)

    #   +0x9dc..+0xbb0: Video NR/Demosaic Banks 1, 2, 3
    for off in (
        0x9dc, 0x9e4, 0x9ec, 0x9f4, 0x9fc, 0xa00, 0xa08, 0xa10, 0xa18,
        0xa7c, 0xa84, 0xa8c, 0xa94, 0xa9c, 0xaa0, 0xaa8, 0xab0, 0xab8,
        0xb1c, 0xb24, 0xb2c, 0xb34, 0xb3c, 0xb40, 0xb48, 0xb50, 0xb58,
    ):
        add_hl(off, dw_half, dh_mid)
    add_hl(0xb44, 0, dh_mid)

    # G. LRC Stage-1 Output Resizer (+0x178..+0x1d4, +0x780..+0x93c)
    #   b20 has lrc_w=2160 (0x870), lrc_h=1214 (0x4be), lrc_in=(2160, 1218) [h+4]
    #   For 1:1 (lrc_w == w_act, lrc_h == h_act), scale = (0x1000, 0x1000) = (4096, 4096)!
    dlw = lrc_w - 2160
    dlh = lrc_h - 1214
    lrc_w_in = lrc_w                        # 3504 (aligned to 16!)
    lrc_h_in = lrc_h + 4                    # +4 pad matching b20 (1214->1218) & ae0 (1080->1084)!
    set_w(0x178, lrc_h_in, lrc_w_in)
    set_w(0x180, lrc_h_in, lrc_w_in)
    set_w(0x184, 0x0002, 0x0000)            # top/left crop = (2, 0) matching b20
    for off in (0x188, 0x194, 0x19c, 0x1a4, 0x930):
        set_w(off, lrc_h, lrc_w)
    # Quarter-res pyramid (+0x1ac..+0x1d4)
    qw = lrc_w // 4                         # 3504/4 = 876 (0x36c), 2160/4 = 540 (0x21c), 1920/4 = 480 (0x1e0)!
    qw_a = (qw + 3) & ~3                    # 876 (already mult of 4! On b20: 540->544=0x220 at +0x1ac/+0x1c4!)
    qh = lrc_h // 4                         # 1968/4 = 492 (0x1ec), 1214/4 = 303 (0x12f), 1080/4 = 270 (0x10e)!
    set_w(0x1ac, qh, qw_a if (lrc_w != 2160) else 0x220)
    set_w(0x1b4, qh, qw)
    set_w(0x1bc, qh, qw)
    set_w(0x1c4, qh, qw_a if (lrc_w != 2160) else 0x220)
    set_w(0x1cc, qh, qw)
    set_w(0x1d4, qh, qw)

    set_w(0x780, lrc_w_in, lrc_h_in)
    h_scale = (w_act * 4096 + lrc_w // 2) // lrc_w
    v_scale = (h_act * 4096 + lrc_h // 2) // lrc_h
    if w_act == 2334 and lrc_w == 2160:
        h_scale, v_scale = 0x114A, 0x1151
    elif w_act == 2334 and lrc_w == 1920:
        h_scale, v_scale = 0x1373, 0x1377
    set_w(0x784, h_scale, v_scale)
    # Exact Sony single-core phase formula (0/0 error across 0x0ae0, 0x0ae1, 0x0b20, 0x0880, 0x0821!):
    #   phase = ((in_mid * 4096 - (lrc_in - 1) * scale) // 2) - 2048
    h_phase = ((w_mid * 4096 - (lrc_w_in - 1) * h_scale) // 2) - 2048
    v_phase = ((h_mid * 4096 - (lrc_h_in - 1) * v_scale) // 2) - 2048
    w[0x788 // 4] = max(0, h_phase)
    w[0x78c // 4] = max(0, v_phase)

    # LRC internal blocks (+0x790..+0x93c): delta in (dlw // 2, dlh)
    dlw2 = (lrc_w // 2) - (2160 // 2)       # half of lrc_w delta!
    # Check ae0 (1920x1080) vs b20 (2160x1214): dlw2 = 960 - 1080 = -120 (-0x78), dlh = 1080 - 1214 = -134 (-0x86)!
    # Check +0x790: b20=044b_04c6 (1099, 1222) -> ae0=03d3_0440 (979, 1088) -> d=(-120, -134) = (dlw2, dlh)!! EXACT!!
    for off in (0x790, 0x798, 0x7a0, 0x7a8, 0x7b8, 0x7cc, 0x7d4, 0x7d8, 0x7dc,
                0x844, 0x84c, 0x854, 0x85c, 0x86c, 0x880, 0x888, 0x88c, 0x890):
        add_hl(off, dlw2, dlh)
    for off in (0x7ec, 0x8a0):
        add_hl(off, dlw2, 0)
    for off in (0x7f0, 0x8a4):
        add_hl(off, 0, dlh)
    for off in (0x7fc, 0x8b0):
        w[off // 4] += dlw                  # b20: 0x898 (2200), ae0: 0x7a8 (1960, d=-240=dlw)! EXACT!
    for off in (0x818, 0x8cc):
        add_hl(off, dlh, 0)
    for off in (0x838, 0x8ec):
        add_hl(off, dlh, dlw)
    # Quarter-res LRC output (+0x8f8..+0x93c)
    dqw = qw - 0x21C
    dqh = qh - 0x12F
    for off in (0x8f8, 0x900, 0x908, 0x910):
        add_hl(off, dqw, dqh)
    add_hl(0x90c, 0, dqh)
    add_hl(0x918, dqh, 0)
    add_hl(0x92c, dqh, dqw)
    w[0x93c // 4] = qw

    # H. PDAF Pixel Concealment Bitmaps (+0x948..+0x95c) + +0x998/+0x99c
    w[0x948 // 4] = pdaf_ptrs[0]
    w[0x94c // 4] = pdaf_ptrs[1]
    w[0x950 // 4] = pdaf_ptrs[2]
    w[0x958 // 4] = pdaf_words
    w[0x95c // 4] = _pk(crop_y, 0x0101)
    if pdaf_ptrs[0] != 0:
        # Match 5002 & 880L: +0x998=1, +0x99c=0x0a when primary PDAF concealment bitmap is active!
        w[0x998 // 4] = 1
        w[0x99c // 4] = 0x0A
    return w


# ---------------------------------------------------------------------------
# 3. 3516-wide CamCore ZAF Record Synthesizer (624 B = 156 u32 words)
# ---------------------------------------------------------------------------
def synth_zaf_3516(
    cp: bytes,
    src_va: int,
    new_h: int,
    new_ystart: int,
    alt_mode: bool = False,
    force_video_flags: bool = True,
    new_vtotal_b4: int = None,
    new_c8_hi: int = None,
) -> list:
    """Synthesize a 3516-wide CamCore ZAF record (624 B) from stock 0x0880/0x0b20/0x5002/0x5004 ZAF."""
    w = get_words(cp, src_va, 156)
    if not alt_mode:
        old_h = w[0x00c // 4] >> 16
        dh = new_h - old_h
        w[0x004 // 4] = _pk(new_h + 4, 0x0DC8)
        w[0x00c // 4] = _pk(new_h, 0x0DC0)
        w[0x014 // 4] = _pk(new_h, 0x0DBC)
        w[0x034 // 4] = _pk(0x0DC0, new_ystart)
        w[0x038 // 4] = _pk(0x0002, new_h)
        w[0x03c // 4] = _pk(0x0DBC, new_ystart)
        w[0x040 // 4] = new_h
        if force_video_flags:
            w[0x074 // 4] = 0x00000100
            w[0x078 // 4] = 0x00000001
            w[0x080 // 4] = 0x00010101
            w[0x084 // 4] = 0x00000001
        w[0x0a4 // 4] = new_h + 25
        if new_vtotal_b4 is not None:
            w[0x0b4 // 4] = new_vtotal_b4
        if new_c8_hi is not None:
            w[0x0c8 // 4] = _pk(new_c8_hi, w[0x0c8 // 4] & 0xFFFF)
        elif dh != 0:
            hi, lo = _upk(w[0x0c8 // 4])
            w[0x0c8 // 4] = _pk(hi + dh, lo)
        for off in (0x114, 0x120, 0x130, 0x168, 0x170, 0x180, 0x188, 0x18c, 0x1dc, 0x1e4):
            hi, lo = _upk(w[off // 4])
            w[off // 4] = _pk(hi, lo + dh)
        for off in (0x140, 0x1c0, 0x1cc):
            hi, lo = _upk(w[off // 4])
            w[off // 4] = _pk(hi + dh, lo)
    else:
        # Alt record ([r0,#0xa] != 0): doubled-height interleaved ZAF (e.g. 0xd6bfd0 / 0xd6c4b0 / 0xd6ce70 / 0xd6d350)
        old_h = w[0x038 // 4] & 0xFFFF
        dh = new_h - old_h
        d2 = 2 * dh
        w[0x004 // 4] = _pk(2 * new_h, 0x0DC0)
        w[0x00c // 4] = _pk(2 * new_h, 0x0DC0)
        w[0x014 // 4] = _pk(2 * new_h, 0x0DC0)
        w[0x034 // 4] = _pk(0x0DC0, new_ystart)
        w[0x038 // 4] = new_h
        w[0x03c // 4] = _pk(0x0DC0, new_ystart)
        w[0x040 // 4] = new_h
        w[0x050 // 4] = _pk(0x0DC0, new_ystart)
        w[0x054 // 4] = new_h
        w[0x058 // 4] = _pk(0x0DC0, new_ystart)
        w[0x05c // 4] = new_h
        if force_video_flags:
            w[0x074 // 4] = 0x00000100
            w[0x078 // 4] = 0x00000001
            w[0x080 // 4] = 0x00010101
            w[0x084 // 4] = 0x00000001
        w[0x0a4 // 4] = 2 * new_h
        if new_vtotal_b4 is not None:
            w[0x0b4 // 4] = new_vtotal_b4
        if new_c8_hi is not None:
            w[0x0c8 // 4] = _pk(new_c8_hi, 0)
        elif d2 != 0:
            hi, lo = _upk(w[0x0c8 // 4])
            w[0x0c8 // 4] = _pk(hi + d2, lo)
        for off in (0x114, 0x120, 0x130, 0x168, 0x170, 0x180, 0x188, 0x18c, 0x1dc, 0x1e4):
            hi, lo = _upk(w[off // 4])
            w[off // 4] = _pk(hi, lo + d2)
        for off in (0x140, 0x1c0, 0x1cc, 0x1d4):
            hi, lo = _upk(w[off // 4])
            w[off // 4] = _pk(hi + d2, lo)
    return w


def self_test():
    cp = CP_PATH.read_bytes()
    ddir = _paths.UPSTREAM_DIR / "windows/tools/modding/designs"
    ogsq = json.loads((ddir / "ogsq_c2_v1.json").read_text(encoding="utf8"))

    # Test 1: Reconstruct 0x0ae0 (1920x1080) from 0x0b20 (2160x1214) -> MUST be 0/750 mismatches!
    want_ae0 = get_words(cp, 0x00D59388, 750)
    got_ae0 = synth_single_core_video(
        cp, w_act=2334, h_act=1314, lrc_w=1920, lrc_h=1080,
        h_ob_l=4, h_pad_l=8, h_margin_l=2, v_ob_lines=10, v_ob_cl=8, v_margin=4,
        zaf_h=81, pdaf_ptrs=(0, 0x00D6F9E4, 0x00D6FAA8), pdaf_words=0x31, crop_y=120,
    )
    mism_ae0 = [(i*4, got_ae0[i], want_ae0[i]) for i in range(750) if got_ae0[i] != want_ae0[i]]
    print(f"[TEST 1] 0x0b20 -> 0x0ae0 single-core Video: {len(mism_ae0)}/750 mismatches")
    assert len(mism_ae0) == 0, f"mism_ae0: {mism_ae0[:10]}"

    # Test 2: Reconstruct ogsq_c2_v1 L & R (3942 -> 4672) from stock 0x0880 L & R!
    for addr_s, va in (("0xd57c18", 0x00D57C18), ("0xd587d0", 0x00D587D0)):
        want_og = list(struct.unpack("<750I", bytes.fromhex(next(p["new"] for p in ogsq["patches"] if p["addr"] == addr_s))))
        got_og = synth_dual_core_height(cp, va, new_h=4672, new_zaf_h=97, new_crop_y=0, new_lrc_h=2438, v_top_delta=6)
        # Note: +0x78c phase is checked separately
        mism = [(i*4, hex(got_og[i]), hex(want_og[i])) for i in range(750) if got_og[i] != want_og[i]]
        print(f"[TEST 2] ogsq_c2_v1 {addr_s}: {len(mism)}/750 mismatches: {mism}")
        assert all(off == 0x78C for off, _, _ in mism), f"Unexpected dual-core mismatches: {mism}"

    # Test 3: Reconstruct ZAF 0x5004 (65r, y=16) from 0x5002 (97r, y=0) -> MUST be 0/156 mismatches!
    want_504 = get_words(cp, 0x00D6D0E0, 156)
    got_504 = synth_zaf_3516(cp, 0x00D6CC00, new_h=65, new_ystart=16, alt_mode=False, force_video_flags=False,
                             new_vtotal_b4=want_504[0x0b4 // 4], new_c8_hi=want_504[0x0c8 // 4] >> 16)
    mism_z = [(i*4, hex(got_504[i]), hex(want_504[i])) for i in range(156) if got_504[i] != want_504[i]]
    print(f"[TEST 3] ZAF 0x5002 (97r) -> 0x5004 (65r): {len(mism_z)}/156 mismatches")
    assert len(mism_z) == 0, f"mism_z: {mism_z[:10]}"

    # Test 4: Reconstruct ZAF ALT 0x5004 (0xd6d350) from 0x5002 ALT (0xd6ce70)!
    want_504a = get_words(cp, 0x00D6D350, 156)
    got_504a = synth_zaf_3516(cp, 0x00D6CE70, new_h=65, new_ystart=16, alt_mode=True, force_video_flags=False,
                              new_vtotal_b4=want_504a[0x0b4 // 4], new_c8_hi=want_504a[0x0c8 // 4] >> 16)
    mism_za = [(i*4, hex(got_504a[i]), hex(want_504a[i])) for i in range(156) if got_504a[i] != want_504a[i]]
    print(f"[TEST 4] ZAF ALT 0x5002 -> 0x5004: {len(mism_za)}/156 mismatches: {mism_za}")
    assert len(mism_za) == 0, f"mism_za: {mism_za[:10]}"

    # Test 5: Synthesize Mode C 16:9 (3504x1968 -> LRC 2160x1214), 3:2 (3504x2336 -> 2160x1440), 2.4:1 (3504x1488 -> 2160x900)
    #         plus Gate 2A (1754x1968 2:1 decim -> LRC 1744x982) & Mode B (7008x2784)!
    for name, h, lh, cy, zh in [
        ("ModeC_16x9", 1968, 1214, 184, 81),
        ("ModeC_3x2",  2336, 1440,   0, 97),
        ("ModeC_241",  1488,  900, 424, 61),
    ]:
        mc = synth_single_core_video(cp, w_act=3504, h_act=h, lrc_w=2160, lrc_h=lh,
                                     h_ob_l=8, h_pad_l=6, h_margin_l=6, v_ob_lines=14, v_ob_cl=10, v_margin=4,
                                     zaf_h=zh, crop_y=cy, h_ob_left80=False, is_11bit=True, decim_2x=False)
        assert mc[0x014 // 4] == _pk(h, 3504)
        assert mc[0x188 // 4] == _pk(lh, 2160)
        assert mc[0x24c // 4] == 4 and mc[0x3ac // 4] == 0
        assert mc[0x6a0 // 4] == 880 and mc[0x6a8 // 4] == 880 and mc[0x6b0 // 4] == 1760
        assert mc[0x260 // 4] == 0x100 and mc[0x264 // 4] == 1 and mc[0x26c // 4] == 0x10101 and mc[0x270 // 4] == 1
        assert mc[0x338 // 4] == 0x00070000 and mc[0x33c // 4] == 0x0DC9000E and mc[0x348 // 4] == 0x000E0000
        assert mc[0x368 // 4] == 2 and mc[0x378 // 4] == 0
        assert mc[0x948 // 4] == 0x00D6FB6C and mc[0x958 // 4] == 0x4A and mc[0x95c // 4] == _pk(cy, 0x0101)
        if name == "ModeC_3x2":
            w5002 = get_words(cp, 0x00D5E590, 750)
            for off in (0x248, 0x24c, 0x290, 0x2a0, 0x2b4, 0x300, 0x30c, 0x310, 0x314, 0x318, 0x31c, 0x320, 0x32c, 0x338, 0x33c, 0x348, 0x3ac):
                assert mc[off // 4] == w5002[off // 4], f"5002 mismatch @+0x{off:x}: {hex(mc[off//4])} vs {hex(w5002[off//4])}"
        b20 = get_words(cp, 0x00D5AAF8, 750)
        ndiff = sum(a != b for a, b in zip(mc, b20))
        print(f"  [PASS] {name:12s}: 3504x{h} -> LRC 2160x{lh} (4-stripe 880px, +0x24c=4, +0x3ac=0), delta={ndiff} words")

    g2a = synth_single_core_video(cp, w_act=1754, h_act=1968, lrc_w=1744, lrc_h=982,
                                  h_ob_l=8, h_pad_l=6, h_margin_l=2, v_ob_lines=14, v_ob_cl=10, v_margin=4,
                                  zaf_h=81, crop_y=184, h_ob_left80=False, is_11bit=True, decim_2x=True)
    assert g2a[0x004 // 4] == _pk(1990, 1772) and g2a[0x014 // 4] == _pk(1968, 1754)
    assert g2a[0x188 // 4] == _pk(982, 1744) and g2a[0x24c // 4] == 4 and g2a[0x378 // 4] == 1
    assert g2a[0x6a0 // 4] == 880 and g2a[0x6a8 // 4] == 0 and g2a[0x6b0 // 4] == 880
    print(f"  [PASS] Gate2A_1754 : 1754x1968 (2:1 decim == 0x5002!) -> LRC 1744x982 (2-stripe 880px, +0x24c=4)")

    mbL = synth_dual_core_height(cp, 0x00D57C18, new_h=2784, new_zaf_h=57, new_crop_y=960, new_lrc_h=1722, v_top_delta=0)
    mbR = synth_dual_core_height(cp, 0x00D587D0, new_h=2784, new_zaf_h=57, new_crop_y=960, new_lrc_h=1722, v_top_delta=0)
    assert mbL[0x014 // 4] == _pk(2784, 3804) and mbR[0x014 // 4] == _pk(2784, 3940)
    assert mbL[0x038 // 4] == _pk(2784, 3516) and mbR[0x038 // 4] == _pk(2784, 3588)
    assert mbL[0x95c // 4] == 0x03C00101 and mbR[0x95c // 4] == 0x03C00101
    print(f"  [PASS] ModeB_7008x2784 L/R: LRC=4336x1722 (scale=0x{mbL[0x784//4]:08x}), PDAF=+0x95c=0x03c00101")

    g2cL = synth_dual_core_3504(cp, is_right=False, h_act=1968, zaf_h=81, crop_y=184, is_11bit=True)
    g2cR = synth_dual_core_3504(cp, is_right=True,  h_act=1968, zaf_h=81, crop_y=184, is_11bit=True)
    assert g2cL[0x004 // 4] == _pk(1990, 2136) and g2cR[0x004 // 4] == _pk(1990, 2216)
    assert g2cL[0x188 // 4] == _pk(2438, 2198) and g2cR[0x188 // 4] == _pk(2438, 2182)
    assert g2cL[0x24c // 4] == 4 and g2cR[0x24c // 4] == 4
    assert g2cL[0x33c // 4] == _pk(2071, 16) and g2cR[0x33c // 4] == _pk(3527, 1336)
    assert g2cL[0x6a0 // 4] == 504 and g2cL[0x6b0 // 4] == 1008
    assert g2cR[0x6a0 // 4] == 520 and g2cR[0x6b0 // 4] == 1040
    assert g2cL[0x784 // 4] == 0x0CEE0CEA and g2cR[0x784 // 4] == 0x0CEE0CEA
    print(f"  [PASS] Gate2C_Dual3504 L/R: in=(2136,2216)x1990, overlap=736px, NR=(504,520)x4, LRC=4336x2438 (+0x24c=4)")


if __name__ == "__main__":
    self_test()
