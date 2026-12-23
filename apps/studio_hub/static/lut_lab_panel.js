/* Project a7C II — Studio Hub Wave 28 Real-Time Interactive Spectral LUT Lab (`lut_lab_panel.js`)
 *
 * Pure vanilla ES2020 + HTML5 Canvas (zero CDN, zero external libraries).
 * Features:
 *   - Exact client-side 17^3 spectral recipe synthesizer matching `lut_lab_generator.py` v28.0 (all 11 recipes)
 *   - Real-time 6-tetrahedron 3D LUT interpolation on Canvas (< 6 ms/frame at 640x360)
 *   - Built-in procedural S-Log3 Cinema Test Frame (MacBeth 24-patch + skin-tone sphere +
 *     +5.5 EV tungsten/neon speculars + 15-stop exposure ramp) + drag-and-drop user photo/frame loader
 *   - Interactive Before/After split-wipe slider (pointer drag + keyboard accessible)
 *   - Live Mini RGB Parade Scope Canvas computed in real time from the graded output frame
 *   - 1-Click Download .cube (17^3 / 33^3 / 65^3) + Push Live to Camera 60fps HW IPSX Slot 1..16
 */
(function (root) {
  "use strict";

  const ENGINE_VERSION = "v28.0";

  // Published Sony S-Gamut3.Cine (D65) <-> ITU-R BT.709 (D65) & ACES AP1 (D60) exact matrices
  const M_SG3C_709 = [
    [ 1.6269474, -0.5401385, -0.0868089],
    [-0.1785155,  1.4179409, -0.2394254],
    [-0.0444361, -0.1959200,  1.2403561],
  ];
  const M_709_TO_SG3C = [
    [0.6456795, 0.2591145, 0.0952060],
    [0.0875300, 0.7596996, 0.1527704],
    [0.0369574, 0.1292809, 0.8337617],
  ];
  const M_SG3C_TO_AP1 = [
    [ 0.9347617,  0.1409836, -0.0757454],
    [-0.0499797,  1.2587857, -0.2088061],
    [-0.0246706, -0.0261859,  1.0508565],
  ];

  // Standard 24-patch BabelColor MacBeth ColorChecker (D65 sRGB 8-bit)
  const MACBETH_24 = [
    [115, 82, 68], [194, 150, 130], [98, 122, 157], [87, 108, 67], [133, 128, 177], [103, 189, 170],
    [214, 126, 44], [80, 91, 166], [193, 90, 99], [94, 60, 108], [157, 188, 64], [224, 163, 46],
    [56, 61, 150], [70, 148, 73], [175, 54, 60], [231, 199, 31], [187, 86, 149], [8, 133, 161],
    [243, 243, 242], [200, 200, 200], [160, 160, 160], [122, 122, 121], [85, 85, 85], [52, 52, 52],
  ];

  const RECIPES = {
    open_filmic_rolloff: {
      label: "Open Filmic Rolloff",
      kind: "filmic",
      category: "Filmic & Neutral DRT",
      tagline: "AgX/OpenDRT-inspired desaturating highlight rolloff · skin-tone hue locked to +6 EV",
      power: 1.42, mid_scale: 1.075, desat_knee: 0.34, desat_rate: 0.30, base_density: 0.06,
    },
    kodak_2383_neutral_print: {
      label: "Kodak 2383 Neutral Print (D60)",
      kind: "print",
      category: "Photochemical Print Stocks",
      tagline: "Balanced D60 photochemical print curve · clean shadow density · zero cyan/green cast",
      m_neg: [[1.042, -0.028, -0.014], [-0.016, 1.036, -0.020], [-0.020, -0.030, 1.050]],
      m_dye: [[0.92, 0.05, 0.03], [0.04, 0.91, 0.05], [0.02, 0.05, 0.93]],
      d_min: 0.030, d_max: 2.65, gamma: 0.60, pivot: -2.18, exp_scale: 1.00,
      wp_rgb: [1.004, 1.000, 0.992], sh_rgb: [0.0, 0.0, 0.0], hi_rgb: [0.005, 0.002, -0.007],
    },
    slog3_to_rec709_cst: {
      label: "S-Log3 to Rec.709 CST",
      kind: "cst_709",
      category: "Technical Transforms",
      tagline: "Exact S-Gamut3.Cine/S-Log3 -> ITU-R BT.709 technical CST · CIE Delta-E2000 verified",
      knee_start: 0.80,
    },
    slog3_to_acescct_utility: {
      label: "S-Log3 to ACEScct (AP1)",
      kind: "acescct",
      category: "Technical Transforms",
      tagline: "Exact Bradford-adapted S-Gamut3.Cine/S-Log3 -> ACEScct (AP1) log-to-log grading bridge",
    },
    kodak_2383_d65: {
      label: "Kodak 2383 D65",
      kind: "print",
      category: "Photochemical Print Stocks",
      tagline: "Subtractive CMY Beer-Lambert cinema print · teal shadows · warm amber highlights",
      m_neg: [[1.060, -0.040, -0.020], [-0.020, 1.050, -0.030], [-0.035, -0.055, 1.090]],
      m_dye: [[0.91, 0.06, 0.03], [0.04, 0.89, 0.07], [0.02, 0.05, 0.93]],
      d_min: 0.035, d_max: 2.55, gamma: 0.62, pivot: -2.05, exp_scale: 1.00,
      wp_rgb: [1.000, 1.000, 1.000], sh_rgb: [-0.065, 0.015, 0.080], hi_rgb: [0.045, 0.016, -0.052],
    },
    kodak_2383_d55: {
      label: "Kodak 2383 D55 Warm",
      kind: "print",
      category: "Photochemical Print Stocks",
      tagline: "Warm 5500K theatrical print balance · golden ivory highlights · rich shadows",
      m_neg: [[1.060, -0.040, -0.020], [-0.020, 1.050, -0.030], [-0.035, -0.055, 1.090]],
      m_dye: [[0.91, 0.06, 0.03], [0.04, 0.89, 0.07], [0.02, 0.05, 0.93]],
      d_min: 0.035, d_max: 2.55, gamma: 0.62, pivot: -2.05, exp_scale: 1.00,
      wp_rgb: [1.045, 1.000, 0.905], sh_rgb: [-0.040, 0.012, 0.050], hi_rgb: [0.058, 0.022, -0.072],
    },
    fuji_3513di: {
      label: "Fujifilm 3513DI",
      kind: "print",
      category: "Photochemical Print Stocks",
      tagline: "Subtractive CMY Fuji print · emerald foliage · creamy skin · velvety lifted blacks",
      m_neg: [[1.035, -0.025, -0.010], [-0.035, 1.055, -0.020], [-0.020, -0.030, 1.050]],
      m_dye: [[0.92, 0.05, 0.03], [0.05, 0.90, 0.05], [0.02, 0.06, 0.92]],
      d_min: 0.042, d_max: 2.35, gamma: 0.56, pivot: -2.05, exp_scale: 1.00,
      wp_rgb: [0.990, 1.012, 1.005], sh_rgb: [-0.048, 0.030, 0.040], hi_rgb: [0.028, 0.014, -0.022],
    },
    arri_reveal_709: {
      label: "ARRI Reveal 709",
      kind: "reveal",
      category: "Filmic & Neutral DRT",
      tagline: "Colorimetric neutral Cine 709 · ultra-low MacBeth Delta-E2000 · perceptual highlight desat",
      power: 1.60, desat_start: 0.62, desat_strength: 0.55,
    },
    cinestill_800t: {
      label: "CineStill 800T",
      kind: "print",
      category: "Photochemical Print Stocks",
      tagline: "Tungsten 3200K night-shoulder print · deep steel-blue shadows · warm amber highlights",
      m_neg: [[1.065, -0.040, -0.025], [-0.025, 1.045, -0.020], [-0.030, -0.050, 1.080]],
      m_dye: [[0.90, 0.06, 0.04], [0.04, 0.89, 0.07], [0.03, 0.05, 0.92]],
      d_min: 0.038, d_max: 2.40, gamma: 0.58, pivot: -2.15, exp_scale: 1.10,
      wp_rgb: [0.955, 0.995, 1.045], sh_rgb: [-0.085, 0.008, 0.110], hi_rgb: [0.085, 0.020, -0.068],
    },
    kodak_trix_400: {
      label: "Kodak Tri-X 400 B&W",
      kind: "trix",
      category: "B&W & Exposure Monitors",
      tagline: "Panchromatic silver-gelatin darkroom curve · Grade 3 contrast · strictly achromatic",
      weights: [0.38, 0.50, 0.12], gamma: 1.48, pivot_k: 0.24,
    },
    mono_clip_check: {
      label: "Mono Clip Check",
      kind: "monoclip",
      category: "B&W & Exposure Monitors",
      tagline: "Calibrated monochrome exposure monitor · >94% crimson clip · <3% cobalt crush",
      low_thresh: 0.03, high_thresh: 0.94,
    },
  };

  function clamp01(v) {
    return v < 0 ? 0 : (v > 1 ? 1 : v);
  }

  function smoothstep(e0, e1, x) {
    if (e1 <= e0) return x < e0 ? 0 : 1;
    const t = clamp01((x - e0) / (e1 - e0));
    return t * t * (3 - 2 * t);
  }

  function srgbToLin(u) {
    return u <= 0.04045 ? u / 12.92 : Math.pow((u + 0.055) / 1.055, 2.4);
  }

  function slog3ToLin(x) {
    const c = x * 1023.0;
    if (c >= 171.2102946929) {
      return Math.max(0.0, Math.pow(10.0, (c - 420.0) / 261.5) * 0.19 - 0.01);
    }
    return Math.max(0.0, (c - 95.0) * 0.01125 / (171.2102946929 - 95.0));
  }

  function linToSlog3(lin) {
    if (lin >= 0.01125) {
      return (420.0 + Math.log10((lin + 0.01) / 0.19) * 261.5) / 1023.0;
    }
    return (lin * (171.2102946929 - 95.0) / 0.01125 + 95.0) / 1023.0;
  }

  function linToAcescct(lin) {
    if (lin <= 0.0078125) {
      return clamp01(10.5402377416545 * lin + 0.0729055341958355);
    }
    return clamp01((Math.log2(lin) + 9.72) / 17.52);
  }

  function bt709Oetf(v) {
    const c = clamp01(v);
    if (c < 0.018) return 4.5 * c;
    return clamp01(1.099 * Math.pow(c, 0.45) - 0.099);
  }

  function sg3cTo709Soft(r, g, b) {
    const r7 = M_SG3C_709[0][0] * r + M_SG3C_709[0][1] * g + M_SG3C_709[0][2] * b;
    const g7 = M_SG3C_709[1][0] * r + M_SG3C_709[1][1] * g + M_SG3C_709[1][2] * b;
    const b7 = M_SG3C_709[2][0] * r + M_SG3C_709[2][1] * g + M_SG3C_709[2][2] * b;
    const m = Math.max(r7, g7, b7);
    if (m <= 1e-6) return [0, 0, 0];
    const ch = [r7, g7, b7];
    for (let i = 0; i < 3; i++) {
      let d = (m - ch[i]) / m;
      if (d > 0.85) {
        const e = d - 0.85;
        d = 0.85 + (0.15 * e) / (0.15 + e);
      }
      ch[i] = Math.max(0.0, m * (1.0 - d));
    }
    return ch;
  }

  function sg3cTo709Exact(r, g, b) {
    const r7 = M_SG3C_709[0][0] * r + M_SG3C_709[0][1] * g + M_SG3C_709[0][2] * b;
    const g7 = M_SG3C_709[1][0] * r + M_SG3C_709[1][1] * g + M_SG3C_709[1][2] * b;
    const b7 = M_SG3C_709[2][0] * r + M_SG3C_709[2][1] * g + M_SG3C_709[2][2] * b;
    const mn = Math.min(r7, g7, b7);
    if (mn >= 0.0) return [r7, g7, b7];
    const y = 0.212639 * r7 + 0.715169 * g7 + 0.072192 * b7;
    if (y <= 1e-7) return [0, 0, 0];
    const t = y / (y - mn);
    return [
      Math.max(0.0, y + (r7 - y) * t),
      Math.max(0.0, y + (g7 - y) * t),
      Math.max(0.0, y + (b7 - y) * t),
    ];
  }

  function sg3cToAp1Exact(r, g, b) {
    const ra = M_SG3C_TO_AP1[0][0] * r + M_SG3C_TO_AP1[0][1] * g + M_SG3C_TO_AP1[0][2] * b;
    const ga = M_SG3C_TO_AP1[1][0] * r + M_SG3C_TO_AP1[1][1] * g + M_SG3C_TO_AP1[1][2] * b;
    const ba = M_SG3C_TO_AP1[2][0] * r + M_SG3C_TO_AP1[2][1] * g + M_SG3C_TO_AP1[2][2] * b;
    const mn = Math.min(ra, ga, ba);
    if (mn >= 0.0) return [ra, ga, ba];
    const y = 0.2722287 * ra + 0.6740818 * ga + 0.0536895 * ba;
    if (y <= 1e-7) return [0, 0, 0];
    const t = y / (y - mn);
    return [
      Math.max(0.0, y + (ra - y) * t),
      Math.max(0.0, y + (ga - y) * t),
      Math.max(0.0, y + (ba - y) * t),
    ];
  }

  function applyFinishing(or_, og, ob, p) {
    let r = or_, g = og, b = ob;
    if (Math.abs(p.film_density) > 1e-6) {
      const chroma = Math.max(r, g, b) - Math.min(r, g, b);
      if (chroma > 1e-6) {
        const sc = Math.max(0.45, Math.min(1.35, 1.0 - 0.32 * p.film_density * chroma));
        r = clamp01(r * sc);
        g = clamp01(g * sc);
        b = clamp01(b * sc);
      }
    }
    if (p.halation_tint > 1e-6) {
      const yh = 0.2126 * r + 0.7152 * g + 0.0722 * b;
      const hm = smoothstep(0.60, 0.96, yh);
      if (hm > 0) {
        const amp = 0.14 * p.halation_tint * hm * (1.0 - 0.30 * hm);
        r = clamp01(r + amp);
        g = clamp01(g + 0.30 * amp);
        b = clamp01(b - 0.35 * amp);
      }
    }
    if (Math.abs(p.saturation - 1.0) > 1e-6) {
      const yd = 0.2126 * r + 0.7152 * g + 0.0722 * b;
      r = clamp01(yd + (r - yd) * p.saturation);
      g = clamp01(yd + (g - yd) * p.saturation);
      b = clamp01(yd + (b - yd) * p.saturation);
    }
    return [r, g, b];
  }

  function evalFromLinear(p, rlIn, glIn, blIn) {
    const spec = RECIPES[p.recipe] || RECIPES.kodak_2383_d65;
    let rl = rlIn, gl = glIn, bl = blIn;
    if (p.exposure_ev !== 0) {
      const evGain = Math.pow(2.0, p.exposure_ev);
      rl *= evGain; gl *= evGain; bl *= evGain;
    }

    const kind = spec.kind;
    if (kind === "acescct") {
      let [ra, ga, ba] = sg3cToAp1Exact(rl, gl, bl);
      if (Math.abs(p.contrast) > 1e-6 || Math.abs(p.pivot) > 1e-6) {
        const piv = 0.18 * Math.pow(2.0, p.pivot * 1.5);
        const cExp = Math.max(0.55, 1.0 + 0.40 * p.contrast);
        ra = ra > 1e-8 ? piv * Math.pow(ra / piv, cExp) : 0;
        ga = ga > 1e-8 ? piv * Math.pow(ga / piv, cExp) : 0;
        ba = ba > 1e-8 ? piv * Math.pow(ba / piv, cExp) : 0;
      }
      let r = linToAcescct(ra), g = linToAcescct(ga), b = linToAcescct(ba);
      if (Math.abs(p.saturation - 1.0) > 1e-6) {
        const ya = 0.2722287 * r + 0.6740818 * g + 0.0536895 * b;
        r = clamp01(ya + (r - ya) * p.saturation);
        g = clamp01(ya + (g - ya) * p.saturation);
        b = clamp01(ya + (b - ya) * p.saturation);
      }
      return [r, g, b];
    }

    if (kind === "cst_709") {
      let [r7, g7, b7] = sg3cTo709Exact(rl, gl, bl);
      if (Math.abs(p.contrast) > 1e-6 || Math.abs(p.pivot) > 1e-6) {
        const piv = 0.18 * Math.pow(2.0, p.pivot * 1.5);
        const cExp = Math.max(0.55, 1.0 + 0.40 * p.contrast);
        r7 = r7 > 1e-8 ? piv * Math.pow(r7 / piv, cExp) : 0;
        g7 = g7 > 1e-8 ? piv * Math.pow(g7 / piv, cExp) : 0;
        b7 = b7 > 1e-8 ? piv * Math.pow(b7 / piv, cExp) : 0;
      }
      if (Math.abs(p.shadow_density) > 1e-6) {
        const sp = Math.max(0.65, 1.0 + 0.22 * p.shadow_density);
        r7 = r7 > 0 ? Math.pow(r7, sp) : 0;
        g7 = g7 > 0 ? Math.pow(g7, sp) : 0;
        b7 = b7 > 0 ? Math.pow(b7, sp) : 0;
      }
      const tKnee = Math.max(0.55, Math.min(0.96, spec.knee_start - 0.18 * p.highlight_rolloff - 0.12 * p.highlight_shoulder));
      const span = 1.0 - tKnee;
      const yLin = 0.212639 * r7 + 0.715169 * g7 + 0.072192 * b7;
      let rOut, gOut, bOut;
      if (yLin <= tKnee && Math.max(r7, g7, b7) <= 1.0) {
        rOut = Math.max(0, r7); gOut = Math.max(0, g7); bOut = Math.max(0, b7);
      } else {
        let yTm = yLin, rs = r7, gs = g7, bs = b7, ds = 0;
        if (yLin > tKnee) {
          const u = (yLin - tKnee) / span;
          yTm = tKnee + span * Math.tanh(u);
          const sc = yTm / yLin;
          rs = r7 * sc; gs = g7 * sc; bs = b7 * sc;
          ds = clamp01(Math.tanh(u * 0.75));
        }
        const mOut = Math.max(rs, gs, bs);
        if (mOut > 1.0 && mOut > yTm + 1e-6) {
          ds = Math.max(ds, clamp01((mOut - 1.0) / (mOut - yTm)));
        }
        const om = 1.0 - ds;
        rOut = Math.max(0, rs * om + yTm * ds);
        gOut = Math.max(0, gs * om + yTm * ds);
        bOut = Math.max(0, bs * om + yTm * ds);
      }
      let or_ = bt709Oetf(rOut), og = bt709Oetf(gOut), ob = bt709Oetf(bOut);
      if (Math.abs(p.split_warmth) > 1e-6) {
        const yd = 0.2126 * or_ + 0.7152 * og + 0.0722 * ob;
        const hi = Math.max(0, (yd - 0.45) / 0.55) * (1.0 - yd);
        or_ = clamp01(or_ + 0.04 * p.split_warmth * hi);
        ob  = clamp01(ob  - 0.05 * p.split_warmth * hi);
      }
      return applyFinishing(or_, og, ob, p);
    }

    if (kind === "filmic") {
      const [r7, g7, b7] = sg3cTo709Exact(rl, gl, bl);
      const y = 0.212639 * r7 + 0.715169 * g7 + 0.072192 * b7;
      if (y <= 1e-7) return [0, 0, 0];
      const piv = 0.18 * Math.pow(2.0, p.pivot * 1.25);
      const cExp = Math.max(0.65, 1.06 + 0.35 * p.contrast);
      const yShaped = piv * Math.pow(y / piv, cExp) * spec.mid_scale;
      const pwr = Math.max(0.95, Math.min(2.20, spec.power - 0.28 * p.highlight_rolloff - 0.22 * p.highlight_shoulder));
      const shGain = Math.max(0.60, 1.0 + 0.35 * p.highlight_rolloff + 0.25 * p.highlight_shoulder);
      let yTm = yShaped / Math.pow(1.0 + Math.pow(yShaped * shGain, pwr), 1.0 / pwr);
      if (Math.abs(p.shadow_density) > 1e-6) {
        yTm = clamp01(Math.pow(yTm, Math.max(0.65, 1.0 + 0.28 * p.shadow_density)));
      }
      const sc = yTm / y;
      const rs = r7 * sc, gs = g7 * sc, bs = b7 * sc;
      let ds = 0;
      if (y > spec.desat_knee) {
        const stopsAbove = Math.log2(y / spec.desat_knee);
        const rate = Math.max(0.08, spec.desat_rate + 0.22 * p.highlight_rolloff + 0.12 * p.highlight_shoulder);
        ds = 1.0 - 1.0 / (1.0 + rate * stopsAbove * stopsAbove);
      }
      const mOut = Math.max(rs, gs, bs);
      if (mOut > 1.0 && mOut > yTm + 1e-6) {
        ds = Math.max(ds, clamp01((mOut - 1.0) / (mOut - yTm)));
      }
      const om = 1.0 - ds;
      let ro = rs * om + yTm * ds;
      let go = gs * om + yTm * ds;
      let bo = bs * om + yTm * ds;
      if (spec.base_density > 0) {
        const cSpan = Math.max(ro, go, bo) - Math.min(ro, go, bo);
        if (cSpan > 1e-6) {
          const dSc = 1.0 - spec.base_density * Math.min(1.0, cSpan);
          ro *= dSc; go *= dSc; bo *= dSc;
        }
      }
      let or_ = bt709Oetf(ro), og = bt709Oetf(go), ob = bt709Oetf(bo);
      if (Math.abs(p.split_warmth) > 1e-6) {
        const yd = 0.2126 * or_ + 0.7152 * og + 0.0722 * ob;
        const sh = Math.max(0, 1.0 - 2.4 * yd) * yd;
        const hi = Math.max(0, (yd - 0.45) / 0.55) * (1.0 - yd);
        or_ = clamp01(or_ + 0.025 * p.split_warmth * sh + 0.042 * p.split_warmth * hi);
        ob  = clamp01(ob  - 0.032 * p.split_warmth * sh - 0.052 * p.split_warmth * hi);
      }
      return applyFinishing(or_, og, ob, p);
    }

    const [r7, g7, b7] = sg3cTo709Soft(rl, gl, bl);

    if (kind === "print") {
      const sc = spec.exp_scale;
      const mn = spec.m_neg;
      const er = Math.max(1e-5, sc * (mn[0][0] * r7 + mn[0][1] * g7 + mn[0][2] * b7));
      const eg = Math.max(1e-5, sc * (mn[1][0] * r7 + mn[1][1] * g7 + mn[1][2] * b7));
      const eb = Math.max(1e-5, sc * (mn[2][0] * r7 + mn[2][1] * g7 + mn[2][2] * b7));

      const dMin = Math.max(0.005, spec.d_min + 0.035 * p.highlight_shoulder + 0.028 * p.highlight_rolloff);
      const dMax = Math.max(1.40, spec.d_max + 0.55 * p.shadow_density);
      const gamma = Math.max(0.32, spec.gamma * (1.0 + 0.45 * p.contrast));
      const pivot = spec.pivot - 0.35 * p.highlight_shoulder - 0.30 * p.highlight_rolloff + 1.10 * p.pivot;

      const cmy0 = dMin + (dMax - dMin) / (1.0 + Math.pow(2.0, gamma * (Math.log2(er / 0.18) - pivot)));
      const cmy1 = dMin + (dMax - dMin) / (1.0 + Math.pow(2.0, gamma * (Math.log2(eg / 0.18) - pivot)));
      const cmy2 = dMin + (dMax - dMin) / (1.0 + Math.pow(2.0, gamma * (Math.log2(eb / 0.18) - pivot)));

      const md = spec.m_dye;
      const d0 = md[0][0] * cmy0 + md[0][1] * cmy1 + md[0][2] * cmy2;
      const d1 = md[1][0] * cmy0 + md[1][1] * cmy1 + md[1][2] * cmy2;
      const d2 = md[2][0] * cmy0 + md[2][1] * cmy1 + md[2][2] * cmy2;

      const tMin = Math.pow(10.0, -dMax);
      const tMax = Math.pow(10.0, -dMin);
      const invSpan = 1.0 / (tMax - tMin);
      const wp = spec.wp_rgb;
      const o0 = bt709Oetf(clamp01((Math.pow(10.0, -d0) - tMin) * invSpan * (wp[0] * (1.0 + 0.045 * p.split_warmth))));
      const o1 = bt709Oetf(clamp01((Math.pow(10.0, -d1) - tMin) * invSpan * wp[1]));
      const o2 = bt709Oetf(clamp01((Math.pow(10.0, -d2) - tMin) * invSpan * (wp[2] * (1.0 - 0.075 * p.split_warmth))));

      const y = 0.2126 * o0 + 0.7152 * o1 + 0.0722 * o2;
      const sh = Math.max(0, 1.0 - 2.6 * y) * y;
      const hi = Math.max(0, (y - 0.50) * 2.0) * (1.0 - y);
      const shRgb = spec.sh_rgb, hiRgb = spec.hi_rgb;
      const or_ = clamp01(o0 + (shRgb[0] + 0.03 * p.split_warmth) * sh + (hiRgb[0] + 0.035 * p.split_warmth) * hi);
      const og  = clamp01(o1 + shRgb[1] * sh + hiRgb[1] * hi);
      const ob  = clamp01(o2 + (shRgb[2] - 0.04 * p.split_warmth) * sh + (hiRgb[2] - 0.045 * p.split_warmth) * hi);
      return applyFinishing(or_, og, ob, p);
    }

    if (kind === "reveal") {
      const y = 0.212639 * r7 + 0.715169 * g7 + 0.072192 * b7;
      if (y <= 1e-7) return [0, 0, 0];
      const pwr = Math.max(1.05, spec.power * (1.0 - 0.30 * p.highlight_shoulder - 0.25 * p.highlight_rolloff));
      let yIn = Math.pow(y, 1.0 + 0.28 * p.contrast);
      if (Math.abs(p.pivot) > 1e-6) {
        const piv = 0.18 * Math.pow(2.0, p.pivot * 1.2);
        yIn = piv * Math.pow(y / piv, 1.0 + 0.28 * p.contrast);
      }
      let yTm = yIn / Math.pow(1.0 + Math.pow(yIn, pwr), 1.0 / pwr);
      if (p.shadow_density !== 0) {
        yTm = clamp01(Math.pow(yTm, 1.0 + 0.25 * p.shadow_density));
      }
      const sc = yTm / y;
      let ds = clamp01((yTm - spec.desat_start) / (1.0 - spec.desat_start));
      const dsStr = Math.max(0.0, Math.min(1.0, spec.desat_strength + 0.25 * p.highlight_rolloff));
      ds = ds * ds * dsStr;
      const rs = r7 * sc, gs = g7 * sc, bs = b7 * sc;
      const mOut = Math.max(rs, gs, bs);
      if (mOut > 1.0 && mOut > yTm + 1e-5) {
        ds = Math.max(ds, clamp01((mOut - 1.0) / (mOut - yTm)));
      }
      const om = 1.0 - ds;
      let or_ = bt709Oetf(rs * om + yTm * ds);
      let og  = bt709Oetf(gs * om + yTm * ds);
      let ob  = bt709Oetf(bs * om + yTm * ds);
      if (p.split_warmth !== 0) {
        const yd = 0.2126 * or_ + 0.7152 * og + 0.0722 * ob;
        const hi = Math.max(0, (yd - 0.45) / 0.55) * (1.0 - yd);
        or_ = clamp01(or_ + 0.045 * p.split_warmth * hi);
        ob  = clamp01(ob  - 0.055 * p.split_warmth * hi);
      }
      return applyFinishing(or_, og, ob, p);
    }

    if (kind === "monoclip") {
      const y = 0.212639 * r7 + 0.715169 * g7 + 0.072192 * b7;
      let yMono = 0;
      if (y > 1e-7) {
        yMono = bt709Oetf(y / Math.pow(1.0 + Math.pow(y, 1.25), 0.80));
      }
      if (yMono < spec.low_thresh) return [0x14 / 255, 0x48 / 255, 0xF0 / 255];
      if (yMono > spec.high_thresh) return [0xE8 / 255, 0x14 / 255, 0x28 / 255];
      return [yMono, yMono, yMono];
    }

    // kodak_trix_400
    const [wr, wg, wb] = spec.weights;
    const y = Math.max(0, wr * r7 + wg * g7 + wb * b7);
    if (y <= 1e-7) return [0, 0, 0];
    const gEff = Math.max(0.95, spec.gamma * (1.0 + 0.40 * p.contrast));
    const kEff = Math.max(0.06, spec.pivot_k * (1.0 + 0.30 * p.shadow_density + 0.40 * p.pivot));
    const yp = Math.pow(y, gEff);
    const v = yp / (yp + kEff);
    const bw = clamp01(Math.pow(v, 0.50 + 0.08 * p.highlight_shoulder + 0.08 * p.highlight_rolloff) * 1.015 - 0.012);
    if (p.split_warmth !== 0) {
      const ton = bw * (1.0 - bw) * 0.09 * p.split_warmth;
      return [clamp01(bw + ton), clamp01(bw + 0.3 * ton), clamp01(bw - ton)];
    }
    return [bw, bw, bw];
  }

  function evalRecipeRgb(params, sr, sg, sb) {
    return evalFromLinear(params, slog3ToLin(sr), slog3ToLin(sg), slog3ToLin(sb));
  }

  /** Build a 17^3 Float32Array 3D LUT in Adobe R-fastest order: idx = (ri + gi*N + bi*N*N) * 3. */
  function buildLut3D(params, size = 17) {
    const n = size;
    const denom = n - 1;
    const linAxis = new Float64Array(n);
    for (let i = 0; i < n; i++) linAxis[i] = slog3ToLin(i / denom);
    const lut = new Float32Array(n * n * n * 3);
    let ptr = 0;
    for (let bi = 0; bi < n; bi++) {
      const bl = linAxis[bi];
      for (let gi = 0; gi < n; gi++) {
        const gl = linAxis[gi];
        for (let ri = 0; ri < n; ri++) {
          const rgb = evalFromLinear(params, linAxis[ri], gl, bl);
          lut[ptr++] = rgb[0];
          lut[ptr++] = rgb[1];
          lut[ptr++] = rgb[2];
        }
      }
    }
    return lut;
  }

  /**
   * Exact 6-tetrahedron 3D LUT interpolation (Sakamoto subdivision of the unit cube).
   * Writes [r, g, b] in [0, 1] into `out` at index `outOff`.
   */
  function tetrahedralLookup(lut, size, rIn, gIn, bIn, out, outOff) {
    const maxI = size - 1;
    const rScaled = (rIn < 0 ? 0 : (rIn > 1 ? 1 : rIn)) * maxI;
    const gScaled = (gIn < 0 ? 0 : (gIn > 1 ? 1 : gIn)) * maxI;
    const bScaled = (bIn < 0 ? 0 : (bIn > 1 ? 1 : bIn)) * maxI;

    const r0 = rScaled >= maxI ? maxI : (rScaled | 0);
    const g0 = gScaled >= maxI ? maxI : (gScaled | 0);
    const b0 = bScaled >= maxI ? maxI : (bScaled | 0);
    const r1 = r0 < maxI ? r0 + 1 : maxI;
    const g1 = g0 < maxI ? g0 + 1 : maxI;
    const b1 = b0 < maxI ? b0 + 1 : maxI;

    const dr = rScaled - r0;
    const dg = gScaled - g0;
    const db = bScaled - b0;

    const n = size;
    const n2 = n * n;
    const i000 = (r0 + g0 * n + b0 * n2) * 3;
    const i111 = (r1 + g1 * n + b1 * n2) * 3;

    let ia, ib, wa, wb, wc, wd;
    if (dr >= dg) {
      if (dg >= db) {
        // Tetrahedron 1: dr >= dg >= db (c000, c100, c110, c111)
        ia = (r1 + g0 * n + b0 * n2) * 3;
        ib = (r1 + g1 * n + b0 * n2) * 3;
        wa = 1.0 - dr; wb = dr - dg; wc = dg - db; wd = db;
      } else if (dr >= db) {
        // Tetrahedron 2: dr >= db > dg (c000, c100, c101, c111)
        ia = (r1 + g0 * n + b0 * n2) * 3;
        ib = (r1 + g0 * n + b1 * n2) * 3;
        wa = 1.0 - dr; wb = dr - db; wc = db - dg; wd = dg;
      } else {
        // Tetrahedron 3: db > dr >= dg (c000, c001, c101, c111)
        ia = (r0 + g0 * n + b1 * n2) * 3;
        ib = (r1 + g0 * n + b1 * n2) * 3;
        wa = 1.0 - db; wb = db - dr; wc = dr - dg; wd = dg;
      }
    } else {
      if (db > dg) {
        // Tetrahedron 4: db > dg > dr (c000, c001, c011, c111)
        ia = (r0 + g0 * n + b1 * n2) * 3;
        ib = (r0 + g1 * n + b1 * n2) * 3;
        wa = 1.0 - db; wb = db - dg; wc = dg - dr; wd = dr;
      } else if (db > dr) {
        // Tetrahedron 5: dg >= db > dr (c000, c010, c011, c111)
        ia = (r0 + g1 * n + b0 * n2) * 3;
        ib = (r0 + g1 * n + b1 * n2) * 3;
        wa = 1.0 - dg; wb = dg - db; wc = db - dr; wd = dr;
      } else {
        // Tetrahedron 6: dg > dr >= db (c000, c010, c110, c111)
        ia = (r0 + g1 * n + b0 * n2) * 3;
        ib = (r1 + g1 * n + b0 * n2) * 3;
        wa = 1.0 - dg; wb = dg - dr; wc = dr - db; wd = db;
      }
    }

    out[outOff]     = wa * lut[i000]     + wb * lut[ia]     + wc * lut[ib]     + wd * lut[i111];
    out[outOff + 1] = wa * lut[i000 + 1] + wb * lut[ia + 1] + wc * lut[ib + 1] + wd * lut[i111 + 1];
    out[outOff + 2] = wa * lut[i000 + 2] + wb * lut[ia + 2] + wc * lut[ib + 2] + wd * lut[i111 + 2];
  }

  /** Encode linear Rec.709 RGB into S-Gamut3.Cine / S-Log3 uint8 triplet [0..255]. */
  function lin709ToSlog3U8(rl, gl, bl) {
    const rs = M_709_TO_SG3C[0][0] * rl + M_709_TO_SG3C[0][1] * gl + M_709_TO_SG3C[0][2] * bl;
    const gs = M_709_TO_SG3C[1][0] * rl + M_709_TO_SG3C[1][1] * gl + M_709_TO_SG3C[1][2] * bl;
    const bs = M_709_TO_SG3C[2][0] * rl + M_709_TO_SG3C[2][1] * gl + M_709_TO_SG3C[2][2] * bl;
    return [
      Math.max(0, Math.min(255, Math.round(clamp01(linToSlog3(Math.max(0, rs))) * 255))),
      Math.max(0, Math.min(255, Math.round(clamp01(linToSlog3(Math.max(0, gs))) * 255))),
      Math.max(0, Math.min(255, Math.round(clamp01(linToSlog3(Math.max(0, bs))) * 255))),
    ];
  }

  /**
   * Synthesize Built-in Procedural Cinema Test Frame (640x360) in authentic S-Log3 / S-Gamut3.Cine:
   *   - Left: 24-Patch MacBeth ColorChecker (exact BabelColor D65 -> S-Gamut3.Cine/S-Log3)
   *   - Center-Right: Illuminated Skin-Tone Portrait Sphere (-3 EV shadow -> +3.5 EV specular)
   *   - Top-Right: Practical Tungsten (2800K) + Cyan/Magenta/Amber Neon Speculars (up to +5.5 EV)
   *   - Bottom: Continuous 15-Stop S-Log3 Exposure Ramp (-7 EV .. 0 EV 18% gray .. +7 EV)
   */
  function generateProceduralCinemaFrame(width, height) {
    const data = new Uint8ClampedArray(width * height * 4);

    // 1. Subtle S-Log3 studio dark-room backdrop (-3.5 EV -> -2.2 EV gradient)
    for (let y = 0; y < height; y++) {
      const fy = y / height;
      for (let x = 0; x < width; x++) {
        const fx = x / width;
        const lum = 0.015 + 0.028 * (1.0 - fy) * (0.7 + 0.3 * Math.sin(fx * Math.PI));
        const [r, g, b] = lin709ToSlog3U8(lum * 0.96, lum * 0.99, lum * 1.06);
        const o = (y * width + x) * 4;
        data[o] = r; data[o + 1] = g; data[o + 2] = b; data[o + 3] = 255;
      }
    }

    const fillRectLog = (x0, y0, w, h, rgb8) => {
      const x1 = Math.min(width, x0 + w);
      const y1 = Math.min(height, y0 + h);
      for (let y = Math.max(0, y0); y < y1; y++) {
        let o = (y * width + Math.max(0, x0)) * 4;
        for (let x = Math.max(0, x0); x < x1; x++) {
          data[o++] = rgb8[0]; data[o++] = rgb8[1]; data[o++] = rgb8[2]; data[o++] = 255;
        }
      }
    };

    // 2. 24-Patch MacBeth ColorChecker (left side, 6 cols x 4 rows)
    const chartX = 18, chartY = 20, sw = 44, sh = 44, gap = 6;
    const frameBg = lin709ToSlog3U8(0.008, 0.008, 0.008);
    fillRectLog(chartX - 8, chartY - 8, 6 * sw + 5 * gap + 16, 4 * sh + 3 * gap + 16, frameBg);
    for (let i = 0; i < 24; i++) {
      const col = i % 6;
      const row = (i / 6) | 0;
      const [sr, sg, sb] = MACBETH_24[i];
      const u8 = lin709ToSlog3U8(srgbToLin(sr / 255), srgbToLin(sg / 255), srgbToLin(sb / 255));
      fillRectLog(chartX + col * (sw + gap), chartY + row * (sh + gap), sw, sh, u8);
    }

    // 3. Realistic S-Log3 Skin-Tone Illuminated Portrait Sphere + Cheek Specular (-3 EV .. +3.8 EV)
    const scx = 418, scy = 148, srad = 72;
    const skinBaseR = 0.44, skinBaseG = 0.255, skinBaseB = 0.175; // realistic warm skin linear reflectance
    const lx = -0.45, ly = -0.48, lz = 0.753; // key light vector
    for (let y = scy - srad; y <= scy + srad; y++) {
      if (y < 0 || y >= height) continue;
      for (let x = scx - srad; x <= scx + srad; x++) {
        if (x < 0 || x >= width) continue;
        const nx = (x - scx) / srad;
        const ny = (y - scy) / srad;
        const r2 = nx * nx + ny * ny;
        if (r2 > 1.0) continue;
        const nz = Math.sqrt(Math.max(0, 1.0 - r2));
        const ndl = Math.max(0, nx * lx + ny * ly + nz * lz);
        const rim = Math.pow(1.0 - nz, 3.0) * 0.42;
        const hx = lx, hy = ly, hz = lz + 1.0;
        const hLen = Math.hypot(hx, hy, hz);
        const spec = Math.pow(Math.max(0, (nx * hx + ny * hy + nz * hz) / hLen), 22.0);
        // Key light + cool sky fill + subtle warm specular up to ~2.8 linear (+4 EV)
        const keyE = 0.04 + 1.35 * ndl;
        const rl = skinBaseR * keyE + rim * 0.16 + spec * 2.40;
        const gl = skinBaseG * keyE + rim * 0.24 + spec * 2.10;
        const bl = skinBaseB * keyE + rim * 0.48 + spec * 1.75;
        const u8 = lin709ToSlog3U8(rl, gl, bl);
        const o = (y * width + x) * 4;
        data[o] = u8[0]; data[o + 1] = u8[1]; data[o + 2] = u8[2]; data[o + 3] = 255;
      }
    }

    // 4. High-EV Tungsten & Neon Highlight Specular Orbs (reaching +5.5 EV = ~8.0 linear!)
    const orbs = [
      { cx: 556, cy: 58, rad: 34, rgb: [8.5, 4.2, 1.1] },   // 2800K Warm Tungsten Practical
      { cx: 598, cy: 132, rad: 30, rgb: [6.8, 0.9, 4.6] },  // Magenta Cinema Neon
      { cx: 552, cy: 204, rad: 30, rgb: [0.8, 5.4, 7.8] },  // Cyan Night Neon
      { cx: 506, cy: 52, rad: 22, rgb: [10.0, 9.8, 9.4] },  // +5.8 EV Pure White Specular
    ];
    for (const orb of orbs) {
      const rOuter = orb.rad * 1.45;
      for (let y = Math.floor(orb.cy - rOuter); y <= Math.ceil(orb.cy + rOuter); y++) {
        if (y < 0 || y >= height) continue;
        for (let x = Math.floor(orb.cx - rOuter); x <= Math.ceil(orb.cx + rOuter); x++) {
          if (x < 0 || x >= width) continue;
          const dist = Math.hypot(x - orb.cx, y - orb.cy) / orb.rad;
          if (dist > 1.45) continue;
          const falloff = Math.exp(-dist * dist * 2.2);
          const core = dist < 0.35 ? 1.0 : falloff;
          const rl = 0.02 + orb.rgb[0] * core;
          const gl = 0.02 + orb.rgb[1] * core;
          const bl = 0.02 + orb.rgb[2] * core;
          const u8 = lin709ToSlog3U8(rl, gl, bl);
          const o = (y * width + x) * 4;
          // Additive blend in S-Log3 display preview approximation (take brighter)
          data[o]     = Math.max(data[o], u8[0]);
          data[o + 1] = Math.max(data[o + 1], u8[1]);
          data[o + 2] = Math.max(data[o + 2], u8[2]);
        }
      }
    }

    // 5. Skin-Tone Multi-Stop Gradient Strip (under MacBeth chart, -2.5 EV .. +3.5 EV)
    const sgX = 18, sgY = 236, sgW = 304, sgH = 26;
    for (let px = 0; px < sgW; px++) {
      const ev = -2.5 + 6.0 * (px / (sgW - 1));
      const gain = Math.pow(2.0, ev);
      const u8 = lin709ToSlog3U8(skinBaseR * gain, skinBaseG * gain, skinBaseB * gain);
      fillRectLog(sgX + px, sgY, 1, sgH, u8);
    }

    // 6. Full-Width 15-Stop S-Log3 Exposure Ramp (-7 EV .. 0 EV .. +7 EV)
    const rampX = 18, rampY = 282, rampW = width - 36, rampH = 54;
    for (let px = 0; px < rampW; px++) {
      const ev = -7.0 + 14.0 * (px / (rampW - 1));
      const lin = 0.18 * Math.pow(2.0, ev);
      const slU8 = Math.max(0, Math.min(255, Math.round(clamp01(linToSlog3(lin)) * 255)));
      fillRectLog(rampX + px, rampY, 1, rampH, [slU8, slU8, slU8]);
    }
    // 18% Mid-Gray 0 EV tick marker above and below ramp
    const midX = rampX + (rampW >> 1);
    const tickU8 = lin709ToSlog3U8(0.95, 0.55, 0.12);
    fillRectLog(midX - 1, rampY - 5, 2, 5, tickU8);
    fillRectLog(midX - 1, rampY + rampH, 2, 5, tickU8);

    return data;
  }

  /** Convert an arbitrary sRGB ImageData buffer into simulated S-Log3/S-Gamut3.Cine pixels. */
  function convertSrgbBufferToSlog3(srcData) {
    const out = new Uint8ClampedArray(srcData.length);
    for (let i = 0; i < srcData.length; i += 4) {
      const rl = srgbToLin(srcData[i] / 255.0);
      const gl = srgbToLin(srcData[i + 1] / 255.0);
      const bl = srgbToLin(srcData[i + 2] / 255.0);
      const u8 = lin709ToSlog3U8(rl, gl, bl);
      out[i] = u8[0];
      out[i + 1] = u8[1];
      out[i + 2] = u8[2];
      out[i + 3] = 255;
    }
    return out;
  }

  /** Render real-time RGB Parade Scope from graded RGBA pixel buffer onto scopeCanvas. */
  function renderRgbParade(scopeCanvas, gradedData, srcW, srcH) {
    const ctx = scopeCanvas.getContext("2d");
    if (!ctx) return;
    const sw = scopeCanvas.width;
    const sh = scopeCanvas.height;
    const img = ctx.createImageData(sw, sh);
    const px = img.data;

    // Dark scope obsidian background
    for (let i = 0; i < px.length; i += 4) {
      px[i] = 10; px[i + 1] = 12; px[i + 2] = 17; px[i + 3] = 255;
    }

    // Graticule lines at 0%, 18%, 50%, 90%, 100% IRE
    const padTop = 6, padBot = 6;
    const plotH = sh - padTop - padBot;
    for (const ire of [0.0, 0.18, 0.50, 0.90, 1.0]) {
      const gy = Math.round(padTop + (1.0 - ire) * (plotH - 1));
      const isRef = ire === 0.18 || ire === 0.90;
      for (let x = 0; x < sw; x++) {
        const o = (gy * sw + x) * 4;
        px[o] = isRef ? 48 : 30;
        px[o + 1] = isRef ? 54 : 35;
        px[o + 2] = isRef ? 68 : 46;
      }
    }

    // Accumulate R, G, B histograms into 3 horizontal thirds (subsampled by 2px for 60fps fluidity)
    const thirdW = Math.floor((sw - 8) / 3);
    const offsets = [2, 4 + thirdW, 6 + thirdW * 2];
    const stepX = Math.max(1, Math.floor(srcW / thirdW));
    const stepY = 2;

    for (let sx = 0; sx < srcW; sx += stepX) {
      const col = Math.min(thirdW - 1, Math.floor((sx / srcW) * thirdW));
      for (let sy = 0; sy < srcH; sy += stepY) {
        const si = (sy * srcW + sx) * 4;
        for (let ch = 0; ch < 3; ch++) {
          const val = gradedData[si + ch] / 255.0;
          const py = padTop + Math.round((1.0 - val) * (plotH - 1));
          const dx = offsets[ch] + col;
          const di = (py * sw + dx) * 4;
          if (ch === 0) {
            px[di]     = Math.min(255, px[di] + 24);
            px[di + 1] = Math.min(255, px[di + 1] + 5);
            px[di + 2] = Math.min(255, px[di + 2] + 5);
          } else if (ch === 1) {
            px[di]     = Math.min(255, px[di] + 5);
            px[di + 1] = Math.min(255, px[di + 1] + 24);
            px[di + 2] = Math.min(255, px[di + 2] + 9);
          } else {
            px[di]     = Math.min(255, px[di] + 6);
            px[di + 1] = Math.min(255, px[di + 1] + 13);
            px[di + 2] = Math.min(255, px[di + 2] + 28);
          }
        }
      }
    }

    // Column dividers
    for (const divX of [3 + thirdW, 5 + thirdW * 2]) {
      for (let y = 0; y < sh; y++) {
        const o = (y * sw + divX) * 4;
        px[o] = 36; px[o + 1] = 42; px[o + 2] = 54;
      }
    }
    ctx.putImageData(img, 0, 0);
  }

  function injectStyles() {
    if (typeof document === "undefined" || document.getElementById("lut-lab-v28-css")) return;
    const style = document.createElement("style");
    style.id = "lut-lab-v28-css";
    style.textContent = `
      .lutlab-shell { display:flex; flex-direction:column; gap:18px; }
      .lutlab-header { display:flex; align-items:flex-start; justify-content:space-between; gap:12px; flex-wrap:wrap; }
      .lutlab-workspace { display:grid; grid-template-columns:minmax(0, 1.55fr) minmax(260px, 1fr); gap:18px; align-items:start; }
      @media (max-width: 900px) { .lutlab-workspace { grid-template-columns:1fr; } }
      .lutlab-stage-wrap { display:flex; flex-direction:column; gap:10px; }
      .lutlab-canvas-box { position:relative; width:100%; aspect-ratio:16/9; border-radius:10px; overflow:hidden;
        background:#090b10; border:1px solid var(--border-strong, rgba(255,255,255,0.12)); user-select:none; touch-action:none; }
      .lutlab-canvas-box.drag-over { border-color:var(--accent, #d98a3c); box-shadow:0 0 0 2px rgba(217,138,60,0.28); }
      .lutlab-canvas { width:100%; height:100%; display:block; }
      .lutlab-wipe-line { position:absolute; top:0; bottom:0; width:2px; background:rgba(255,255,255,0.88);
        pointer-events:none; transform:translateX(-1px); box-shadow:0 0 8px rgba(0,0,0,0.75); }
      .lutlab-wipe-handle { position:absolute; top:50%; width:30px; height:30px; border-radius:999px;
        transform:translate(-50%, -50%); background:rgba(14,17,24,0.92); border:1.5px solid var(--accent, #d98a3c);
        color:#eef0f4; display:flex; align-items:center; justify-content:center; font-size:12px; cursor:ew-resize;
        box-shadow:0 2px 10px rgba(0,0,0,0.65); }
      .lutlab-pill { position:absolute; top:10px; padding:3px 9px; border-radius:999px; font-size:11px; font-weight:500;
        background:rgba(10,12,18,0.80); border:1px solid rgba(255,255,255,0.12); color:#e2e6ef; pointer-events:none; }
      .lutlab-pill-left { left:10px; }
      .lutlab-pill-right { right:10px; border-color:rgba(217,138,60,0.45); color:#f2c28b; }
      .lutlab-stage-bar { display:flex; align-items:center; justify-content:space-between; gap:10px; flex-wrap:wrap; }
      .lutlab-scope-row { display:grid; grid-template-columns:minmax(0, 1fr) auto; gap:12px; align-items:center;
        padding:10px 12px; border-radius:10px; background:var(--inset, #0b0d12); border:1px solid var(--border, rgba(255,255,255,0.07)); }
      .lutlab-parade { width:100%; height:96px; border-radius:6px; display:block; }
      .lutlab-scope-meta { display:flex; flex-direction:column; gap:4px; font-size:11.5px; color:var(--ink-muted, #98a0b0); min-width:116px; }
      .lutlab-controls { display:flex; flex-direction:column; gap:12px; }
      .lutlab-slider-grid { display:grid; grid-template-columns:repeat(2, minmax(0, 1fr)); gap:10px 14px; }
      .lutlab-slider-row { display:flex; flex-direction:column; gap:4px; }
      .lutlab-slider-head { display:flex; justify-content:space-between; align-items:center; font-size:12px; color:var(--ink-muted, #98a0b0); }
      .lutlab-slider-val { font-family:var(--font-mono, monospace); font-size:11.5px; color:var(--ink, #eef0f4); }
      .lutlab-range { width:100%; accent-color:var(--accent, #d98a3c); cursor:pointer; }
      .lutlab-export-bar { display:flex; flex-wrap:wrap; align-items:center; gap:10px; padding-top:12px;
        border-top:1px solid var(--border, rgba(255,255,255,0.07)); }
      .lutlab-status { font-size:12px; color:var(--ink-muted, #98a0b0); margin-left:auto; }
      .lutlab-size-group { display:inline-flex; gap:2px; padding:2px; border-radius:8px;
        background:var(--inset, #0b0d12); border:1px solid var(--border, rgba(255,255,255,0.08)); }
      .lutlab-size-btn { border:0; background:transparent; color:var(--ink-muted, #98a0b0); padding:4px 9px;
        border-radius:6px; font-size:12px; font-weight:500; cursor:pointer; }
      .lutlab-size-btn.active { background:var(--surface-elev, #1c212c); color:var(--ink, #eef0f4); }
      .lutlab-slot-select { width:92px; padding:5px 8px; border-radius:8px; background:var(--inset, #0b0d12);
        border:1px solid var(--border-strong, rgba(255,255,255,0.12)); color:var(--ink, #eef0f4); font-size:12px; }
      @media (prefers-reduced-motion: reduce) { .lutlab-wipe-handle { transition:none; } }
    `;
    document.head.appendChild(style);
  }

  function getSessionToken() {
    const meta = document.querySelector('meta[name="hub-session-token"]');
    return meta ? (meta.getAttribute("content") || "") : "";
  }

  async function initSpectralLutLab(hooks) {
    const h = hooks || {};
    const mount =
      h.mount ||
      document.getElementById("lut-lab-mount") ||
      document.getElementById("lut-lab-root");
    if (!mount) return null;

    injectStyles();

    // Try fetching server recipe catalog; degrade gracefully to built-in v28 catalog if offline
    let serverSpec = null;
    try {
      const res = await fetch("/api/lut-lab/recipes", { cache: "no-store" });
      if (res.ok) serverSpec = await res.json();
    } catch {
      /* offline preview mode still works 100% locally */
    }

    const FRAME_W = 640;
    const FRAME_H = 360;

    const state = {
      params: {
        recipe: "open_filmic_rolloff",
        contrast: 0.0,
        pivot: 0.0,
        split_warmth: 0.0,
        shadow_density: 0.0,
        highlight_shoulder: 0.0,
        highlight_rolloff: 0.0,
        halation_tint: 0.0,
        film_density: 0.0,
        saturation: 1.0,
        exposure_ev: 0.0,
      },
      exportSize: 33,
      targetSlot: 1,
      wipeFrac: 0.50,
      sourceMode: "procedural", // "procedural" | "custom"
      customRawRgba: null,
      convertCustomToSlog3: true,
      slog3Source: generateProceduralCinemaFrame(FRAME_W, FRAME_H),
      gradedBuffer: new Uint8ClampedArray(FRAME_W * FRAME_H * 4),
      lut17: null,
      rafPending: false,
      dirtyLut: true,
    };

    mount.innerHTML = `
      <div class="surface-card padded-card lutlab-shell">
        <div class="lutlab-header">
          <div>
            <h3 class="card-title">Interactive Spectral 3D LUT Studio</h3>
            <p class="card-sub" id="lab-recipe-tagline">Real-time 17³ tetrahedral preview · live RGB parade · 17³ / 33³ / 65³ .cube export &amp; 60fps HW IPSX push</p>
          </div>
          <span class="mono-quiet" id="lab-space-badge">S-Log3 → Rec.709 · ${ENGINE_VERSION}</span>
        </div>

        <div class="lutlab-workspace">
          <!-- Left: Real-Time Tetrahedral Preview Canvas + Split-Wipe + RGB Parade -->
          <div class="lutlab-stage-wrap">
            <div class="lutlab-canvas-box" id="lab-canvas-box" aria-label="Interactive LUT preview canvas. Drop a photo or drag the split wipe handle.">
              <canvas id="lab-preview-canvas" class="lutlab-canvas" width="${FRAME_W}" height="${FRAME_H}"></canvas>
              <div id="lab-wipe-line" class="lutlab-wipe-line" style="left:50%"></div>
              <div id="lab-wipe-handle" class="lutlab-wipe-handle" style="left:50%" role="slider" tabindex="0"
                   aria-label="Before and after split wipe" aria-valuemin="0" aria-valuemax="100" aria-valuenow="50">↔</div>
              <span class="lutlab-pill lutlab-pill-left">S-Log3 Input</span>
              <span class="lutlab-pill lutlab-pill-right" id="lab-after-pill">Open Filmic Rolloff</span>
            </div>

            <div class="lutlab-stage-bar">
              <div style="display:flex;align-items:center;gap:8px;flex-wrap:wrap;">
                <input type="file" id="lab-img-input" accept="image/png,image/jpeg,image/webp" hidden />
                <button type="button" id="lab-load-img-btn" class="btn-secondary btn-sm">Load Photo / Frame</button>
                <button type="button" id="lab-chart-btn" class="btn-ghost btn-sm">Cinema Chart</button>
                <label class="mini-check" id="lab-srgb-wrap" style="display:none;font-size:12px;">
                  <input type="checkbox" id="lab-srgb-conv" checked />
                  <span>Convert sRGB → S-Log3</span>
                </label>
              </div>
              <span class="mono-quiet" id="lab-perf-badge">17³ Tetrahedral · 50% wipe</span>
            </div>

            <div class="lutlab-scope-row">
              <canvas id="lab-parade-canvas" class="lutlab-parade" width="300" height="96" aria-label="Live RGB Parade Scope"></canvas>
              <div class="lutlab-scope-meta">
                <strong style="color:var(--ink,#eef0f4);font-weight:600;">RGB Parade</strong>
                <span>100% / 90% Clip</span>
                <span>50% / 18% Mid</span>
                <span id="lab-clip-readout" class="mono-quiet">R·G·B Live</span>
              </div>
            </div>
          </div>

          <!-- Right: Recipe Selector & 10 Parametric Grading Sliders -->
          <div class="lutlab-controls">
            <div class="field-group" style="margin:0;">
              <label class="field-label" for="lab-recipe">Cinema Transform / Print Stock (11)</label>
              <select id="lab-recipe" class="text-input"></select>
            </div>

            <div class="lutlab-slider-grid" id="lab-sliders"></div>

            <div style="display:flex;gap:8px;flex-wrap:wrap;">
              <button type="button" id="lab-reset-btn" class="btn-ghost btn-sm">Reset Controls</button>
            </div>
          </div>
        </div>

        <!-- Export & 1-Click Camera Hardware IPSX Push Bar -->
        <div class="lutlab-export-bar">
          <div class="lutlab-size-group" role="radiogroup" aria-label="Export LUT grid size">
            <button type="button" class="lutlab-size-btn" data-size="17">17³</button>
            <button type="button" class="lutlab-size-btn active" data-size="33">33³</button>
            <button type="button" class="lutlab-size-btn" data-size="65">65³</button>
          </div>
          <button type="button" id="lab-download-btn" class="btn-secondary btn-sm">Download .cube (33³)</button>

          <select id="lab-slot-select" class="lutlab-slot-select" aria-label="Camera RAM MLUT Slot"></select>
          <button type="button" id="lab-push-hw-btn" class="btn-primary btn-sm">Push Live to Camera 60fps HW IPSX</button>
          <button type="button" id="lab-gen-load-btn" class="btn-ghost btn-sm">Load into Pusher</button>
          <span class="lutlab-status" id="lab-status">Ready · 0 NAND writes</span>
        </div>
      </div>
    `;

    // Populate 11 recipes grouped cleanly
    const recipeSel = mount.querySelector("#lab-recipe");
    const catalog = (serverSpec && Array.isArray(serverSpec.recipes) && serverSpec.recipes.length)
      ? serverSpec.recipes
      : Object.keys(RECIPES).map((id) => ({ id, label: RECIPES[id].label, category: RECIPES[id].category, tagline: RECIPES[id].tagline }));
    for (const r of catalog) {
      const opt = document.createElement("option");
      opt.value = String(r.id);
      opt.textContent = String(r.label || r.id);
      recipeSel.appendChild(opt);
    }
    recipeSel.value = state.params.recipe;

    // Populate slots 1..16
    const slotSel = mount.querySelector("#lab-slot-select");
    for (let s = 1; s <= 16; s++) {
      const opt = document.createElement("option");
      opt.value = String(s);
      opt.textContent = `Slot ${String(s).padStart(2, "0")}`;
      slotSel.appendChild(opt);
    }

    // Build all 10 parametric sliders
    const sliderSpecs = [
      { key: "exposure_ev",        label: "Exposure EV",       min: -2.0, max: 2.0, step: 0.05, def: 0.0, signed: true },
      { key: "contrast",           label: "Contrast",          min: -0.5, max: 0.5, step: 0.02, def: 0.0, signed: true },
      { key: "pivot",              label: "Pivot",             min: -0.5, max: 0.5, step: 0.02, def: 0.0, signed: true },
      { key: "saturation",         label: "Saturation",        min:  0.0, max: 1.6, step: 0.02, def: 1.0, signed: false },
      { key: "split_warmth",       label: "Split Tone",        min: -1.0, max: 1.0, step: 0.04, def: 0.0, signed: true },
      { key: "shadow_density",     label: "Shadow Density",    min: -0.5, max: 0.5, step: 0.02, def: 0.0, signed: true },
      { key: "highlight_shoulder", label: "Shoulder",          min: -0.5, max: 0.5, step: 0.02, def: 0.0, signed: true },
      { key: "highlight_rolloff",  label: "Highlight Rolloff", min: -0.5, max: 0.5, step: 0.02, def: 0.0, signed: true },
      { key: "film_density",       label: "Print Density",     min: -0.5, max: 0.5, step: 0.02, def: 0.0, signed: true },
      { key: "halation_tint",      label: "Halation Tint",     min:  0.0, max: 1.0, step: 0.02, def: 0.0, signed: false },
    ];

    const sliderWrap = mount.querySelector("#lab-sliders");
    const sliderEls = {};
    for (const s of sliderSpecs) {
      const row = document.createElement("label");
      row.className = "lutlab-slider-row";
      const valStr = (s.signed && s.def >= 0 ? "+" : "") + s.def.toFixed(2);
      row.innerHTML = `
        <span class="lutlab-slider-head">
          <span>${s.label}</span>
          <span class="lutlab-slider-val" id="lab-v-${s.key}">${valStr}</span>
        </span>
        <input type="range" class="lutlab-range" id="lab-in-${s.key}"
               min="${s.min}" max="${s.max}" step="${s.step}" value="${s.def}" />
      `;
      const inp = row.querySelector("input");
      const valEl = row.querySelector(".lutlab-slider-val");
      inp.addEventListener("input", () => {
        const v = Number(inp.value);
        state.params[s.key] = v;
        valEl.textContent = (s.signed && v >= 0 ? "+" : "") + v.toFixed(2);
        state.dirtyLut = true;
        scheduleRender();
      });
      sliderEls[s.key] = { inp, valEl, spec: s };
      sliderWrap.appendChild(row);
    }

    const previewCanvas = mount.querySelector("#lab-preview-canvas");
    const previewCtx = previewCanvas.getContext("2d");
    const paradeCanvas = mount.querySelector("#lab-parade-canvas");
    const wipeLine = mount.querySelector("#lab-wipe-line");
    const wipeHandle = mount.querySelector("#lab-wipe-handle");
    const afterPill = mount.querySelector("#lab-after-pill");
    const taglineEl = mount.querySelector("#lab-recipe-tagline");
    const perfBadge = mount.querySelector("#lab-perf-badge");
    const statusEl = mount.querySelector("#lab-status");

    function updateRecipeHeader() {
      const rSpec = RECIPES[state.params.recipe];
      if (rSpec) {
        afterPill.textContent = rSpec.label;
        taglineEl.textContent = rSpec.tagline;
      }
    }

    function renderFrame() {
      state.rafPending = false;
      const t0 = performance.now();

      if (state.dirtyLut || !state.lut17) {
        state.lut17 = buildLut3D(state.params, 17);
        state.dirtyLut = false;
      }

      const src = state.slog3Source;
      const graded = state.gradedBuffer;
      const lut = state.lut17;
      const splitX = Math.round(state.wipeFrac * FRAME_W);
      const outImg = previewCtx.createImageData(FRAME_W, FRAME_H);
      const disp = outImg.data;
      const tmp = new Float32Array(3);
      const inv255 = 1.0 / 255.0;

      for (let y = 0; y < FRAME_H; y++) {
        const rowBase = y * FRAME_W;
        for (let x = 0; x < FRAME_W; x++) {
          const i = (rowBase + x) * 4;
          const sr = src[i] * inv255;
          const sg = src[i + 1] * inv255;
          const sb = src[i + 2] * inv255;
          tetrahedralLookup(lut, 17, sr, sg, sb, tmp, 0);
          const gr = tmp[0] <= 0 ? 0 : (tmp[0] >= 1 ? 255 : (tmp[0] * 255.0 + 0.5) | 0);
          const gg = tmp[1] <= 0 ? 0 : (tmp[1] >= 1 ? 255 : (tmp[1] * 255.0 + 0.5) | 0);
          const gb = tmp[2] <= 0 ? 0 : (tmp[2] >= 1 ? 255 : (tmp[2] * 255.0 + 0.5) | 0);
          graded[i] = gr; graded[i + 1] = gg; graded[i + 2] = gb; graded[i + 3] = 255;
          if (x < splitX) {
            disp[i] = src[i]; disp[i + 1] = src[i + 1]; disp[i + 2] = src[i + 2]; disp[i + 3] = 255;
          } else {
            disp[i] = gr; disp[i + 1] = gg; disp[i + 2] = gb; disp[i + 3] = 255;
          }
        }
      }

      previewCtx.putImageData(outImg, 0, 0);
      renderRgbParade(paradeCanvas, graded, FRAME_W, FRAME_H);

      const pct = Math.round(state.wipeFrac * 100);
      wipeLine.style.left = `${pct}%`;
      wipeHandle.style.left = `${pct}%`;
      wipeHandle.setAttribute("aria-valuenow", String(pct));
      const dt = performance.now() - t0;
      perfBadge.textContent = `17³ Tetrahedral · ${dt.toFixed(1)} ms · ${pct}% wipe`;
    }

    function scheduleRender() {
      if (!state.rafPending) {
        state.rafPending = true;
        requestAnimationFrame(renderFrame);
      }
    }

    // Recipe selector change
    recipeSel.addEventListener("change", () => {
      state.params.recipe = recipeSel.value;
      state.dirtyLut = true;
      updateRecipeHeader();
      scheduleRender();
    });

    // Split-wipe pointer drag + keyboard support
    const canvasBox = mount.querySelector("#lab-canvas-box");
    let draggingWipe = false;
    const setWipeFromClientX = (clientX) => {
      const rect = canvasBox.getBoundingClientRect();
      if (rect.width <= 0) return;
      state.wipeFrac = clamp01((clientX - rect.left) / rect.width);
      scheduleRender();
    };
    canvasBox.addEventListener("pointerdown", (e) => {
      draggingWipe = true;
      canvasBox.setPointerCapture?.(e.pointerId);
      setWipeFromClientX(e.clientX);
    });
    canvasBox.addEventListener("pointermove", (e) => {
      if (!draggingWipe) return;
      setWipeFromClientX(e.clientX);
    });
    const endDrag = () => { draggingWipe = false; };
    canvasBox.addEventListener("pointerup", endDrag);
    canvasBox.addEventListener("pointercancel", endDrag);
    wipeHandle.addEventListener("keydown", (e) => {
      if (e.key === "ArrowLeft") { state.wipeFrac = clamp01(state.wipeFrac - 0.05); scheduleRender(); }
      if (e.key === "ArrowRight") { state.wipeFrac = clamp01(state.wipeFrac + 0.05); scheduleRender(); }
    });

    // Drag-and-drop & file-picker user photo/frame loader
    const imgInput = mount.querySelector("#lab-img-input");
    const srgbWrap = mount.querySelector("#lab-srgb-wrap");
    const srgbConvCb = mount.querySelector("#lab-srgb-conv");

    function refreshCustomSource() {
      if (!state.customRawRgba) return;
      state.slog3Source = state.convertCustomToSlog3
        ? convertSrgbBufferToSlog3(state.customRawRgba)
        : new Uint8ClampedArray(state.customRawRgba);
      scheduleRender();
    }

    function loadImageFile(file) {
      if (!file || !file.type.startsWith("image/")) return;
      const url = URL.createObjectURL(file);
      const img = new Image();
      img.onload = () => {
        const off = document.createElement("canvas");
        off.width = FRAME_W;
        off.height = FRAME_H;
        const octx = off.getContext("2d");
        // Cover-fit image cleanly into 16:9 grading canvas
        const scale = Math.max(FRAME_W / img.width, FRAME_H / img.height);
        const dw = img.width * scale;
        const dh = img.height * scale;
        octx.fillStyle = "#090b10";
        octx.fillRect(0, 0, FRAME_W, FRAME_H);
        octx.drawImage(img, (FRAME_W - dw) * 0.5, (FRAME_H - dh) * 0.5, dw, dh);
        state.customRawRgba = octx.getImageData(0, 0, FRAME_W, FRAME_H).data;
        state.sourceMode = "custom";
        srgbWrap.style.display = "inline-flex";
        refreshCustomSource();
        statusEl.textContent = `Loaded frame: ${file.name}`;
        URL.revokeObjectURL(url);
      };
      img.onerror = () => {
        statusEl.textContent = "Could not decode image file.";
        URL.revokeObjectURL(url);
      };
      img.src = url;
    }

    mount.querySelector("#lab-load-img-btn").addEventListener("click", () => imgInput.click());
    imgInput.addEventListener("change", () => {
      if (imgInput.files && imgInput.files[0]) loadImageFile(imgInput.files[0]);
    });
    canvasBox.addEventListener("dragover", (e) => {
      e.preventDefault();
      canvasBox.classList.add("drag-over");
    });
    canvasBox.addEventListener("dragleave", () => canvasBox.classList.remove("drag-over"));
    canvasBox.addEventListener("drop", (e) => {
      e.preventDefault();
      canvasBox.classList.remove("drag-over");
      const file = e.dataTransfer?.files?.[0];
      if (file) loadImageFile(file);
    });
    srgbConvCb.addEventListener("change", () => {
      state.convertCustomToSlog3 = Boolean(srgbConvCb.checked);
      refreshCustomSource();
    });
    mount.querySelector("#lab-chart-btn").addEventListener("click", () => {
      state.sourceMode = "procedural";
      state.customRawRgba = null;
      srgbWrap.style.display = "none";
      state.slog3Source = generateProceduralCinemaFrame(FRAME_W, FRAME_H);
      statusEl.textContent = "Procedural S-Log3 Cinema Chart active.";
      scheduleRender();
    });

    // Reset sliders
    mount.querySelector("#lab-reset-btn").addEventListener("click", () => {
      for (const s of sliderSpecs) {
        state.params[s.key] = s.def;
        const { inp, valEl } = sliderEls[s.key];
        inp.value = String(s.def);
        valEl.textContent = (s.signed && s.def >= 0 ? "+" : "") + s.def.toFixed(2);
      }
      state.dirtyLut = true;
      scheduleRender();
    });

    // Export grid size toggle (17^3 / 33^3 / 65^3)
    const downloadBtn = mount.querySelector("#lab-download-btn");
    const sizeBtns = Array.from(mount.querySelectorAll(".lutlab-size-btn"));
    for (const btn of sizeBtns) {
      btn.addEventListener("click", () => {
        state.exportSize = Number(btn.dataset.size);
        for (const b of sizeBtns) b.classList.toggle("active", b === btn);
        downloadBtn.textContent = `Download .cube (${state.exportSize}³)`;
      });
    }

    slotSel.addEventListener("change", () => {
      state.targetSlot = Number(slotSel.value) || 1;
    });

    async function requestCubeFromServer(size) {
      const payload = { ...state.params, size };
      const r = await fetch("/api/lut-lab/generate", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify(payload),
      });
      const data = await r.json();
      if (!r.ok || !data.valid) throw new Error(data.error || "LUT generation failed");
      return data;
    }

    // 1-Click Download .cube (17^3 / 33^3 / 65^3)
    downloadBtn.addEventListener("click", async () => {
      const sz = state.exportSize;
      statusEl.textContent = `Synthesizing ${sz}³ .cube…`;
      try {
        const data = await requestCubeFromServer(sz);
        const blob = new Blob([data.cube_text], { type: "text/plain;charset=utf-8" });
        const url = URL.createObjectURL(blob);
        const a = document.createElement("a");
        a.href = url;
        a.download = data.filename;
        a.click();
        URL.revokeObjectURL(url);
        statusEl.textContent = `Downloaded ${data.filename} (${sz}³)`;
      } catch (err) {
        statusEl.textContent = String(err.message || err);
        if (typeof h.onError === "function") h.onError(String(err.message || err));
      }
    });

    // Load 33^3 into Studio Hub MLUT Pusher
    mount.querySelector("#lab-gen-load-btn").addEventListener("click", async () => {
      const hwSize = state.exportSize === 17 ? 17 : 33;
      statusEl.textContent = `Generating ${hwSize}³ for MLUT Pusher…`;
      try {
        const data = await requestCubeFromServer(hwSize);
        if (typeof h.onCubeGenerated === "function") {
          h.onCubeGenerated(data.cube_text, data.filename, data.inspection);
        }
        statusEl.textContent = `Loaded ${data.filename} into Pusher (${hwSize}³ → 20³ IPSX)`;
      } catch (err) {
        statusEl.textContent = String(err.message || err);
        if (typeof h.onError === "function") h.onError(String(err.message || err));
      }
    });

    // 1-Click Push Live to Camera 60fps HW IPSX Slot 1..16 (wired to /api/push-mlut & /api/mlut/push)
    mount.querySelector("#lab-push-hw-btn").addEventListener("click", async () => {
      const hwSize = state.exportSize === 17 ? 17 : 33;
      const slot = state.targetSlot;
      statusEl.textContent = `Compiling ${hwSize}³ → 48,128 B IPSX Slot ${String(slot).padStart(2, "0")}…`;
      try {
        const data = await requestCubeFromServer(hwSize);
        const dispName = (RECIPES[state.params.recipe]?.label || state.params.recipe).slice(0, 32);
        if (typeof h.onCubeGenerated === "function") {
          h.onCubeGenerated(data.cube_text, data.filename, data.inspection);
        }
        if (typeof h.onPushToCamera === "function") {
          await h.onPushToCamera({
            cube_text: data.cube_text,
            filename: data.filename,
            slot,
            name: dispName,
            go: true,
            disp_lut: true,
          });
          statusEl.textContent = `Queued Slot ${String(slot).padStart(2, "0")} '${dispName}' (0 NAND)`;
          return;
        }
        const pushPayload = {
          cube_text: data.cube_text,
          filename: data.filename,
          slot,
          name: dispName,
          go: true,
          disp_lut: true,
          usb_send: Boolean(h.liveUsb),
        };
        const headers = { "Content-Type": "application/json" };
        const tok = h.token || getSessionToken();
        if (tok) headers["X-Hub-Token"] = tok;

        // Try /api/push-mlut first (Wave 28 alias), fall back cleanly to /api/mlut/push (Wave 27 route)
        let pushRes = await fetch(h.pushUrl || "/api/push-mlut", {
          method: "POST",
          headers,
          body: JSON.stringify(pushPayload),
        });
        if (pushRes.status === 404) {
          pushRes = await fetch("/api/mlut/push", {
            method: "POST",
            headers,
            body: JSON.stringify(pushPayload),
          });
        }
        const pushData = await pushRes.json();
        if (!pushRes.ok) throw new Error(pushData.error || `Push failed (HTTP ${pushRes.status})`);
        if (typeof h.onJobStarted === "function") h.onJobStarted(pushData);
        statusEl.textContent = `Pushed Slot ${String(slot).padStart(2, "0")} '${dispName}' (${hwSize}³ → 20³ IPSX)`;
      } catch (err) {
        statusEl.textContent = String(err.message || err);
        if (typeof h.onError === "function") h.onError(String(err.message || err));
      }
    });

    updateRecipeHeader();
    renderFrame();
    return { state, renderFrame };
  }

  root.SpectralLutEngine = {
    ENGINE_VERSION,
    RECIPES,
    evalRecipeRgb,
    buildLut3D,
    tetrahedralLookup,
    generateProceduralCinemaFrame,
    lin709ToSlog3U8,
  };
  root.initSpectralLutLab = initSpectralLutLab;
})(typeof window !== "undefined" ? window : globalThis);
