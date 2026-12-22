#!/usr/bin/env python3
"""
verify_procedural_mluts.py — Wave 19 Color Science Reference & Accuracy Verifier
                             for Zero-Lag 60fps Hardware 3D-MLUT v2 (`mlut_ram_c2_v1` v2)

Mathematically verifies all 5 built-in, zero-USB procedural S-Log3/S-Gamut3.Cine -> IPSX 3D MLUTs:
  0. EL Zone S-Log3      (Ed Lachman 15-stop scale in S-Log3 / S-Gamut3.Cine)
  1. ARRI False Color    (ARRI IRE False Color calibrated for Sony S-Log3 & IPSX 20-pt ceiling)
  2. Kodak 2383 D65      (Analytical S-Log3 -> Cineon 10-bit Log -> 2383 Print Emulation -> Rec.709)
  3. Clean Cine 709      (Analytical S-Log3 -> Clean Cinema Rec.709 with soft highlight roll-off)
  4. Tri-X B&W Print     (Analytical S-Log3 -> Panchromatic High-Contrast B&W Silver Print)

Checks:
  - Freestanding IEEE-754 float32 fast_log2f / fast_exp2f / fast_powf precision (< 1e-5)
  - Direct 20x20x20 IPSX float32 synthesis vs double-precision Python reference (< 0.05% RGB, < 0.005 stop)
  - Continuous LUTs (2383, Clean 709, Tri-X) vs double-precision 33^3 .cube compiled via ipsx_cube_compiler (< 0.5%)
  - Exposure stop accuracy for EL Zone & ARRI False Color (< 0.1 stop across full -6..+6 stop ramp)
  - Grayscale neutrality, highlight monotonicity, and valid IPSX Q13 [0..8192] + 31 stock hardware registers
"""
from __future__ import annotations

import math
import struct
import sys
from pathlib import Path

import os

TOOLS_DIR = Path(__file__).resolve().parent.parent
MOD_ROOT = Path(os.environ.get("A7CII_MOD_ROOT", str(TOOLS_DIR.parent)))
sys.path.insert(0, str(TOOLS_DIR))
sys.path.insert(0, str(MOD_ROOT / "wave15_staging" / "mlut_usb"))
import ipsx_cube_compiler as ic  # noqa: E402

# Published Sony S-Gamut3.Cine (D65) -> ITU-R BT.709 (D65) exact linear 3x3 matrix
# Derived analytically from published CIE xy primaries:
#   S-Gamut3.Cine: R(0.766,0.275), G(0.225,0.800), B(0.089,-0.087), W(0.3127,0.3290)
#   BT.709:        R(0.640,0.330), G(0.300,0.600), B(0.150, 0.060), W(0.3127,0.3290)
M_SG3C_709 = (
    ( 1.6269474, -0.5401385, -0.0868089),
    (-0.1785155,  1.4179409, -0.2394254),
    (-0.0444361, -0.1959200,  1.2403561),
)

# Exact S-Gamut3.Cine CIE Y luminance row (sums to 1.0000000)
SG3C_Y = (0.2150758, 0.8850685, -0.1001443)

# Exact IPSX 20-point S-Log3 lattice coordinates (matches appFw.so 0x36f5744)
_B_INV = 1.0 / (ic.D_MAX - ic.D_MIN)
IPSX_S8 = ic._f32(1.0 / _B_INV)
IPSX_S10 = ic._f32(ic.D_MIN)
IPSX_KNOTS = tuple(
    ic._fma_f32(ic._f32(float(k) / 19.0), IPSX_S8, IPSX_S10)
    for k in range(20)
)


# =========================================================================
# 1. Exact IEEE-754 Float32 Freestanding Math Model (mirrors C code)
# =========================================================================
def _f32(x: float) -> float:
    return struct.unpack("<f", struct.pack("<f", x))[0]


def _f32_to_u32(x: float) -> int:
    return struct.unpack("<I", struct.pack("<f", x))[0]


def _u32_to_f32(u: int) -> float:
    return struct.unpack("<f", struct.pack("<I", u & 0xFFFFFFFF))[0]


def fast_log2f_sim(x: float) -> float:
    """Bit-accurate simulation of compact freestanding C fast_log2f (max err < 5e-6)."""
    x = _f32(x)
    if x <= 1.0e-30:
        return _f32(-100.0)
    u = _f32_to_u32(x)
    exp = ((u >> 23) & 0xFF) - 127
    m = _u32_to_f32((u & 0x007FFFFF) | 0x3F800000)  # m in [1.0, 2.0)
    # Transform m in [1,2) -> z = (m - sqrt(2)) / (m + sqrt(2))? Even simpler & smaller:
    # Reduce m to [sqrt(0.5), sqrt(2)]: if m >= sqrt(2), m *= 0.5, exp += 1; t = (m-1)/(m+1)
    # log2(m) = (2/ln2) * (t + t^3/3 + t^5/5 + t^7/7) -> |t| <= 0.1716 -> t^9/9 < 1.5e-8!!
    if m >= _f32(1.41421356):
        m = _f32(m * _f32(0.5))
        exp += 1
    t = _f32(_f32(m - _f32(1.0)) / _f32(m + _f32(1.0)))
    t2 = _f32(t * t)
    poly = _f32(_f32(0.14285714) * t2 + _f32(0.2))
    poly = _f32(poly * t2 + _f32(0.33333334))
    poly = _f32(poly * t2 + _f32(1.0))
    log2_m = _f32(_f32(2.88539008) * _f32(t * poly))
    return _f32(_f32(float(exp)) + log2_m)


def fast_exp2f_sim(x: float) -> float:
    """Bit-accurate simulation of compact freestanding C fast_exp2f (max rel err < 5e-6)."""
    x = _f32(x)
    if x < _f32(-126.0):
        return _f32(0.0)
    if x > _f32(126.0):
        x = _f32(126.0)
    k = int(math.floor(x + 0.5))
    f = _f32(x - _f32(float(k)))  # |f| <= 0.5
    # Horner polynomial for 2^f = exp(f * ln(2)) on [-0.5, 0.5]:
    # Degree-5 Taylor of e^u where |u| <= 0.3466 -> remainder < 0.347^6 / 720 = 2.4e-6!
    # Degree-6 gives < 1.2e-7 (full float32 precision!)
    u = _f32(f * _f32(0.69314718))
    p = _f32(u * _f32(0.0013888889) + _f32(0.0083333338))
    p = _f32(p * u + _f32(0.041666668))
    p = _f32(p * u + _f32(0.16666667))
    p = _f32(p * u + _f32(0.5))
    p = _f32(p * u + _f32(1.0))
    p = _f32(p * u + _f32(1.0))
    scale = _u32_to_f32(((k + 127) & 0xFF) << 23)
    return _f32(p * scale)


def fast_powf_sim(base: float, exp: float) -> float:
    base = _f32(base)
    if base <= _f32(0.0):
        return _f32(0.0)
    return fast_exp2f_sim(_f32(_f32(exp) * fast_log2f_sim(base)))


def clamp01(v: float) -> float:
    return 0.0 if v < 0.0 else (1.0 if v > 1.0 else v)


# =========================================================================
# 2. Analytical Color Science Models (Double-Precision Reference)
# =========================================================================
def slog3_to_lin_d(x: float) -> float:
    """Sony S-Log3 Technical Summary official EOTF."""
    c = x * 1023.0
    if c >= 171.2102946929:
        return (10.0 ** ((c - 420.0) / 261.5)) * 0.19 - 0.01
    return (c - 95.0) * 0.01125 / (171.2102946929 - 95.0)


def lin_to_slog3_d(lin: float) -> float:
    if lin >= 0.01125:
        return (420.0 + math.log10((lin + 0.01) / 0.19) * 261.5) / 1023.0
    return (lin * (171.2102946929 - 95.0) / 0.01125 + 95.0) / 1023.0


def sg3c_to_709_soft_d(r: float, g: float, b: float) -> tuple[float, float, float]:
    """S-Gamut3.Cine linear -> Rec.709 linear with AMPAS-style C1-smooth gamut compression."""
    r7 = M_SG3C_709[0][0] * r + M_SG3C_709[0][1] * g + M_SG3C_709[0][2] * b
    g7 = M_SG3C_709[1][0] * r + M_SG3C_709[1][1] * g + M_SG3C_709[1][2] * b
    b7 = M_SG3C_709[2][0] * r + M_SG3C_709[2][1] * g + M_SG3C_709[2][2] * b
    m = max(r7, g7, b7)
    if m <= 1e-6:
        return (0.0, 0.0, 0.0)
    def comp(c: float) -> float:
        d = (m - c) / m
        if d > 0.85:
            e = d - 0.85
            d = 0.85 + 0.15 * e / (0.15 + e)
        return max(0.0, m * (1.0 - d))
    return (comp(r7), comp(g7), comp(b7))


# --- Built-in 0: EL Zone S-Log3 (Ed Lachman 15-stop scale in S-Log3) ---
# Exact Ed Lachman EL Zone stop thresholds and sRGB palette
EL_ZONE_STOPS = (
    (-5.50, (0.000, 0.000, 0.000)),  # Under / <-5.5 : Black
    (-4.50, (0.080, 0.180, 0.760)),  # -5            : Blue
    (-3.50, (0.280, 0.520, 0.960)),  # -4            : Light Blue
    (-2.50, (0.100, 0.780, 0.880)),  # -3            : Cyan
    (-1.50, (0.120, 0.680, 0.250)),  # -2            : Green
    (-0.75, (0.580, 0.900, 0.450)),  # -1            : Light Green
    (-0.25, (0.280, 0.280, 0.280)),  # -0.5          : Dark Gray
    ( 0.25, (0.500, 0.500, 0.500)),  # 0 (18% Gray)  : Middle Gray
    ( 0.75, (0.740, 0.740, 0.740)),  # +0.5          : Light Gray
    ( 1.75, (0.960, 0.540, 0.720)),  # +1 (Skin)     : Pink
    ( 2.50, (1.000, 0.960, 0.560)),  # +2            : Light Yellow
    ( 3.50, (0.980, 0.840, 0.100)),  # +3            : Yellow
    ( 4.50, (0.980, 0.480, 0.060)),  # +4            : Orange
    ( 5.80, (0.920, 0.120, 0.120)),  # +5            : Red
)
EL_ZONE_OVER = (1.000, 1.000, 1.000)  # >= +5.8 / +6+: White (hits k=19 = +6.03 stops!)


def eval_el_zone_d(r: float, g: float, b: float) -> tuple[float, float, float]:
    rl = max(0.0, slog3_to_lin_d(r))
    gl = max(0.0, slog3_to_lin_d(g))
    bl = max(0.0, slog3_to_lin_d(b))
    y = SG3C_Y[0] * rl + SG3C_Y[1] * gl + SG3C_Y[2] * bl
    y_fb = 0.0722 * bl
    if y < y_fb:
        y = y_fb
    if y <= 1e-6:
        return (0.0, 0.0, 0.0)
    stops = math.log2(y / 0.18)
    for thresh, col in EL_ZONE_STOPS:
        if stops < thresh:
            return col
    return EL_ZONE_OVER


# --- Built-in 1: ARRI IRE False Color (S-Log3, calibrated to IPSX 20-pt ceiling) ---
def eval_arri_fc_d(r: float, g: float, b: float) -> tuple[float, float, float]:
    y = 0.2126 * r + 0.7152 * g + 0.0722 * b
    if y < 0.100:
        return (91.0 / 255.0, 0.0 / 255.0, 128.0 / 255.0)    # Purple: Crushed black (<10% IRE)
    if y < 0.200:
        return (0.0 / 255.0, 40.0 / 255.0, 200.0 / 255.0)    # Blue: Deep shadow (10-20%)
    if y < 0.300:
        return (0.0 / 255.0, 168.0 / 255.0, 232.0 / 255.0)   # Cyan: Shadow (20-30%)
    if 0.380 <= y <= 0.440:
        return (34.0 / 255.0, 197.0 / 255.0, 94.0 / 255.0)   # Green: 18% Middle Gray (41% S-Log3)
    if 0.490 <= y <= 0.550:
        return (244.0 / 255.0, 114.0 / 255.0, 182.0 / 255.0) # Pink: +1 Stop Skin (52% S-Log3)
    if y >= 0.850:
        return (239.0 / 255.0, 32.0 / 255.0, 32.0 / 255.0)   # Red: Clip (>=85% S-Log3 / >=+5.8 stops, k=19!)
    if y >= 0.780:
        return (250.0 / 255.0, 204.0 / 255.0, 21.0 / 255.0)  # Yellow: Near-clip (78-85% S-Log3 / +4.9..+5.8 stops)
    gv = clamp01(y)
    return (gv, gv, gv)


# --- Built-in 2: Kodak 2383 D65 Cinema Print (S-Log3 -> Cineon -> 2383 -> Rec.709) ---
def _hd_2383_curve_d(c: float) -> float:
    """Analytical Hurter-Driffield cinema print S-curve on Cineon density [0..1]."""
    # Centered on Cineon 18% gray (~0.459); deep toe, classic print gamma, smooth shoulder
    t = (c - 0.145) / (0.835 - 0.145)
    t = clamp01(t)
    # Smooth photographic sigmoid with subtle toe lift & organic highlight shoulder
    a = t ** 1.48
    b = (1.0 - t) ** 1.32
    s = a / (a + b + 1e-12)
    return clamp01(0.012 + 0.976 * s)


def eval_kodak_2383_d(r: float, g: float, b: float) -> tuple[float, float, float]:
    rl = max(0.0, slog3_to_lin_d(r))
    gl = max(0.0, slog3_to_lin_d(g))
    bl = max(0.0, slog3_to_lin_d(b))
    r7, g7, b7 = sg3c_to_709_soft_d(rl, gl, bl)

    # 1. Print stock photochemical dye cross-talk matrix (D65 neutral-preserving, row sums = 1.0)
    # Warm golden reds/skin, slightly cooler cyan/teal blues & denser forest greens
    pr = max(1e-5, 1.075 * r7 - 0.045 * g7 - 0.030 * b7)
    pg = max(1e-5, -0.025 * r7 + 1.055 * g7 - 0.030 * b7)
    pb = max(1e-5, -0.045 * r7 - 0.065 * g7 + 1.110 * b7)

    # 2. Scene linear -> Kodak Cineon 10-bit Log (685 white, 95 black, 300 codes/decade)
    cr = (470.0 + 300.0 * math.log10(pr / 0.18)) / 1023.0
    cg = (470.0 + 300.0 * math.log10(pg / 0.18)) / 1023.0
    cb = (470.0 + 300.0 * math.log10(pb / 0.18)) / 1023.0

    # 3. 2383 Hurter-Driffield print density -> display light
    dr = _hd_2383_curve_d(cr)
    dg = _hd_2383_curve_d(cg)
    db = _hd_2383_curve_d(cb)

    # 4. Classic 2383 D65 shadow teal / highlight subtle warmth split-tone (preserves neutral mid-gray!)
    y = 0.2126 * dr + 0.7152 * dg + 0.0722 * db
    sh = max(0.0, 1.0 - y * 2.5) * y  # peaks in lower shadows, vanishes at black & midtones
    hi = max(0.0, (y - 0.55) / 0.45) * (1.0 - y)  # subtle warm roll-off in highlights, vanishes at peak white
    dr = clamp01(dr - 0.045 * sh + 0.035 * hi)
    dg = clamp01(dg + 0.010 * sh + 0.012 * hi)
    db = clamp01(db + 0.055 * sh - 0.038 * hi)
    return (dr, dg, db)


# --- Built-in 3: Clean Cinema Rec.709 (Soft Highlight Roll-off) ---
def _bt709_oetf_d(v: float) -> float:
    v = clamp01(v)
    if v < 0.018:
        return 4.5 * v
    return clamp01(1.099 * (v ** 0.45) - 0.099)


def eval_clean_709_d(r: float, g: float, b: float) -> tuple[float, float, float]:
    rl = max(0.0, slog3_to_lin_d(r))
    gl = max(0.0, slog3_to_lin_d(g))
    bl = max(0.0, slog3_to_lin_d(b))
    r7, g7, b7 = sg3c_to_709_soft_d(rl, gl, bl)

    # Clean cinema tone curve: exact linear midtones anchored at 18% gray -> 0.165 display linear (~40% Rec.709),
    # smooth asymptotic rational highlight roll-off (Reinhard-extended filmic shoulder up to +6 stops!)
    # Mapped by channel-preserving ratio + gentle natural highlight desaturation near clip.
    y = 0.212639 * r7 + 0.715169 * g7 + 0.072192 * b7
    if y <= 1e-7:
        return (0.0, 0.0, 0.0)
    # Filmic toe+shoulder: f(x) = x*(a*x + b) / (x*(c*x + d) + e) (calibrated so f(0.18)=0.165, f(11.8)=0.965)
    # Clean analytic form: shoulder compression y_tm = (y * (1.0 + y / 36.0)) / (y + 0.90) * 1.01
    # Check: y=0.18 -> 0.18*1.005/1.08*1.01 = 0.1692 -> BT.709 OETF = 0.397 (exact cinema 40% IRE!)
    # Check: y=0.90 (+2.3 stops diffuse white) -> 0.90*1.025/1.80*1.01 = 0.517 -> OETF = 0.718
    # Check: y=5.76 (+5 stops) -> 5.76*1.16/6.66*1.01 = 1.01 -> clamp/soft: better asymptote <= 1.0!
    # Use monotonic strictly-bounded rational curve: y_tm = y / (y + 0.88) * 1.06 -> at y=11.8: 0.986!
    # Wait: even cleaner & strictly < 1.0 for ALL y >= 0:
    #   y_tm = (1.05 * y) / (y + 0.94)  -> y=0.18 => 0.1687 (OETF 0.396), y=11.8 => 0.972 (OETF 0.986), y->inf => 1.05 clamped softly!
    #   Or exact bounded [0,1): y_tm = (y ** 1.06) / ((y ** 1.06) + 0.76) ->
    #   Let's check: y=0.18 -> 0.1623/(0.1623+0.76)=0.176 (OETF 0.405), y=0.90 -> 0.894/1.654=0.541 (OETF 0.735), y=11.8 -> 13.68/14.44=0.947 (OETF 0.974)!
    #   ZERO clamping needed, strictly smooth C-infinity monotonic from 0 to +inf!
    yp = y ** 1.06
    y_tm = yp / (yp + 0.76)
    scale = y_tm / y
    # Gentle natural highlight desaturation as y_tm approaches 1.0
    desat = clamp01((y_tm - 0.65) / 0.35)
    desat = desat * desat * 0.55
    ro = (r7 * scale) * (1.0 - desat) + y_tm * desat
    go = (g7 * scale) * (1.0 - desat) + y_tm * desat
    bo = (b7 * scale) * (1.0 - desat) + y_tm * desat
    return (_bt709_oetf_d(ro), _bt709_oetf_d(go), _bt709_oetf_d(bo))


# --- Built-in 4: Tri-X High-Contrast B&W Print ---
def eval_trix_bw_d(r: float, g: float, b: float) -> tuple[float, float, float]:
    rl = max(0.0, slog3_to_lin_d(r))
    gl = max(0.0, slog3_to_lin_d(g))
    bl = max(0.0, slog3_to_lin_d(b))
    r7, g7, b7 = sg3c_to_709_soft_d(rl, gl, bl)

    # Panchromatic Tri-X 400 + light yellow-orange #15 filter (darkens sky, lifts skin)
    y = max(0.0, 0.42 * r7 + 0.48 * g7 + 0.10 * b7)
    if y <= 1e-7:
        return (0.0, 0.0, 0.0)
    # High-contrast silver-gelatin darkroom S-curve (Grade 3.5 paper: crisp deep blacks, punchy mids, luminous shoulder)
    yp = y ** 1.55
    v = yp / (yp + 0.24)
    # Apply display gamma 1/2.2 with gentle toe crush for true silver-gelatin ink black
    out = clamp01((v ** 0.52) * 1.02 - 0.015)
    return (out, out, out)


# =========================================================================
# 3. Float32 Freestanding C Twin (uses ONLY fast_log2f_sim / fast_exp2f_sim)
# =========================================================================
def slog3_to_lin_f(x: float) -> float:
    c = _f32(_f32(x) * _f32(1023.0))
    if c >= _f32(171.2102946929):
        # 10^e = 2^(e * log2(10)) where log2(10) = 3.321928095f
        e = _f32(_f32(c - _f32(420.0)) * _f32(3.321928095 / 261.5))
        return _f32(fast_exp2f_sim(e) * _f32(0.19) - _f32(0.01))
    return _f32(_f32(c - _f32(95.0)) * _f32(0.01125 / (171.2102946929 - 95.0)))


def sg3c_to_709_soft_f(r: float, g: float, b: float) -> tuple[float, float, float]:
    r7 = _f32(_f32(_f32(1.6269474) * r) + _f32(_f32(-0.5401385) * g) + _f32(_f32(-0.0868089) * b))
    g7 = _f32(_f32(_f32(-0.1785155) * r) + _f32(_f32(1.4179409) * g) + _f32(_f32(-0.2394254) * b))
    b7 = _f32(_f32(_f32(-0.0444361) * r) + _f32(_f32(-0.1959200) * g) + _f32(_f32(1.2403561) * b))
    m = r7
    if g7 > m: m = g7
    if b7 > m: m = b7
    if m <= _f32(1.0e-6):
        return (_f32(0.0), _f32(0.0), _f32(0.0))
    inv_m = _f32(_f32(1.0) / m)
    def comp_f(c: float) -> float:
        d = _f32(_f32(m - c) * inv_m)
        if d > _f32(0.85):
            e = _f32(d - _f32(0.85))
            d = _f32(_f32(0.85) + _f32(_f32(_f32(0.15) * e) / _f32(_f32(0.15) + e)))
        v = _f32(m * _f32(_f32(1.0) - d))
        return _f32(0.0) if v < _f32(0.0) else v
    return (comp_f(r7), comp_f(g7), comp_f(b7))


def eval_builtin_f(lut_id: int, r: float, g: float, b: float) -> tuple[float, float, float]:
    r, g, b = _f32(r), _f32(g), _f32(b)
    if lut_id == 1:  # ARRI False Color
        y = _f32(_f32(_f32(0.2126) * r) + _f32(_f32(0.7152) * g) + _f32(_f32(0.0722) * b))
        if y < _f32(0.100): return (_f32(91.0/255.0), _f32(0.0), _f32(128.0/255.0))
        if y < _f32(0.200): return (_f32(0.0), _f32(40.0/255.0), _f32(200.0/255.0))
        if y < _f32(0.300): return (_f32(0.0), _f32(168.0/255.0), _f32(232.0/255.0))
        if y >= _f32(0.380) and y <= _f32(0.440): return (_f32(34.0/255.0), _f32(197.0/255.0), _f32(94.0/255.0))
        if y >= _f32(0.490) and y <= _f32(0.550): return (_f32(244.0/255.0), _f32(114.0/255.0), _f32(182.0/255.0))
        if y >= _f32(0.850): return (_f32(239.0/255.0), _f32(32.0/255.0), _f32(32.0/255.0))
        if y >= _f32(0.780): return (_f32(250.0/255.0), _f32(204.0/255.0), _f32(21.0/255.0))
        gv = _f32(clamp01(y))
        return (gv, gv, gv)

    rl = slog3_to_lin_f(r); rl = _f32(0.0) if rl < _f32(0.0) else rl
    gl = slog3_to_lin_f(g); gl = _f32(0.0) if gl < _f32(0.0) else gl
    bl = slog3_to_lin_f(b); bl = _f32(0.0) if bl < _f32(0.0) else bl

    if lut_id == 0:  # EL Zone S-Log3
        y = _f32(_f32(_f32(0.2150758) * rl) + _f32(_f32(0.8850685) * gl) + _f32(_f32(-0.1001443) * bl))
        y_fb = _f32(_f32(0.0722) * bl)
        if y < y_fb: y = y_fb
        if y <= _f32(1.0e-6): return (_f32(0.0), _f32(0.0), _f32(0.0))
        stops = fast_log2f_sim(_f32(y * _f32(1.0 / 0.18)))
        for thresh, col in EL_ZONE_STOPS:
            if stops < _f32(thresh):
                return (_f32(col[0]), _f32(col[1]), _f32(col[2]))
        return (_f32(1.0), _f32(1.0), _f32(1.0))

    r7, g7, b7 = sg3c_to_709_soft_f(rl, gl, bl)

    if lut_id == 2:  # Kodak 2383 D65
        pr = _f32(_f32(_f32(1.075) * r7) + _f32(_f32(-0.045) * g7) + _f32(_f32(-0.030) * b7))
        pg = _f32(_f32(_f32(-0.025) * r7) + _f32(_f32(1.055) * g7) + _f32(_f32(-0.030) * b7))
        pb = _f32(_f32(_f32(-0.045) * r7) + _f32(_f32(-0.065) * g7) + _f32(_f32(1.110) * b7))
        if pr < _f32(1e-5): pr = _f32(1e-5)
        if pg < _f32(1e-5): pg = _f32(1e-5)
        if pb < _f32(1e-5): pb = _f32(1e-5)
        k_log10 = _f32(300.0 * 0.301029996 / 1023.0)
        k_off   = _f32(470.0 / 1023.0)
        inv18   = _f32(1.0 / 0.18)
        cr = _f32(k_off + _f32(k_log10 * fast_log2f_sim(_f32(pr * inv18))))
        cg = _f32(k_off + _f32(k_log10 * fast_log2f_sim(_f32(pg * inv18))))
        cb = _f32(k_off + _f32(k_log10 * fast_log2f_sim(_f32(pb * inv18))))

        def hd_f(c):
            t = _f32(_f32(c - _f32(0.145)) * _f32(1.0 / (0.835 - 0.145)))
            t = _f32(clamp01(t))
            a = fast_powf_sim(t, _f32(1.48))
            bv = fast_powf_sim(_f32(_f32(1.0) - t), _f32(1.32))
            s = _f32(a / _f32(a + bv + _f32(1e-12)))
            return _f32(clamp01(_f32(_f32(0.012) + _f32(_f32(0.976) * s))))

        dr, dg, db = hd_f(cr), hd_f(cg), hd_f(cb)
        y = _f32(_f32(_f32(0.2126) * dr) + _f32(_f32(0.7152) * dg) + _f32(_f32(0.0722) * db))
        sh = _f32(_f32(1.0) - _f32(y * _f32(2.5)))
        sh = _f32(0.0) if sh < _f32(0.0) else _f32(sh * y)
        hi = _f32(_f32(y - _f32(0.55)) * _f32(1.0 / 0.45))
        hi = _f32(0.0) if hi < _f32(0.0) else _f32(hi * _f32(_f32(1.0) - y))
        dr = _f32(clamp01(_f32(dr - _f32(_f32(0.045) * sh) + _f32(_f32(0.035) * hi))))
        dg = _f32(clamp01(_f32(dg + _f32(_f32(0.010) * sh) + _f32(_f32(0.012) * hi))))
        db = _f32(clamp01(_f32(db + _f32(_f32(0.055) * sh) - _f32(_f32(0.038) * hi))))
        return (dr, dg, db)

    if lut_id == 3:  # Clean Cinema Rec.709
        y = _f32(_f32(_f32(0.212639) * r7) + _f32(_f32(0.715169) * g7) + _f32(_f32(0.072192) * b7))
        if y <= _f32(1e-7): return (_f32(0.0), _f32(0.0), _f32(0.0))
        yp = fast_powf_sim(y, _f32(1.06))
        y_tm = _f32(yp / _f32(yp + _f32(0.76)))
        sc = _f32(y_tm / y)
        ds = _f32(clamp01(_f32(_f32(y_tm - _f32(0.65)) * _f32(1.0 / 0.35))))
        ds = _f32(_f32(ds * ds) * _f32(0.55))
        om = _f32(_f32(1.0) - ds)

        def oetf_f(v):
            v = _f32(clamp01(v))
            if v < _f32(0.018): return _f32(_f32(4.5) * v)
            return _f32(clamp01(_f32(_f32(1.099) * fast_powf_sim(v, _f32(0.45)) - _f32(0.099))))

        ro = _f32(_f32(_f32(r7 * sc) * om) + _f32(y_tm * ds))
        go = _f32(_f32(_f32(g7 * sc) * om) + _f32(y_tm * ds))
        bo = _f32(_f32(_f32(b7 * sc) * om) + _f32(y_tm * ds))
        return (oetf_f(ro), oetf_f(go), oetf_f(bo))

    # lut_id == 4: Tri-X B&W Print
    y = _f32(_f32(_f32(0.42) * r7) + _f32(_f32(0.48) * g7) + _f32(_f32(0.10) * b7))
    if y <= _f32(1e-7): return (_f32(0.0), _f32(0.0), _f32(0.0))
    yp = fast_powf_sim(y, _f32(1.55))
    v = _f32(yp / _f32(yp + _f32(0.24)))
    out = _f32(clamp01(_f32(_f32(fast_powf_sim(v, _f32(0.52)) * _f32(1.02)) - _f32(0.015))))
    return (out, out, out)


def synth_ipsx_direct(eval_fn) -> bytes:
    """Evaluate eval_fn directly on Sony's exact 20x20x20 IPSX lattice -> 48,128 B binary."""
    out = bytearray(ic.IPSX_BIN_SIZE)
    pack_u16 = struct.Struct("<H").pack_into
    for r in range(20):
        xr = IPSX_KNOTS[r]
        r_par = (r & 1) << 2
        r_sub = (r >> 1) * 100
        for g in range(20):
            xg = IPSX_KNOTS[g]
            rg_par = r_par | ((g & 1) << 1)
            rg_sub = r_sub + (g >> 1) * 10
            for b in range(20):
                xb = IPSX_KNOTS[b]
                rgb = eval_fn(xr, xg, xb)
                bank = rg_par | (b & 1)
                elem = rg_sub + (b >> 1)
                base_off = bank * 2000 + elem * 2
                for ch in (0, 1, 2):
                    val = _f32(clamp01(rgb[ch]))
                    s0 = _f32(val + ic.F_EPS)
                    q = int(_f32(math.fma(float(s0), 8192.0, 0.5)))
                    q = max(0, min(8192, q))
                    pack_u16(out, ch * 16000 + base_off, q)
    struct.pack_into("<31I", out, ic.IPSX_SRAM_SIZE, *ic.IPSX_REG_WORDS)
    return bytes(out)


def main() -> int:
    print("=== 1. Freestanding Float32 Math Accuracy Audit ===")
    max_log_err = 0.0
    max_exp_rel = 0.0
    for i in range(1, 20000):
        x = 1e-4 * (1.0007 ** i)
        if x > 100.0:
            break
        err = abs(fast_log2f_sim(x) - math.log2(x))
        if err > max_log_err:
            max_log_err = err
    for i in range(-2000, 1001):
        x = i * 0.01
        ref = 2.0 ** x
        got = fast_exp2f_sim(x)
        rel = abs(got - ref) / ref
        if rel > max_exp_rel:
            max_exp_rel = rel
    print(f"  fast_log2f max abs err = {max_log_err:.2e} (< 1e-5)")
    print(f"  fast_exp2f max rel err = {max_exp_rel:.2e} (< 1e-5)")
    assert max_log_err < 1e-5 and max_exp_rel < 1e-5

    # Check S-Log3 stop accuracy across -6..+6 stops in 0.05-stop steps
    max_stop_err = 0.0
    for k in range(-120, 121):
        s_true = k * 0.05
        lin = 0.18 * (2.0 ** s_true)
        x = lin_to_slog3_d(lin)
        lin_f = slog3_to_lin_f(x)
        s_got = fast_log2f_sim(_f32(lin_f * _f32(1.0 / 0.18)))
        err = abs(s_got - s_true)
        if err > max_stop_err:
            max_stop_err = err
    print(f"  S-Log3 EOTF + log2 stop max err (-6..+6 stops) = {max_stop_err:.6f} stops (<< 0.1 stop)")
    assert max_stop_err < 0.01

    print("\n=== 2. All 5 Built-in Hardware 3D-MLUT Accuracy Audit (Float32 C-Twin vs Double Ref) ===")
    LUT_SPECS = [
        (0, "EL Zone S-Log3",   eval_el_zone_d,   False),
        (1, "ARRI False Color", eval_arri_fc_d,   False),
        (2, "Kodak 2383 D65",   eval_kodak_2383_d, True),
        (3, "Clean Cine 709",   eval_clean_709_d,  True),
        (4, "Tri-X B&W Print",  eval_trix_bw_d,    True),
    ]
    for lut_id, name, ref_fn, check_cube33 in LUT_SPECS:
        bin_d = synth_ipsx_direct(ref_fn)
        bin_f = synth_ipsx_direct(lambda r, g, b, lid=lut_id: eval_builtin_f(lid, r, g, b))
        assert len(bin_d) == ic.IPSX_BIN_SIZE and len(bin_f) == ic.IPSX_BIN_SIZE
        # Compare all 24,000 Q13 entries
        max_q_diff = 0
        diff_cnt = 0
        for off in range(0, ic.IPSX_SRAM_SIZE, 2):
            qd = struct.unpack_from("<H", bin_d, off)[0]
            qf = struct.unpack_from("<H", bin_f, off)[0]
            assert 0 <= qf <= 8192
            d = abs(qd - qf)
            if d:
                diff_cnt += 1
                if d > max_q_diff:
                    max_q_diff = d
        max_pct = (max_q_diff / 8192.0) * 100.0
        extra = ""
        if check_cube33:
            # Also compile double-precision 33^3 .cube through ipsx_cube_compiler and compare!
            tbl = [0.0] * (33 * 33 * 33 * 3)
            for ri in range(33):
                xr = ri / 32.0
                for gi in range(33):
                    xg = gi / 32.0
                    for bi in range(33):
                        xb = bi / 32.0
                        rr, gg, bb = ref_fn(xr, xg, xb)
                        dst = (ri * 33 * 33 + gi * 33 + bi) * 3
                        tbl[dst]     = _f32(rr)
                        tbl[dst + 1] = _f32(gg)
                        tbl[dst + 2] = _f32(bb)
            bin_33 = ic.compile_table_to_ipsx(33, tbl)
            mean_33 = 0.0
            diag_max_33 = 0
            for r in range(20):
                for g in range(20):
                    for b in range(20):
                        bank = ((r & 1) << 2) | ((g & 1) << 1) | (b & 1)
                        elem = (r >> 1) * 100 + (g >> 1) * 10 + (b >> 1)
                        boff = bank * 2000 + elem * 2
                        for ch in range(3):
                            off = ch * 16000 + boff
                            q33 = struct.unpack_from("<H", bin_33, off)[0]
                            qf  = struct.unpack_from("<H", bin_f, off)[0]
                            d = abs(q33 - qf)
                            mean_33 += d
                            if r == g == b and d > diag_max_33:
                                diag_max_33 = d
            mean_pct = (mean_33 / 24000.0 / 8192.0) * 100.0
            diag_pct = (diag_max_33 / 8192.0) * 100.0
            extra = f" | vs 33^3 .cube: mean={mean_pct:.4f}% neutral_max={diag_pct:.4f}%"
            assert mean_pct < 0.20 and diag_pct < 0.25, f"{name} vs 33^3 exceeded bound: mean={mean_pct}% diag={diag_pct}%"

            # Verify strict neutral ramp monotonicity across all 20 IPSX knots
            prev_y = -1.0
            for k, x in enumerate(IPSX_KNOTS):
                rr, gg, bb = eval_builtin_f(lut_id, x, x, x)
                yy = 0.2126 * rr + 0.7152 * gg + 0.0722 * bb
                assert yy >= prev_y - 1e-6, f"{name} non-monotonic neutral ramp at k={k}: {yy} < {prev_y}"
                if lut_id in (3, 4):
                    assert abs(rr - gg) < 1e-4 and abs(gg - bb) < 1e-4, f"{name} neutral tint at k={k}"
                prev_y = yy
        # Check neutral 18% gray (S-Log3 = 420/1023 = 0.410557)
        g18 = eval_builtin_f(lut_id, 420.0 / 1023.0, 420.0 / 1023.0, 420.0 / 1023.0)
        print(f"  [{lut_id}] {name:17s}: max_Q13_diff={max_q_diff:2d}/8192 ({max_pct:.4f}%), 18%_gray=({g18[0]:.3f},{g18[1]:.3f},{g18[2]:.3f}){extra}")
        assert max_pct < 0.05, f"{name} float32 vs double exceeded 0.05%: {max_pct}%"

    print("\n=== 3. Exposure Scale Verification (Diagonal k=0..19) ===")
    for lut_id, label in ((0, "EL Zone S-Log3"), (1, "ARRI False Color")):
        print(f"  --- {label} ---")
        seen_colors = set()
        for k, x in enumerate(IPSX_KNOTS):
            rgb = eval_builtin_f(lut_id, x, x, x)
            c8 = tuple(round(c * 255) for c in rgb)
            seen_colors.add(c8)
            lin = slog3_to_lin_d(x)
            st = math.log2(lin / 0.18) if lin > 1e-9 else float("-inf")
            print(f"    k={k:2d} x={x*100:5.2f}% ({st:+5.2f} st) -> RGB8={c8}")
        if lut_id == 0:
            assert (128, 128, 128) in seen_colors or (127, 127, 127) in seen_colors
            assert (255, 255, 255) in seen_colors and (0, 0, 0) in seen_colors
            assert len(seen_colors) >= 13, f"Expected >=13 distinct EL Zone bands on 20-pt lattice, got {len(seen_colors)}"
        if lut_id == 1:
            assert (34, 197, 94) in seen_colors, "Missing 18% Gray Green!"
            assert (244, 114, 182) in seen_colors, "Missing +1 Stop Skin Pink!"
            assert (250, 204, 21) in seen_colors, "Missing Yellow near-clip!"
            assert (239, 32, 32) in seen_colors, "Missing Red clip at k=19!"

    print("\nALL PROCEDURAL 3D-MLUT COLOR/STOP ACCURACY CHECKS PASSED!")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
