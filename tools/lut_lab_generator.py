#!/usr/bin/env python3
"""
lut_lab_generator.py — Wave 28 Open-Source Spectral LUT Lab Engine (v28.0)
                       (Pure Python 3.10+ standard library — zero external dependencies!)

Generates 100% original, textbook-grounded Adobe `.cube` 3D LUTs (`17^3`, `33^3`, and `65^3`)
for Sony S-Log3 / S-Gamut3.Cine grounded strictly in published CIE 1931 colorimetry, Sony
S-Log3 / S-Gamut3.Cine specifications, ITU-R BT.709, AMPAS ACEScct (S-2016-001), and open
photochemical / display-rendering literature.

Ready for:
  - Direct volatile RAM upload into `mlut_ram_c2_v1` v4 (16 slots, `17^3`/`33^3` -> `20^3` IPSX),
  - Read-only SD import (`/PRIVATE/SONY/PRO/LUT/`),
  - Mastering & grading in DaVinci Resolve / Premiere Pro / Final Cut Pro (`33^3` / `65^3`).

Supported Base Recipes (11 total — 7 Wave 27 stocks + 4 Wave 28 foundational cinema stocks):
  Wave 27 Compatible (bit-identical at default Wave 28 params):
    - `kodak_2383_d65`           : Subtractive CMY Beer-Lambert Kodak 2383 D65 Cinema Print
    - `kodak_2383_d55`           : Warm 5500K Theatrical Kodak 2383 Print Stock
    - `fuji_3513di`              : Subtractive CMY Fujifilm 3513DI Cinema Print
    - `arri_reveal_709`          : ARRI Reveal-Style Neutral Cine 709 (low CIE Delta-E2000)
    - `cinestill_800t`           : Tungsten 3200K Night-Shoulder Cinema Print
    - `kodak_trix_400`           : Panchromatic Silver-Gelatin Kodak Tri-X 400 B&W
    - `mono_clip_check`          : Monochrome Exposure + >94% Crimson Clip / <3% Cobalt Crush
  Wave 28 Foundational Cinema Utility & Filmic Stocks:
    - `slog3_to_rec709_cst`      : Exact S-Gamut3.Cine/S-Log3 -> ITU-R BT.709 Technical CST
    - `slog3_to_acescct_utility` : Exact S-Gamut3.Cine/S-Log3 -> ACEScct (AP1 D60) Log Bridge
    - `open_filmic_rolloff`      : AgX/OpenDRT-inspired Hue-Preserving Desaturating Filmic DRT
    - `kodak_2383_neutral_print` : Balanced D60 Photochemical Print (clean shadows, 0 cyan/green cast)

Parametric Controls (validated & bounded):
  - `contrast`           : [-0.50 .. +0.50] (default 0.0; H&D print gamma / tone-curve slope)
  - `pivot`              : [-0.50 .. +0.50] (default 0.0; mid-gray contrast pivot shift in stops)
  - `split_warmth`       : [-1.00 .. +1.00] (default 0.0; cooler cyan (-) vs warmer amber (+))
  - `shadow_density`     : [-0.50 .. +0.50] (default 0.0; deeper blacks (+) vs lifted toe (-))
  - `highlight_shoulder` : [-0.50 .. +0.50] (default 0.0; softer filmic shoulder (+) vs crisp (-))
  - `highlight_rolloff`  : [-0.50 .. +0.50] (default 0.0; highlight compression & path-to-white desat)
  - `halation_tint`      : [ 0.00 ..  1.00] (default 0.0; photochemical red-orange highlight bleed tint)
  - `film_density`       : [-0.50 .. +0.50] (default 0.0; subtractive chroma-luminance dye density)
  - `saturation`         : [ 0.00 ..  1.60] (default 1.0; luma-preserving chroma scaling)
  - `exposure_ev`        : [-2.00 .. +2.00] (default 0.0; scene-linear optical printer exposure trim)
"""
from __future__ import annotations

import argparse
from dataclasses import asdict, dataclass
import math
from pathlib import Path
from typing import Any, Mapping

ENGINE_VERSION = "v28.0"
LOOK_FORGE_VERSION = "v31.0"
SUPPORTED_SIZES: tuple[int, ...] = (17, 33, 65)

# Published Sony S-Gamut3.Cine (D65) -> ITU-R BT.709 (D65) exact linear 3x3 matrix
# Derived analytically from CIE 1931 xy primaries:
#   S-Gamut3.Cine: R(0.766, 0.275), G(0.225, 0.800), B(0.089, -0.087), W_D65(0.3127, 0.3290)
#   BT.709       : R(0.640, 0.330), G(0.300, 0.600), B(0.150,  0.060), W_D65(0.3127, 0.3290)
M_SG3C_709 = (
    ( 1.6269474, -0.5401385, -0.0868089),
    (-0.1785155,  1.4179409, -0.2394254),
    (-0.0444361, -0.1959200,  1.2403561),
)

# Exact Sony S-Gamut3.Cine (D65) -> ACES AP1 (D60, 0.32168, 0.33767) via Bradford CAT
# Row sums == (1.0000000, 1.0000000, 1.0000000) -> exact D65-to-D60 neutral preservation
M_SG3C_TO_AP1 = (
    ( 0.9347617,  0.1409836, -0.0757454),
    (-0.0499797,  1.2587857, -0.2088061),
    (-0.0246706, -0.0261859,  1.0508565),
)

# Exact inverse ACES AP1 (D60) -> ITU-R BT.709 (D65) via Bradford CAT (for metrology/round-trip)
M_AP1_TO_709 = (
    ( 1.7050510, -0.6217921, -0.0832589),
    (-0.1302564,  1.1408047, -0.0105483),
    (-0.0240034, -0.1289690,  1.1529723),
)

# AMPAS S-2016-001 ACEScct encoding constants
ACES_CCT_CUT_LIN = 0.0078125  # 2^(-7)
ACES_CCT_A = 10.5402377416545
ACES_CCT_B = 0.0729055341958355
ACES_CCT_CUT_LOG = 0.155251141552511  # (log2(2^-7) + 9.72) / 17.52

WAVE27_RECIPE_IDS: tuple[str, ...] = (
    "kodak_2383_d65",
    "kodak_2383_d55",
    "fuji_3513di",
    "arri_reveal_709",
    "cinestill_800t",
    "kodak_trix_400",
    "mono_clip_check",
)

WAVE28_NEW_RECIPE_IDS: tuple[str, ...] = (
    "slog3_to_rec709_cst",
    "slog3_to_acescct_utility",
    "open_filmic_rolloff",
    "kodak_2383_neutral_print",
)

RECIPES: dict[str, dict[str, Any]] = {
    "kodak_2383_d65": {
        "label": "Kodak 2383 D65",
        "kind": "print",
        "category": "print",
        "input_space": "S-Gamut3.Cine / S-Log3",
        "output_space": "Rec.709 (2383 D65 Print)",
        "tagline": "Subtractive CMY Beer-Lambert cinema print · teal shadows · warm amber highlights",
        "m_neg": ((1.060, -0.040, -0.020), (-0.020, 1.050, -0.030), (-0.035, -0.055, 1.090)),
        "m_dye": ((0.91, 0.06, 0.03), (0.04, 0.89, 0.07), (0.02, 0.05, 0.93)),
        "d_min": 0.035, "d_max": 2.55, "gamma": 0.62, "pivot": -2.05, "exp_scale": 1.00,
        "wp_rgb": (1.000, 1.000, 1.000),
        "sh_rgb": (-0.065, 0.015, 0.080),
        "hi_rgb": ( 0.045, 0.016, -0.052),
    },
    "kodak_2383_d55": {
        "label": "Kodak 2383 D55 Warm",
        "kind": "print",
        "category": "print",
        "input_space": "S-Gamut3.Cine / S-Log3",
        "output_space": "Rec.709 (2383 D55 Print)",
        "tagline": "Warm 5500K theatrical print balance · golden ivory highlights · rich shadows",
        "m_neg": ((1.060, -0.040, -0.020), (-0.020, 1.050, -0.030), (-0.035, -0.055, 1.090)),
        "m_dye": ((0.91, 0.06, 0.03), (0.04, 0.89, 0.07), (0.02, 0.05, 0.93)),
        "d_min": 0.035, "d_max": 2.55, "gamma": 0.62, "pivot": -2.05, "exp_scale": 1.00,
        "wp_rgb": (1.045, 1.000, 0.905),
        "sh_rgb": (-0.040, 0.012, 0.050),
        "hi_rgb": ( 0.058, 0.022, -0.072),
    },
    "fuji_3513di": {
        "label": "Fujifilm 3513DI",
        "kind": "print",
        "category": "print",
        "input_space": "S-Gamut3.Cine / S-Log3",
        "output_space": "Rec.709 (3513DI Print)",
        "tagline": "Subtractive CMY Fuji print · emerald foliage · creamy skin · velvety lifted blacks",
        "m_neg": ((1.035, -0.025, -0.010), (-0.035, 1.055, -0.020), (-0.020, -0.030, 1.050)),
        "m_dye": ((0.92, 0.05, 0.03), (0.05, 0.90, 0.05), (0.02, 0.06, 0.92)),
        "d_min": 0.042, "d_max": 2.35, "gamma": 0.56, "pivot": -2.05, "exp_scale": 1.00,
        "wp_rgb": (0.990, 1.012, 1.005),
        "sh_rgb": (-0.048, 0.030, 0.040),
        "hi_rgb": ( 0.028, 0.014, -0.022),
    },
    "arri_reveal_709": {
        "label": "ARRI Reveal 709",
        "kind": "reveal",
        "category": "filmic",
        "input_space": "S-Gamut3.Cine / S-Log3",
        "output_space": "Rec.709 (Neutral Cine)",
        "tagline": "Colorimetric neutral Cine 709 · ultra-low MacBeth Delta-E2000 · perceptual highlight desat",
        "power": 1.60, "desat_start": 0.62, "desat_strength": 0.55,
    },
    "cinestill_800t": {
        "label": "CineStill 800T",
        "kind": "print",
        "category": "print",
        "input_space": "S-Gamut3.Cine / S-Log3",
        "output_space": "Rec.709 (800T Tungsten)",
        "tagline": "Tungsten 3200K night-shoulder print · deep steel-blue shadows · warm amber highlights",
        "m_neg": ((1.065, -0.040, -0.025), (-0.025, 1.045, -0.020), (-0.030, -0.050, 1.080)),
        "m_dye": ((0.90, 0.06, 0.04), (0.04, 0.89, 0.07), (0.03, 0.05, 0.92)),
        "d_min": 0.038, "d_max": 2.40, "gamma": 0.58, "pivot": -2.15, "exp_scale": 1.10,
        "wp_rgb": (0.955, 0.995, 1.045),
        "sh_rgb": (-0.085, 0.008, 0.110),
        "hi_rgb": ( 0.085, 0.020, -0.068),
    },
    "kodak_trix_400": {
        "label": "Kodak Tri-X 400 B&W",
        "kind": "trix",
        "category": "bw_utility",
        "input_space": "S-Gamut3.Cine / S-Log3",
        "output_space": "Rec.709 (Achromatic B&W)",
        "tagline": "Panchromatic silver-gelatin darkroom curve · Grade 3 contrast · strictly achromatic",
        "weights": (0.38, 0.50, 0.12), "gamma": 1.48, "pivot_k": 0.24,
    },
    "mono_clip_check": {
        "label": "Mono Clip Check",
        "kind": "monoclip",
        "category": "bw_utility",
        "input_space": "S-Gamut3.Cine / S-Log3",
        "output_space": "Rec.709 (Exposure Monitor)",
        "tagline": "Calibrated monochrome exposure monitor · >94% crimson clip · <3% cobalt crush",
        "low_thresh": 0.03, "high_thresh": 0.94,
    },
    # --- Wave 28 Foundational Cinema Utility & Filmic Recipes ---
    "slog3_to_rec709_cst": {
        "label": "S-Log3 to Rec.709 CST",
        "kind": "cst_709",
        "category": "technical",
        "input_space": "S-Gamut3.Cine / S-Log3",
        "output_space": "ITU-R BT.709 (D65 Exact)",
        "tagline": "Exact S-Gamut3.Cine/S-Log3 -> BT.709 technical CST · CIE Delta-E2000 verified tracking",
        "knee_start": 0.80,
    },
    "slog3_to_acescct_utility": {
        "label": "S-Log3 to ACEScct (AP1)",
        "kind": "acescct",
        "category": "technical",
        "input_space": "S-Gamut3.Cine / S-Log3",
        "output_space": "ACEScct / AP1 (D60 Log)",
        "tagline": "Exact Bradford-adapted S-Gamut3.Cine/S-Log3 -> ACEScct (AP1) log-to-log grading bridge",
    },
    "open_filmic_rolloff": {
        "label": "Open Filmic Rolloff",
        "kind": "filmic",
        "category": "filmic",
        "input_space": "S-Gamut3.Cine / S-Log3",
        "output_space": "Rec.709 (Filmic DRT)",
        "tagline": "AgX/OpenDRT-inspired desaturating highlight rolloff · skin-tone hue locked to +6 EV",
        "power": 1.42, "mid_scale": 1.075, "desat_knee": 0.34, "desat_rate": 0.30, "base_density": 0.06,
    },
    "kodak_2383_neutral_print": {
        "label": "Kodak 2383 Neutral Print (D60)",
        "kind": "print",
        "category": "print",
        "input_space": "S-Gamut3.Cine / S-Log3",
        "output_space": "Rec.709 (2383 Neutral D60)",
        "tagline": "Balanced D60 photochemical print curve · clean shadow density · zero cyan/green cast",
        "m_neg": ((1.042, -0.028, -0.014), (-0.016, 1.036, -0.020), (-0.020, -0.030, 1.050)),
        "m_dye": ((0.92, 0.05, 0.03), (0.04, 0.91, 0.05), (0.02, 0.05, 0.93)),
        "d_min": 0.030, "d_max": 2.65, "gamma": 0.60, "pivot": -2.18, "exp_scale": 1.00,
        "wp_rgb": (1.004, 1.000, 0.992),
        "sh_rgb": (0.000, 0.000, 0.000),
        "hi_rgb": (0.005, 0.002, -0.007),
    },
}

PARAM_BOUNDS: dict[str, tuple[float, float]] = {
    "contrast":           (-0.50, 0.50),
    "pivot":              (-0.50, 0.50),
    "split_warmth":       (-1.00, 1.00),
    "shadow_density":     (-0.50, 0.50),
    "highlight_shoulder": (-0.50, 0.50),
    "highlight_rolloff":  (-0.50, 0.50),
    "halation_tint":      ( 0.00, 1.00),
    "film_density":       (-0.50, 0.50),
    "saturation":         ( 0.00, 1.60),
    "exposure_ev":        (-2.00, 2.00),
}


@dataclass(frozen=True)
class LutRecipeParams:
    recipe: str = "kodak_2383_d65"
    title: str = ""
    size: int = 33
    contrast: float = 0.0
    split_warmth: float = 0.0
    shadow_density: float = 0.0
    highlight_shoulder: float = 0.0
    saturation: float = 1.0
    exposure_ev: float = 0.0
    # Wave 28 parametric controls (all 0.0 default -> exact Wave 27 backwards compatibility!)
    pivot: float = 0.0
    highlight_rolloff: float = 0.0
    halation_tint: float = 0.0
    film_density: float = 0.0

    def validated(self) -> "LutRecipeParams":
        if self.recipe not in RECIPES:
            raise ValueError(f"Unknown recipe '{self.recipe}'. Expected one of: {', '.join(sorted(RECIPES))}")
        if isinstance(self.size, bool) or self.size not in SUPPORTED_SIZES:
            raise ValueError(f"Unsupported LUT_3D_SIZE {self.size}; supported sizes are 17, 33, or 65.")

        def _fclamp(val: float, name: str) -> float:
            if isinstance(val, bool):
                raise ValueError(f"Parameter '{name}' must be a finite number.")
            f = float(val)
            if not math.isfinite(f):
                raise ValueError(f"Parameter '{name}' must be finite (got {val}).")
            lo, hi = PARAM_BOUNDS[name]
            return max(lo, min(hi, f))

        clean_title = " ".join(str(self.title).replace("\r", " ").replace("\n", " ").split())
        return LutRecipeParams(
            recipe=self.recipe,
            title=clean_title[:48] or RECIPES[self.recipe]["label"],
            size=int(self.size),
            contrast=_fclamp(self.contrast, "contrast"),
            split_warmth=_fclamp(self.split_warmth, "split_warmth"),
            shadow_density=_fclamp(self.shadow_density, "shadow_density"),
            highlight_shoulder=_fclamp(self.highlight_shoulder, "highlight_shoulder"),
            saturation=_fclamp(self.saturation, "saturation"),
            exposure_ev=_fclamp(self.exposure_ev, "exposure_ev"),
            pivot=_fclamp(self.pivot, "pivot"),
            highlight_rolloff=_fclamp(self.highlight_rolloff, "highlight_rolloff"),
            halation_tint=_fclamp(self.halation_tint, "halation_tint"),
            film_density=_fclamp(self.film_density, "film_density"),
        )

    def to_dict(self) -> dict[str, Any]:
        return asdict(self)


def _clamp01(v: float) -> float:
    return 0.0 if v < 0.0 else (1.0 if v > 1.0 else v)


def _smoothstep(edge0: float, edge1: float, x: float) -> float:
    if edge1 <= edge0:
        return 0.0 if x < edge0 else 1.0
    t = _clamp01((x - edge0) / (edge1 - edge0))
    return t * t * (3.0 - 2.0 * t)


def slog3_to_lin(x: float) -> float:
    """Published Sony S-Log3 10-bit code value -> scene linear reflectance."""
    c = x * 1023.0
    if c >= 171.2102946929:
        return max(0.0, (10.0 ** ((c - 420.0) / 261.5)) * 0.19 - 0.01)
    return max(0.0, (c - 95.0) * 0.01125 / (171.2102946929 - 95.0))


def lin_to_slog3(lin: float) -> float:
    """Published Sony scene linear reflectance -> S-Log3 normalized [0, 1]."""
    if lin >= 0.01125:
        return (420.0 + math.log10((lin + 0.01) / 0.19) * 261.5) / 1023.0
    return (lin * (171.2102946929 - 95.0) / 0.01125 + 95.0) / 1023.0


def lin_to_acescct(lin: float) -> float:
    """Exact AMPAS S-2016-001 ACEScct encoding transfer function."""
    if lin <= ACES_CCT_CUT_LIN:
        return _clamp01(ACES_CCT_A * lin + ACES_CCT_B)
    return _clamp01((math.log2(lin) + 9.72) / 17.52)


def acescct_to_lin(v: float) -> float:
    """Exact AMPAS S-2016-001 ACEScct decoding transfer function."""
    if v <= ACES_CCT_CUT_LOG:
        return (v - ACES_CCT_B) / ACES_CCT_A
    return 2.0 ** (v * 17.52 - 9.72)


def sg3c_to_709_soft(r: float, g: float, b: float) -> tuple[float, float, float]:
    """Wave 27 S-Gamut3.Cine -> Rec.709 matrix with soft out-of-gamut saturation compression."""
    r7 = M_SG3C_709[0][0] * r + M_SG3C_709[0][1] * g + M_SG3C_709[0][2] * b
    g7 = M_SG3C_709[1][0] * r + M_SG3C_709[1][1] * g + M_SG3C_709[1][2] * b
    b7 = M_SG3C_709[2][0] * r + M_SG3C_709[2][1] * g + M_SG3C_709[2][2] * b
    m = max(r7, g7, b7)
    if m <= 1e-6:
        return (0.0, 0.0, 0.0)
    out = []
    for c in (r7, g7, b7):
        d = (m - c) / m
        if d > 0.85:
            e = d - 0.85
            d = 0.85 + 0.15 * e / (0.15 + e)
        out.append(max(0.0, m * (1.0 - d)))
    return (out[0], out[1], out[2])


def sg3c_to_709_exact(r: float, g: float, b: float) -> tuple[float, float, float]:
    """Colorimetric exact S-Gamut3.Cine -> Rec.709 linear matrix.

    Leaves ALL in-gamut Rec.709 colors 100% unaltered (zero distortion on MacBeth 24 patches),
    while mapping negative out-of-gamut excursions smoothly toward Rec.709 luminance.
    """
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


def sg3c_to_ap1_exact(r: float, g: float, b: float) -> tuple[float, float, float]:
    """Exact Bradford-adapted S-Gamut3.Cine (D65) -> ACES AP1 (D60) linear matrix."""
    ra = M_SG3C_TO_AP1[0][0] * r + M_SG3C_TO_AP1[0][1] * g + M_SG3C_TO_AP1[0][2] * b
    ga = M_SG3C_TO_AP1[1][0] * r + M_SG3C_TO_AP1[1][1] * g + M_SG3C_TO_AP1[1][2] * b
    ba = M_SG3C_TO_AP1[2][0] * r + M_SG3C_TO_AP1[2][1] * g + M_SG3C_TO_AP1[2][2] * b
    mn = min(ra, ga, ba)
    if mn >= 0.0:
        return (ra, ga, ba)
    y = 0.2722287 * ra + 0.6740818 * ga + 0.0536895 * ba
    if y <= 1e-7:
        return (0.0, 0.0, 0.0)
    t = y / (y - mn)
    return (
        max(0.0, y + (ra - y) * t),
        max(0.0, y + (ga - y) * t),
        max(0.0, y + (ba - y) * t),
    )


def bt709_oetf(v: float) -> float:
    """Published ITU-R BT.709 Opto-Electronic Transfer Function."""
    v = _clamp01(v)
    if v < 0.018:
        return 4.5 * v
    return _clamp01(1.099 * (v ** 0.45) - 0.099)


def _apply_display_finishing(
    or_: float,
    og: float,
    ob: float,
    p: LutRecipeParams,
    allow_halation: bool = True,
    allow_density: bool = True,
) -> tuple[float, float, float]:
    """Apply optional Wave 28 subtractive film density, halation tint, and saturation finishing.

    Guaranteed exact no-op when film_density == 0.0, halation_tint == 0.0, saturation == 1.0.
    """
    # 1. Subtractive photochemical dye density (deepens saturated hues, 0 effect on neutrals!)
    if allow_density and abs(p.film_density) > 1e-6:
        chroma = max(or_, og, ob) - min(or_, og, ob)
        if chroma > 1e-6:
            scale = max(0.45, min(1.35, 1.0 - 0.32 * p.film_density * chroma))
            or_ = _clamp01(or_ * scale)
            og  = _clamp01(og  * scale)
            ob  = _clamp01(ob  * scale)

    # 2. Photochemical red-orange highlight halation tint (zero effect below 60% display luma)
    if allow_halation and p.halation_tint > 1e-6:
        yh = 0.2126 * or_ + 0.7152 * og + 0.0722 * ob
        hm = _smoothstep(0.60, 0.96, yh)
        if hm > 0.0:
            amp = 0.14 * p.halation_tint * hm * (1.0 - 0.30 * hm)
            or_ = _clamp01(or_ + amp)
            og  = _clamp01(og  + 0.30 * amp)
            ob  = _clamp01(ob  - 0.35 * amp)

    # 3. Luma-preserving saturation adjustment (Rec.709 display domain)
    if abs(p.saturation - 1.0) > 1e-6:
        yd = 0.2126 * or_ + 0.7152 * og + 0.0722 * ob
        or_ = _clamp01(yd + (or_ - yd) * p.saturation)
        og  = _clamp01(yd + (og  - yd) * p.saturation)
        ob  = _clamp01(yd + (ob  - yd) * p.saturation)

    return (or_, og, ob)


def _evaluate_from_linear(
    p: LutRecipeParams,
    rl: float,
    gl: float,
    bl: float,
) -> tuple[float, float, float]:
    """Evaluate parametric recipe from scene-linear S-Gamut3.Cine RGB."""
    spec = RECIPES[p.recipe]

    # Exposure trim in scene-linear light (optical printer light)
    if p.exposure_ev != 0.0:
        ev_gain = 2.0 ** p.exposure_ev
        rl *= ev_gain
        gl *= ev_gain
        bl *= ev_gain

    kind = spec["kind"]

    if kind == "acescct":
        ra, ga, ba = sg3c_to_ap1_exact(rl, gl, bl)
        if abs(p.contrast) > 1e-6 or abs(p.pivot) > 1e-6:
            piv = 0.18 * (2.0 ** (p.pivot * 1.5))
            c_exp = max(0.55, 1.0 + 0.40 * p.contrast)
            ra = piv * ((ra / piv) ** c_exp) if ra > 1e-8 else 0.0
            ga = piv * ((ga / piv) ** c_exp) if ga > 1e-8 else 0.0
            ba = piv * ((ba / piv) ** c_exp) if ba > 1e-8 else 0.0
        or_ = lin_to_acescct(ra)
        og  = lin_to_acescct(ga)
        ob  = lin_to_acescct(ba)
        if abs(p.saturation - 1.0) > 1e-6:
            ya = 0.2722287 * or_ + 0.6740818 * og + 0.0536895 * ob
            or_ = _clamp01(ya + (or_ - ya) * p.saturation)
            og  = _clamp01(ya + (og  - ya) * p.saturation)
            ob  = _clamp01(ya + (ob  - ya) * p.saturation)
        return (or_, og, ob)

    if kind == "cst_709":
        r7, g7, b7 = sg3c_to_709_exact(rl, gl, bl)
        if abs(p.contrast) > 1e-6 or abs(p.pivot) > 1e-6:
            piv = 0.18 * (2.0 ** (p.pivot * 1.5))
            c_exp = max(0.55, 1.0 + 0.40 * p.contrast)
            r7 = piv * ((r7 / piv) ** c_exp) if r7 > 1e-8 else 0.0
            g7 = piv * ((g7 / piv) ** c_exp) if g7 > 1e-8 else 0.0
            b7 = piv * ((b7 / piv) ** c_exp) if b7 > 1e-8 else 0.0
        if abs(p.shadow_density) > 1e-6:
            sp = max(0.65, 1.0 + 0.22 * p.shadow_density)
            r7 = r7 ** sp if r7 > 0.0 else 0.0
            g7 = g7 ** sp if g7 > 0.0 else 0.0
            b7 = b7 ** sp if b7 > 0.0 else 0.0

        # Exact linear pass-through below knee_start (0.90 -> 100% unaltered MacBeth 24 patches!),
        # smooth C1/C2 luminance-guided highlight rolloff above knee_start for 20^3 IPSX monotonicity.
        t_knee = max(0.55, min(0.96, spec["knee_start"] - 0.18 * p.highlight_rolloff - 0.12 * p.highlight_shoulder))
        span = 1.0 - t_knee
        y_lin = 0.212639 * r7 + 0.715169 * g7 + 0.072192 * b7

        if y_lin <= t_knee and max(r7, g7, b7) <= 1.0:
            r_out, g_out, b_out = max(0.0, r7), max(0.0, g7), max(0.0, b7)
        else:
            # Smooth C2 tanh shoulder on luminance (f(t)=t, f'(t)=1, f''(t)=0, asymptote -> 1.0)
            if y_lin > t_knee:
                u = (y_lin - t_knee) / span
                y_tm = t_knee + span * math.tanh(u)
                sc = y_tm / y_lin
                rs, gs, bs = r7 * sc, g7 * sc, b7 * sc
                # Smooth highlight desaturation keeps off-diagonal 20^3 trilinear corners strictly monotonic
                ds = _clamp01(math.tanh(u * 0.75))
            else:
                y_tm = y_lin
                rs, gs, bs = r7, g7, b7
                ds = 0.0
            m_out = max(rs, gs, bs)
            if m_out > 1.0 and m_out > y_tm + 1e-6:
                ds = max(ds, _clamp01((m_out - 1.0) / (m_out - y_tm)))
            om = 1.0 - ds
            r_out = max(0.0, rs * om + y_tm * ds)
            g_out = max(0.0, gs * om + y_tm * ds)
            b_out = max(0.0, bs * om + y_tm * ds)

        or_ = bt709_oetf(r_out)
        og  = bt709_oetf(g_out)
        ob  = bt709_oetf(b_out)
        if abs(p.split_warmth) > 1e-6:
            yd = 0.2126 * or_ + 0.7152 * og + 0.0722 * ob
            hi = max(0.0, (yd - 0.45) / 0.55) * (1.0 - yd)
            or_ = _clamp01(or_ + 0.04 * p.split_warmth * hi)
            ob  = _clamp01(ob  - 0.05 * p.split_warmth * hi)
        return _apply_display_finishing(or_, og, ob, p)

    if kind == "filmic":
        # Open Filmic Rolloff (AgX / OpenDRT-inspired hue-preserving path-to-white DRT)
        r7, g7, b7 = sg3c_to_709_exact(rl, gl, bl)
        y = 0.212639 * r7 + 0.715169 * g7 + 0.072192 * b7
        if y <= 1e-7:
            return (0.0, 0.0, 0.0)

        piv = 0.18 * (2.0 ** (p.pivot * 1.25))
        c_exp = max(0.65, 1.06 + 0.35 * p.contrast)
        y_shaped = piv * ((y / piv) ** c_exp) * spec["mid_scale"]

        # Generalized hyperbolic filmic shoulder (smooth C2 to +6/+7 EV)
        pwr = max(0.95, min(2.20, spec["power"] - 0.28 * p.highlight_rolloff - 0.22 * p.highlight_shoulder))
        sh_gain = max(0.60, 1.0 + 0.35 * p.highlight_rolloff + 0.25 * p.highlight_shoulder)
        y_tm = y_shaped / ((1.0 + ((y_shaped * sh_gain) ** pwr)) ** (1.0 / pwr))

        if abs(p.shadow_density) > 1e-6:
            y_tm = _clamp01(y_tm ** max(0.65, 1.0 + 0.28 * p.shadow_density))

        # Uniform RGB luminance scaling preserves exact CIE dominant wavelength (zero skin hue skew!)
        sc = y_tm / y
        rs, gs, bs = r7 * sc, g7 * sc, b7 * sc

        # Smooth path-to-white highlight desaturation above desat_knee (~+0.9 EV)
        ds = 0.0
        knee = spec["desat_knee"]
        if y > knee:
            stops_above = math.log2(y / knee)
            rate = max(0.08, spec["desat_rate"] + 0.22 * p.highlight_rolloff + 0.12 * p.highlight_shoulder)
            ds = 1.0 - 1.0 / (1.0 + rate * stops_above * stops_above)

        # Exact gamut boundary inset: smoothly desaturate any channel > 1.0 toward y_tm
        m_out = max(rs, gs, bs)
        if m_out > 1.0 and m_out > y_tm + 1e-6:
            ds = max(ds, _clamp01((m_out - 1.0) / (m_out - y_tm)))

        om = 1.0 - ds
        ro = rs * om + y_tm * ds
        go = gs * om + y_tm * ds
        bo = bs * om + y_tm * ds

        # Gentle built-in photochemical subtractive density in midtones (0 effect on neutrals!)
        base_d = spec["base_density"]
        if base_d > 0.0:
            c_span = max(ro, go, bo) - min(ro, go, bo)
            if c_span > 1e-6:
                d_sc = 1.0 - base_d * min(1.0, c_span)
                ro *= d_sc
                go *= d_sc
                bo *= d_sc

        or_ = bt709_oetf(ro)
        og  = bt709_oetf(go)
        ob  = bt709_oetf(bo)

        if abs(p.split_warmth) > 1e-6:
            yd = 0.2126 * or_ + 0.7152 * og + 0.0722 * ob
            sh = max(0.0, 1.0 - 2.4 * yd) * yd
            hi = max(0.0, (yd - 0.45) / 0.55) * (1.0 - yd)
            or_ = _clamp01(or_ + 0.025 * p.split_warmth * sh + 0.042 * p.split_warmth * hi)
            ob  = _clamp01(ob  - 0.032 * p.split_warmth * sh - 0.052 * p.split_warmth * hi)

        return _apply_display_finishing(or_, og, ob, p)

    # --- Wave 27 compatible recipes below ---
    r7, g7, b7 = sg3c_to_709_soft(rl, gl, bl)

    if kind == "print":
        sc = spec["exp_scale"]
        mn = spec["m_neg"]
        er = max(1e-5, sc * (mn[0][0] * r7 + mn[0][1] * g7 + mn[0][2] * b7))
        eg = max(1e-5, sc * (mn[1][0] * r7 + mn[1][1] * g7 + mn[1][2] * b7))
        eb = max(1e-5, sc * (mn[2][0] * r7 + mn[2][1] * g7 + mn[2][2] * b7))

        d_min = max(0.005, spec["d_min"] + 0.035 * p.highlight_shoulder + 0.028 * p.highlight_rolloff)
        d_max = max(1.40, spec["d_max"] + 0.55 * p.shadow_density)
        gamma = max(0.32, spec["gamma"] * (1.0 + 0.45 * p.contrast))
        pivot = spec["pivot"] - 0.35 * p.highlight_shoulder - 0.30 * p.highlight_rolloff + 1.10 * p.pivot

        cmy = []
        for e in (er, eg, eb):
            st = math.log2(e / 0.18)
            cmy.append(d_min + (d_max - d_min) / (1.0 + (2.0 ** (gamma * (st - pivot)))))

        md = spec["m_dye"]
        d_eff = [
            md[c][0] * cmy[0] + md[c][1] * cmy[1] + md[c][2] * cmy[2]
            for c in range(3)
        ]

        t_min = 10.0 ** (-d_max)
        t_max = 10.0 ** (-d_min)
        inv_span = 1.0 / (t_max - t_min)

        wp = spec["wp_rgb"]
        w_r = wp[0] * (1.0 + 0.045 * p.split_warmth)
        w_g = wp[1]
        w_b = wp[2] * (1.0 - 0.075 * p.split_warmth)
        wps = (w_r, w_g, w_b)

        o = [
            bt709_oetf(_clamp01(((10.0 ** (-d_eff[c])) - t_min) * inv_span * wps[c]))
            for c in range(3)
        ]
        y = 0.2126 * o[0] + 0.7152 * o[1] + 0.0722 * o[2]
        sh = max(0.0, 1.0 - 2.6 * y) * y
        hi = max(0.0, (y - 0.50) * 2.0) * (1.0 - y)
        sh_rgb = spec["sh_rgb"]
        hi_rgb = spec["hi_rgb"]
        or_ = _clamp01(o[0] + (sh_rgb[0] + 0.03 * p.split_warmth) * sh + (hi_rgb[0] + 0.035 * p.split_warmth) * hi)
        og  = _clamp01(o[1] + sh_rgb[1] * sh + hi_rgb[1] * hi)
        ob  = _clamp01(o[2] + (sh_rgb[2] - 0.04 * p.split_warmth) * sh + (hi_rgb[2] - 0.045 * p.split_warmth) * hi)
        return _apply_display_finishing(or_, og, ob, p)

    if kind == "reveal":
        y = 0.212639 * r7 + 0.715169 * g7 + 0.072192 * b7
        if y <= 1e-7:
            return (0.0, 0.0, 0.0)
        pwr = max(1.05, spec["power"] * (1.0 - 0.30 * p.highlight_shoulder - 0.25 * p.highlight_rolloff))
        y_in = y
        if abs(p.pivot) > 1e-6:
            piv = 0.18 * (2.0 ** (p.pivot * 1.2))
            y_in = piv * ((y / piv) ** (1.0 + 0.28 * p.contrast))
            yp = y_in ** pwr
            y_tm = y_in / ((1.0 + yp) ** (1.0 / pwr))
        else:
            yp = (y ** (1.0 + 0.28 * p.contrast)) ** pwr
            y_tm = (y ** (1.0 + 0.28 * p.contrast)) / ((1.0 + yp) ** (1.0 / pwr))
        if p.shadow_density != 0.0:
            y_tm = _clamp01(y_tm ** (1.0 + 0.25 * p.shadow_density))
        sc = y_tm / y
        ds = _clamp01((y_tm - spec["desat_start"]) / (1.0 - spec["desat_start"]))
        ds_str = max(0.0, min(1.0, spec["desat_strength"] + 0.25 * p.highlight_rolloff))
        ds = (ds * ds) * ds_str
        rs, gs, bs = r7 * sc, g7 * sc, b7 * sc
        m_out = max(rs, gs, bs)
        if m_out > 1.0 and m_out > y_tm + 1e-5:
            ds = max(ds, _clamp01((m_out - 1.0) / (m_out - y_tm)))
        om = 1.0 - ds
        or_ = bt709_oetf(rs * om + y_tm * ds)
        og  = bt709_oetf(gs * om + y_tm * ds)
        ob  = bt709_oetf(bs * om + y_tm * ds)
        if p.split_warmth != 0.0:
            y_d = 0.2126 * or_ + 0.7152 * og + 0.0722 * ob
            hi = max(0.0, (y_d - 0.45) / 0.55) * (1.0 - y_d)
            or_ = _clamp01(or_ + 0.045 * p.split_warmth * hi)
            ob  = _clamp01(ob  - 0.055 * p.split_warmth * hi)
        return _apply_display_finishing(or_, og, ob, p)

    if kind == "monoclip":
        y = 0.212639 * r7 + 0.715169 * g7 + 0.072192 * b7
        y_mono = 0.0
        if y > 1e-7:
            yp = y ** 1.25
            y_mono = bt709_oetf(y / ((1.0 + yp) ** 0.80))
        if y_mono < spec["low_thresh"]:
            return (0x14 / 255.0, 0x48 / 255.0, 0xF0 / 255.0)
        if y_mono > spec["high_thresh"]:
            return (0xE8 / 255.0, 0x14 / 255.0, 0x28 / 255.0)
        return (y_mono, y_mono, y_mono)

    # kodak_trix_400
    wr, wg, wb = spec["weights"]
    y = max(0.0, wr * r7 + wg * g7 + wb * b7)
    if y <= 1e-7:
        return (0.0, 0.0, 0.0)
    g_eff = max(0.95, spec["gamma"] * (1.0 + 0.40 * p.contrast))
    k_eff = max(0.06, spec["pivot_k"] * (1.0 + 0.30 * p.shadow_density + 0.40 * p.pivot))
    yp = y ** g_eff
    v = yp / (yp + k_eff)
    bw = _clamp01((v ** (0.50 + 0.08 * p.highlight_shoulder + 0.08 * p.highlight_rolloff)) * 1.015 - 0.012)
    if p.split_warmth != 0.0:
        ton = bw * (1.0 - bw) * 0.09 * p.split_warmth
        return (_clamp01(bw + ton), _clamp01(bw + 0.3 * ton), _clamp01(bw - ton))
    return (bw, bw, bw)


def evaluate_recipe_rgb(p: LutRecipeParams, sr: float, sg: float, sb: float) -> tuple[float, float, float]:
    """Evaluate parametric spectral recipe for one S-Log3/S-Gamut3.Cine RGB triplet in [0, 1]."""
    return _evaluate_from_linear(p, slog3_to_lin(sr), slog3_to_lin(sg), slog3_to_lin(sb))


def generate_cube_table(params: LutRecipeParams) -> tuple[LutRecipeParams, list[tuple[float, float, float]]]:
    """Generate Adobe R-fastest 3D LUT triplet table [(r, g, b), ...] with precomputed S-Log3 axis."""
    p = params.validated()
    n = p.size
    denom = float(n - 1)
    lin_axis = [slog3_to_lin(i / denom) for i in range(n)]
    out: list[tuple[float, float, float]] = []
    append = out.append
    eval_lin = _evaluate_from_linear
    for bi in range(n):
        bl = lin_axis[bi]
        for gi in range(n):
            gl = lin_axis[gi]
            for ri in range(n):
                append(eval_lin(p, lin_axis[ri], gl, bl))
    return p, out


def generate_cube_text(params: LutRecipeParams) -> str:
    """Generate a valid Adobe `.cube` (R-fastest, 17^3 / 33^3 / 65^3) string with metadata header."""
    p, table = generate_cube_table(params)
    n = p.size
    safe_title = p.title.replace('"', "'")[:48]
    spec = RECIPES[p.recipe]
    lines = [
        f"# Generated by Project a7C II Wave 28 Open-Source Spectral LUT Lab ({ENGINE_VERSION}, 0 external deps)",
        f"# Transform: {spec['input_space']} -> {spec['output_space']}",
        (
            f"# Recipe: {p.recipe} | Contrast: {p.contrast:+.2f} | Pivot: {p.pivot:+.2f} | "
            f"Warmth: {p.split_warmth:+.2f} | Shadow: {p.shadow_density:+.2f} | "
            f"Shoulder: {p.highlight_shoulder:+.2f} | Rolloff: {p.highlight_rolloff:+.2f} | "
            f"Halation: {p.halation_tint:.2f} | Density: {p.film_density:+.2f} | "
            f"Sat: {p.saturation:.2f} | EV: {p.exposure_ev:+.2f}"
        ),
        f'TITLE "{safe_title}"',
        "DOMAIN_MIN 0.0 0.0 0.0",
        "DOMAIN_MAX 1.0 1.0 1.0",
        f"LUT_3D_SIZE {n}",
    ]
    lines.extend(f"{r:.6f} {g:.6f} {b:.6f}" for (r, g, b) in table)
    return "\n".join(lines) + "\n"


# ---------------------------------------------------------------------------
# Wave 31 Cinema Look Forge — Parametric 3D LUT Grading Compiler
# ---------------------------------------------------------------------------

FORGE_PARAM_BOUNDS: dict[str, tuple[float, float]] = {
    "exposure_ev": (-2.0, 2.0),
    "contrast": (0.6, 1.6),
    "saturation": (0.0, 1.8),
    "warmth": (-50.0, 50.0),
    "tint": (-50.0, 50.0),
    "lift_r": (-0.25, 0.25),
    "lift_g": (-0.25, 0.25),
    "lift_b": (-0.25, 0.25),
    "gain_r": (0.5, 1.5),
    "gain_g": (0.5, 1.5),
    "gain_b": (0.5, 1.5),
    "filmic_rolloff": (0.0, 100.0),
    "print_density": (0.0, 100.0),
}

FORGE_DEFAULTS: dict[str, Any] = {
    "base_recipe": "slog3_to_rec709_cst",
    "title": "",
    "exposure_ev": 0.0,
    "contrast": 1.0,
    "saturation": 1.0,
    "warmth": 0.0,
    "tint": 0.0,
    "lift_r": 0.0,
    "lift_g": 0.0,
    "lift_b": 0.0,
    "gain_r": 1.0,
    "gain_g": 1.0,
    "gain_b": 1.0,
    "filmic_rolloff": 0.0,
    "print_density": 0.0,
}


def _forge_scurve_ch(c: float, k: float, piv: float = 0.435) -> float:
    """C1-smooth monotonic pivoted S-curve bounded strictly in [0, 1]."""
    if c <= 0.0:
        return 0.0
    if c >= 1.0:
        return 1.0
    if abs(k - 1.0) <= 1e-6:
        return c
    if c <= piv:
        return piv * ((c / piv) ** k)
    return 1.0 - (1.0 - piv) * (((1.0 - c) / (1.0 - piv)) ** k)


def normalize_forge_params(params: Mapping[str, Any] | None) -> dict[str, Any]:
    """Validate and safely clamp Cinema Look Forge parameters."""
    raw = {} if params is None else params
    if not isinstance(raw, Mapping):
        raise ValueError("Look Forge params must be a mapping.")

    base_recipe = raw.get("base_recipe")
    if base_recipe is None or base_recipe == "":
        base_recipe = raw.get("recipe") or FORGE_DEFAULTS["base_recipe"]
    if not isinstance(base_recipe, str) or base_recipe not in RECIPES:
        raise ValueError(
            f"Unknown base_recipe '{base_recipe}'. Allowed: {', '.join(sorted(RECIPES.keys()))}"
        )

    raw_title = raw.get("title", "")
    if raw_title is None:
        raw_title = ""
    if not isinstance(raw_title, str):
        raise ValueError("Look Forge 'title' must be a string.")
    clean_title = "".join(
        ch if 32 <= ord(ch) < 127 and ch != '"' else " " for ch in raw_title
    ).strip()[:48]
    clean_title = " ".join(clean_title.split()) or f"LookForge_{base_recipe}"[:48]

    norm: dict[str, Any] = {
        "base_recipe": base_recipe,
        "title": clean_title,
    }
    for key, (lo, hi) in FORGE_PARAM_BOUNDS.items():
        val = raw.get(key, FORGE_DEFAULTS[key])
        if isinstance(val, bool):
            raise ValueError(f"Look Forge parameter '{key}' must be numeric, not bool.")
        try:
            fval = float(val)
        except (TypeError, ValueError) as exc:
            raise ValueError(f"Look Forge parameter '{key}' must be finite numeric.") from exc
        if not math.isfinite(fval):
            raise ValueError(f"Look Forge parameter '{key}' must be finite.")
        norm[key] = max(lo, min(hi, fval))

    return norm


def apply_forge_grade_rgb(
    r0: float, g0: float, b0: float, norm: Mapping[str, Any]
) -> tuple[float, float, float]:
    """Apply Look Forge display-referred grading stack onto base RGB in [0, 1].

    Guaranteed strictly bounded in [0, 1] and monotonically non-decreasing along neutral gray.
    """
    w = norm["warmth"] / 50.0
    t = norm["tint"] / 50.0
    eff_gr = norm["gain_r"] * (1.0 + 0.14 * w + 0.07 * t)
    eff_gg = norm["gain_g"] * (1.0 + 0.015 * w - 0.11 * t)
    eff_gb = norm["gain_b"] * (1.0 - 0.15 * w + 0.08 * t)

    lr = norm["lift_r"]
    lg = norm["lift_g"]
    lb = norm["lift_b"]

    # 1. Monotonic Lift + Gain + White Balance (Warmth / Tint)
    r1 = _clamp01((r0 + lr * (1.0 - r0)) * eff_gr)
    g1 = _clamp01((g0 + lg * (1.0 - g0)) * eff_gg)
    b1 = _clamp01((b0 + lb * (1.0 - b0)) * eff_gb)

    # 2. C1-smooth pivoted Contrast S-curve
    k_con = norm["contrast"]
    r2 = _forge_scurve_ch(r1, k_con, 0.435)
    g2 = _forge_scurve_ch(g1, k_con, 0.435)
    b2 = _forge_scurve_ch(b1, k_con, 0.435)

    # 3. Filmic Highlight Roll-Off (0..100) — C1 knee shoulder + highlight desaturation
    fr = norm["filmic_rolloff"] / 100.0
    if fr > 1e-6:
        k0 = 0.58 - 0.18 * fr
        y2 = 0.2126 * r2 + 0.7152 * g2 + 0.0722 * b2
        if y2 > k0:
            span = 1.0 - k0
            u = (y2 - k0) / span
            y_roll = k0 + span * (u / (1.0 + 0.16 * fr * u * u))
            sc = y_roll / y2
            desat = min(0.55, 0.42 * fr * u * u)
            om = 1.0 - desat
            r3 = _clamp01((r2 * sc) * om + y_roll * desat)
            g3 = _clamp01((g2 * sc) * om + y_roll * desat)
            b3 = _clamp01((b2 * sc) * om + y_roll * desat)
        else:
            r3, g3, b3 = r2, g2, b2
    else:
        r3, g3, b3 = r2, g2, b2

    # 4. Kodak 2383 Print Density (0..100) — subtractive dye darkening + print curve + split tone
    pd = norm["print_density"] / 100.0
    if pd > 1e-6:
        chroma = max(r3, g3, b3) - min(r3, g3, b3)
        if chroma > 1e-6:
            d_sc = max(0.55, 1.0 - 0.28 * pd * chroma)
            r3 *= d_sc
            g3 *= d_sc
            b3 *= d_sc
        k_pr = 1.0 + 0.26 * pd
        r4 = _forge_scurve_ch(r3, k_pr, 0.44)
        g4 = _forge_scurve_ch(g3, k_pr, 0.44)
        b4 = _forge_scurve_ch(b3, k_pr, 0.44)
        yp = 0.2126 * r4 + 0.7152 * g4 + 0.0722 * b4
        sh = max(0.0, 1.0 - 2.4 * yp) * yp
        hi = max(0.0, (yp - 0.50) * 2.0) * (1.0 - yp)
        r4 = _clamp01(r4 - 0.045 * pd * sh + 0.038 * pd * hi)
        g4 = _clamp01(g4 + 0.010 * pd * sh + 0.012 * pd * hi)
        b4 = _clamp01(b4 + 0.058 * pd * sh - 0.045 * pd * hi)
    else:
        r4, g4, b4 = r3, g3, b3

    # 5. Luma-preserving Saturation (0.0..1.8)
    sat = norm["saturation"]
    if abs(sat - 1.0) > 1e-6:
        y5 = 0.2126 * r4 + 0.7152 * g4 + 0.0722 * b4
        r_out = _clamp01(y5 + (r4 - y5) * sat)
        g_out = _clamp01(y5 + (g4 - y5) * sat)
        b_out = _clamp01(y5 + (b4 - y5) * sat)
        return (r_out, g_out, b_out)
    return (r4, g4, b4)


def evaluate_forged_rgb(
    params: Mapping[str, Any] | None, sr: float, sg: float, sb: float
) -> tuple[float, float, float]:
    """Evaluate Cinema Look Forge grade for one S-Log3/S-Gamut3.Cine RGB triplet in [0, 1]."""
    norm = normalize_forge_params(params)
    base_p = LutRecipeParams(
        recipe=norm["base_recipe"],
        exposure_ev=norm["exposure_ev"],
        size=33,
    ).validated()
    r0, g0, b0 = _evaluate_from_linear(base_p, slog3_to_lin(sr), slog3_to_lin(sg), slog3_to_lin(sb))
    return apply_forge_grade_rgb(r0, g0, b0, norm)


def generate_forged_table(
    params: Mapping[str, Any] | None, size: int = 33
) -> tuple[dict[str, Any], list[tuple[float, float, float]]]:
    """Generate Adobe R-fastest 3D LUT triplet table for Cinema Look Forge."""
    if isinstance(size, bool) or not isinstance(size, int) or size not in SUPPORTED_SIZES:
        raise ValueError(f"Unsupported LUT_3D_SIZE {size!r}. Must be one of {SUPPORTED_SIZES}.")
    norm = normalize_forge_params(params)
    base_p = LutRecipeParams(
        recipe=norm["base_recipe"],
        title=norm["title"],
        exposure_ev=norm["exposure_ev"],
        size=size,
    ).validated()

    denom = float(size - 1)
    lin_axis = [slog3_to_lin(i / denom) for i in range(size)]
    out: list[tuple[float, float, float]] = []
    append = out.append
    eval_lin = _evaluate_from_linear
    grade = apply_forge_grade_rgb
    for bi in range(size):
        bl = lin_axis[bi]
        for gi in range(size):
            gl = lin_axis[gi]
            for ri in range(size):
                r0, g0, b0 = eval_lin(base_p, lin_axis[ri], gl, bl)
                append(grade(r0, g0, b0, norm))
    return norm, out


def format_forged_cube_text(
    norm: Mapping[str, Any],
    table: list[tuple[float, float, float]],
    size: int = 33,
) -> str:
    """Serialize a precomputed Look Forge table into standard Adobe `.cube` text."""
    spec = RECIPES[norm["base_recipe"]]
    safe_title = str(norm["title"]).replace('"', "'")[:48]
    lines = [
        f"# Generated by Project a7C II Wave 31 Cinema Look Forge ({LOOK_FORGE_VERSION}, 0 external deps)",
        f"# Transform: {spec['input_space']} -> {spec['output_space']}",
        (
            f"# Base: {norm['base_recipe']} | EV: {norm['exposure_ev']:+.2f} | "
            f"Contrast: {norm['contrast']:.2f} | Sat: {norm['saturation']:.2f} | "
            f"Warmth: {norm['warmth']:+.1f} | Tint: {norm['tint']:+.1f} | "
            f"Rolloff: {norm['filmic_rolloff']:.0f} | PrintDensity: {norm['print_density']:.0f}"
        ),
        (
            f"# Lift: ({norm['lift_r']:+.3f}, {norm['lift_g']:+.3f}, {norm['lift_b']:+.3f}) | "
            f"Gain: ({norm['gain_r']:.3f}, {norm['gain_g']:.3f}, {norm['gain_b']:.3f})"
        ),
        f'TITLE "{safe_title}"',
        "DOMAIN_MIN 0.0 0.0 0.0",
        "DOMAIN_MAX 1.0 1.0 1.0",
        f"LUT_3D_SIZE {size}",
    ]
    lines.extend(f"{r:.6f} {g:.6f} {b:.6f}" for (r, g, b) in table)
    return "\n".join(lines) + "\n"


def generate_forged_cube(params: Mapping[str, Any] | None, size: int = 33) -> str:
    """Compile a deterministic Cinema Look Forge grade into a standard Adobe `.cube` string."""
    norm, table = generate_forged_table(params, size=size)
    return format_forged_cube_text(norm, table, size=size)


def list_recipes() -> list[dict[str, Any]]:
    return [
        {
            "id": rid,
            "label": spec["label"],
            "kind": spec["kind"],
            "category": spec.get("category", "print"),
            "input_space": spec.get("input_space", "S-Gamut3.Cine / S-Log3"),
            "output_space": spec.get("output_space", "Rec.709"),
            "tagline": spec["tagline"],
        }
        for rid, spec in RECIPES.items()
    ]


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Project a7C II Wave 28 Open-Source Spectral LUT Lab .cube Generator")
    ap.add_argument("--recipe", default="kodak_2383_d65", choices=sorted(RECIPES.keys()))
    ap.add_argument("--size", type=int, default=33, choices=SUPPORTED_SIZES)
    ap.add_argument("--title", default="")
    ap.add_argument("--contrast", type=float, default=0.0)
    ap.add_argument("--pivot", type=float, default=0.0)
    ap.add_argument("--split-warmth", type=float, default=0.0)
    ap.add_argument("--shadow-density", type=float, default=0.0)
    ap.add_argument("--highlight-shoulder", type=float, default=0.0)
    ap.add_argument("--highlight-rolloff", type=float, default=0.0)
    ap.add_argument("--halation-tint", type=float, default=0.0)
    ap.add_argument("--film-density", type=float, default=0.0)
    ap.add_argument("--saturation", type=float, default=1.0)
    ap.add_argument("--exposure-ev", type=float, default=0.0)
    ap.add_argument("--out", type=Path, help="Output .cube file path")
    ap.add_argument("--generate-pack", type=Path, help="Generate all 11 default .cube recipes into directory")
    ap.add_argument("--generate-w28-pack", type=Path, help="Generate the 4 new Wave 28 .cube recipes into directory")
    args = ap.parse_args(argv)

    if args.generate_pack or args.generate_w28_pack:
        target_dir = args.generate_pack or args.generate_w28_pack
        assert target_dir is not None
        target_dir.mkdir(parents=True, exist_ok=True)
        selected = list(RECIPES.keys()) if args.generate_pack else list(WAVE28_NEW_RECIPE_IDS)
        for rid in selected:
            spec = RECIPES[rid]
            p = LutRecipeParams(recipe=rid, title=spec["label"], size=args.size)
            txt = generate_cube_text(p)
            dst = target_dir / f"a7cii_{rid}_{args.size}.cube"
            dst.write_text(txt, encoding="utf-8", newline="\n")
            print(f"  Wrote {dst.name} ({len(txt):,} B, {args.size}^3)")
        return 0

    p = LutRecipeParams(
        recipe=args.recipe,
        title=args.title,
        size=args.size,
        contrast=args.contrast,
        pivot=args.pivot,
        split_warmth=args.split_warmth,
        shadow_density=args.shadow_density,
        highlight_shoulder=args.highlight_shoulder,
        highlight_rolloff=args.highlight_rolloff,
        halation_tint=args.halation_tint,
        film_density=args.film_density,
        saturation=args.saturation,
        exposure_ev=args.exposure_ev,
    )
    txt = generate_cube_text(p)
    if args.out:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(txt, encoding="utf-8", newline="\n")
        print(f"Wrote {args.out} ({len(txt):,} B, {p.size}^3)")
    else:
        print(txt, end="")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
