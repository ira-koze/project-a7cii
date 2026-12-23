#!/usr/bin/env python3
"""
lut_lab_generator.py — Wave 27 Parametric Spectral Print-Film 33^3 / 17^3 `.cube` LUT Generator
                       (Pure Python 3.10+ standard library — zero external dependencies!)

Generates clean-room Adobe `.cube` 3D LUTs for Sony S-Log3 / S-Gamut3.Cine -> Rec.709 / Cinema Print
ready for:
  - Direct upload into `mlut_ram_c2_v1` v4's 16 volatile RAM slots via `push_mlut_cube.py` or Studio Hub,
  - Read-only SD import (`/PRIVATE/SONY/PRO/LUT/`),
  - Post-production matching in DaVinci Resolve / Premiere Pro / Final Cut Pro!

Supported Base Recipes:
  - `kodak_2383_d65`  : Subtractive CMY Beer-Lambert Kodak 2383 D65 Cinema Print
  - `kodak_2383_d55`  : Warm 5500K Theatrical Kodak 2383 Print Stock
  - `fuji_3513di`     : Subtractive CMY Fujifilm 3513DI Cinema Print
  - `arri_reveal_709` : ARRI Reveal-Style Neutral Cine 709 (low CIE ΔE2000)
  - `cinestill_800t`  : Tungsten 3200K Night-Shoulder Cinema Print
  - `kodak_trix_400`  : Panchromatic Silver-Gelatin Kodak Tri-X 400 B&W
  - `mono_clip_check` : Monochrome Exposure + >94% Crimson Clip / <3% Cobalt Crush

Parametric Controls (validated & bounded):
  - `contrast`           : [-0.50 .. +0.50] (default 0.0; modulates H&D print gamma / curve slope)
  - `split_warmth`       : [-1.00 .. +1.00] (default 0.0; negative = cooler cyan, positive = warmer amber)
  - `shadow_density`     : [-0.50 .. +0.50] (default 0.0; deeper blacks (+) vs lifted velvety toe (-))
  - `highlight_shoulder` : [-0.50 .. +0.50] (default 0.0; softer filmic rolloff (+) vs brighter highlights (-))
  - `saturation`         : [ 0.00 ..  1.60] (default 1.0; luma-preserving chroma scaling)
  - `exposure_ev`        : [-2.00 .. +2.00] (default 0.0; optical printer light exposure trim in stops)
"""
from __future__ import annotations

import argparse
from dataclasses import asdict, dataclass
import math
from pathlib import Path
from typing import Any

# Published Sony S-Gamut3.Cine (D65) -> Rec.709 (D65) exact linear 3x3 matrix
M_SG3C_709 = (
    ( 1.6269474, -0.5401385, -0.0868089),
    (-0.1785155,  1.4179409, -0.2394254),
    (-0.0444361, -0.1959200,  1.2403561),
)

RECIPES: dict[str, dict[str, Any]] = {
    "kodak_2383_d65": {
        "label": "Kodak 2383 D65",
        "kind": "print",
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
        "tagline": "Colorimetric neutral Cine 709 · ultra-low MacBeth ΔE2000 · perceptual highlight desat",
        "power": 1.60, "desat_start": 0.62, "desat_strength": 0.55,
    },
    "cinestill_800t": {
        "label": "CineStill 800T",
        "kind": "print",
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
        "tagline": "Panchromatic silver-gelatin darkroom curve · Grade 3 contrast · strictly achromatic",
        "weights": (0.38, 0.50, 0.12), "gamma": 1.48, "pivot_k": 0.24,
    },
    "mono_clip_check": {
        "label": "Mono Clip Check",
        "kind": "monoclip",
        "tagline": "Calibrated monochrome exposure monitor · >94% crimson clip · <3% cobalt crush",
        "low_thresh": 0.03, "high_thresh": 0.94,
    },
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

    def validated(self) -> "LutRecipeParams":
        if self.recipe not in RECIPES:
            raise ValueError(f"Unknown recipe '{self.recipe}'. Expected one of: {', '.join(sorted(RECIPES))}")
        if isinstance(self.size, bool) or self.size not in (17, 33):
            raise ValueError(f"Unsupported LUT_3D_SIZE {self.size}; Sony IPSX requires 17 or 33.")

        def _fclamp(val: float, lo: float, hi: float, name: str) -> float:
            if isinstance(val, bool):
                raise ValueError(f"Parameter '{name}' must be a finite number.")
            f = float(val)
            if not math.isfinite(f):
                raise ValueError(f"Parameter '{name}' must be finite (got {val}).")
            return max(lo, min(hi, f))

        clean_title = " ".join(str(self.title).replace("\r", " ").replace("\n", " ").split())
        return LutRecipeParams(
            recipe=self.recipe,
            title=clean_title[:48] or RECIPES[self.recipe]["label"],
            size=int(self.size),
            contrast=_fclamp(self.contrast, -0.50, 0.50, "contrast"),
            split_warmth=_fclamp(self.split_warmth, -1.00, 1.00, "split_warmth"),
            shadow_density=_fclamp(self.shadow_density, -0.50, 0.50, "shadow_density"),
            highlight_shoulder=_fclamp(self.highlight_shoulder, -0.50, 0.50, "highlight_shoulder"),
            saturation=_fclamp(self.saturation, 0.00, 1.60, "saturation"),
            exposure_ev=_fclamp(self.exposure_ev, -2.00, 2.00, "exposure_ev"),
        )

    def to_dict(self) -> dict[str, Any]:
        return asdict(self)


def _clamp01(v: float) -> float:
    return 0.0 if v < 0.0 else (1.0 if v > 1.0 else v)


def slog3_to_lin(x: float) -> float:
    c = x * 1023.0
    if c >= 171.2102946929:
        return max(0.0, (10.0 ** ((c - 420.0) / 261.5)) * 0.19 - 0.01)
    return max(0.0, (c - 95.0) * 0.01125 / (171.2102946929 - 95.0))


def sg3c_to_709_soft(r: float, g: float, b: float) -> tuple[float, float, float]:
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


def bt709_oetf(v: float) -> float:
    v = _clamp01(v)
    if v < 0.018:
        return 4.5 * v
    return _clamp01(1.099 * (v ** 0.45) - 0.099)


def evaluate_recipe_rgb(p: LutRecipeParams, sr: float, sg: float, sb: float) -> tuple[float, float, float]:
    """Evaluate parametric spectral print-film recipe for one S-Log3/S-Gamut3.Cine RGB triplet."""
    spec = RECIPES[p.recipe]
    rl, gl, bl = slog3_to_lin(sr), slog3_to_lin(sg), slog3_to_lin(sb)

    # Exposure trim in scene-linear light (optical printer light)
    if p.exposure_ev != 0.0:
        ev_gain = 2.0 ** p.exposure_ev
        rl *= ev_gain
        gl *= ev_gain
        bl *= ev_gain

    r7, g7, b7 = sg3c_to_709_soft(rl, gl, bl)
    kind = spec["kind"]

    if kind == "print":
        sc = spec["exp_scale"]
        mn = spec["m_neg"]
        er = max(1e-5, sc * (mn[0][0] * r7 + mn[0][1] * g7 + mn[0][2] * b7))
        eg = max(1e-5, sc * (mn[1][0] * r7 + mn[1][1] * g7 + mn[1][2] * b7))
        eb = max(1e-5, sc * (mn[2][0] * r7 + mn[2][1] * g7 + mn[2][2] * b7))

        d_min = max(0.005, spec["d_min"] + 0.035 * p.highlight_shoulder)
        d_max = max(1.40, spec["d_max"] + 0.55 * p.shadow_density)
        gamma = max(0.32, spec["gamma"] * (1.0 + 0.45 * p.contrast))
        pivot = spec["pivot"] - 0.35 * p.highlight_shoulder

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
        # Split warmth shifts projection white-point + highlight warmth gently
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

    elif kind == "reveal":
        y = 0.212639 * r7 + 0.715169 * g7 + 0.072192 * b7
        if y <= 1e-7:
            return (0.0, 0.0, 0.0)
        pwr = max(1.05, spec["power"] * (1.0 - 0.30 * p.highlight_shoulder))
        yp = (y ** (1.0 + 0.28 * p.contrast)) ** pwr
        y_tm = (y ** (1.0 + 0.28 * p.contrast)) / ((1.0 + yp) ** (1.0 / pwr))
        if p.shadow_density != 0.0:
            y_tm = _clamp01(y_tm ** (1.0 + 0.25 * p.shadow_density))
        sc = y_tm / y
        ds = _clamp01((y_tm - spec["desat_start"]) / (1.0 - spec["desat_start"]))
        ds = (ds * ds) * spec["desat_strength"]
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

    elif kind == "monoclip":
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

    else:  # kodak_trix_400
        wr, wg, wb = spec["weights"]
        y = max(0.0, wr * r7 + wg * g7 + wb * b7)
        if y <= 1e-7:
            return (0.0, 0.0, 0.0)
        g_eff = max(0.95, spec["gamma"] * (1.0 + 0.40 * p.contrast))
        k_eff = max(0.10, spec["pivot_k"] * (1.0 + 0.30 * p.shadow_density))
        yp = y ** g_eff
        v = yp / (yp + k_eff)
        bw = _clamp01((v ** (0.50 + 0.08 * p.highlight_shoulder)) * 1.015 - 0.012)
        if p.split_warmth != 0.0:
            # Optional selenium/sepia paper toning when split_warmth != 0
            ton = bw * (1.0 - bw) * 0.09 * p.split_warmth
            return (_clamp01(bw + ton), _clamp01(bw + 0.3 * ton), _clamp01(bw - ton))
        return (bw, bw, bw)

    # Luma-preserving saturation adjustment (Rec.709 display domain)
    if abs(p.saturation - 1.0) > 1e-6:
        yd = 0.2126 * or_ + 0.7152 * og + 0.0722 * ob
        or_ = _clamp01(yd + (or_ - yd) * p.saturation)
        og  = _clamp01(yd + (og  - yd) * p.saturation)
        ob  = _clamp01(yd + (ob  - yd) * p.saturation)
    return (or_, og, ob)


def generate_cube_text(params: LutRecipeParams) -> str:
    """Generate a valid Adobe `.cube` (R-fastest, 17^3 or 33^3) string with metadata header."""
    p = params.validated()
    n = p.size
    denom = float(n - 1)
    safe_title = p.title.replace('"', "'")[:48]
    lines = [
        "# Generated by Project a7C II Wave 27 Spectral LUT Lab (0 external dependencies)",
        f"# Recipe: {p.recipe} | Contrast: {p.contrast:+.2f} | Warmth: {p.split_warmth:+.2f} | "
        f"Shadow: {p.shadow_density:+.2f} | Shoulder: {p.highlight_shoulder:+.2f} | "
        f"Sat: {p.saturation:.2f} | EV: {p.exposure_ev:+.2f}",
        f'TITLE "{safe_title}"',
        "DOMAIN_MIN 0.0 0.0 0.0",
        "DOMAIN_MAX 1.0 1.0 1.0",
        f"LUT_3D_SIZE {n}",
    ]
    # Adobe .cube standard order: R varies fastest, then G, then B
    for bi in range(n):
        sb = bi / denom
        for gi in range(n):
            sg = gi / denom
            for ri in range(n):
                sr = ri / denom
                or_, og, ob = evaluate_recipe_rgb(p, sr, sg, sb)
                lines.append(f"{or_:.6f} {og:.6f} {ob:.6f}")
    return "\n".join(lines) + "\n"


def list_recipes() -> list[dict[str, Any]]:
    return [
        {
            "id": rid,
            "label": spec["label"],
            "kind": spec["kind"],
            "tagline": spec["tagline"],
        }
        for rid, spec in RECIPES.items()
    ]


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Project a7C II Wave 27 Parametric Spectral Print-Film .cube Generator")
    ap.add_argument("--recipe", default="kodak_2383_d65", choices=sorted(RECIPES.keys()))
    ap.add_argument("--size", type=int, default=33, choices=(17, 33))
    ap.add_argument("--title", default="")
    ap.add_argument("--contrast", type=float, default=0.0)
    ap.add_argument("--split-warmth", type=float, default=0.0)
    ap.add_argument("--shadow-density", type=float, default=0.0)
    ap.add_argument("--highlight-shoulder", type=float, default=0.0)
    ap.add_argument("--saturation", type=float, default=1.0)
    ap.add_argument("--exposure-ev", type=float, default=0.0)
    ap.add_argument("--out", type=Path, help="Output .cube file path")
    ap.add_argument("--generate-pack", type=Path, help="Generate all 7 default 33^3 .cube recipes into directory")
    args = ap.parse_args(argv)

    if args.generate_pack:
        args.generate_pack.mkdir(parents=True, exist_ok=True)
        for rid, spec in RECIPES.items():
            p = LutRecipeParams(recipe=rid, title=spec["label"], size=args.size)
            txt = generate_cube_text(p)
            dst = args.generate_pack / f"a7cii_{rid}_{args.size}.cube"
            dst.write_text(txt, encoding="utf-8", newline="\n")
            print(f"  Wrote {dst.name} ({len(txt):,} B, {args.size}^3)")
        return 0

    p = LutRecipeParams(
        recipe=args.recipe,
        title=args.title,
        size=args.size,
        contrast=args.contrast,
        split_warmth=args.split_warmth,
        shadow_density=args.shadow_density,
        highlight_shoulder=args.highlight_shoulder,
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
