#!/usr/bin/env python3
"""
spectral_bw_zone_luts.py — Wave 32 Leica Monochrom Spectral Glass B&W Filters,
                           Ansel Adams Zone System I-X & 14-Bit RAW Highlight Headroom
                           Sony Hardware IPSX 3D LUT Suite (Pure Python 3 Stdlib)

Compiles 6 zero-lag 60 fps 33^3 Adobe `.cube` + byte-exact 48,128 B (0xBC00) Sony
BIONZ XR IPSX hardware 3D LUTs for Sony ILCE-7CM2 (a7C II, Ver. 2.01) S-Log3 /
S-Gamut3.Cine, with optional cross-verification against `ipsx_cube_compiler.py`.

Included Hardware LUTs (6 total, zero new menus — loads directly into existing MLUT slots):
  1. a7cii_Mono_25A_Red_SLOG3    : Wratten 25A Red glass (dramatic black skies, luminous skin)
  2. a7cii_Mono_21_Orange_SLOG3  : Wratten 21 Orange (classic street/landscape haze cut)
  3. a7cii_Mono_8_Yellow_SLOG3   : Wratten 8 K2 Yellow (natural orthochromatic contrast)
  4. a7cii_Mono_11_Green_SLOG3   : Wratten 11 X1 Yellow-Green (Leica portrait & foliage separation)
  5. a7cii_ZoneSystem_IX_SLOG3   : Ansel Adams Zone System I-X 0.0 ms hardware exposure map
  6. a7cii_RAW_Headroom_SLOG3    : 14-Bit RAW Highlight Headroom Map (+0..+4 stops above Rec.709 clip)

Zero third-party dependencies (pure Python 3 stdlib), zero NVRAM/NAND touches.
"""
from __future__ import annotations

import argparse
from dataclasses import dataclass
import hashlib
import importlib.util
import json
import math
import os
from pathlib import Path
import struct
import sys
from typing import Any, Callable, Sequence

sys.dont_write_bytecode = True

LUT_SIZE = 33
IPSX_BIN_SIZE = 0xBC00   # 48,128 B
IPSX_SRAM_SIZE = 0xBB80  # 48,000 B

# Published Sony S-Gamut3.Cine (D65) -> ITU-R BT.709 (D65) exact CIE 1931 3x3 matrix
M_SG3C_709 = (
    ( 1.6269474, -0.5401385, -0.0868089),
    (-0.1785155,  1.4179409, -0.2394254),
    (-0.0444361, -0.1959200,  1.2403561),
)

# Exact Ver. 2.01 appFw.so IPSX 20^3 lattice bounds and 31-word register block
D_MAX = struct.unpack("<d", bytes.fromhex("594cf63fd5ceeb3f"))[0]  # 0.8689981698283972
D_MIN = struct.unpack("<d", bytes.fromhex("c6175f7cf1c5b73f"))[0]  # 0.09286412512218964
F_EPS = struct.unpack("<f", bytes.fromhex("bd370635"))[0]          # 4.999999987376214e-07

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

_PACK_F32 = struct.Struct("<f").pack
_UNPACK_F32 = struct.Struct("<f").unpack


def _f32(x: float) -> float:
    return _UNPACK_F32(_PACK_F32(x))[0]


if hasattr(math, "fma"):
    def _fma(a: float, b: float, c: float) -> float:
        return math.fma(a, b, c)
else:
    from decimal import Decimal as _Decimal

    def _fma(a: float, b: float, c: float) -> float:
        return float(_Decimal.from_float(a) * _Decimal.from_float(b) + _Decimal.from_float(c))


def _fma_f32(a: float, b: float, c: float) -> float:
    return _f32(_fma(a, b, c))


def _clamp01(v: float) -> float:
    return 0.0 if v < 0.0 else (1.0 if v > 1.0 else v)


def _lerp_rgb(
    a: tuple[float, float, float],
    b: tuple[float, float, float],
    t: float,
) -> tuple[float, float, float]:
    t = _clamp01(t)
    om = 1.0 - t
    return (
        _clamp01(a[0] * om + b[0] * t),
        _clamp01(a[1] * om + b[1] * t),
        _clamp01(a[2] * om + b[2] * t),
    )


# ---------------------------------------------------------------------------
# Colorimetry Primitives (Sony S-Log3 / S-Gamut3.Cine -> ITU-R BT.709)
# ---------------------------------------------------------------------------
def slog3_to_lin(x: float) -> float:
    """Published Sony S-Log3 10-bit code value -> scene linear reflectance."""
    c = x * 1023.0
    if c >= 171.2102946929:
        return max(0.0, (10.0 ** ((c - 420.0) / 261.5)) * 0.19 - 0.01)
    return max(0.0, (c - 95.0) * 0.01125 / (171.2102946929 - 95.0))


def lin_to_slog3(lin: float) -> float:
    """Published Sony scene linear reflectance -> S-Log3 normalized [0, 1]."""
    if lin >= 0.01125:
        return _clamp01((420.0 + math.log10((lin + 0.01) / 0.19) * 261.5) / 1023.0)
    return _clamp01((lin * (171.2102946929 - 95.0) / 0.01125 + 95.0) / 1023.0)


def sg3c_to_709_exact(r: float, g: float, b: float) -> tuple[float, float, float]:
    """Colorimetric exact S-Gamut3.Cine -> Rec.709 linear matrix with smooth gamut inset."""
    r7 = M_SG3C_709[0][0] * r + M_SG3C_709[0][1] * g + M_SG3C_709[0][2] * b
    g7 = M_SG3C_709[1][0] * r + M_SG3C_709[1][1] * g + M_SG3C_709[1][2] * b
    b7 = M_SG3C_709[2][0] * r + M_SG3C_709[2][1] * g + M_SG3C_709[2][2] * b
    mn = min(r7, g7, b7)
    if mn >= 0.0:
        return (r7, g7, b7)
    y = 0.212639 * r7 + 0.715169 * g7 + 0.072192 * b7
    if y <= 1e-7:
        return (0.0, 0.0, 0.0)
    t = y / (y - mn)
    return (
        max(0.0, y + (r7 - y) * t),
        max(0.0, y + (g7 - y) * t),
        max(0.0, y + (b7 - y) * t),
    )


def bt709_oetf(v: float) -> float:
    """Published ITU-R BT.709 Opto-Electronic Transfer Function."""
    v = _clamp01(v)
    if v < 0.018:
        return 4.5 * v
    return _clamp01(1.099 * (v ** 0.45) - 0.099)


def _silver_gelatin_curve(y_lin: float, gamma_grade: float, k_pivot: float) -> float:
    """Strictly monotonic Leica Monochrom / silver-gelatin H&D curve anchored to 18% middle gray."""
    if y_lin <= 1e-7:
        return 0.0
    c = (y_lin / 0.18) ** gamma_grade
    disp_lin = c / (c + k_pivot)
    return bt709_oetf(disp_lin)


# ---------------------------------------------------------------------------
# Spectral Glass B&W, Ansel Adams Zone System I-X & RAW Headroom Evaluators
# ---------------------------------------------------------------------------
def _make_wratten_bw_eval(
    weights: tuple[float, float, float],
    gamma_grade: float,
    k_pivot: float,
) -> Callable[[float, float, float], tuple[float, float, float]]:
    wr, wg, wb = weights

    def _eval(rl: float, gl: float, bl: float) -> tuple[float, float, float]:
        r7, g7, b7 = sg3c_to_709_exact(rl, gl, bl)
        y_f = max(0.0, wr * r7 + wg * g7 + wb * b7)
        bw = _silver_gelatin_curve(y_f, gamma_grade, k_pivot)
        return (bw, bw, bw)

    return _eval


# Ansel Adams Zone System I-X color bands anchored to Zone V = 18% middle gray (0.0 EV)
# Tuple: (ev_upper_edge, (R, G, B), zone_name)
ZONE_SYSTEM_PALETTE: tuple[tuple[float, tuple[float, float, float], str], ...] = (
    (-4.5, (0.03, 0.02, 0.06), "Zone 0 (Black Clip)"),
    (-3.5, (0.16, 0.08, 0.46), "Zone I (Near Black)"),
    (-2.5, (0.12, 0.28, 0.82), "Zone II (First Detail)"),
    (-1.5, (0.06, 0.64, 0.92), "Zone III (Shadow Texture)"),
    (-0.5, (0.08, 0.74, 0.56), "Zone IV (Open Shadow)"),
    ( 0.5, (0.16, 0.86, 0.24), "Zone V (18% Middle Gray)"),
    ( 1.5, (0.76, 0.88, 0.20), "Zone VI (Light Stone / Skin Shadow)"),
    ( 2.5, (0.98, 0.70, 0.22), "Zone VII (Luminous Skin)"),
    ( 3.5, (0.98, 0.42, 0.10), "Zone VIII (Highlight Texture)"),
    ( 5.0, (0.94, 0.16, 0.62), "Zone IX (Glare / Near White)"),
    (99.0, (0.98, 0.06, 0.12), "Zone X (Specular Clip)"),
)


def _eval_zone_system_ix(rl: float, gl: float, bl: float) -> tuple[float, float, float]:
    """Ansel Adams Zone System I-X hardware exposure map anchored to Zone V = 0.18 reflectance."""
    r7, g7, b7 = sg3c_to_709_exact(rl, gl, bl)
    y_lin = 0.212639 * r7 + 0.715169 * g7 + 0.072192 * b7
    if y_lin <= 1e-6:
        return ZONE_SYSTEM_PALETTE[0][1]
    ev = math.log2(y_lin / 0.18)

    # Smooth 0.06-EV micro-feather at zone boundaries for clean 20^3 IPSX tetrahedral hardware lookup
    feather = 0.06
    for idx, (edge, col, _name) in enumerate(ZONE_SYSTEM_PALETTE):
        if ev < edge - feather or idx == len(ZONE_SYSTEM_PALETTE) - 1:
            return col
        if ev < edge + feather:
            nxt = ZONE_SYSTEM_PALETTE[idx + 1][1]
            t = (ev - (edge - feather)) / (2.0 * feather)
            return _lerp_rgb(col, nxt, t)
    return ZONE_SYSTEM_PALETTE[-1][1]


# 14-Bit RAW Highlight Headroom Map above Rec.709 100% white (lin = 1.00)
RAW_HEADROOM_BANDS: tuple[tuple[float, tuple[float, float, float], str], ...] = (
    (1.0, (0.06, 0.82, 0.96), "+0..+1 EV above 709 (~3+ stops RAW headroom)"),
    (2.0, (0.14, 0.92, 0.42), "+1..+2 EV above 709 (~2 stops RAW headroom)"),
    (3.0, (0.98, 0.80, 0.10), "+2..+3 EV above 709 (~1 stop RAW headroom)"),
    (3.5, (0.98, 0.36, 0.06), "+3..+3.5 EV above 709 (<0.5 stop left)"),
    (99.0, (0.98, 0.06, 0.14), ">=+3.5 EV above 709 (Sensor / S-Log3 Clip)"),
)


def _eval_raw_headroom(rl: float, gl: float, bl: float) -> tuple[float, float, float]:
    """14-Bit RAW Highlight Headroom Map: subdued monochrome Rec.709 below clip,
    vivid stop-mapped headroom bands across S-Log3's top 4 stops above Rec.709 white."""
    r7, g7, b7 = sg3c_to_709_exact(rl, gl, bl)
    y_lin = 0.212639 * r7 + 0.715169 * g7 + 0.072192 * b7
    peak_ch = max(r7, g7, b7, y_lin)

    # Below Rec.709 1.0 white: clean subdued monochrome preview (0..0.72) so headroom pops clearly
    mono = bt709_oetf(min(1.0, max(0.0, y_lin))) * 0.72
    if peak_ch < 0.98:
        return (mono, mono, mono)

    stops_above_709 = math.log2(max(peak_ch, 1e-6))
    if stops_above_709 < 0.0:
        # Smooth transition from 0.98..1.00 linear white into +0..+1 EV Cyan
        t = (peak_ch - 0.98) / 0.02
        return _lerp_rgb((mono, mono, mono), RAW_HEADROOM_BANDS[0][1], t)

    feather = 0.05
    for idx, (edge, col, _desc) in enumerate(RAW_HEADROOM_BANDS):
        if stops_above_709 < edge - feather or idx == len(RAW_HEADROOM_BANDS) - 1:
            return col
        if stops_above_709 < edge + feather:
            nxt = RAW_HEADROOM_BANDS[idx + 1][1]
            t = (stops_above_709 - (edge - feather)) / (2.0 * feather)
            return _lerp_rgb(col, nxt, t)
    return RAW_HEADROOM_BANDS[-1][1]


@dataclass(frozen=True)
class SpectralLutSpec:
    stem: str
    title: str
    category: str
    description: str
    achromatic: bool
    evaluator: Callable[[float, float, float], tuple[float, float, float]]


LUT_SPECS: tuple[SpectralLutSpec, ...] = (
    SpectralLutSpec(
        stem="a7cii_Mono_25A_Red_SLOG3",
        title="Leica Mono 25A Red SLog3",
        category="spectral_bw",
        description="Wratten 25A Red glass (0.90R/0.09G/0.01B, 585nm cut): dramatic black skies, luminous skin",
        achromatic=True,
        evaluator=_make_wratten_bw_eval((0.90, 0.09, 0.01), gamma_grade=1.28, k_pivot=4.20),
    ),
    SpectralLutSpec(
        stem="a7cii_Mono_21_Orange_SLOG3",
        title="Leica Mono 21 Orange SLog3",
        category="spectral_bw",
        description="Wratten 21 Orange glass (0.64R/0.32G/0.04B): classic street & landscape punch",
        achromatic=True,
        evaluator=_make_wratten_bw_eval((0.64, 0.32, 0.04), gamma_grade=1.20, k_pivot=4.20),
    ),
    SpectralLutSpec(
        stem="a7cii_Mono_8_Yellow_SLOG3",
        title="Leica Mono 8 Yellow SLog3",
        category="spectral_bw",
        description="Wratten 8 K2 Yellow glass (0.40R/0.54G/0.06B): natural orthochromatic contrast",
        achromatic=True,
        evaluator=_make_wratten_bw_eval((0.40, 0.54, 0.06), gamma_grade=1.12, k_pivot=4.20),
    ),
    SpectralLutSpec(
        stem="a7cii_Mono_11_Green_SLOG3",
        title="Leica Mono 11 Green SLog3",
        category="spectral_bw",
        description="Wratten 11 X1 Yellow-Green (0.20R/0.68G/0.12B): portrait & foliage separation",
        achromatic=True,
        evaluator=_make_wratten_bw_eval((0.20, 0.68, 0.12), gamma_grade=1.14, k_pivot=4.20),
    ),
    SpectralLutSpec(
        stem="a7cii_ZoneSystem_IX_SLOG3",
        title="Ansel Adams Zone I-X SLog3",
        category="zone_system",
        description="Ansel Adams Zone System I-X 0.0 ms hardware exposure map anchored to Zone V 18% gray",
        achromatic=False,
        evaluator=_eval_zone_system_ix,
    ),
    SpectralLutSpec(
        stem="a7cii_RAW_Headroom_SLOG3",
        title="14-Bit RAW Headroom SLog3",
        category="raw_headroom",
        description="14-Bit RAW Highlight Headroom Map revealing stops above Rec.709 clip inside S-Log3 top 4 stops",
        achromatic=False,
        evaluator=_eval_raw_headroom,
    ),
)

LUT_SPEC_BY_STEM: dict[str, SpectralLutSpec] = {s.stem: s for s in LUT_SPECS}


# ---------------------------------------------------------------------------
# Adobe 33^3 .cube Generator & Built-In Bit-Exact Ver. 2.01 IPSX Compiler
# ---------------------------------------------------------------------------
def generate_cube_table(spec: SpectralLutSpec, size: int = LUT_SIZE) -> list[tuple[float, float, float]]:
    """Generate Adobe R-fastest 3D LUT triplet table [(r, g, b), ...] with exact S-Log3 axis."""
    denom = float(size - 1)
    lin_axis = [slog3_to_lin(i / denom) for i in range(size)]
    ev = spec.evaluator
    out: list[tuple[float, float, float]] = []
    append = out.append
    for bi in range(size):
        bl = lin_axis[bi]
        for gi in range(size):
            gl = lin_axis[gi]
            for ri in range(size):
                append(ev(lin_axis[ri], gl, bl))
    return out


def format_cube_text(spec: SpectralLutSpec, table: Sequence[tuple[float, float, float]], size: int = LUT_SIZE) -> str:
    lines = [
        "# Generated by Wave 32 Optical Craft & Zero-Bloat DP Toolkit (pure Python stdlib)",
        f"# Suite: {spec.category} | {spec.description}",
        "# Input: Sony S-Gamut3.Cine / S-Log3 | Target: ITU-R BT.709 / BIONZ XR IPSX 20^3 HW MLUT",
        f'TITLE "{spec.title}"',
        "DOMAIN_MIN 0.0 0.0 0.0",
        "DOMAIN_MAX 1.0 1.0 1.0",
        f"LUT_3D_SIZE {size}",
    ]
    lines.extend(f"{r:.6f} {g:.6f} {b:.6f}" for (r, g, b) in table)
    return "\n".join(lines) + "\n"


def _idx_calc(n: int, x: float) -> int:
    nm1 = n - 1
    d = float(nm1) * x
    if d < 0.0:
        d = 0.0
    elif d > 65535.0:
        d = 65535.0
    i = int(d)
    if i >= nm1:
        i = nm1
    return i


def _tetra_interp(
    d0: float, d1: float, d2: float,
    c000: float, c001: float, c010: float, c011: float,
    c100: float, c101: float, c110: float, c111: float,
    step: float,
) -> float:
    if d0 >= d1 and d1 >= d2:
        t = (d0 - d1) * c100
        t = _fma(step - d0, c000, t)
        t = _fma(d1 - d2, c110, t)
        t = _fma(d2, c111, t)
        return t / step
    if d0 >= d2 and d1 < d2:
        t = (d0 - d2) * c100
        t = _fma(c000, step - d0, t)
        t = _fma(d2 - d1, c101, t)
        t = _fma(d1, c111, t)
        return t / step
    if d0 < d1 and d0 > d2:
        t = (d0 - d2) * c110
        t = _fma(c000, step - d1, t)
        t = _fma(d1 - d0, c010, t)
        t = _fma(d2, c111, t)
        return t / step
    if d1 > d2 and d0 <= d2:
        t = (d1 - d2) * c010
        t = _fma(c000, step - d1, t)
        t = _fma(d2 - d0, c011, t)
        t = _fma(d0, c111, t)
        return t / step
    if d0 < d2 and d0 >= d1:
        t = (d2 - d0) * c001
        t = _fma(c000, step - d2, t)
        t = _fma(c101, d0 - d1, t)
        t = _fma(d1, c111, t)
        return t / step
    if d1 <= d2 and d0 < d1:
        t = (d2 - d1) * c001
        t = _fma(c000, step - d2, t)
        t = _fma(c011, d1 - d0, t)
        t = _fma(d0, c111, t)
        return t / step
    return 0.0


def compile_cube_text_to_ipsx_builtin(cube_text: str) -> bytes:
    """Bit-exact standalone Ver. 2.01 Sony IPSX 48,128 B hardware MLUT compiler."""
    n = -1
    triplets: list[tuple[float, float, float]] = []
    for raw_line in cube_text.splitlines():
        line = raw_line.strip()
        if not line or line.startswith("#") or line.startswith(("TITLE", "DOMAIN_MIN", "DOMAIN_MAX", "LUT_3D_INPUT_RANGE")):
            continue
        if line.startswith("LUT_3D_SIZE"):
            n = int(line.split()[1])
            continue
        parts = line.split()
        if len(parts) >= 3:
            triplets.append((_f32(float(parts[0])), _f32(float(parts[1])), _f32(float(parts[2]))))

    if n not in (17, 33) or len(triplets) != n * n * n:
        raise ValueError(f"Invalid .cube table: size={n}, triplets={len(triplets)}")

    n2 = n * n
    b_fastest = [0.0] * (n * n * n * 3)
    for idx, (rv, gv, bv) in enumerate(triplets):
        r = idx % n
        rem = idx // n
        g = rem % n
        b = rem // n
        dst = (r * n2 + g * n + b) * 3
        b_fastest[dst] = rv
        b_fastest[dst + 1] = gv
        b_fastest[dst + 2] = bv

    nm1 = n - 1
    nm1_f = float(nm1)
    step = 1.0 / nm1_f
    s8 = _f32(1.0 / (1.0 / (D_MAX - D_MIN)))
    s10 = _f32(D_MIN)
    f19 = _f32(19.0)

    grid_i0 = [0] * 20
    grid_i1 = [0] * 20
    grid_dx = [0.0] * 20
    for k in range(20):
        u = _f32(_f32(float(k)) / f19)
        x = _fma_f32(u, s8, s10)
        i0 = _idx_calc(n, x)
        i1 = i0 + 1 if i0 < nm1 else nm1
        grid_i0[k] = i0
        grid_i1[k] = i1
        grid_dx[k] = float(x) - (float(i0) / nm1_f)

    out = bytearray(IPSX_BIN_SIZE)
    pack_u16 = struct.Struct("<H").pack_into
    for r in range(20):
        r0, r1, dx = grid_i0[r], grid_i1[r], grid_dx[r]
        r0_off, r1_off = r0 * n2, r1 * n2
        r_par, r_sub = (r & 1) << 2, (r >> 1) * 100
        for g in range(20):
            g0, g1, dy = grid_i0[g], grid_i1[g], grid_dx[g]
            rg00, rg01 = r0_off + g0 * n, r0_off + g1 * n
            rg10, rg11 = r1_off + g0 * n, r1_off + g1 * n
            rg_par, rg_sub = r_par | ((g & 1) << 1), r_sub + (g >> 1) * 10
            for b in range(20):
                b0, b1, dz = grid_i0[b], grid_i1[b], grid_dx[b]
                p000, p001 = (rg00 + b0) * 3, (rg00 + b1) * 3
                p010, p011 = (rg01 + b0) * 3, (rg01 + b1) * 3
                p100, p101 = (rg10 + b0) * 3, (rg10 + b1) * 3
                p110, p111 = (rg11 + b0) * 3, (rg11 + b1) * 3
                base_off = (rg_par | (b & 1)) * 2000 + (rg_sub + (b >> 1)) * 2
                for ch in (0, 1, 2):
                    val = _f32(_tetra_interp(
                        dx, dy, dz,
                        b_fastest[p000 + ch], b_fastest[p001 + ch],
                        b_fastest[p010 + ch], b_fastest[p011 + ch],
                        b_fastest[p100 + ch], b_fastest[p101 + ch],
                        b_fastest[p110 + ch], b_fastest[p111 + ch],
                        step,
                    ))
                    if val > 1.0:
                        val = 1.0
                    elif val < 0.0:
                        val = 0.0
                    s0 = _f32(val + F_EPS)
                    q = int(_f32(_fma(float(s0), 8192.0, 0.5)))
                    q = 0 if q < 0 else (0xFFFF if q > 0xFFFF else q)
                    pack_u16(out, ch * 16000 + base_off, q)

    struct.pack_into("<31I", out, IPSX_SRAM_SIZE, *IPSX_REG_WORDS)
    return bytes(out)


def load_reference_ipsx_compiler(explicit_path: str | Path | None = None) -> Any | None:
    """Locate and import `ipsx_cube_compiler.py` if provided via CLI, env, or parent tree."""
    cands: list[Path] = []
    if explicit_path:
        cands.append(Path(explicit_path))
    env_p = os.environ.get("A7CII_IPSX_COMPILER")
    if env_p:
        cands.append(Path(env_p))
    here = Path(__file__).resolve().parent
    cands.extend([
        here / "ipsx_cube_compiler.py",
        here.parent / "ipsx_cube_compiler.py",
    ])
    for p in here.parents:
        cands.append(p / "tools" / "ipsx_cube_compiler.py")
        cands.append(p / "sony-a7cii-feature-research" / "tools" / "ipsx_cube_compiler.py")

    for cand in cands:
        if cand.is_file():
            spec = importlib.util.spec_from_file_location("_ref_ipsx_cube_compiler", str(cand))
            if spec and spec.loader:
                mod = importlib.util.module_from_spec(spec)
                spec.loader.exec_module(mod)
                return mod
    return None


def build_all_luts(
    out_dir: Path,
    ipsx_compiler_path: str | Path | None = None,
    require_ref_compiler: bool = False,
) -> dict[str, Any]:
    """Generate all 6 33^3 .cube + 48,128 B .ipsx files and verify byte-exact IPSX parity."""
    out_dir = Path(out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)
    ref_mod = load_reference_ipsx_compiler(ipsx_compiler_path)
    if require_ref_compiler and ref_mod is None:
        raise FileNotFoundError("Reference ipsx_cube_compiler.py not found (pass --ipsx-compiler)")

    entries: list[dict[str, Any]] = []
    for spec in LUT_SPECS:
        table = generate_cube_table(spec, LUT_SIZE)
        cube_text = format_cube_text(spec, table, LUT_SIZE)
        cube_path = out_dir / f"{spec.stem}.cube"
        ipsx_path = out_dir / f"{spec.stem}.ipsx"

        cube_bytes = cube_text.encode("utf-8")
        cube_path.write_bytes(cube_bytes)

        ipsx_builtin = compile_cube_text_to_ipsx_builtin(cube_text)
        assert len(ipsx_builtin) == IPSX_BIN_SIZE

        ref_verified = False
        if ref_mod is not None:
            ipsx_ref, n_ref, title_ref = ref_mod.compile_cube_file(cube_path)
            assert n_ref == LUT_SIZE, f"{spec.stem}: expected N={LUT_SIZE}, got {n_ref}"
            assert title_ref == spec.title, f"{spec.stem}: title mismatch {title_ref!r} vs {spec.title!r}"
            assert len(ipsx_ref) == IPSX_BIN_SIZE, f"{spec.stem}: IPSX size {len(ipsx_ref)} != {IPSX_BIN_SIZE}"
            assert ipsx_ref == ipsx_builtin, f"{spec.stem}: built-in vs reference IPSX compiler mismatch!"
            ipsx_blob = ipsx_ref
            ref_verified = True
        else:
            ipsx_blob = ipsx_builtin

        # Verify IPSX hardware register trailer (0xBB80..0xBBFF)
        regs = struct.unpack_from("<31I", ipsx_blob, IPSX_SRAM_SIZE)
        assert regs == IPSX_REG_WORDS, f"{spec.stem}: IPSX register block mismatch"
        assert ipsx_blob[IPSX_BIN_SIZE - 4 :] == b"\x00\x00\x00\x00"

        # Verify strict hardware achromaticity for the 4 Leica Monochrom spectral glass LUTs
        if spec.achromatic:
            ch_r = ipsx_blob[0:16000]
            ch_g = ipsx_blob[16000:32000]
            ch_b = ipsx_blob[32000:48000]
            assert ch_r == ch_g == ch_b, f"{spec.stem}: Monochrome IPSX channels R/G/B diverged!"

        ipsx_path.write_bytes(ipsx_blob)

        entries.append({
            "stem": spec.stem,
            "title": spec.title,
            "category": spec.category,
            "description": spec.description,
            "achromatic": spec.achromatic,
            "cube_file": cube_path.name,
            "cube_bytes": len(cube_bytes),
            "cube_sha256": hashlib.sha256(cube_bytes).hexdigest(),
            "ipsx_file": ipsx_path.name,
            "ipsx_bytes": len(ipsx_blob),
            "ipsx_sha256": hashlib.sha256(ipsx_blob).hexdigest(),
            "ref_ipsx_verified": ref_verified,
        })

    manifest = {
        "suite": "wave32_spectral_bw_zone_luts",
        "lut_3d_size": LUT_SIZE,
        "ipsx_bin_size": IPSX_BIN_SIZE,
        "ref_compiler_verified": ref_mod is not None,
        "count": len(entries),
        "luts": entries,
    }
    (out_dir / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8", newline="\n")
    return manifest


def main(argv: Sequence[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Compile Wave 32 Leica Monochrom Spectral Glass B&W & Zone System IPSX LUT Suite")
    ap.add_argument("--out-dir", type=Path, default=Path("luts"), help="Output directory for .cube + .ipsx + manifest.json")
    ap.add_argument("--ipsx-compiler", type=Path, default=None, help="Path to reference ipsx_cube_compiler.py")
    ap.add_argument("--require-ref", action="store_true", help="Fail if reference ipsx_cube_compiler.py is not found")
    args = ap.parse_args(argv)

    manifest = build_all_luts(args.out_dir, args.ipsx_compiler, require_ref_compiler=args.require_ref)
    for item in manifest["luts"]:
        tag = "REF-VERIFIED" if item["ref_ipsx_verified"] else "BUILTIN"
        print(f"  [{tag}] {item['ipsx_file']:36s} ({item['ipsx_bytes']:,} B) SHA-256: {item['ipsx_sha256']}")
    print(f"Compiled {manifest['count']} 33^3 .cube + 48,128 B IPSX hardware LUTs into {args.out_dir}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
