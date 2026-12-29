#!/usr/bin/env python3
"""
sooc_recipe_studio.py — Wave 33.2 Beat-Fuji SOOC Recipe Pack Builder, LUT/IPSX Compiler & Validator
                        for Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01).

Pure Python 3.10+ standard library (zero third-party dependencies).

Solves the #1 stills photographer pain point on Sony a7C II: getting finished, tactile,
tweakable Straight-Out-Of-Camera (SOOC) JPEGs without living in Lightroom.

Generates complete, validated SOOC Recipe Packs combining:
  - Camera Film Roll + Sony Creative Look base (`film_roll_c2_v1` Roll A / Roll B mapping)
  - White Balance (Kelvin + A-B / G-M fine shift) & tone controls
  - `stills_fx_c2_v1` Wave 33.2 Optical Mist HDF (Off / Black 1/8 / Black 1/4 / White HDF),
    Fuji-style Color Chrome (Off / Weak / Strong), Per-Stock 35mm Grain (0..9 + 800T Halation),
    and Side-by-Side Clean Copy (`/DCIM/101CLEAN/`)
  - Calibrated 33^3 (or 17^3) Adobe `.cube` 3D LUT (`/PRIVATE/SONY/PRO/LUT/<SLUG>.cube`)
  - Bit-exact 48,128 B (`0xBC00`) Sony BIONZ XR IPSX hardware MLUT binary (`.bin`) compiled via
    `tools/ipsx_cube_compiler.py` for 1-click volatile RAM upload in Studio Hub!
  - Machine-validated `/PRIVATE/CINEMALAB/RECIPES/<slug>.json` + `PACK_INDEX.JSON` manifests

Safety & Clean-Room Guarantees:
  - 100% RAM-only / SD-file-only workflow: ZERO NAND flash writes, ZERO camera NVRAM writes.
  - Strict slug sanitization (zero path traversal) and atomic `.tmp -> replace` writes.
"""
from __future__ import annotations

import argparse
from dataclasses import asdict, dataclass
from datetime import datetime, timezone
import hashlib
import json
import math
import os
from pathlib import Path
import re
import stat
import sys
import tempfile
from typing import Any, Mapping, Sequence

_TOOLS_DIR = Path(__file__).resolve().parent
if str(_TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(_TOOLS_DIR))

import ipsx_cube_compiler as _ipsx  # noqa: E402

SCHEMA_VERSION = 1
STUDIO_VERSION = "v33.2"
TARGET_MODEL = "ILCE-7CM2"
TARGET_FIRMWARE = "2.01"

SD_RECIPES_REL = Path("PRIVATE") / "CINEMALAB" / "RECIPES"
SD_PRO_LUT_REL = Path("PRIVATE") / "SONY" / "PRO" / "LUT"

SLUG_RE = re.compile(r"^[a-z0-9][a-z0-9_]{1,47}$")

MIST_MODES: dict[str, int] = {
    "off": 0,
    "black_1_8": 1,
    "black_1_4": 2,
    "white_hdf": 3,
}
MIST_ID_TO_NAME: dict[int, str] = {v: k for k, v in MIST_MODES.items()}

CHROME_MODES: dict[str, int] = {
    "off": 0,
    "weak": 1,
    "strong": 2,
}
CHROME_ID_TO_NAME: dict[int, str] = {v: k for k, v in CHROME_MODES.items()}

DRO_MODES: dict[str, int] = {
    "off": 0,
    "auto": 1,
    "lv1": 2,
    "lv2": 3,
    "lv3": 4,
    "lv4": 5,
    "lv5": 6,
}

SFX_MODES: dict[str, int] = {
    "off": 0,
    "35mm_fine": 1,
    "35mm_classic": 2,
    "35mm_800t": 3,
}

# Exact ILCE-7CM2 Ver. 2.01 Creative Look IDs matching stills_fx_block.c `sfx_map_stock_idx()`
CREATIVE_LOOK_IDS: dict[str, int] = {
    "ST": 1,
    "PT": 2,
    "NT": 3,
    "VV2": 4,
    "FL": 5,
    "IN": 6,
    "SH": 7,
    "BW": 10,
    "FL2": 17,
    "FL3": 18,
}

ROLL_NAMES: dict[int, str] = {
    0: "Stock Sony",
    1: "Roll A (Fuji / Ricoh)",
    2: "Roll B (Kodak / Cine)",
}


@dataclass(frozen=True)
class GradingParams:
    """Parametric pure-stdlib color science recipe for 33^3 SOOC `.cube` LUT synthesis."""
    exposure_ev: float = 0.0        # [-1.5 .. +1.5]
    contrast: float = 0.0           # [-0.5 .. +0.6]
    shadow_lift: float = 0.0        # [0.0 .. 0.14] matte film toe lift
    highlight_rolloff: float = 0.15 # [0.0 .. 0.65] filmic highlight shoulder compression
    warmth: float = 0.0             # [-0.35 .. +0.35] amber (+) vs cool tungsten (-)
    tint_gm: float = 0.0            # [-0.25 .. +0.25] green (-) vs magenta (+)
    saturation: float = 1.0         # [0.0 .. 1.55]
    color_chrome_strength: float = 0.0  # [0.0 .. 1.0] deep-saturation luminance rolloff
    shadow_tint_r: float = 0.0      # [-0.08 .. +0.08] split-tone shadow R shift
    shadow_tint_g: float = 0.0      # [-0.08 .. +0.08] split-tone shadow G shift
    shadow_tint_b: float = 0.0      # [-0.08 .. +0.08] split-tone shadow B shift
    hi_tint_r: float = 0.0          # [-0.08 .. +0.08] split-tone highlight R shift
    hi_tint_g: float = 0.0          # [-0.08 .. +0.08] split-tone highlight G shift
    hi_tint_b: float = 0.0          # [-0.08 .. +0.08] split-tone highlight B shift
    channel_mix: tuple[tuple[float, float, float], ...] = (
        (1.0, 0.0, 0.0),
        (0.0, 1.0, 0.0),
        (0.0, 0.0, 1.0),
    )
    monochrome: bool = False
    mono_weights: tuple[float, float, float] = (0.299, 0.587, 0.114)
    anti_green_shadow: float = 0.0     # [0.0 .. 1.0] LED/fluorescent green-olive shadow cast neutralizer (Y < 0.54)
    specular_amber_sheen: float = 0.0  # [0.0 .. 1.0] golden-amber specular skin highlight roll-off (headroom-safe)
    mixed_tone_balance: float = 0.0    # [0.0 .. 1.0] MST 8-10 shadow breathing room + MST 1-3 highlight shoulder


@dataclass(frozen=True)
class SoocRecipeSpec:
    recipe_id: str
    name: str
    category: str
    description: str
    roll_index: int
    creative_look_code: str
    wb_mode: str
    wb_kelvin: int
    wb_shift_ab: int      # -9 (Blue) .. +9 (Amber)
    wb_shift_gm: int      # -9 (Green) .. +9 (Magenta)
    contrast: int         # -9 .. +9
    highlights: int       # -9 .. +9
    shadows: int          # -9 .. +9
    fade: int             # 0 .. 9
    saturation: int       # -9 .. +9
    sharpness: int        # 0 .. 9
    clarity: int          # -9 .. +9
    sfx_mode: str         # off | 35mm_fine | 35mm_classic | 35mm_800t
    stock_grain_level: int  # 0 .. 9
    grain_halation: bool
    optical_mist: str     # off | black_1_8 | black_1_4 | white_hdf
    color_chrome: str     # off | weak | strong
    clean_copy_backup: bool
    grading: GradingParams
    dro_level: str = "auto"  # off | auto | lv1 .. lv5


BUILTIN_RECIPES: dict[str, SoocRecipeSpec] = {
    "classic_cuban_neg": SoocRecipeSpec(
        recipe_id="classic_cuban_neg",
        name="Classic Cuban Neg",
        category="color_negative",
        description=(
            "Warm Havana golden-hour negative with muted olive greens, rich terracotta reds, "
            "Fuji Color Chrome Strong skies, subtle Black Mist 1/8 highlight bloom, and tactile 35mm grain."
        ),
        roll_index=1,
        creative_look_code="FL",
        wb_mode="kelvin",
        wb_kelvin=6000,
        wb_shift_ab=4,
        wb_shift_gm=-4,
        contrast=2,
        highlights=-2,
        shadows=1,
        fade=2,
        saturation=1,
        sharpness=2,
        clarity=-2,
        sfx_mode="off",
        stock_grain_level=4,
        grain_halation=False,
        optical_mist="black_1_8",
        color_chrome="strong",
        clean_copy_backup=True,
        grading=GradingParams(
            exposure_ev=0.05,
            contrast=0.18,
            shadow_lift=0.032,
            highlight_rolloff=0.32,
            warmth=0.14,
            tint_gm=-0.04,
            saturation=1.06,
            color_chrome_strength=0.75,
            shadow_tint_r=0.014,
            shadow_tint_g=0.008,
            shadow_tint_b=-0.018,
            hi_tint_r=0.028,
            hi_tint_g=0.012,
            hi_tint_b=-0.022,
            channel_mix=(
                (1.04, -0.02, -0.02),
                (-0.02, 0.99, 0.03),
                (-0.03, 0.04, 0.99),
            ),
        ),
    ),
    "reggies_portra": SoocRecipeSpec(
        recipe_id="reggies_portra",
        name="Reggie's Portra",
        category="portrait",
        description=(
            "All-day natural portrait negative modeled on overexposed Portra 400: clean peaches-and-cream "
            "skin tones, soft pastel highlight shoulder, gentle Black Mist 1/8 glow, and fine organic grain."
        ),
        roll_index=2,
        creative_look_code="VV2",
        wb_mode="awb_ambiance",
        wb_kelvin=5600,
        wb_shift_ab=2,
        wb_shift_gm=-3,
        contrast=-1,
        highlights=-3,
        shadows=2,
        fade=1,
        saturation=-1,
        sharpness=2,
        clarity=-1,
        sfx_mode="off",
        stock_grain_level=2,
        grain_halation=False,
        optical_mist="black_1_8",
        color_chrome="weak",
        clean_copy_backup=True,
        grading=GradingParams(
            exposure_ev=0.12,
            contrast=0.06,
            shadow_lift=0.024,
            highlight_rolloff=0.38,
            warmth=0.07,
            tint_gm=-0.015,
            saturation=0.96,
            color_chrome_strength=0.35,
            shadow_tint_r=0.008,
            shadow_tint_g=0.004,
            shadow_tint_b=-0.006,
            hi_tint_r=0.016,
            hi_tint_g=0.010,
            hi_tint_b=-0.010,
            channel_mix=(
                (1.02, 0.00, -0.02),
                (-0.01, 1.01, 0.00),
                (-0.02, 0.03, 0.99),
            ),
        ),
    ),
    "cinestill_night_mist": SoocRecipeSpec(
        recipe_id="cinestill_night_mist",
        name="CineStill Night Mist",
        category="night_tungsten",
        description=(
            "Neon-lit tungsten street cinema: cool cyan-blue shadow base, 800T warm-red highlight halation "
            "layered with Black Mist 1/4 optical diffusion, and pushed ISO 800 silver grain."
        ),
        roll_index=2,
        creative_look_code="FL3",
        wb_mode="tungsten",
        wb_kelvin=3600,
        wb_shift_ab=-2,
        wb_shift_gm=1,
        contrast=3,
        highlights=-1,
        shadows=-2,
        fade=1,
        saturation=2,
        sharpness=3,
        clarity=-2,
        sfx_mode="35mm_800t",
        stock_grain_level=6,
        grain_halation=True,
        optical_mist="black_1_4",
        color_chrome="weak",
        clean_copy_backup=True,
        grading=GradingParams(
            exposure_ev=0.0,
            contrast=0.22,
            shadow_lift=0.018,
            highlight_rolloff=0.28,
            warmth=-0.10,
            tint_gm=0.02,
            saturation=1.10,
            color_chrome_strength=0.40,
            shadow_tint_r=-0.028,
            shadow_tint_g=0.004,
            shadow_tint_b=0.026,
            hi_tint_r=0.026,
            hi_tint_g=0.004,
            hi_tint_b=-0.014,
            channel_mix=(
                (1.05, -0.03, -0.02),
                (-0.02, 1.00, 0.02),
                (-0.04, 0.05, 0.99),
            ),
        ),
    ),
    "leica_monochrom_hc": SoocRecipeSpec(
        recipe_id="leica_monochrom_hc",
        name="Leica Monochrom HC",
        category="monochrome",
        description=(
            "High-contrast silver-gelatin monochrome with subtle orange-red spectral filtration that "
            "deepens blue skies, keeps skin luminous, and pairs crisp micro-contrast with fine grain."
        ),
        roll_index=1,
        creative_look_code="FL2",
        wb_mode="daylight",
        wb_kelvin=5500,
        wb_shift_ab=0,
        wb_shift_gm=0,
        contrast=5,
        highlights=1,
        shadows=-3,
        fade=0,
        saturation=0,
        sharpness=4,
        clarity=3,
        sfx_mode="off",
        stock_grain_level=3,
        grain_halation=False,
        optical_mist="off",
        color_chrome="off",
        clean_copy_backup=True,
        grading=GradingParams(
            exposure_ev=0.02,
            contrast=0.34,
            shadow_lift=0.005,
            highlight_rolloff=0.22,
            warmth=0.0,
            tint_gm=0.0,
            saturation=0.0,
            color_chrome_strength=0.0,
            monochrome=True,
            mono_weights=(0.44, 0.46, 0.10),
        ),
    ),
    "kodak_gold_summer": SoocRecipeSpec(
        recipe_id="kodak_gold_summer",
        name="Kodak Gold Summer",
        category="color_negative",
        description=(
            "Sun-soaked nostalgia straight out of camera: golden-honey highlights with dreamy White Mist HDF "
            "halation, warm yellows, deep Color Chrome Weak blues, and classic ISO 200/400 grain."
        ),
        roll_index=2,
        creative_look_code="FL",
        wb_mode="kelvin",
        wb_kelvin=5800,
        wb_shift_ab=3,
        wb_shift_gm=-2,
        contrast=1,
        highlights=-2,
        shadows=1,
        fade=2,
        saturation=2,
        sharpness=2,
        clarity=-2,
        sfx_mode="off",
        stock_grain_level=4,
        grain_halation=False,
        optical_mist="white_hdf",
        color_chrome="weak",
        clean_copy_backup=True,
        grading=GradingParams(
            exposure_ev=0.08,
            contrast=0.14,
            shadow_lift=0.028,
            highlight_rolloff=0.34,
            warmth=0.12,
            tint_gm=-0.02,
            saturation=1.12,
            color_chrome_strength=0.45,
            shadow_tint_r=0.010,
            shadow_tint_g=0.006,
            shadow_tint_b=-0.012,
            hi_tint_r=0.030,
            hi_tint_g=0.018,
            hi_tint_b=-0.024,
            channel_mix=(
                (1.03, 0.01, -0.04),
                (-0.01, 1.01, 0.00),
                (-0.02, 0.02, 1.00),
            ),
        ),
    ),
    "ricoh_positive_hdf": SoocRecipeSpec(
        recipe_id="ricoh_positive_hdf",
        name="Ricoh Positive HDF",
        category="slide_chrome",
        description=(
            "Pocket street-camera Positive Film look fused with Ricoh GR III HDF-style White Mist highlight "
            "diffusion, deep Color Chrome Strong contrast, and ultra-fine street texture."
        ),
        roll_index=1,
        creative_look_code="SH",
        wb_mode="daylight",
        wb_kelvin=5400,
        wb_shift_ab=1,
        wb_shift_gm=1,
        contrast=3,
        highlights=-1,
        shadows=-1,
        fade=0,
        saturation=3,
        sharpness=3,
        clarity=1,
        sfx_mode="off",
        stock_grain_level=2,
        grain_halation=False,
        optical_mist="white_hdf",
        color_chrome="strong",
        clean_copy_backup=True,
        grading=GradingParams(
            exposure_ev=0.0,
            contrast=0.24,
            shadow_lift=0.010,
            highlight_rolloff=0.26,
            warmth=0.03,
            tint_gm=0.01,
            saturation=1.16,
            color_chrome_strength=0.80,
            shadow_tint_r=-0.006,
            shadow_tint_g=0.002,
            shadow_tint_b=0.008,
            hi_tint_r=0.012,
            hi_tint_g=0.008,
            hi_tint_b=-0.006,
            channel_mix=(
                (1.04, -0.02, -0.02),
                (-0.02, 1.03, -0.01),
                (-0.01, -0.01, 1.02),
            ),
        ),
    ),
    "fuji_velvia_chrome": SoocRecipeSpec(
        recipe_id="fuji_velvia_chrome",
        name="Fuji Velvia Chrome",
        category="slide_chrome",
        description=(
            "Landscape slide film transparency with saturated cobalt skies, lush emerald greens, "
            "Fuji Color Chrome Strong luminance rolloff to prevent neon clipping, and whisper-fine grain."
        ),
        roll_index=1,
        creative_look_code="IN",
        wb_mode="daylight",
        wb_kelvin=5300,
        wb_shift_ab=0,
        wb_shift_gm=1,
        contrast=3,
        highlights=0,
        shadows=-2,
        fade=0,
        saturation=4,
        sharpness=4,
        clarity=2,
        sfx_mode="off",
        stock_grain_level=1,
        grain_halation=False,
        optical_mist="off",
        color_chrome="strong",
        clean_copy_backup=True,
        grading=GradingParams(
            exposure_ev=-0.05,
            contrast=0.26,
            shadow_lift=0.002,
            highlight_rolloff=0.20,
            warmth=0.01,
            tint_gm=0.02,
            saturation=1.24,
            color_chrome_strength=0.90,
            shadow_tint_r=-0.006,
            shadow_tint_g=-0.002,
            shadow_tint_b=0.010,
            hi_tint_r=0.008,
            hi_tint_g=0.004,
            hi_tint_b=-0.004,
            channel_mix=(
                (1.06, -0.04, -0.02),
                (-0.03, 1.06, -0.03),
                (-0.02, -0.03, 1.05),
            ),
        ),
    ),
    "kodak_trix_street": SoocRecipeSpec(
        recipe_id="kodak_trix_street",
        name="Kodak Tri-X Street",
        category="street_bw",
        description=(
            "Gritty pushed ISO 400 photojournalism black-and-white with chunky silver halide grain, "
            "anchored blacks, gentle Black Mist 1/8 streetlight glow, and timeless documentary midtones."
        ),
        roll_index=2,
        creative_look_code="IN",
        wb_mode="daylight",
        wb_kelvin=5200,
        wb_shift_ab=0,
        wb_shift_gm=0,
        contrast=4,
        highlights=0,
        shadows=-2,
        fade=1,
        saturation=0,
        sharpness=3,
        clarity=2,
        sfx_mode="off",
        stock_grain_level=7,
        grain_halation=False,
        optical_mist="black_1_8",
        color_chrome="off",
        clean_copy_backup=True,
        grading=GradingParams(
            exposure_ev=0.0,
            contrast=0.28,
            shadow_lift=0.016,
            highlight_rolloff=0.28,
            warmth=0.0,
            tint_gm=0.0,
            saturation=0.0,
            color_chrome_strength=0.0,
            monochrome=True,
            mono_weights=(0.34, 0.52, 0.14),
        ),
    ),
    "melanin_luminous_500t": SoocRecipeSpec(
        recipe_id="melanin_luminous_500t",
        name="Melanin Luminous 500T",
        category="melanin_real_tone",
        description=(
            "Vision3 500T-inspired inclusive cinema look for MST 6-10: anchors deep mahogany/umber "
            "undertones, strips LED green-olive shadow cast with zero ashy black lift, and rolls "
            "specular cheekbone sheen into warm golden-amber."
        ),
        roll_index=2,
        creative_look_code="FL",
        wb_mode="kelvin",
        wb_kelvin=5600,
        wb_shift_ab=2,
        wb_shift_gm=1,
        contrast=1,
        highlights=-2,
        shadows=2,
        fade=0,
        saturation=1,
        sharpness=3,
        clarity=-1,
        sfx_mode="off",
        stock_grain_level=3,
        grain_halation=False,
        optical_mist="black_1_8",
        color_chrome="weak",
        clean_copy_backup=True,
        dro_level="lv2",
        grading=GradingParams(
            exposure_ev=0.04,
            contrast=0.10,
            shadow_lift=0.0,
            highlight_rolloff=0.34,
            warmth=0.06,
            tint_gm=0.03,
            saturation=1.04,
            color_chrome_strength=0.30,
            shadow_tint_r=0.0,
            shadow_tint_g=0.0,
            shadow_tint_b=0.0,
            hi_tint_r=0.014,
            hi_tint_g=0.008,
            hi_tint_b=-0.012,
            channel_mix=(
                (1.03, -0.01, -0.02),
                (-0.01, 0.99, 0.02),
                (-0.02, 0.02, 1.00),
            ),
            anti_green_shadow=0.85,
            specular_amber_sheen=0.70,
            mixed_tone_balance=0.20,
        ),
    ),
    "deep_umber_portra": SoocRecipeSpec(
        recipe_id="deep_umber_portra",
        name="Deep Umber Portra",
        category="melanin_real_tone",
        description=(
            "Warm sunlit portrait stock calibrated for MST 6-10 skin tones: rich golden-red undertone "
            "separation, clean mid-shadow contrast with DRO Lv3, zero chalky fade, and subtle Black Mist 1/8 glow."
        ),
        roll_index=0,
        creative_look_code="PT",
        wb_mode="kelvin",
        wb_kelvin=5800,
        wb_shift_ab=3,
        wb_shift_gm=1,
        contrast=0,
        highlights=-3,
        shadows=3,
        fade=0,
        saturation=1,
        sharpness=2,
        clarity=-1,
        sfx_mode="off",
        stock_grain_level=2,
        grain_halation=False,
        optical_mist="black_1_8",
        color_chrome="weak",
        clean_copy_backup=True,
        dro_level="lv3",
        grading=GradingParams(
            exposure_ev=0.10,
            contrast=0.06,
            shadow_lift=0.0,
            highlight_rolloff=0.38,
            warmth=0.09,
            tint_gm=0.025,
            saturation=1.03,
            color_chrome_strength=0.25,
            shadow_tint_r=0.0,
            shadow_tint_g=0.0,
            shadow_tint_b=0.0,
            hi_tint_r=0.016,
            hi_tint_g=0.010,
            hi_tint_b=-0.012,
            channel_mix=(
                (1.04, -0.01, -0.03),
                (-0.01, 1.00, 0.01),
                (-0.02, 0.02, 1.00),
            ),
            anti_green_shadow=0.70,
            specular_amber_sheen=0.50,
            mixed_tone_balance=0.35,
        ),
    ),
    "mixed_tone_balanced": SoocRecipeSpec(
        recipe_id="mixed_tone_balanced",
        name="Mixed-Tone Balanced",
        category="melanin_real_tone",
        description=(
            "Dual-slope dynamic range portrait recipe for mixed-complexion frames (MST 1-3 and MST 8-10 "
            "together): opens deep melanin shadow detail without washing blacks while holding fair-skin "
            "highlights comfortably below clip."
        ),
        roll_index=0,
        creative_look_code="VV2",
        wb_mode="awb_ambiance",
        wb_kelvin=5500,
        wb_shift_ab=1,
        wb_shift_gm=1,
        contrast=-1,
        highlights=-4,
        shadows=4,
        fade=0,
        saturation=0,
        sharpness=3,
        clarity=-1,
        sfx_mode="off",
        stock_grain_level=1,
        grain_halation=False,
        optical_mist="off",
        color_chrome="weak",
        clean_copy_backup=True,
        dro_level="lv4",
        grading=GradingParams(
            exposure_ev=0.0,
            contrast=-0.04,
            shadow_lift=0.0,
            highlight_rolloff=0.52,
            warmth=0.04,
            tint_gm=0.02,
            saturation=0.99,
            color_chrome_strength=0.20,
            shadow_tint_r=0.0,
            shadow_tint_g=0.0,
            shadow_tint_b=0.0,
            hi_tint_r=0.008,
            hi_tint_g=0.004,
            hi_tint_b=-0.006,
            channel_mix=(
                (1.02, -0.01, -0.01),
                (-0.01, 0.995, 0.015),
                (-0.01, 0.01, 1.00),
            ),
            anti_green_shadow=0.65,
            specular_amber_sheen=0.40,
            mixed_tone_balance=0.90,
        ),
    ),
    "studio_velvet_no_ash": SoocRecipeSpec(
        recipe_id="studio_velvet_no_ash",
        name="Studio Velvet (No-Ash)",
        category="melanin_real_tone",
        description=(
            "Deep, sculptural studio portrait look for MST 7-10: clean velvet shadows with zero green or "
            "gray chalkiness, neutral-rich blacks (fade=0, DRO Lv1), and luminous golden specular roll-off."
        ),
        roll_index=0,
        creative_look_code="IN",
        wb_mode="kelvin",
        wb_kelvin=5400,
        wb_shift_ab=1,
        wb_shift_gm=2,
        contrast=2,
        highlights=-2,
        shadows=-1,
        fade=0,
        saturation=1,
        sharpness=4,
        clarity=1,
        sfx_mode="off",
        stock_grain_level=0,
        grain_halation=False,
        optical_mist="off",
        color_chrome="strong",
        clean_copy_backup=True,
        dro_level="lv1",
        grading=GradingParams(
            exposure_ev=0.02,
            contrast=0.16,
            shadow_lift=0.0,
            highlight_rolloff=0.30,
            warmth=0.04,
            tint_gm=0.04,
            saturation=1.05,
            color_chrome_strength=0.55,
            shadow_tint_r=0.0,
            shadow_tint_g=0.0,
            shadow_tint_b=0.0,
            hi_tint_r=0.012,
            hi_tint_g=0.006,
            hi_tint_b=-0.010,
            channel_mix=(
                (1.03, -0.02, -0.01),
                (-0.01, 0.98, 0.03),
                (-0.01, 0.01, 1.00),
            ),
            anti_green_shadow=0.95,
            specular_amber_sheen=0.60,
            mixed_tone_balance=0.0,
        ),
    ),
}


def _clamp01(x: float) -> float:
    if x <= 0.0:
        return 0.0
    if x >= 1.0:
        return 1.0
    return x


def _srgb_to_lin(c: float) -> float:
    c = _clamp01(c)
    if c <= 0.04045:
        return c / 12.92
    return ((c + 0.055) / 1.055) ** 2.4


def _lin_to_srgb(c: float) -> float:
    c = _clamp01(c)
    if c <= 0.0031308:
        return 12.92 * c
    return 1.055 * (c ** (1.0 / 2.4)) - 0.055


def _filmic_tone_curve(x: float, contrast: float, shadow_lift: float, rolloff: float) -> float:
    """Smooth, strictly monotonic filmic tone curve mapping [0, 1] -> [0, 1]."""
    x = _clamp01(x)
    # Pivot contrast around perceptual 0.44 mid-gray using symmetric power S-curve
    pivot = 0.44
    slope = 1.0 + contrast * 1.15
    if slope < 0.45:
        slope = 0.45
    if x <= pivot:
        t = x / pivot
        y = pivot * (t ** slope)
    else:
        t = (1.0 - x) / (1.0 - pivot)
        y = 1.0 - (1.0 - pivot) * (t ** slope)

    # Highlight shoulder rolloff (smooth knee above 0.65)
    if rolloff > 0.0 and y > 0.65:
        ex = (y - 0.65) / 0.35
        k = 1.0 + rolloff * 1.8
        compressed = (ex * k) / (1.0 + ex * (k - 1.0))
        # Blend softly so y=1.0 still reaches near-white cleanly while keeping headroom
        y = 0.65 + 0.35 * (0.35 * ex + 0.65 * compressed)

    # Matte film shadow toe lift
    if shadow_lift > 0.0:
        y = shadow_lift + y * (1.0 - shadow_lift)

    return _clamp01(y)


def evaluate_grading_rgb(r: float, g: float, b: float, gp: GradingParams) -> tuple[float, float, float]:
    """Evaluate pure-stdlib SOOC color science at normalized sRGB/display input (r, g, b) in [0, 1]."""
    lr = _srgb_to_lin(r)
    lg = _srgb_to_lin(g)
    lb = _srgb_to_lin(b)

    # 1. Exposure trim + optical WB temperature/tint gains in linear light
    exp_gain = 2.0 ** gp.exposure_ev
    w_r = 1.0 + gp.warmth * 0.42 + gp.tint_gm * 0.16
    w_g = 1.0 - gp.tint_gm * 0.24
    w_b = 1.0 - gp.warmth * 0.46 + gp.tint_gm * 0.16
    lr = max(0.0, lr * exp_gain * w_r)
    lg = max(0.0, lg * exp_gain * w_g)
    lb = max(0.0, lb * exp_gain * w_b)

    # 2. Photochemical dye channel-mix matrix (linear)
    m = gp.channel_mix
    mr = max(0.0, m[0][0] * lr + m[0][1] * lg + m[0][2] * lb)
    mg = max(0.0, m[1][0] * lr + m[1][1] * lg + m[1][2] * lb)
    mb = max(0.0, m[2][0] * lr + m[2][1] * lg + m[2][2] * lb)

    # Back to perceptual display space for smooth tone curve & Color Chrome
    pr = _lin_to_srgb(min(1.0, mr))
    pg = _lin_to_srgb(min(1.0, mg))
    pb = _lin_to_srgb(min(1.0, mb))

    # 3. Monochrome spectral mixer OR color saturation + Fuji Color Chrome rolloff
    if gp.monochrome:
        wr, wg, wb = gp.mono_weights
        wsum = wr + wg + wb
        if wsum <= 1e-6:
            wr, wg, wb, wsum = 0.299, 0.587, 0.114, 1.0
        lum = _clamp01((wr * pr + wg * pg + wb * pb) / wsum)
        t = _filmic_tone_curve(lum, gp.contrast, gp.shadow_lift, gp.highlight_rolloff)
        return (t, t, t)

    # Perceptual BT.709 luma
    luma = 0.2126 * pr + 0.7152 * pg + 0.0722 * pb
    dr, dg, db = pr - luma, pg - luma, pb - luma

    # Fuji Color Chrome: deepen luminance of highly saturated colors while keeping neutrals & skin clean
    if gp.color_chrome_strength > 0.0:
        sat = math.sqrt(dr * dr + dg * dg + db * db)
        if sat > 0.12:
            sat_ex = min(1.0, (sat - 0.12) / 0.55)
            mid_bell = max(0.0, 1.0 - ((luma - 0.50) / 0.48) ** 2)
            luma_drop = 0.16 * gp.color_chrome_strength * sat_ex * sat_ex * mid_bell
            luma = max(0.0, luma - luma_drop)

    # Luma-preserving saturation scale
    pr = _clamp01(luma + dr * gp.saturation)
    pg = _clamp01(luma + dg * gp.saturation)
    pb = _clamp01(luma + db * gp.saturation)

    # 4. Filmic S-curve + shoulder rolloff + matte shadow toe
    pr = _filmic_tone_curve(pr, gp.contrast, gp.shadow_lift, gp.highlight_rolloff)
    pg = _filmic_tone_curve(pg, gp.contrast, gp.shadow_lift, gp.highlight_rolloff)
    pb = _filmic_tone_curve(pb, gp.contrast, gp.shadow_lift, gp.highlight_rolloff)

    # 5. Subtle split-tone shadows & highlights (smoothly weighted so pure black/white stay clean)
    l_out = 0.2126 * pr + 0.7152 * pg + 0.0722 * pb
    sh_w = max(0.0, (1.0 - l_out * 2.0)) ** 1.5
    hi_w = max(0.0, (l_out - 0.45) / 0.55) ** 1.5
    pr = _clamp01(pr + sh_w * gp.shadow_tint_r + hi_w * gp.hi_tint_r)
    pg = _clamp01(pg + sh_w * gp.shadow_tint_g + hi_w * gp.hi_tint_g)
    pb = _clamp01(pb + sh_w * gp.shadow_tint_b + hi_w * gp.hi_tint_b)

    # 6. Optional Melanin / Real-Tone Cinema Science (zero effect when all three params == 0.0!)
    if gp.mixed_tone_balance > 0.0 or gp.anti_green_shadow > 0.0 or gp.specular_amber_sheen > 0.0:
        y_cur = 0.2126 * pr + 0.7152 * pg + 0.0722 * pb

        # 6a. Dual-slope mixed-tone balance: opens deep melanin shadows (zero black-point lift!)
        #     while compressing bright fair-skin highlights softly below clip (strictly monotonic).
        if gp.mixed_tone_balance > 0.0 and 0.0 < y_cur < 1.0:
            mb = gp.mixed_tone_balance
            y_new = y_cur + 0.22 * mb * y_cur * ((1.0 - y_cur) ** 2)
            if y_cur > 0.54:
                hi_u = (y_cur - 0.54) / 0.46
                y_new -= 0.14 * mb * hi_u * (1.0 - hi_u)
            y_new = _clamp01(y_new)
            scale = max(0.70, min(1.35, y_new / max(y_cur, 1e-4)))
            pr = _clamp01(pr * scale)
            pg = _clamp01(pg * scale)
            pb = _clamp01(pb * scale)
            y_cur = 0.2126 * pr + 0.7152 * pg + 0.0722 * pb

        # 6b. Anti-green/olive shadow cast neutralizer (MST 7-10 under LED/fluorescent, zero black shift!)
        if gp.anti_green_shadow > 0.0 and 0.01 < y_cur < 0.54:
            sh_env = 1.0 if y_cur <= 0.35 else _clamp01((0.54 - y_cur) / 0.19)
            blk_fade = _clamp01((y_cur - 0.01) / 0.03)
            g_ref = 0.54 * pr + 0.46 * pb
            g_exc = pg - g_ref
            if g_exc > 0.0 and pr >= 0.85 * pb:
                w_warm = _clamp01((pr - pb + 0.10) / 0.25)
                dg = g_exc * gp.anti_green_shadow * sh_env * blk_fade * w_warm * 0.62
                pg = _clamp01(pg - dg)
                pr = _clamp01(pr + 0.55 * dg)
                pb = _clamp01(pb - 0.10 * dg)

        # 6c. Headroom-safe golden-amber specular cheekbone sheen roll-off (never hard-clips red!)
        if gp.specular_amber_sheen > 0.0 and 0.48 < y_cur < 1.0 and pr > pb + 0.005 and pg >= pb:
            rb = pr - pb
            ratio_rg = (pr - pg) / (rb + 0.01)
            if -0.05 <= ratio_rg <= 0.85:
                if ratio_rg < 0.25:
                    w_hue = _clamp01((ratio_rg + 0.05) / 0.30)
                elif ratio_rg <= 0.60:
                    w_hue = 1.0
                else:
                    w_hue = _clamp01((0.85 - ratio_rg) / 0.25)
                chroma = rb / (pr + 0.04)
                w_chr = _clamp01((chroma - 0.05) / 0.20)
                t_hi = (y_cur - 0.48) / 0.52
                bell = t_hi * (1.0 - t_hi)
                warm_k = 0.16 * gp.specular_amber_sheen * w_hue * w_chr * bell
                pr = _clamp01(pr + warm_k * (1.0 - pr))
                pg = _clamp01(pg + 0.40 * warm_k * (1.0 - pg))
                pb = _clamp01(pb - 0.60 * warm_k)

    return (pr, pg, pb)


def _sanitize_cube_title(raw_name: str) -> str:
    cleaned = raw_name.replace("\r", " ").replace("\n", " ").replace('"', "'")
    cleaned = "".join(ch for ch in cleaned if 0x20 <= ord(ch) <= 0x7E).strip()
    return cleaned[:64] or "SOOC_RECIPE"


def generate_cube_text(spec: SoocRecipeSpec, lut_size: int = 33) -> str:
    """Generate a calibrated Adobe `.cube` 3D LUT (17^3 or 33^3, R-fastest) for a SOOC recipe."""
    if lut_size not in (17, 33):
        raise ValueError(f"Unsupported lut_size={lut_size}; Sony BIONZ XR IPSX requires 17 or 33")
    safe_title = _sanitize_cube_title(spec.name)
    lines: list[str] = [
        f"# Sony a7C II Beat-Fuji SOOC Recipe LUT ({STUDIO_VERSION})",
        f"# Recipe: {spec.recipe_id} | Roll {spec.roll_index} ({spec.creative_look_code}) | "
        f"Mist={spec.optical_mist} | ColorChrome={spec.color_chrome} | Grain={spec.stock_grain_level}",
        f'TITLE "{safe_title}"',
        f"LUT_3D_SIZE {lut_size}",
        "DOMAIN_MIN 0.0 0.0 0.0",
        "DOMAIN_MAX 1.0 1.0 1.0",
    ]
    denom = float(lut_size - 1)
    gp = spec.grading
    # Adobe .cube standard order: R fastest, then G, then B
    for bi in range(lut_size):
        b = bi / denom
        for gi in range(lut_size):
            g = gi / denom
            for ri in range(lut_size):
                r = ri / denom
                or_, og, ob = evaluate_grading_rgb(r, g, b, gp)
                lines.append(f"{or_:.6f} {og:.6f} {ob:.6f}")
    return "\n".join(lines) + "\n"


def compile_cube_to_ipsx_bytes(cube_text: str) -> bytes:
    """Compile `.cube` text into Sony's exact 48,128 B (0xBC00) IPSX hardware MLUT binary."""
    n, table, _ = _ipsx.parse_cube_text(cube_text)
    blob = _ipsx.compile_table_to_ipsx(n, table)
    if len(blob) != _ipsx.IPSX_BIN_SIZE:
        raise RuntimeError(f"Unexpected IPSX binary size {len(blob)} != {_ipsx.IPSX_BIN_SIZE}")
    return blob


def _sanitize_slug(slug: str) -> str:
    s = str(slug).strip().lower()
    if not SLUG_RE.match(s):
        raise ValueError(f"Invalid recipe_id {slug!r}: must match {SLUG_RE.pattern}")
    return s


def _validate_spec_bounds(spec: SoocRecipeSpec) -> None:
    _sanitize_slug(spec.recipe_id)
    if not (1 <= len(spec.name.strip()) <= 64):
        raise ValueError(f"Invalid recipe name length: {spec.name!r}")
    if spec.roll_index not in ROLL_NAMES:
        raise ValueError(f"roll_index must be in {sorted(ROLL_NAMES)}, got {spec.roll_index}")
    if spec.creative_look_code not in CREATIVE_LOOK_IDS:
        raise ValueError(f"Unsupported creative_look_code {spec.creative_look_code!r}")
    if not (2500 <= spec.wb_kelvin <= 9900):
        raise ValueError(f"wb_kelvin out of Sony range [2500..9900]: {spec.wb_kelvin}")
    if not (-9 <= spec.wb_shift_ab <= 9) or not (-9 <= spec.wb_shift_gm <= 9):
        raise ValueError("wb_shift_ab / wb_shift_gm must be in [-9..+9]")
    for fld in ("contrast", "highlights", "shadows", "saturation", "clarity"):
        val = getattr(spec, fld)
        if not (-9 <= val <= 9):
            raise ValueError(f"{fld} must be in [-9..+9], got {val}")
    for fld in ("fade", "sharpness", "stock_grain_level"):
        val = getattr(spec, fld)
        if not (0 <= val <= 9):
            raise ValueError(f"{fld} must be in [0..9], got {val}")
    if spec.sfx_mode not in SFX_MODES:
        raise ValueError(f"Unsupported sfx_mode {spec.sfx_mode!r}")
    if spec.optical_mist not in MIST_MODES:
        raise ValueError(f"Unsupported optical_mist {spec.optical_mist!r}")
    if spec.color_chrome not in CHROME_MODES:
        raise ValueError(f"Unsupported color_chrome {spec.color_chrome!r}")
    if spec.dro_level not in DRO_MODES:
        raise ValueError(f"Unsupported dro_level {spec.dro_level!r}")
    gp = spec.grading
    float_bounds: tuple[tuple[str, float, float], ...] = (
        ("exposure_ev", -1.5, 1.5),
        ("contrast", -0.8, 0.8),
        ("shadow_lift", 0.0, 0.25),
        ("highlight_rolloff", 0.0, 0.9),
        ("warmth", -0.5, 0.5),
        ("tint_gm", -0.4, 0.4),
        ("saturation", 0.0, 1.6),
        ("color_chrome_strength", 0.0, 1.0),
        ("shadow_tint_r", -0.2, 0.2),
        ("shadow_tint_g", -0.2, 0.2),
        ("shadow_tint_b", -0.2, 0.2),
        ("hi_tint_r", -0.2, 0.2),
        ("hi_tint_g", -0.2, 0.2),
        ("hi_tint_b", -0.2, 0.2),
        ("anti_green_shadow", 0.0, 1.0),
        ("specular_amber_sheen", 0.0, 1.0),
        ("mixed_tone_balance", 0.0, 1.0),
    )
    for fld, lo, hi in float_bounds:
        v = getattr(gp, fld)
        if isinstance(v, bool) or not isinstance(v, (int, float)) or not math.isfinite(float(v)) or not (lo <= float(v) <= hi):
            raise ValueError(f"grading.{fld} must be finite in [{lo}..{hi}]: {v!r}")

    if not isinstance(gp.channel_mix, (tuple, list)) or len(gp.channel_mix) != 3:
        raise ValueError("grading.channel_mix must be a 3x3 matrix")
    for r_idx, row in enumerate(gp.channel_mix):
        if not isinstance(row, (tuple, list)) or len(row) != 3:
            raise ValueError(f"grading.channel_mix row {r_idx} must have 3 elements")
        for v in row:
            if isinstance(v, bool) or not isinstance(v, (int, float)) or not math.isfinite(float(v)) or not (-2.0 <= float(v) <= 2.0):
                raise ValueError(f"grading.channel_mix value must be finite in [-2.0..2.0]: {v!r}")

    if not isinstance(gp.mono_weights, (tuple, list)) or len(gp.mono_weights) != 3:
        raise ValueError("grading.mono_weights must have 3 elements")
    mw_sum = 0.0
    for v in gp.mono_weights:
        if isinstance(v, bool) or not isinstance(v, (int, float)) or not math.isfinite(float(v)) or not (0.0 <= float(v) <= 2.0):
            raise ValueError(f"grading.mono_weights value must be finite in [0.0..2.0]: {v!r}")
        mw_sum += float(v)
    if mw_sum <= 0.0:
        raise ValueError("grading.mono_weights sum must be > 0")


def spec_from_dict(data: Mapping[str, Any]) -> SoocRecipeSpec:
    """Construct & validate a custom `SoocRecipeSpec` from a JSON/dict payload (optional base preset inheritance)."""
    base_id = data.get("base_recipe")
    if base_id:
        if base_id not in BUILTIN_RECIPES:
            raise ValueError(f"Unknown base_recipe {base_id!r}")
        base = BUILTIN_RECIPES[base_id]
        merged = asdict(base)
    else:
        merged = asdict(BUILTIN_RECIPES["classic_cuban_neg"])

    gp_dict = dict(merged["grading"])
    if isinstance(data.get("grading"), Mapping):
        gp_dict.update(data["grading"])
    if "channel_mix" in gp_dict:
        gp_dict["channel_mix"] = tuple(tuple(float(v) for v in row) for row in gp_dict["channel_mix"])
    if "mono_weights" in gp_dict:
        gp_dict["mono_weights"] = tuple(float(v) for v in gp_dict["mono_weights"])

    for k, v in data.items():
        if k in ("grading", "base_recipe"):
            continue
        if k in merged:
            merged[k] = v

    gp = GradingParams(**gp_dict)
    merged["grading"] = gp
    spec = SoocRecipeSpec(**merged)
    _validate_spec_bounds(spec)
    return spec


_DARWIN_SYSTEM_LINKS = frozenset({"/var", "/tmp", "/etc"})


def _is_symlink_or_junction(path: Path) -> bool:
    try:
        if path.is_symlink():
            return True
        is_junc = getattr(os.path, "isjunction", None)
        if callable(is_junc) and is_junc(path):
            return True
        st = path.lstat()
        attrs = getattr(st, "st_file_attributes", 0)
        if attrs & getattr(stat, "FILE_ATTRIBUTE_REPARSE_POINT", 0x400):
            return True
    except OSError:
        pass
    return False


def _has_symlink_between(path: Path, root: Path) -> bool:
    if _is_symlink_or_junction(root):
        return True
    try:
        rel = path.relative_to(root)
    except ValueError:
        return True
    cur = root
    for part in rel.parts:
        cur = cur / part
        if _is_symlink_or_junction(cur):
            return True
    return False


def _ensure_safe_dir_under_root(target_dir: Path, root: Path, *, create: bool = True) -> Path:
    if _has_symlink_between(target_dir, root) or not target_dir.is_relative_to(root):
        raise ValueError(f"Symlink or path escape rejected under SD root: {target_dir.name}")
    rel_parts = target_dir.relative_to(root).parts
    cur = root
    for part in rel_parts:
        cur = cur / part
        if _is_symlink_or_junction(cur):
            raise ValueError(f"Refusing symlink directory under SD root: {part}")
        if create and not cur.exists():
            cur.mkdir()
        if cur.exists() and (_is_symlink_or_junction(cur) or not cur.is_dir()):
            raise ValueError(f"Refusing symlink or non-directory under SD root: {part}")
    root_res = root.resolve(strict=True)
    if cur.exists():
        cur_res = cur.resolve(strict=True)
        if not cur_res.is_relative_to(root_res):
            raise ValueError(f"Directory escapes SD root: {target_dir.name}")
        return cur_res
    return target_dir


def _atomic_write_bytes(path: Path, payload: bytes, *, containment_root: Path | None = None) -> None:
    if containment_root is not None:
        _ensure_safe_dir_under_root(path.parent, containment_root, create=True)
        if _is_symlink_or_junction(path):
            raise ValueError(f"Refusing symlink destination file: {path.name}")
    else:
        if _is_symlink_or_junction(path.parent) or _is_symlink_or_junction(path):
            raise ValueError(f"Refusing symlink destination: {path.name}")
        path.parent.mkdir(parents=True, exist_ok=True)
    fd, tmp_name = tempfile.mkstemp(prefix=f".{path.name}.", suffix=".tmp", dir=str(path.parent))
    tmp_path = Path(tmp_name)
    try:
        with os.fdopen(fd, "wb") as f:
            f.write(payload)
            f.flush()
            os.fsync(f.fileno())
        if _is_symlink_or_junction(path):
            raise ValueError(f"Refusing symlink destination file: {path.name}")
        os.replace(tmp_path, path)
    except BaseException:
        try:
            tmp_path.unlink(missing_ok=True)
        except OSError:
            pass
        raise


def build_recipe_manifest(
    spec: SoocRecipeSpec,
    lut_size: int,
    cube_bytes: bytes,
    ipsx_bytes: bytes | None,
) -> dict[str, Any]:
    """Assemble the canonical `/PRIVATE/CINEMALAB/RECIPES/<slug>.json` schema v1 document."""
    _validate_spec_bounds(spec)
    slug = spec.recipe_id
    lut_stem = slug.upper()
    cube_sha = hashlib.sha256(cube_bytes).hexdigest()
    ipsx_sha = hashlib.sha256(ipsx_bytes).hexdigest() if ipsx_bytes is not None else None
    return {
        "schema_version": SCHEMA_VERSION,
        "studio_version": STUDIO_VERSION,
        "target_model": TARGET_MODEL,
        "target_firmware": TARGET_FIRMWARE,
        "nvram_writes": 0,
        "nand_writes": 0,
        "generated_utc": datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "recipe_id": slug,
        "name": spec.name,
        "category": spec.category,
        "description": spec.description,
        "film_roll": {
            "roll_index": spec.roll_index,
            "roll_name": ROLL_NAMES[spec.roll_index],
            "creative_look_code": spec.creative_look_code,
            "creative_look_id": CREATIVE_LOOK_IDS[spec.creative_look_code],
        },
        "white_balance": {
            "mode": spec.wb_mode,
            "kelvin": spec.wb_kelvin,
            "shift_ab": spec.wb_shift_ab,
            "shift_gm": spec.wb_shift_gm,
        },
        "tone_controls": {
            "contrast": spec.contrast,
            "highlights": spec.highlights,
            "shadows": spec.shadows,
            "fade": spec.fade,
            "saturation": spec.saturation,
            "sharpness": spec.sharpness,
            "clarity": spec.clarity,
            "dro": spec.dro_level,
            "dro_id": DRO_MODES[spec.dro_level],
        },
        "stills_fx": {
            "mode": spec.sfx_mode,
            "mode_id": SFX_MODES[spec.sfx_mode],
            "stock_grain_level": spec.stock_grain_level,
            "grain_halation": bool(spec.grain_halation),
            "optical_mist": spec.optical_mist,
            "optical_mist_id": MIST_MODES[spec.optical_mist],
            "color_chrome": spec.color_chrome,
            "color_chrome_id": CHROME_MODES[spec.color_chrome],
            "clean_copy_backup": bool(spec.clean_copy_backup),
        },
        "lut": {
            "cube_filename": f"{lut_stem}.cube",
            "ipsx_filename": f"{lut_stem}.bin" if ipsx_bytes is not None else None,
            "lut_size": lut_size,
            "cube_bytes": len(cube_bytes),
            "cube_sha256": cube_sha,
            "ipsx_bytes": len(ipsx_bytes) if ipsx_bytes is not None else 0,
            "ipsx_sha256": ipsx_sha,
            "sd_pro_lut_path": f"/PRIVATE/SONY/PRO/LUT/{lut_stem}.cube",
            "sd_recipe_dir": "/PRIVATE/CINEMALAB/RECIPES",
        },
        "grading_params": asdict(spec.grading),
    }


def build_recipe_bundle(
    spec: SoocRecipeSpec,
    out_dir: Path,
    *,
    lut_size: int = 33,
    emit_ipsx: bool = True,
    pro_lut_dir: Path | None = None,
    dry_run: bool = False,
    containment_root: Path | None = None,
) -> dict[str, Any]:
    """Build `<slug>.json`, `<SLUG>.cube`, and optional 48 KB IPSX `<SLUG>.bin` atomically."""
    _validate_spec_bounds(spec)
    cube_text = generate_cube_text(spec, lut_size=lut_size)
    cube_bytes = cube_text.encode("ascii")
    ipsx_bytes = compile_cube_to_ipsx_bytes(cube_text) if emit_ipsx else None
    manifest = build_recipe_manifest(spec, lut_size, cube_bytes, ipsx_bytes)

    slug = spec.recipe_id
    lut_stem = slug.upper()
    json_path = out_dir / f"{slug}.json"
    cube_path = out_dir / f"{lut_stem}.cube"
    ipsx_path = out_dir / f"{lut_stem}.bin"
    pro_path = (pro_lut_dir / f"{lut_stem}.cube") if pro_lut_dir is not None else None

    if not dry_run:
        json_bytes = (json.dumps(manifest, indent=2, sort_keys=False) + "\n").encode("utf-8")
        _atomic_write_bytes(json_path, json_bytes, containment_root=containment_root)
        _atomic_write_bytes(cube_path, cube_bytes, containment_root=containment_root)
        if ipsx_bytes is not None:
            _atomic_write_bytes(ipsx_path, ipsx_bytes, containment_root=containment_root)
        if pro_path is not None:
            _atomic_write_bytes(pro_path, cube_bytes, containment_root=containment_root)

    return {
        "recipe_id": slug,
        "name": spec.name,
        "json_path": str(json_path),
        "cube_path": str(cube_path),
        "ipsx_path": str(ipsx_path) if ipsx_bytes is not None else None,
        "pro_lut_path": str(pro_path) if pro_path is not None else None,
        "cube_sha256": manifest["lut"]["cube_sha256"],
        "ipsx_sha256": manifest["lut"]["ipsx_sha256"],
        "ipsx_bytes": manifest["lut"]["ipsx_bytes"],
        "dry_run": dry_run,
        "manifest": manifest,
    }


def build_sooc_pack(
    out_dir: Path,
    *,
    recipe_ids: Sequence[str] | None = None,
    lut_size: int = 33,
    emit_ipsx: bool = True,
    pro_lut_dir: Path | None = None,
    dry_run: bool = False,
    containment_root: Path | None = None,
) -> dict[str, Any]:
    """Build a complete Beat-Fuji SOOC Recipe Pack + `PACK_INDEX.JSON`."""
    selected_ids = list(recipe_ids) if recipe_ids else list(BUILTIN_RECIPES.keys())
    unknown = [rid for rid in selected_ids if rid not in BUILTIN_RECIPES]
    if unknown:
        raise ValueError(f"Unknown built-in recipe IDs: {unknown}")

    results: list[dict[str, Any]] = []
    index_entries: list[dict[str, Any]] = []
    for rid in selected_ids:
        spec = BUILTIN_RECIPES[rid]
        res = build_recipe_bundle(
            spec,
            out_dir,
            lut_size=lut_size,
            emit_ipsx=emit_ipsx,
            pro_lut_dir=pro_lut_dir,
            dry_run=dry_run,
            containment_root=containment_root,
        )
        m = res["manifest"]
        results.append({k: v for k, v in res.items() if k != "manifest"})
        index_entries.append({
            "recipe_id": m["recipe_id"],
            "name": m["name"],
            "category": m["category"],
            "json_file": f"{rid}.json",
            "cube_file": m["lut"]["cube_filename"],
            "ipsx_file": m["lut"]["ipsx_filename"],
            "cube_sha256": m["lut"]["cube_sha256"],
            "ipsx_sha256": m["lut"]["ipsx_sha256"],
            "roll_index": m["film_roll"]["roll_index"],
            "creative_look_code": m["film_roll"]["creative_look_code"],
            "optical_mist": m["stills_fx"]["optical_mist"],
            "color_chrome": m["stills_fx"]["color_chrome"],
            "stock_grain_level": m["stills_fx"]["stock_grain_level"],
        })

    pack_index = {
        "schema_version": SCHEMA_VERSION,
        "studio_version": STUDIO_VERSION,
        "target_model": TARGET_MODEL,
        "target_firmware": TARGET_FIRMWARE,
        "nvram_writes": 0,
        "nand_writes": 0,
        "generated_utc": datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "recipe_count": len(index_entries),
        "recipes": index_entries,
    }
    index_path = out_dir / "PACK_INDEX.JSON"
    if not dry_run:
        _atomic_write_bytes(
            index_path,
            (json.dumps(pack_index, indent=2) + "\n").encode("utf-8"),
            containment_root=containment_root,
        )

    return {
        "ok": True,
        "out_dir": str(out_dir),
        "pro_lut_dir": str(pro_lut_dir) if pro_lut_dir else None,
        "index_path": str(index_path),
        "recipe_count": len(results),
        "dry_run": dry_run,
        "recipes": results,
    }


def export_pack_to_sd(
    sd_root: Path,
    *,
    recipe_ids: Sequence[str] | None = None,
    lut_size: int = 33,
    emit_ipsx: bool = True,
    dry_run: bool = False,
) -> dict[str, Any]:
    """Export SOOC Recipe Pack straight into a Sony SD root (`/PRIVATE/CINEMALAB/RECIPES` + `/PRIVATE/SONY/PRO/LUT`)."""
    raw_str = str(sd_root)
    if not raw_str.strip() or any(ord(ch) < 0x20 for ch in raw_str):
        raise ValueError("Invalid SD root path.")
    if raw_str.strip().startswith(("\\\\", "//", "\\/", "/\\")):
        raise ValueError("UNC or device SD root path rejected.")
    raw_root = Path(raw_str.strip())
    if ".." in raw_root.parts:
        raise ValueError("Path traversal ('..') rejected in SD root.")
    if _is_symlink_or_junction(raw_root):
        raise ValueError("Refusing symlink or junction SD root.")
    if not raw_root.exists() or not raw_root.is_dir():
        raise FileNotFoundError(f"SD root directory does not exist: {raw_root.name}")
    root = raw_root.resolve(strict=True)
    recipes_dir = _ensure_safe_dir_under_root(root / SD_RECIPES_REL, root, create=not dry_run)
    pro_lut_dir = _ensure_safe_dir_under_root(root / SD_PRO_LUT_REL, root, create=not dry_run)
    return build_sooc_pack(
        recipes_dir,
        recipe_ids=recipe_ids,
        lut_size=lut_size,
        emit_ipsx=emit_ipsx,
        pro_lut_dir=pro_lut_dir,
        dry_run=dry_run,
        containment_root=root,
    )


def validate_recipe_bundle(json_path: Path) -> dict[str, Any]:
    """Strictly validate a `<slug>.json` recipe manifest plus its companion `.cube` and `.bin` IPSX LUT."""
    errors: list[str] = []
    jp = json_path.resolve()
    if not jp.is_file():
        return {"ok": False, "path": str(jp), "errors": ["Recipe JSON file does not exist"]}

    try:
        doc = json.loads(jp.read_text(encoding="utf-8"))
    except Exception as exc:
        return {"ok": False, "path": str(jp), "errors": [f"Invalid JSON: {exc}"]}

    if not isinstance(doc, dict):
        return {"ok": False, "path": str(jp), "errors": ["Root JSON value must be an object"]}

    if doc.get("schema_version") != SCHEMA_VERSION:
        errors.append(f"Unsupported schema_version: {doc.get('schema_version')!r}")
    if doc.get("nvram_writes") != 0 or doc.get("nand_writes") != 0:
        errors.append("Recipe must declare nvram_writes==0 and nand_writes==0")

    rid = doc.get("recipe_id", "")
    if not isinstance(rid, str) or not SLUG_RE.match(rid):
        errors.append(f"Invalid recipe_id: {rid!r}")

    sfx = doc.get("stills_fx", {})
    if not isinstance(sfx, dict):
        errors.append("Missing stills_fx object")
    else:
        mist_name = sfx.get("optical_mist")
        mist_id = sfx.get("optical_mist_id")
        if mist_name not in MIST_MODES or MIST_MODES[mist_name] != mist_id:
            errors.append(f"Invalid optical_mist ({mist_name!r}, id={mist_id!r})")
        chrome_name = sfx.get("color_chrome")
        chrome_id = sfx.get("color_chrome_id")
        if chrome_name not in CHROME_MODES or CHROME_MODES[chrome_name] != chrome_id:
            errors.append(f"Invalid color_chrome ({chrome_name!r}, id={chrome_id!r})")
        gl = sfx.get("stock_grain_level")
        if not isinstance(gl, int) or not (0 <= gl <= 9):
            errors.append(f"Invalid stock_grain_level: {gl!r}")

    lut = doc.get("lut", {})
    if not isinstance(lut, dict):
        errors.append("Missing lut object")
        return {"ok": False, "path": str(jp), "errors": errors}

    cube_name = lut.get("cube_filename")
    if not isinstance(cube_name, str) or "/" in cube_name or "\\" in cube_name or ".." in cube_name:
        errors.append(f"Unsafe cube_filename: {cube_name!r}")
    else:
        cube_path = (jp.parent / cube_name).resolve()
        if cube_path.parent != jp.parent:
            errors.append("cube_filename escapes recipe directory")
        elif not cube_path.is_file():
            errors.append(f"Missing companion .cube file: {cube_name}")
        else:
            raw_cube = cube_path.read_bytes()
            got_sha = hashlib.sha256(raw_cube).hexdigest()
            if lut.get("cube_sha256") and got_sha != lut.get("cube_sha256"):
                errors.append(f".cube SHA-256 mismatch: got {got_sha[:16]}, expected {str(lut.get('cube_sha256'))[:16]}")
            try:
                n, tbl, _ = _ipsx.parse_cube_text(raw_cube.decode("ascii"))
                if lut.get("lut_size") != n:
                    errors.append(f"lut_size mismatch: manifest={lut.get('lut_size')}, cube={n}")
                for v in tbl:
                    if math.isnan(v) or math.isinf(v) or v < -1e-4 or v > 1.0001:
                        errors.append(f"Out-of-bounds LUT sample value: {v}")
                        break
            except Exception as exc:
                errors.append(f"Invalid .cube contents: {exc}")

    ipsx_name = lut.get("ipsx_filename")
    if ipsx_name is not None:
        if not isinstance(ipsx_name, str) or "/" in ipsx_name or "\\" in ipsx_name or ".." in ipsx_name:
            errors.append(f"Unsafe ipsx_filename: {ipsx_name!r}")
        else:
            ipsx_path = (jp.parent / ipsx_name).resolve()
            if ipsx_path.parent != jp.parent:
                errors.append("ipsx_filename escapes recipe directory")
            elif not ipsx_path.is_file():
                errors.append(f"Missing companion IPSX .bin file: {ipsx_name}")
            else:
                raw_bin = ipsx_path.read_bytes()
                if len(raw_bin) != _ipsx.IPSX_BIN_SIZE:
                    errors.append(f"IPSX binary size {len(raw_bin)} != {_ipsx.IPSX_BIN_SIZE}")
                got_bsha = hashlib.sha256(raw_bin).hexdigest()
                if lut.get("ipsx_sha256") and got_bsha != lut.get("ipsx_sha256"):
                    errors.append(f"IPSX SHA-256 mismatch: got {got_bsha[:16]}, expected {str(lut.get('ipsx_sha256'))[:16]}")

    return {
        "ok": len(errors) == 0,
        "path": str(jp),
        "recipe_id": rid,
        "errors": errors,
    }


def list_builtin_recipes() -> list[dict[str, Any]]:
    """Return Studio Hub-friendly metadata summaries for all built-in SOOC recipes."""
    out: list[dict[str, Any]] = []
    for rid, spec in BUILTIN_RECIPES.items():
        out.append({
            "recipe_id": rid,
            "name": spec.name,
            "category": spec.category,
            "description": spec.description,
            "roll_index": spec.roll_index,
            "roll_name": ROLL_NAMES[spec.roll_index],
            "creative_look_code": spec.creative_look_code,
            "wb_kelvin": spec.wb_kelvin,
            "wb_shift_ab": spec.wb_shift_ab,
            "wb_shift_gm": spec.wb_shift_gm,
            "dro_level": spec.dro_level,
            "optical_mist": spec.optical_mist,
            "optical_mist_id": MIST_MODES[spec.optical_mist],
            "color_chrome": spec.color_chrome,
            "color_chrome_id": CHROME_MODES[spec.color_chrome],
            "stock_grain_level": spec.stock_grain_level,
            "grain_halation": spec.grain_halation,
            "clean_copy_backup": spec.clean_copy_backup,
        })
    return out


def _build_arg_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(
        prog="sooc_recipe_studio.py",
        description="Sony a7C II Beat-Fuji SOOC Recipe Pack Builder, 33^3 .cube & 48 KB IPSX Compiler.",
    )
    sub = p.add_subparsers(dest="cmd", required=True)

    p_list = sub.add_parser("list", help="List all built-in Beat-Fuji SOOC recipes")
    p_list.add_argument("--json", action="store_true", help="Emit JSON output")

    p_pack = sub.add_parser("build-pack", help="Build a SOOC Recipe Pack (.json + .cube + 48 KB IPSX .bin)")
    p_pack.add_argument("--out", required=True, type=Path, help="Output directory for recipe bundles")
    p_pack.add_argument("--pro-lut-dir", type=Path, default=None, help="Optional extra dir for .cube copies")
    p_pack.add_argument("--recipes", nargs="*", default=None, help="Subset of built-in recipe IDs")
    p_pack.add_argument("--lut-size", type=int, choices=(17, 33), default=33)
    p_pack.add_argument("--no-ipsx", action="store_true", help="Skip 48 KB IPSX .bin compilation")
    p_pack.add_argument("--dry-run", action="store_true", help="Compute manifests without writing files")
    p_pack.add_argument("--json", action="store_true", help="Emit JSON output")

    p_one = sub.add_parser("build-recipe", help="Build a single custom recipe from a JSON spec file")
    p_one.add_argument("--spec", required=True, type=Path, help="Path to custom recipe JSON override")
    p_one.add_argument("--out", required=True, type=Path, help="Output directory")
    p_one.add_argument("--lut-size", type=int, choices=(17, 33), default=33)
    p_one.add_argument("--no-ipsx", action="store_true")
    p_one.add_argument("--json", action="store_true")

    p_sd = sub.add_parser("export-sd", help="Export SOOC pack directly to a Sony SD card root")
    p_sd.add_argument("--sd-root", required=True, type=Path, help="Mounted SD card root path")
    p_sd.add_argument("--recipes", nargs="*", default=None)
    p_sd.add_argument("--lut-size", type=int, choices=(17, 33), default=33)
    p_sd.add_argument("--dry-run", action="store_true")
    p_sd.add_argument("--json", action="store_true")

    p_val = sub.add_parser("validate", help="Validate a recipe JSON file or a whole RECIPES directory")
    p_val.add_argument("target", type=Path, help="Path to <slug>.json or directory of recipes")
    p_val.add_argument("--json", action="store_true")

    return p


def main(argv: Sequence[str] | None = None) -> int:
    args = _build_arg_parser().parse_args(argv)
    if args.cmd == "list":
        items = list_builtin_recipes()
        if args.json:
            print(json.dumps({"studio_version": STUDIO_VERSION, "recipes": items}, indent=2))
        else:
            for it in items:
                print(
                    f"{it['recipe_id']:22s} | {it['name']:20s} | Roll {it['roll_index']} {it['creative_look_code']:3s} | "
                    f"WB {it['wb_kelvin']}K | Mist={it['optical_mist']:9s} | Chrome={it['color_chrome']:6s} | Grain={it['stock_grain_level']}"
                )
        return 0

    if args.cmd == "build-pack":
        res = build_sooc_pack(
            args.out,
            recipe_ids=args.recipes,
            lut_size=args.lut_size,
            emit_ipsx=not args.no_ipsx,
            pro_lut_dir=args.pro_lut_dir,
            dry_run=args.dry_run,
        )
        if args.json:
            print(json.dumps(res, indent=2))
        else:
            print(f"Built {res['recipe_count']} SOOC recipes -> {res['out_dir']} (dry_run={res['dry_run']})")
        return 0

    if args.cmd == "build-recipe":
        raw = json.loads(args.spec.read_text(encoding="utf-8"))
        spec = spec_from_dict(raw)
        res = build_recipe_bundle(spec, args.out, lut_size=args.lut_size, emit_ipsx=not args.no_ipsx)
        payload = {k: v for k, v in res.items() if k != "manifest"}
        if args.json:
            print(json.dumps(payload, indent=2))
        else:
            print(f"Built custom SOOC recipe {spec.recipe_id} -> {args.out}")
        return 0

    if args.cmd == "export-sd":
        res = export_pack_to_sd(args.sd_root, recipe_ids=args.recipes, lut_size=args.lut_size, dry_run=args.dry_run)
        if args.json:
            print(json.dumps(res, indent=2))
        else:
            print(f"Exported {res['recipe_count']} SOOC recipes to SD root {args.sd_root} (dry_run={res['dry_run']})")
        return 0

    if args.cmd == "validate":
        tgt: Path = args.target
        targets = sorted(
            p for p in tgt.glob("*.json") if p.name.upper() != "PACK_INDEX.JSON"
        ) if tgt.is_dir() else [tgt]
        reports = [validate_recipe_bundle(p) for p in targets]
        all_ok = bool(reports) and all(r["ok"] for r in reports)
        if args.json:
            print(json.dumps({"ok": all_ok, "checked": len(reports), "reports": reports}, indent=2))
        else:
            for r in reports:
                st = "PASS" if r["ok"] else f"FAIL: {r['errors']}"
                print(f"[{st}] {r['path']}")
        return 0 if all_ok else 1

    return 2


if __name__ == "__main__":
    raise SystemExit(main())
