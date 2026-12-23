#!/usr/bin/env python3
"""
color_science_q28_ref.py — Exact Pure-Integer Q28 Reference Evaluator for Wave 27 `mlut_ram_c2_v1` v4.

Mirrors the exact fixed-point integer arithmetic of `mlut_ram_block.c` (0 float / 0 libm) across all 11
procedural 20^3 S-Log3/S-Gamut3.Cine IPSX hardware LUTs:
  0: EL Zone S-Log3      (Ed Lachman 15-stop scale, Tier A MLSP)
  1: ARRI False Color    (ARRI IRE False Color, Tier A MLSP)
  2: Kodak 2383 D65      (Subtractive CMY Beer-Lambert Cinema Print D65)
  3: ARRI Reveal 709     (ARRI Reveal-Style Neutral Cine 709)
  4: Kodak Tri-X 400     (Panchromatic Silver-Gelatin B&W Print)
  5: IRE Spectrum        (11-Band Stepped IRE Contour, Tier A MLSP)
  6: Astro Night Red     (650 nm Scotopic Night Vision, 8000/8000 G==0 && B==0, Tier A MLSP)
  7: Kodak 2383 D55      (Warm 5500K Theatrical Print Stock)
  8: Fujifilm 3513DI     (Subtractive CMY Fujifilm 3513DI Print)
  9: CineStill 800T      (Tungsten 3200K Night-Shoulder Cinema Print)
 10: Mono Clip Check     (Monochrome Exposure + >94% Crimson Clip / <3% Cobalt Crush)
"""
from __future__ import annotations

import struct

IPSX_BIN_SIZE  = 0xBC00  # 48,128 B
IPSX_SRAM_SIZE = 0xBB80  # 48,000 B
IPSX_REG_SIZE  = 0x007C  # 124 B

IPSX_REG_WORDS: tuple[int, ...] = (
    0x00000001, 0x00000000, 0x00000000, 0x00000000,
    0x00000000, 0x00010101, 0x00000000, 0x00000000,
    0x00000000, 0x00000000, 0x00000000,
    0x000002F8, 0x00000447, 0x00000596, 0x000006E4,
    0x00000833, 0x00000981, 0x00000AD0, 0x00000C1F,
    0x00000D6D, 0x00000EBC, 0x0000100B, 0x00001159,
    0x000012A8, 0x000013F7, 0x00001545, 0x00001694,
    0x000017E2, 0x00001931, 0x00001A80, 0x00001BCE,
)

Q28_SHIFT = 28
Q28_ONE   = 1 << Q28_SHIFT
Q28_HALF  = 1 << (Q28_SHIFT - 1)

Q28_1023        = 274609471488
Q28_SLOG3_CUT   = 45958913528
Q28_SLOG3_420   = 112742891520
Q28_SLOG3_95    = 25501368320
Q28_SLOG3_EXP   = 3410032
Q28_SLOG3_LIN   = 39626
Q28_019         = 51002737
Q28_001         = 2684355
Q28_INV18       = 1491308089
Q28_LOG2_10_NEG = -891723283
Q28_SQRT2       = 379625062
Q28_2_OV_LN2    = 774541002
Q28_LN2         = 186065279

IPSX_KNOTS_Q28: tuple[int, ...] = (
    24928024,  35893388,  46858752,  57824112,  68789480,
    79754840,  90720200, 101685568, 112650928, 123616296,
   134581664, 145547024, 156512384, 167477744, 178443104,
   189408480, 200373840, 211339200, 222304576, 233269920,
)

BUILTIN_NAMES: tuple[str, ...] = (
    "EL Zone S-Log3",
    "ARRI False Color",
    "Kodak 2383 D65",
    "ARRI Reveal 709",
    "Kodak Tri-X 400",
    "IRE Spectrum",
    "Astro Night Red",
    "Kodak 2383 D55",
    "Fujifilm 3513DI",
    "CineStill 800T",
    "Mono Clip Check",
)

PRINT_SPECS = (
    {  # [0] Kodak 2383 D65
        "m_neg": (284541583, -10737418, -5368709, -5368709, 281857229, -8053064, -9395241, -14763950, 292594647),
        "m_dye": (244276265, 16106127, 8053064, 10737418, 238907556, 18790482, 5368709, 13421773, 249644974),
        "d_min": 9395241, "d_max": 684510413, "gamma": 166429983, "pivot": -550292685, "exp_scale": 268435456,
        "wp_rgb": (268435456, 268435456, 268435456),
        "sh_rgb": (-17448305, 4026532, 21474836),
        "hi_rgb": (12079596, 4294967, -13958644),
    },
    {  # [1] Kodak 2383 D55
        "m_neg": (284541583, -10737418, -5368709, -5368709, 281857229, -8053064, -9395241, -14763950, 292594647),
        "m_dye": (244276265, 16106127, 8053064, 10737418, 238907556, 18790482, 5368709, 13421773, 249644974),
        "d_min": 9395241, "d_max": 684510413, "gamma": 166429983, "pivot": -550292685, "exp_scale": 268435456,
        "wp_rgb": (280515052, 268435456, 242934088),
        "sh_rgb": (-10737418, 3221225, 13421773),
        "hi_rgb": (15569256, 5905580, -19327353),
    },
    {  # [2] Fujifilm 3513DI
        "m_neg": (277830697, -6710886, -2684355, -9395241, 283199406, -5368709, -5368709, -8053064, 281857229),
        "m_dye": (246960620, 13421773, 8053064, 13421773, 241591910, 13421773, 5368709, 16106127, 246960620),
        "d_min": 11274289, "d_max": 630823322, "gamma": 150323855, "pivot": -550292685, "exp_scale": 268435456,
        "wp_rgb": (265751101, 271656681, 269777633),
        "sh_rgb": (-12884902, 8053064, 10737418),
        "hi_rgb": (7516193, 3758096, -5905580),
    },
    {  # [3] CineStill 800T
        "m_neg": (285883761, -10737418, -6710886, -6710886, 280515052, -5368709, -8053064, -13421773, 289910292),
        "m_dye": (241591910, 16106127, 10737418, 10737418, 238907556, 18790482, 8053064, 13421773, 246960620),
        "d_min": 10200547, "d_max": 644245094, "gamma": 155692564, "pivot": -577136230, "exp_scale": 295279002,
        "wp_rgb": (256355860, 267093279, 280515052),
        "sh_rgb": (-22817014, 2147484, 29527900),
        "hi_rgb": (22817014, 5368709, -18253611),
    },
)

ELZ_THRESH_Q28 = (
   -1476395008, -1207959552,  -939524096,  -671088640,  -402653184,  -201326592,   -67108864,
      67108864,   201326592,   469762048,   671088640,   939524096,  1207959552,  1556925645,
)

ELZ_RGB_Q28 = (
    (        0,         0,         0),
    ( 21474836,  48318382, 204010947),
    ( 75161928, 139586437, 257698038),
    ( 26843546, 209379656, 236223201),
    ( 32212255, 182536110,  67108864),
    (155692564, 241591910, 120795955),
    ( 75161928,  75161928,  75161928),
    (134217728, 134217728, 134217728),
    (198642237, 198642237, 198642237),
    (257698038, 144955146, 193273528),
    (268435456, 257698038, 150323855),
    (263066747, 225485783,  26843546),
    (263066747, 128849019,  16106127),
    (246960620,  32212255,  32212255),
    (268435456, 268435456, 268435456),
)

IRESPEC_THRESH_Q28 = (
     10737418,  26843546,  53687091,  77846282, 102005473, 118111601,
    136902083, 153008210, 182536110, 209379656, 233538847, 252329329,
)

IRESPEC_RGB8 = (
    (0x7C, 0x00, 0xB8), (0x00, 0x44, 0xEE), (0x00, 0xBC, 0xE6),
    (0x34, 0x3A, 0x46), (0x54, 0x5C, 0x6A), (0x22, 0xD4, 0x55),
    (0x78, 0x80, 0x8E), (0xFF, 0x6E, 0xB4), (0x9E, 0xA6, 0xB2),
    (0xC6, 0xCC, 0xD6), (0xFF, 0xE0, 0x20), (0xFF, 0x88, 0x11),
    (0xF4, 0x18, 0x18),
)


def q28_clamp01(v: int) -> int:
    return 0 if v < 0 else (Q28_ONE if v > Q28_ONE else v)


def q28_mul(a: int, b: int) -> int:
    p = a * b
    if p >= 0:
        return (p + Q28_HALF) >> Q28_SHIFT
    return -(((-p) + Q28_HALF) >> Q28_SHIFT)


def q28_div(a: int, b: int) -> int:
    if b == 0:
        return 0
    neg = (a < 0) ^ (b < 0)
    na = -a if a < 0 else a
    nb = -b if b < 0 else b
    sh = Q28_SHIFT
    while sh > 0 and na >= (1 << (62 - sh)):
        nb >>= 1
        sh -= 1
    if nb == 0:
        return (-16 * Q28_ONE) if neg else (16 * Q28_ONE)
    v = ((na << sh) + (nb >> 1)) // nb
    return -v if neg else v


def q28_log2(x: int) -> int:
    if x <= 0:
        return -100 * Q28_ONE
    k = x.bit_length() - 1
    exp = k - Q28_SHIFT
    m = (x >> (k - Q28_SHIFT)) if k >= Q28_SHIFT else (x << (Q28_SHIFT - k))
    if m >= Q28_SQRT2:
        m >>= 1
        exp += 1
    t = q28_div(m - Q28_ONE, m + Q28_ONE)
    t2 = q28_mul(t, t)
    poly = q28_mul(38347923, t2) + 53687091
    poly = q28_mul(poly, t2) + 89478485
    poly = q28_mul(poly, t2) + Q28_ONE
    return (exp << Q28_SHIFT) + q28_mul(Q28_2_OV_LN2, q28_mul(t, poly))


def q28_exp2(x: int) -> int:
    if x < -28 * Q28_ONE:
        return 0
    if x > 14 * Q28_ONE:
        x = 14 * Q28_ONE
    k = ((x + Q28_HALF) >> Q28_SHIFT) if x >= 0 else -(((-x) + Q28_HALF) >> Q28_SHIFT)
    f = x - (k << Q28_SHIFT)
    u = q28_mul(f, Q28_LN2)
    p = q28_mul(u, 372827) + 2236962
    p = q28_mul(p, u) + 11184811
    p = q28_mul(p, u) + 44739243
    p = q28_mul(p, u) + 134217728
    p = q28_mul(p, u) + Q28_ONE
    p = q28_mul(p, u) + Q28_ONE
    if k >= 0:
        return p << k
    s = -k
    if s > 34:
        return 0
    return (p + (1 << (s - 1))) >> s


def q28_pow(base: int, exp_q28: int) -> int:
    if base <= 0:
        return 0
    return q28_exp2(q28_mul(exp_q28, q28_log2(base)))


def u8_to_q28(c: int) -> int:
    return ((c << Q28_SHIFT) + 127) // 255


def slog3_to_lin_q28(x: int) -> int:
    c = q28_mul(x, Q28_1023)
    if c >= Q28_SLOG3_CUT:
        e = q28_mul(c - Q28_SLOG3_420, Q28_SLOG3_EXP)
        v = q28_mul(q28_exp2(e), Q28_019) - Q28_001
        return v if v > 0 else 0
    v = q28_mul(c - Q28_SLOG3_95, Q28_SLOG3_LIN)
    return v if v > 0 else 0


def sg3c_to_709_soft_q28(r: int, g: int, b: int) -> tuple[int, int, int]:
    r7 = q28_mul(436730352, r) + q28_mul(-144992329, g) + q28_mul(-23302586, b)
    g7 = q28_mul(-47919890, r) + q28_mul( 380625617, g) + q28_mul(-64270266, b)
    b7 = q28_mul(-11928226, r) + q28_mul( -52591874, g) + q28_mul(332955556, b)
    m = max(r7, g7, b7)
    if m <= 268:
        return (0, 0, 0)
    th, lim = 228170138, 40265318
    out = []
    for ch in (r7, g7, b7):
        d = q28_div(m - ch, m)
        if d > th:
            e = d - th
            d = th + q28_div(q28_mul(lim, e), lim + e)
        v = q28_mul(m, Q28_ONE - d)
        out.append(v if v > 0 else 0)
    return (out[0], out[1], out[2])


def bt709_oetf_q28(v: int) -> int:
    v = q28_clamp01(v)
    if v < 4831838:
        return q28_mul(1207959552, v)
    return q28_clamp01(q28_mul(295010566, q28_pow(v, 120795955)) - 26575110)


def eval_subtractive_print_q28(r7: int, g7: int, b7: int, sp: dict) -> tuple[int, int, int]:
    sc = sp["exp_scale"]
    mn = sp["m_neg"]
    e = []
    for c in range(3):
        v = q28_mul(mn[c * 3 + 0], r7) + q28_mul(mn[c * 3 + 1], g7) + q28_mul(mn[c * 3 + 2], b7)
        v = q28_mul(sc, v)
        e.append(2684 if v < 2684 else v)

    d_min = sp["d_min"]
    d_max = sp["d_max"]
    d_span = d_max - d_min
    gam = sp["gamma"]
    piv = sp["pivot"]

    cmy = []
    for c in range(3):
        st = q28_log2(q28_mul(e[c], Q28_INV18))
        arg = q28_mul(gam, st - piv)
        cmy.append(d_min + q28_div(d_span, Q28_ONE + q28_exp2(arg)))

    md = sp["m_dye"]
    d_eff = [
        q28_mul(md[c * 3 + 0], cmy[0]) + q28_mul(md[c * 3 + 1], cmy[1]) + q28_mul(md[c * 3 + 2], cmy[2])
        for c in range(3)
    ]

    t_min = q28_exp2(q28_mul(Q28_LOG2_10_NEG, d_max))
    t_max = q28_exp2(q28_mul(Q28_LOG2_10_NEG, d_min))
    inv_span = q28_div(Q28_ONE, t_max - t_min)

    o = []
    for c in range(3):
        tr = q28_exp2(q28_mul(Q28_LOG2_10_NEG, d_eff[c]))
        lin = q28_clamp01(q28_mul(tr - t_min, inv_span))
        lin = q28_clamp01(q28_mul(lin, sp["wp_rgb"][c]))
        o.append(bt709_oetf_q28(lin))

    y = q28_mul(57069378, o[0]) + q28_mul(191985038, o[1]) + q28_mul(19381040, o[2])
    sh = Q28_ONE - q28_mul(y, 697932186)
    sh = q28_mul(sh, y) if sh > 0 else 0
    hi = q28_mul(y - 134217728, 536870912)
    hi = q28_mul(hi, Q28_ONE - y) if hi > 0 else 0

    return (
        q28_clamp01(o[0] + q28_mul(sp["sh_rgb"][0], sh) + q28_mul(sp["hi_rgb"][0], hi)),
        q28_clamp01(o[1] + q28_mul(sp["sh_rgb"][1], sh) + q28_mul(sp["hi_rgb"][1], hi)),
        q28_clamp01(o[2] + q28_mul(sp["sh_rgb"][2], sh) + q28_mul(sp["hi_rgb"][2], hi)),
    )


def eval_builtin_rgb_q28(lut_id: int, r: int, g: int, b: int) -> tuple[int, int, int]:
    if lut_id == 6:  # Astro Night Red
        y = q28_clamp01(q28_mul(57069378, r) + q28_mul(191985038, g) + q28_mul(19381040, b))
        y8 = y * 255
        if y8 < 16 * Q28_ONE:
            r8 = 12 * Q28_ONE + y8 * 3
        elif y8 < 64 * Q28_ONE:
            r8 = 60 * Q28_ONE + ((y8 - 16 * Q28_ONE) * 7) // 4
        elif y8 < 160 * Q28_ONE:
            r8 = 144 * Q28_ONE + ((y8 - 64 * Q28_ONE) * 2) // 3
        else:
            r8 = 208 * Q28_ONE + ((y8 - 160 * Q28_ONE) * 32) // 95
        if r8 > 240 * Q28_ONE:
            r8 = 240 * Q28_ONE
        return ((r8 + 127) // 255, 0, 0)

    if lut_id == 5:  # IRE Spectrum
        y = q28_clamp01(q28_mul(57069378, r) + q28_mul(191985038, g) + q28_mul(19381040, b))
        band = 12
        for k in range(12):
            hit = (y <= IRESPEC_THRESH_Q28[k]) if k in (5, 7) else (y < IRESPEC_THRESH_Q28[k])
            if hit:
                band = k
                break
        c = IRESPEC_RGB8[band]
        return (u8_to_q28(c[0]), u8_to_q28(c[1]), u8_to_q28(c[2]))

    if lut_id == 1:  # ARRI False Color
        y = q28_mul(57069378, r) + q28_mul(191985038, g) + q28_mul(19381040, b)
        if y < 26843546:
            return (u8_to_q28(91), 0, u8_to_q28(128))
        if y < 53687091:
            return (0, u8_to_q28(40), u8_to_q28(200))
        if y < 80530637:
            return (0, u8_to_q28(168), u8_to_q28(232))
        if 102005473 <= y <= 118111601:
            return (u8_to_q28(34), u8_to_q28(197), u8_to_q28(94))
        if 131533373 <= y <= 147639501:
            return (u8_to_q28(244), u8_to_q28(114), u8_to_q28(182))
        if y >= 228170138:
            return (u8_to_q28(239), u8_to_q28(32), u8_to_q28(32))
        if y >= 209379656:
            return (u8_to_q28(250), u8_to_q28(204), u8_to_q28(21))
        gv = q28_clamp01(y)
        return (gv, gv, gv)

    rl = slog3_to_lin_q28(r)
    gl = slog3_to_lin_q28(g)
    bl = slog3_to_lin_q28(b)

    if lut_id == 0:  # EL Zone S-Log3
        y = q28_mul(57733971, rl) + q28_mul(237583768, gl) + q28_mul(-26882283, bl)
        y_fb = q28_mul(19381040, bl)
        if y < y_fb:
            y = y_fb
        if y <= 268:
            return (0, 0, 0)
        stops = q28_log2(q28_mul(y, Q28_INV18))
        zone = 14
        for z in range(14):
            if stops < ELZ_THRESH_Q28[z]:
                zone = z
                break
        return ELZ_RGB_Q28[zone]

    r7, g7, b7 = sg3c_to_709_soft_q28(rl, gl, bl)

    if lut_id == 2:
        return eval_subtractive_print_q28(r7, g7, b7, PRINT_SPECS[0])
    if lut_id == 7:
        return eval_subtractive_print_q28(r7, g7, b7, PRINT_SPECS[1])
    if lut_id == 8:
        return eval_subtractive_print_q28(r7, g7, b7, PRINT_SPECS[2])
    if lut_id == 9:
        return eval_subtractive_print_q28(r7, g7, b7, PRINT_SPECS[3])

    if lut_id == 3:  # ARRI Reveal 709
        y = q28_mul(57079847, r7) + q28_mul(191976717, g7) + q28_mul(19378892, b7)
        if y <= 27:
            return (0, 0, 0)
        yp = q28_pow(y, 429496730)
        den = q28_pow(Q28_ONE + yp, 167772160)
        y_tm = q28_div(y, den)
        sc = q28_div(y_tm, y)
        ds = q28_clamp01(q28_mul(y_tm - 166429983, 706409095))
        ds = q28_mul(q28_mul(ds, ds), 147639501)
        rs = q28_mul(r7, sc)
        gs = q28_mul(g7, sc)
        bs = q28_mul(b7, sc)
        m_out = max(rs, gs, bs)
        if m_out > Q28_ONE and m_out > y_tm + 1024:
            req = q28_clamp01(q28_div(m_out - Q28_ONE, m_out - y_tm))
            if req > ds:
                ds = req
        om = Q28_ONE - ds
        return (
            bt709_oetf_q28(q28_mul(rs, om) + q28_mul(y_tm, ds)),
            bt709_oetf_q28(q28_mul(gs, om) + q28_mul(y_tm, ds)),
            bt709_oetf_q28(q28_mul(bs, om) + q28_mul(y_tm, ds)),
        )

    if lut_id == 10:  # Mono Clip Check
        y = q28_mul(57079847, r7) + q28_mul(191976717, g7) + q28_mul(19378892, b7)
        y_mono = 0
        if y > 27:
            yp = q28_pow(y, 335544320)
            den = q28_pow(Q28_ONE + yp, 214748365)
            y_mono = bt709_oetf_q28(q28_div(y, den))
        if y_mono < 8053064:
            return (u8_to_q28(0x14), u8_to_q28(0x48), u8_to_q28(0xF0))
        if y_mono > 252329329:
            return (u8_to_q28(0xE8), u8_to_q28(0x14), u8_to_q28(0x28))
        return (y_mono, y_mono, y_mono)

    # lut_id == 4: Kodak Tri-X 400
    y = q28_mul(102005473, r7) + q28_mul(134217728, g7) + q28_mul(32212255, b7)
    if y <= 27:
        return (0, 0, 0)
    yp = q28_pow(y, 397284475)
    v = q28_div(yp, yp + 64424509)
    bw = q28_clamp01(q28_mul(q28_pow(v, 134217728), 272461988) - 3221225)
    return (bw, bw, bw)


def synth_builtin_ipsx_q28(builtin_idx: int) -> bytes:
    """Exact bit-for-bit Python twin of C `mlut_synth_builtin_ipsx(builtin_idx, out_bin)`."""
    out = bytearray(IPSX_BIN_SIZE)
    pack_u16 = struct.Struct("<H").pack_into
    for r in range(20):
        xr = IPSX_KNOTS_Q28[r]
        r_par = (r & 1) << 2
        r_sub = (r >> 1) * 100
        for g in range(20):
            xg = IPSX_KNOTS_Q28[g]
            rg_par = r_par | ((g & 1) << 1)
            rg_sub = r_sub + (g >> 1) * 10
            for b in range(20):
                rgb = eval_builtin_rgb_q28(builtin_idx, xr, xg, IPSX_KNOTS_Q28[b])
                bank = rg_par | (b & 1)
                elem = rg_sub + (b >> 1)
                base_off = bank * 2000 + elem * 2
                for ch in (0, 1, 2):
                    val = q28_clamp01(rgb[ch])
                    q = (((val + 134) * 8192) + Q28_HALF) >> Q28_SHIFT
                    if q < 0:
                        q = 0
                    elif q > 8192:
                        q = 8192
                    pack_u16(out, ch * 16000 + base_off, q)
    struct.pack_into("<31I", out, IPSX_SRAM_SIZE, *IPSX_REG_WORDS)
    return bytes(out)
