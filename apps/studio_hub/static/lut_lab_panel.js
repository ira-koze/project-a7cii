/* Project a7C II — Studio Hub v35.0 60fps Real-Time Browser Director's Monitor & Cinema Look Forge (`lut_lab_panel.js`)
 *
 * Pure vanilla ES2020 + HTML5 Canvas + WebRTC getUserMedia (zero CDN, zero external libraries).
 * Features:
 *   - Live Video Source Switcher: Test Chart (S-Log3) | Upload Still | Live Camera (USB-C UVC / HDMI Capture)
 *     with clean track.stop() lifecycle, device selector, and graceful fallback
 *   - Real-Time Browser Cinema Scopes beside monitor: Off | Luma Waveform | RGB Parade | Vectorscope | EL Zone False Color
 *   - Anamorphic De-Squeeze Selector (1.0x | 1.33x | 1.5x | 1.6x | 1.8x | 2.0x) adjusting monitor aspect ratio live
 *   - Live Continuity Ghost / Onion-Skin Reference Grab (Off | Onion 40% | Split Wipe | Edge Diff) + Center Spot IRE/Stop Meter
 *   - Wave 31 Cinema Look Forge: real-time parametric grading deck (Exposure, Contrast, Saturation, Warmth, Tint,
 *     Filmic Roll-Off, 2383 Print Density) -> 33^3 .cube download + 1-click volatile RAM Slot 1..16 HW IPSX push
 *   - Exact client-side 17^3 spectral recipe synthesizer (all 11 recipes) + custom .cube preview + 6-tetrahedron 3D LUT engine
 */
(function (root) {
  "use strict";

  const ENGINE_VERSION = "v35.0";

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
      tagline: "Soft highlights with natural skin tones",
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
    mono_25a_red: {
      label: "Wratten 25A Red B&W (Leica Mono)",
      kind: "wratten_bw",
      category: "Wave 32 Spectral B&W & Exposure",
      tagline: "Wratten 25A Red glass (0.90R/0.09G/0.01B, 585nm cut) · dramatic black skies · luminous skin",
      weights: [0.90, 0.09, 0.01], gamma: 1.28, k_pivot: 4.20,
    },
    mono_21_orange: {
      label: "Wratten 21 Orange B&W (Leica Mono)",
      kind: "wratten_bw",
      category: "Wave 32 Spectral B&W & Exposure",
      tagline: "Wratten 21 Orange glass (0.64R/0.32G/0.04B) · classic street & landscape haze cut",
      weights: [0.64, 0.32, 0.04], gamma: 1.20, k_pivot: 4.20,
    },
    mono_8_yellow: {
      label: "Wratten 8 K2 Yellow B&W (Leica Mono)",
      kind: "wratten_bw",
      category: "Wave 32 Spectral B&W & Exposure",
      tagline: "Wratten 8 K2 Yellow glass (0.40R/0.54G/0.06B) · natural orthochromatic tonal separation",
      weights: [0.40, 0.54, 0.06], gamma: 1.12, k_pivot: 4.20,
    },
    mono_11_green: {
      label: "Wratten 11 Green B&W (Leica Mono)",
      kind: "wratten_bw",
      category: "Wave 32 Spectral B&W & Exposure",
      tagline: "Wratten 11 X1 Yellow-Green (0.20R/0.68G/0.12B) · portrait skin depth & lush foliage",
      weights: [0.20, 0.68, 0.12], gamma: 1.14, k_pivot: 4.20,
    },
    zone_system_ix: {
      label: "Ansel Adams Zone System I–X",
      kind: "zone_ix",
      category: "Wave 32 Spectral B&W & Exposure",
      tagline: "Ansel Adams Zone System I–X 0.0 ms hardware exposure map anchored to Zone V 18% gray",
    },
    raw_headroom: {
      label: "14-Bit RAW Highlight Headroom",
      kind: "raw_headroom",
      category: "Wave 32 Spectral B&W & Exposure",
      tagline: "14-Bit RAW Highlight Headroom map revealing +0..+4 stops above Rec.709 clip inside S-Log3",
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

    if (kind === "wratten_bw") {
      const [er, eg, eb] = sg3cTo709Exact(rl, gl, bl);
      const [wr, wg, wb] = spec.weights;
      const yf = Math.max(0, wr * er + wg * eg + wb * eb);
      if (yf <= 1e-7) return [0, 0, 0];
      const c = Math.pow(yf / 0.18, spec.gamma);
      const bw = bt709Oetf(c / (c + spec.k_pivot));
      return [bw, bw, bw];
    }

    if (kind === "zone_ix") {
      const [er, eg, eb] = sg3cTo709Exact(rl, gl, bl);
      const yl = 0.212639 * er + 0.715169 * eg + 0.072192 * eb;
      const bands = [
        [-4.5, [0.03, 0.02, 0.06]], [-3.5, [0.16, 0.08, 0.46]], [-2.5, [0.12, 0.28, 0.82]],
        [-1.5, [0.06, 0.64, 0.92]], [-0.5, [0.08, 0.74, 0.56]], [ 0.5, [0.16, 0.86, 0.24]],
        [ 1.5, [0.76, 0.88, 0.20]], [ 2.5, [0.98, 0.70, 0.22]], [ 3.5, [0.98, 0.42, 0.10]],
        [ 5.0, [0.94, 0.16, 0.62]], [99.0, [0.98, 0.06, 0.12]],
      ];
      if (yl <= 1e-6) return bands[0][1];
      const ev = Math.log2(yl / 0.18);
      for (let i = 0; i < bands.length; i++) {
        if (ev < bands[i][0] || i === bands.length - 1) return bands[i][1];
      }
      return bands[bands.length - 1][1];
    }

    if (kind === "raw_headroom") {
      const [er, eg, eb] = sg3cTo709Exact(rl, gl, bl);
      const yl = 0.212639 * er + 0.715169 * eg + 0.072192 * eb;
      const pk = Math.max(er, eg, eb, yl);
      const mono = bt709Oetf(Math.min(1.0, Math.max(0.0, yl))) * 0.72;
      if (pk < 1.0) return [mono, mono, mono];
      const st = Math.log2(pk);
      if (st < 1.0) return [0.06, 0.82, 0.96];
      if (st < 2.0) return [0.14, 0.92, 0.42];
      if (st < 3.0) return [0.98, 0.80, 0.10];
      if (st < 3.5) return [0.98, 0.36, 0.06];
      return [0.98, 0.06, 0.14];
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

  function forgeScurveCh(c, k, piv) {
    if (c <= 0) return 0;
    if (c >= 1) return 1;
    if (Math.abs(k - 1.0) <= 1e-6) return c;
    if (c <= piv) return piv * Math.pow(c / piv, k);
    return 1.0 - (1.0 - piv) * Math.pow((1.0 - c) / (1.0 - piv), k);
  }

  /** Wave 31 Cinema Look Forge post-grade stage (bit-matched to Python apply_forge_grade_rgb). */
  function applyLookForgeRgb(rgb, f) {
    if (!f) return rgb;
    const isNeutral =
      Math.abs(f.contrast - 1.0) <= 1e-6 &&
      Math.abs(f.saturation - 1.0) <= 1e-6 &&
      Math.abs(f.warmth) <= 1e-6 &&
      Math.abs(f.tint) <= 1e-6 &&
      Math.abs(f.lift_r || 0) <= 1e-6 &&
      Math.abs(f.lift_g || 0) <= 1e-6 &&
      Math.abs(f.lift_b || 0) <= 1e-6 &&
      Math.abs((f.gain_r ?? 1.0) - 1.0) <= 1e-6 &&
      Math.abs((f.gain_g ?? 1.0) - 1.0) <= 1e-6 &&
      Math.abs((f.gain_b ?? 1.0) - 1.0) <= 1e-6 &&
      Math.abs(f.filmic_rolloff) <= 1e-6 &&
      Math.abs(f.print_density) <= 1e-6;
    if (isNeutral) return rgb;

    const w = f.warmth / 50.0;
    const t = f.tint / 50.0;
    const effGr = (f.gain_r ?? 1.0) * (1.0 + 0.14 * w + 0.07 * t);
    const effGg = (f.gain_g ?? 1.0) * (1.0 + 0.015 * w - 0.11 * t);
    const effGb = (f.gain_b ?? 1.0) * (1.0 - 0.15 * w + 0.08 * t);
    const lr = f.lift_r || 0;
    const lg = f.lift_g || 0;
    const lb = f.lift_b || 0;

    const r1 = clamp01((rgb[0] + lr * (1.0 - rgb[0])) * effGr);
    const g1 = clamp01((rgb[1] + lg * (1.0 - rgb[1])) * effGg);
    const b1 = clamp01((rgb[2] + lb * (1.0 - rgb[2])) * effGb);

    const r2 = forgeScurveCh(r1, f.contrast, 0.435);
    const g2 = forgeScurveCh(g1, f.contrast, 0.435);
    const b2 = forgeScurveCh(b1, f.contrast, 0.435);

    let r3 = r2, g3 = g2, b3 = b2;
    const fr = f.filmic_rolloff / 100.0;
    if (fr > 1e-6) {
      const k0 = 0.58 - 0.18 * fr;
      const y2 = 0.2126 * r2 + 0.7152 * g2 + 0.0722 * b2;
      if (y2 > k0) {
        const span = 1.0 - k0;
        const u = (y2 - k0) / span;
        const yRoll = k0 + span * (u / (1.0 + 0.16 * fr * u * u));
        const sc = yRoll / y2;
        const desat = Math.min(0.55, 0.42 * fr * u * u);
        const om = 1.0 - desat;
        r3 = clamp01(r2 * sc * om + yRoll * desat);
        g3 = clamp01(g2 * sc * om + yRoll * desat);
        b3 = clamp01(b2 * sc * om + yRoll * desat);
      }
    }

    let r4 = r3, g4 = g3, b4 = b3;
    const pd = f.print_density / 100.0;
    if (pd > 1e-6) {
      const chroma = Math.max(r3, g3, b3) - Math.min(r3, g3, b3);
      if (chroma > 1e-6) {
        const dSc = Math.max(0.55, 1.0 - 0.28 * pd * chroma);
        r3 *= dSc; g3 *= dSc; b3 *= dSc;
      }
      const kPr = 1.0 + 0.26 * pd;
      r4 = forgeScurveCh(r3, kPr, 0.44);
      g4 = forgeScurveCh(g3, kPr, 0.44);
      b4 = forgeScurveCh(b3, kPr, 0.44);
      const yp = 0.2126 * r4 + 0.7152 * g4 + 0.0722 * b4;
      const sh = Math.max(0, 1.0 - 2.4 * yp) * yp;
      const hi = Math.max(0, (yp - 0.50) * 2.0) * (1.0 - yp);
      r4 = clamp01(r4 - 0.045 * pd * sh + 0.038 * pd * hi);
      g4 = clamp01(g4 + 0.010 * pd * sh + 0.012 * pd * hi);
      b4 = clamp01(b4 + 0.058 * pd * sh - 0.045 * pd * hi);
    }

    if (Math.abs(f.saturation - 1.0) > 1e-6) {
      const y5 = 0.2126 * r4 + 0.7152 * g4 + 0.0722 * b4;
      return [
        clamp01(y5 + (r4 - y5) * f.saturation),
        clamp01(y5 + (g4 - y5) * f.saturation),
        clamp01(y5 + (b4 - y5) * f.saturation),
      ];
    }
    return [r4, g4, b4];
  }

  /** Build a 17^3 Float32Array 3D LUT in Adobe R-fastest order: idx = (ri + gi*N + bi*N*N) * 3. */
  function buildLut3D(params, size = 17, forge = null) {
    const n = size;
    const denom = n - 1;
    const linAxis = new Float64Array(n);
    for (let i = 0; i < n; i++) linAxis[i] = slog3ToLin(i / denom);
    const effParams = forge && Math.abs(forge.exposure_ev || 0) > 1e-6
      ? { ...params, exposure_ev: (params.exposure_ev || 0) + (forge.exposure_ev || 0) }
      : params;
    const lut = new Float32Array(n * n * n * 3);
    let ptr = 0;
    for (let bi = 0; bi < n; bi++) {
      const bl = linAxis[bi];
      for (let gi = 0; gi < n; gi++) {
        const gl = linAxis[gi];
        for (let ri = 0; ri < n; ri++) {
          let rgb = evalFromLinear(effParams, linAxis[ri], gl, bl);
          if (forge) rgb = applyLookForgeRgb(rgb, forge);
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

  // Fast 256-entry sRGB u8 -> S-Log3 u8 LUT for 60fps live UVC/HDMI & photo conversion
  const SRGB_LIN_LUT = new Float32Array(256);
  for (let i = 0; i < 256; i++) {
    SRGB_LIN_LUT[i] = srgbToLin(i / 255.0);
  }
  const SLOG3_STOP_LUT = new Float32Array(256);
  for (let i = 0; i < 256; i++) {
    const lin = slog3ToLin(i / 255.0);
    SLOG3_STOP_LUT[i] = lin <= 1e-5 ? -7.0 : Math.log2(lin / 0.18);
  }

  /** Convert an arbitrary sRGB ImageData buffer into simulated S-Log3/S-Gamut3.Cine pixels (fast 60fps). */
  function convertSrgbBufferToSlog3(srcData, dstOut) {
    const out = dstOut && dstOut.length === srcData.length ? dstOut : new Uint8ClampedArray(srcData.length);
    const m00 = M_709_TO_SG3C[0][0], m01 = M_709_TO_SG3C[0][1], m02 = M_709_TO_SG3C[0][2];
    const m10 = M_709_TO_SG3C[1][0], m11 = M_709_TO_SG3C[1][1], m12 = M_709_TO_SG3C[1][2];
    const m20 = M_709_TO_SG3C[2][0], m21 = M_709_TO_SG3C[2][1], m22 = M_709_TO_SG3C[2][2];
    for (let i = 0; i < srcData.length; i += 4) {
      const rl = SRGB_LIN_LUT[srcData[i]];
      const gl = SRGB_LIN_LUT[srcData[i + 1]];
      const bl = SRGB_LIN_LUT[srcData[i + 2]];
      const rs = m00 * rl + m01 * gl + m02 * bl;
      const gs = m10 * rl + m11 * gl + m12 * bl;
      const bs = m20 * rl + m21 * gl + m22 * bl;
      out[i]     = (clamp01(linToSlog3(rs > 0 ? rs : 0)) * 255.0 + 0.5) | 0;
      out[i + 1] = (clamp01(linToSlog3(gs > 0 ? gs : 0)) * 255.0 + 0.5) | 0;
      out[i + 2] = (clamp01(linToSlog3(bs > 0 ? bs : 0)) * 255.0 + 0.5) | 0;
      out[i + 3] = 255;
    }
    return out;
  }

  /** Parse an uploaded Adobe .cube text (17^3 or 33^3) into { size, lut: Float32Array, title } for live preview. */
  function parseCubeToFloatLut(text) {
    let size = -1;
    let title = "Custom LUT";
    const vals = [];
    for (const raw of String(text || "").split(/\r?\n/)) {
      const line = raw.trim();
      if (!line || line.startsWith("#")) continue;
      if (line.startsWith("TITLE")) {
        const rest = line.slice(5).trim().replace(/^"(.*)"$/, "$1");
        if (rest) title = rest;
        continue;
      }
      if (line.startsWith("LUT_3D_SIZE")) {
        const parts = line.split(/\s+/);
        size = Number(parts[1]);
        continue;
      }
      if (/^[A-Z_]/.test(line)) continue;
      const p = line.split(/\s+/);
      if (p.length >= 3) {
        const r = Number(p[0]), g = Number(p[1]), b = Number(p[2]);
        if (Number.isFinite(r) && Number.isFinite(g) && Number.isFinite(b)) {
          vals.push(clamp01(r), clamp01(g), clamp01(b));
        }
      }
    }
    if ((size !== 17 && size !== 33) || vals.length < size * size * size * 3) {
      return null;
    }
    return { size, title, lut: new Float32Array(vals.slice(0, size * size * size * 3)) };
  }

  /** Compute center 16x16 spot IRE (0..100%) and S-Log3 stop delta vs 18% middle grey. */
  function computeCenterSpotIre(slog3Data, gradedData, w, h) {
    const cx0 = Math.max(0, (w >> 1) - 8);
    const cy0 = Math.max(0, (h >> 1) - 8);
    const cx1 = Math.min(w, cx0 + 16);
    const cy1 = Math.min(h, cy0 + 16);
    let ySum = 0;
    let logY = 0;
    let count = 0;
    for (let y = cy0; y < cy1; y++) {
      let o = (y * w + cx0) * 4;
      for (let x = cx0; x < cx1; x++, o += 4) {
        ySum += 0.2126 * gradedData[o] + 0.7152 * gradedData[o + 1] + 0.0722 * gradedData[o + 2];
        logY += 0.2126 * slog3Data[o] + 0.7152 * slog3Data[o + 1] + 0.0722 * slog3Data[o + 2];
        count++;
      }
    }
    if (!count) return { ire: 0, stops: 0, clip: false };
    const ire = Math.round((ySum / (count * 255.0)) * 100);
    const slogIdx = Math.max(0, Math.min(255, Math.round(logY / count)));
    const stops = SLOG3_STOP_LUT[slogIdx];
    return { ire, stops, clip: ire >= 96 };
  }

  /** Clear scope ImageData buffer to obsidian dark background. */
  function clearScopePx(px) {
    for (let i = 0; i < px.length; i += 4) {
      px[i] = 10; px[i + 1] = 12; px[i + 2] = 17; px[i + 3] = 255;
    }
  }

  /** Draw horizontal IRE graticules onto a scope ImageData pixel buffer. */
  function drawIreGraticules(px, sw, sh, padTop, padBot) {
    const plotH = sh - padTop - padBot;
    for (const ire of [0.0, 0.18, 0.50, 0.70, 0.90, 1.0]) {
      const gy = Math.round(padTop + (1.0 - ire) * (plotH - 1));
      const isRef = ire === 0.18 || ire === 0.90;
      for (let x = 0; x < sw; x++) {
        const o = (gy * sw + x) * 4;
        px[o] = isRef ? 50 : 28;
        px[o + 1] = isRef ? 56 : 33;
        px[o + 2] = isRef ? 72 : 44;
      }
    }
  }

  /** Render real-time Luma Waveform Scope (Rec.709 Y) onto scopeCanvas. */
  function renderLumaWaveform(scopeCanvas, gradedData, srcW, srcH, reusableImg) {
    const ctx = scopeCanvas.getContext("2d");
    if (!ctx) return { clipPct: 0 };
    const sw = scopeCanvas.width;
    const sh = scopeCanvas.height;
    const img = reusableImg && reusableImg.width === sw && reusableImg.height === sh
      ? reusableImg
      : ctx.createImageData(sw, sh);
    const px = img.data;
    clearScopePx(px);
    const padTop = 8, padBot = 8;
    const plotH = sh - padTop - padBot;
    drawIreGraticules(px, sw, sh, padTop, padBot);

    const stepX = Math.max(1, Math.floor(srcW / sw));
    const stepY = 2;
    let totalSamples = 0;
    let clipped = 0;
    for (let sx = 0; sx < srcW; sx += stepX) {
      const col = Math.min(sw - 1, Math.floor((sx / srcW) * sw));
      for (let sy = 0; sy < srcH; sy += stepY) {
        const si = (sy * srcW + sx) * 4;
        const y = (0.2126 * gradedData[si] + 0.7152 * gradedData[si + 1] + 0.0722 * gradedData[si + 2]) / 255.0;
        totalSamples++;
        if (y >= 0.95) clipped++;
        const py = padTop + Math.round((1.0 - y) * (plotH - 1));
        const di = (py * sw + col) * 4;
        if (y >= 0.95) {
          px[di]     = Math.min(255, px[di] + 38);
          px[di + 1] = Math.min(255, px[di + 1] + 10);
          px[di + 2] = Math.min(255, px[di + 2] + 10);
        } else {
          px[di]     = Math.min(255, px[di] + 10);
          px[di + 1] = Math.min(255, px[di + 1] + 28);
          px[di + 2] = Math.min(255, px[di + 2] + 24);
        }
      }
    }
    ctx.putImageData(img, 0, 0);
    return { clipPct: totalSamples ? (clipped / totalSamples) * 100 : 0 };
  }

  /** Render real-time RGB Parade Scope from graded RGBA pixel buffer onto scopeCanvas. */
  function renderRgbParade(scopeCanvas, gradedData, srcW, srcH, reusableImg) {
    const ctx = scopeCanvas.getContext("2d");
    if (!ctx) return;
    const sw = scopeCanvas.width;
    const sh = scopeCanvas.height;
    const img = reusableImg && reusableImg.width === sw && reusableImg.height === sh
      ? reusableImg
      : ctx.createImageData(sw, sh);
    const px = img.data;
    clearScopePx(px);
    const padTop = 8, padBot = 8;
    const plotH = sh - padTop - padBot;
    drawIreGraticules(px, sw, sh, padTop, padBot);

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

    for (const divX of [3 + thirdW, 5 + thirdW * 2]) {
      for (let y = 0; y < sh; y++) {
        const o = (y * sw + divX) * 4;
        px[o] = 36; px[o + 1] = 42; px[o + 2] = 54;
      }
    }
    ctx.putImageData(img, 0, 0);
  }

  /** Render real-time BT.709 Polar Vectorscope (Cb/Cr) with 75%/100% rings, skin-tone I-line & target boxes. */
  function renderVectorscope(scopeCanvas, gradedData, srcW, srcH, reusableImg) {
    const ctx = scopeCanvas.getContext("2d");
    if (!ctx) return;
    const sw = scopeCanvas.width;
    const sh = scopeCanvas.height;
    const img = reusableImg && reusableImg.width === sw && reusableImg.height === sh
      ? reusableImg
      : ctx.createImageData(sw, sh);
    const px = img.data;
    clearScopePx(px);

    const cx = sw >> 1;
    const cy = sh >> 1;
    const rad = Math.min(sw, sh) * 0.44;

    // Accumulate Cb/Cr chrominance cloud
    const step = 2;
    for (let y = 0; y < srcH; y += step) {
      let si = y * srcW * 4;
      for (let x = 0; x < srcW; x += step, si += step * 4) {
        const r = gradedData[si] / 255.0;
        const g = gradedData[si + 1] / 255.0;
        const b = gradedData[si + 2] / 255.0;
        // BT.709 Pb/Pr in [-0.5, +0.5]
        const cb = -0.114572 * r - 0.385428 * g + 0.500000 * b;
        const cr =  0.500000 * r - 0.454153 * g - 0.045847 * b;
        const dx = Math.round(cx + cb * 2.0 * rad);
        const dy = Math.round(cy - cr * 2.0 * rad);
        if (dx >= 0 && dx < sw && dy >= 0 && dy < sh) {
          const di = (dy * sw + dx) * 4;
          px[di]     = Math.min(255, px[di] + 10 + ((r * 24) | 0));
          px[di + 1] = Math.min(255, px[di + 1] + 14 + ((g * 22) | 0));
          px[di + 2] = Math.min(255, px[di + 2] + 10 + ((b * 24) | 0));
        }
      }
    }
    ctx.putImageData(img, 0, 0);

    // Crisp vector overlays: outer 100% ring, 75% ring, crosshair, skin-tone I-line (123 deg), 6 color targets
    ctx.save();
    ctx.strokeStyle = "rgba(154,162,178,0.28)";
    ctx.lineWidth = 1;
    ctx.beginPath();
    ctx.arc(cx, cy, rad, 0, Math.PI * 2);
    ctx.stroke();
    ctx.beginPath();
    ctx.arc(cx, cy, rad * 0.75, 0, Math.PI * 2);
    ctx.stroke();

    ctx.beginPath();
    ctx.moveTo(cx - rad, cy); ctx.lineTo(cx + rad, cy);
    ctx.moveTo(cx, cy - rad); ctx.lineTo(cx, cy + rad);
    ctx.stroke();

    // Skin-tone I-line (~123 deg in Cb/Cr plane -> upper-left quadrant)
    const iRad = (123 * Math.PI) / 180;
    ctx.strokeStyle = "rgba(217,138,60,0.65)";
    ctx.beginPath();
    ctx.moveTo(cx, cy);
    ctx.lineTo(cx + Math.cos(iRad) * rad, cy - Math.sin(iRad) * rad);
    ctx.stroke();

    // 75% BT.709 primary/secondary target boxes: R, Mg, B, Cy, G, Yl
    const targets = [
      { lbl: "R",  rgb: [0.75, 0, 0],    col: "#f87171" },
      { lbl: "Mg", rgb: [0.75, 0, 0.75], col: "#e879f9" },
      { lbl: "B",  rgb: [0, 0, 0.75],    col: "#60a5fa" },
      { lbl: "Cy", rgb: [0, 0.75, 0.75], col: "#22d3ee" },
      { lbl: "G",  rgb: [0, 0.75, 0],    col: "#34d399" },
      { lbl: "Yl", rgb: [0.75, 0.75, 0], col: "#facc15" },
    ];
    ctx.font = "9px ui-monospace, monospace";
    for (const t of targets) {
      const [tr, tg, tb] = t.rgb;
      const cb = -0.114572 * tr - 0.385428 * tg + 0.500000 * tb;
      const cr =  0.500000 * tr - 0.454153 * tg - 0.045847 * tb;
      const tx = cx + cb * 2.0 * rad;
      const ty = cy - cr * 2.0 * rad;
      ctx.strokeStyle = t.col;
      ctx.strokeRect(tx - 4, ty - 4, 8, 8);
      ctx.fillStyle = t.col;
      ctx.fillText(t.lbl, tx + 6, ty + 3);
    }
    ctx.restore();
  }

  /** Map S-Log3 stops relative to 18% grey -> EL Zone False Color RGB triplet. */
  function elZoneStopColor(ev) {
    if (ev <= -5.0) return [59, 29, 138];    // -5 EV Deep Violet
    if (ev <= -3.5) return [29, 78, 216];    // -4 EV Cobalt Blue
    if (ev <= -2.0) return [6, 182, 212];    // -2.5 EV Cyan
    if (ev <= -0.5) return [16, 185, 129];   // -1 EV Teal Green
    if (ev <=  0.5) return [128, 128, 128];  //  0 EV 18% Middle Grey
    if (ev <=  1.5) return [163, 230, 53];   // +1 EV Skin Key (Lemon)
    if (ev <=  2.5) return [250, 204, 21];   // +2 EV Warm Yellow
    if (ev <=  3.5) return [249, 115, 22];   // +3 EV Amber/Orange
    if (ev <=  5.0) return [239, 68, 68];    // +4..+5 EV Crimson
    return [248, 250, 252];                  // >= +5 EV Highlight Clip
  }

  // Precompute 256-entry S-Log3 luma -> EL Zone RGB table for instant 60fps false color
  const EL_ZONE_RGB_LUT = new Uint8Array(256 * 3);
  for (let i = 0; i < 256; i++) {
    const col = elZoneStopColor(SLOG3_STOP_LUT[i]);
    EL_ZONE_RGB_LUT[i * 3]     = col[0];
    EL_ZONE_RGB_LUT[i * 3 + 1] = col[1];
    EL_ZONE_RGB_LUT[i * 3 + 2] = col[2];
  }

  /** Render real-time EL Zone False Color stop map onto scopeCanvas from S-Log3 source buffer. */
  function renderElZoneFalseColor(scopeCanvas, slog3Data, srcW, srcH, reusableImg) {
    const ctx = scopeCanvas.getContext("2d");
    if (!ctx) return;
    const sw = scopeCanvas.width;
    const sh = scopeCanvas.height;
    const img = reusableImg && reusableImg.width === sw && reusableImg.height === sh
      ? reusableImg
      : ctx.createImageData(sw, sh);
    const px = img.data;
    const scaleX = srcW / sw;
    const scaleY = srcH / sh;
    for (let y = 0; y < sh; y++) {
      const sy = Math.min(srcH - 1, (y * scaleY) | 0);
      const sRow = sy * srcW;
      let di = y * sw * 4;
      for (let x = 0; x < sw; x++, di += 4) {
        const sx = Math.min(srcW - 1, (x * scaleX) | 0);
        const si = (sRow + sx) * 4;
        const yIdx = Math.min(255, ((0.2126 * slog3Data[si] + 0.7152 * slog3Data[si + 1] + 0.0722 * slog3Data[si + 2]) + 0.5) | 0);
        const ci = yIdx * 3;
        px[di]     = EL_ZONE_RGB_LUT[ci];
        px[di + 1] = EL_ZONE_RGB_LUT[ci + 1];
        px[di + 2] = EL_ZONE_RGB_LUT[ci + 2];
        px[di + 3] = 255;
      }
    }
    ctx.putImageData(img, 0, 0);
  }

  function injectStyles() {
    if (typeof document === "undefined" || document.getElementById("lut-lab-v30-css")) return;
    const style = document.createElement("style");
    style.id = "lut-lab-v30-css";
    style.textContent = `
      .lutlab-shell { display:flex; flex-direction:column; gap:12px; }
      .lutlab-top-strip { display:flex; align-items:center; justify-content:space-between; gap:12px; flex-wrap:wrap;
        padding:0 2px; min-height:22px; }
      .lutlab-top-meta { display:inline-flex; align-items:center; gap:12px; flex-wrap:wrap; margin-left:auto; }
      .lutlab-toolbar { display:flex; align-items:center; justify-content:space-between; gap:10px; flex-wrap:wrap;
        padding:10px 12px; border-radius:10px; background:var(--inset,#0b0d12); border:1px solid var(--border,rgba(255,255,255,0.08)); }
      .monitor-bar { display:flex; align-items:center; justify-content:space-between; gap:10px 14px; flex-wrap:wrap;
        padding:9px 12px; border-radius:10px; background:var(--inset,#0b0d12); border:1px solid var(--border,rgba(255,255,255,0.08)); }
      .monitor-bar-group { display:inline-flex; align-items:center; gap:8px; flex-wrap:wrap; }
      .monitor-inline-field { display:inline-flex; align-items:center; gap:6px; margin:0; }
      .monitor-select { height:30px; padding:0 9px; border-radius:7px; background:var(--surface,#111318);
        border:1px solid var(--border-strong,rgba(255,255,255,0.12)); color:var(--ink,#eef0f4); font-size:12px; cursor:pointer; }
      .monitor-look-select { max-width:220px; }
      .monitor-drawer-btn { height:30px; padding:0 11px; border-radius:7px; border:1px solid var(--border,rgba(255,255,255,0.09));
        background:rgba(255,255,255,0.025); color:var(--ink-muted,#98a0b0); font-size:12px; font-weight:500;
        cursor:pointer; white-space:nowrap; transition:border-color 150ms ease, background-color 150ms ease, color 150ms ease; }
      .monitor-drawer-btn:hover { color:var(--ink,#eef0f4); border-color:var(--border-strong,rgba(255,255,255,0.18)); }
      .monitor-drawer-btn.active { border-color:rgba(217,138,60,0.52); background:rgba(217,138,60,0.13); color:#f2c28b; }
      .lutlab-tool-group { display:inline-flex; align-items:center; gap:7px; flex-wrap:wrap; }
      .lutlab-tool-lbl { font-size:11px; color:var(--ink-subtle,#788194); font-weight:500; letter-spacing:0.02em; }
      .lutlab-seg { display:inline-flex; gap:2px; padding:2px; border-radius:8px;
        background:rgba(255,255,255,0.03); border:1px solid var(--border,rgba(255,255,255,0.08)); }
      .lutlab-seg-btn { border:0; background:transparent; color:var(--ink-muted,#98a0b0); padding:4px 9px;
        border-radius:6px; font-size:11.5px; font-weight:500; cursor:pointer; white-space:nowrap; }
      .lutlab-seg-btn:hover { color:var(--ink,#eef0f4); }
      .lutlab-seg-btn.active { background:var(--surface-elev,#1c212c); color:var(--ink,#eef0f4);
        box-shadow:inset 0 0 0 1px rgba(255,255,255,0.08); }
      .lutlab-seg-btn.live-on { background:rgba(52,211,153,0.16); color:#34d399; }
      .lutlab-monitor-row { display:grid; grid-template-columns:minmax(0, 1fr) 292px; gap:14px; align-items:start; }
      .lutlab-monitor-row.scope-off { grid-template-columns:minmax(0, 1fr); }
      @media (max-width: 960px) { .lutlab-monitor-row { grid-template-columns:1fr; } }
      .lutlab-stage-wrap { display:flex; flex-direction:column; gap:10px; min-width:0; }
      .lutlab-canvas-stage { width:100%; display:flex; align-items:center; justify-content:center;
        background:#06070b; border-radius:10px; border:1px solid var(--border-strong,rgba(255,255,255,0.12));
        padding:6px; overflow:hidden; }
      .lutlab-canvas-box { position:relative; width:100%; max-height:480px; aspect-ratio:16/9; border-radius:7px; overflow:hidden;
        background:#090b10; user-select:none; touch-action:none; }
      .lutlab-wratten-section { display:flex; flex-direction:column; gap:7px; padding-top:10px;
        border-top:1px solid rgba(255,255,255,0.06); }
      .lutlab-wratten-gallery { display:flex; flex-wrap:wrap; gap:6px; }
      .lutlab-wratten-chip { border:1px solid var(--border,rgba(255,255,255,0.09)); background:var(--inset,#0b0d12);
        color:var(--ink-muted,#98a0b0); padding:4px 10px; border-radius:999px; font-size:11.5px; cursor:pointer; }
      .lutlab-wratten-chip:hover { color:var(--ink,#eef0f4); border-color:var(--border-strong,rgba(255,255,255,0.18)); }
      .lutlab-wratten-chip.active { border-color:rgba(217,138,60,0.52); background:rgba(217,138,60,0.14); color:#f2c28b; }
      .monitor-subdrawer { border:1px solid rgba(255,255,255,0.07); border-radius:8px; background:rgba(9,11,16,0.55); overflow:hidden; }
      .monitor-subdrawer-summary { display:flex; align-items:center; justify-content:space-between; gap:8px;
        padding:8px 11px; cursor:pointer; list-style:none; font-size:12px; font-weight:500; color:var(--ink-muted,#98a0b0); user-select:none; }
      .monitor-subdrawer-summary::-webkit-details-marker { display:none; }
      .monitor-subdrawer-body { padding:10px 11px 12px; border-top:1px solid rgba(255,255,255,0.06); display:flex; flex-direction:column; gap:10px; }
      .lutlab-canvas-box.drag-over { box-shadow:0 0 0 2px var(--accent,#d98a3c); }
      .lutlab-canvas { width:100%; height:100%; display:block; }
      .lutlab-wipe-line { position:absolute; top:0; bottom:0; width:2px; background:rgba(255,255,255,0.88);
        pointer-events:none; transform:translateX(-1px); box-shadow:0 0 8px rgba(0,0,0,0.75); }
      .lutlab-wipe-handle { position:absolute; top:50%; width:30px; height:30px; border-radius:999px;
        transform:translate(-50%, -50%); background:rgba(14,17,24,0.92); border:1.5px solid var(--accent,#d98a3c);
        color:#eef0f4; display:flex; align-items:center; justify-content:center; font-size:12px; cursor:ew-resize;
        box-shadow:0 2px 10px rgba(0,0,0,0.65); }
      .lutlab-pill { position:absolute; top:10px; padding:3px 9px; border-radius:999px; font-size:11px; font-weight:500;
        background:rgba(10,12,18,0.82); border:1px solid rgba(255,255,255,0.12); color:#e2e6ef; pointer-events:none; }
      .lutlab-pill-left { left:10px; }
      .lutlab-pill-right { right:10px; border-color:rgba(217,138,60,0.45); color:#f2c28b; }
      .lutlab-spot-hud { position:absolute; bottom:10px; left:50%; transform:translateX(-50%);
        padding:3px 10px; border-radius:999px; font-family:var(--font-mono,monospace); font-size:11px;
        background:rgba(9,11,16,0.84); border:1px solid rgba(255,255,255,0.14); color:#eef0f4; pointer-events:none;
        display:inline-flex; align-items:center; gap:8px; white-space:nowrap; }
      .lutlab-spot-hud.clip { border-color:rgba(248,113,113,0.65); color:#fecaca; }
      .lutlab-crosshair { position:absolute; left:50%; top:50%; width:16px; height:16px; transform:translate(-50%,-50%);
        border:1px solid rgba(217,138,60,0.75); border-radius:2px; pointer-events:none; }
      .lutlab-stage-bar { display:flex; align-items:center; justify-content:space-between; gap:10px; flex-wrap:wrap; }
      .lutlab-cam-notice { padding:8px 11px; border-radius:8px; background:rgba(248,113,113,0.10);
        border:1px solid rgba(248,113,113,0.32); color:#fecaca; font-size:12px; }
      .lutlab-scope-panel { display:flex; flex-direction:column; gap:10px; padding:12px; border-radius:10px;
        background:var(--inset,#0b0d12); border:1px solid var(--border,rgba(255,255,255,0.08)); }
      .lutlab-scope-canvas { width:100%; height:220px; border-radius:7px; display:block; background:#090b10;
        border:1px solid rgba(255,255,255,0.06); }
      .lutlab-scope-head { display:flex; align-items:center; justify-content:space-between; gap:8px; }
      .lutlab-scope-title { font-size:12px; font-weight:600; color:var(--ink,#eef0f4); }
      .lutlab-el-legend { display:grid; grid-template-columns:repeat(10, 1fr); gap:2px; border-radius:4px; overflow:hidden; }
      .lutlab-el-swatch { height:12px; display:flex; align-items:center; justify-content:center; font-size:8px;
        font-family:var(--font-mono,monospace); color:#090a0d; font-weight:700; }
      .lutlab-controls-panel { display:grid; grid-template-columns:minmax(220px, 0.7fr) minmax(0, 1.3fr); gap:16px; align-items:start;
        padding-top:12px; border-top:1px solid var(--border,rgba(255,255,255,0.07)); }
      @media (max-width: 820px) { .lutlab-controls-panel { grid-template-columns:1fr; } }
      .lutlab-slider-grid { display:grid; grid-template-columns:repeat(2, minmax(0, 1fr)); gap:10px 14px; }
      .lutlab-slider-row { display:flex; flex-direction:column; gap:4px; }
      .lutlab-slider-head { display:flex; justify-content:space-between; align-items:center; font-size:12px; color:var(--ink-muted,#98a0b0); }
      .lutlab-slider-val { font-family:var(--font-mono,monospace); font-size:11.5px; color:var(--ink,#eef0f4); }
      .lutlab-range { width:100%; accent-color:var(--accent,#d98a3c); cursor:pointer; }
      .lutlab-export-bar { display:flex; flex-wrap:wrap; align-items:center; gap:10px; padding-top:12px;
        border-top:1px solid var(--border,rgba(255,255,255,0.07)); }
      .lutlab-status { font-size:12px; color:var(--ink-muted,#98a0b0); margin-left:auto; }
      .lutlab-size-group { display:inline-flex; gap:2px; padding:2px; border-radius:8px;
        background:var(--inset,#0b0d12); border:1px solid var(--border,rgba(255,255,255,0.08)); }
      .lutlab-size-btn { border:0; background:transparent; color:var(--ink-muted,#98a0b0); padding:4px 9px;
        border-radius:6px; font-size:12px; font-weight:500; cursor:pointer; }
      .lutlab-size-btn.active { background:var(--surface-elev,#1c212c); color:var(--ink,#eef0f4); }
      .lutlab-slot-select { width:98px; padding:5px 8px; border-radius:8px; background:var(--inset,#0b0d12);
        border:1px solid var(--border-strong,rgba(255,255,255,0.12)); color:var(--ink,#eef0f4); font-size:12px; }
      .lutlab-cam-select { max-width:210px; height:30px; padding:0 8px; border-radius:7px; background:var(--surface,#111318);
        border:1px solid var(--border-strong,rgba(255,255,255,0.12)); color:var(--ink,#eef0f4); font-size:11.5px; }
      .lutlab-forge-deck { border-radius:10px; background:linear-gradient(180deg, rgba(217,138,60,0.06), rgba(11,13,18,0.94));
        border:1px solid rgba(217,138,60,0.28); overflow:hidden; }
      .lutlab-forge-summary { display:flex; align-items:center; justify-content:space-between; gap:10px; flex-wrap:wrap;
        padding:11px 14px; cursor:pointer; list-style:none; user-select:none; }
      .lutlab-forge-summary::-webkit-details-marker { display:none; }
      .lutlab-forge-title { display:inline-flex; align-items:center; gap:8px; font-size:13px; font-weight:600; color:var(--ink,#eef0f4); }
      .lutlab-forge-pill { padding:2px 8px; border-radius:999px; font-family:var(--font-mono,monospace); font-size:10.5px;
        background:rgba(217,138,60,0.16); color:#f2c28b; border:1px solid rgba(217,138,60,0.38); }
      .lutlab-forge-body { padding:0 14px 14px; display:flex; flex-direction:column; gap:12px;
        border-top:1px solid rgba(255,255,255,0.06); }
      .lutlab-forge-grid { display:grid; grid-template-columns:repeat(3, minmax(0, 1fr)); gap:10px 14px; padding-top:12px; }
      @media (max-width: 820px) { .lutlab-forge-grid { grid-template-columns:repeat(2, minmax(0, 1fr)); } }
      @media (max-width: 540px) { .lutlab-forge-grid { grid-template-columns:1fr; } }
      .lutlab-forge-actions { display:flex; align-items:center; flex-wrap:wrap; gap:8px; padding-top:10px;
        border-top:1px solid rgba(255,255,255,0.06); }
      .lutlab-forge-name { flex:1 1 170px; max-width:230px; height:32px; padding:0 10px; border-radius:7px;
        border:1px solid var(--border-strong,rgba(255,255,255,0.12)); background:var(--inset,#0b0d12);
        color:var(--ink,#eef0f4); font-size:12px; }
      .lutlab-forge-meta { font-family:var(--font-mono,monospace); font-size:11px; color:var(--ink-subtle,#8a93a6); margin-left:auto; }
      .lutlab-clone-row { display:grid; grid-template-columns:repeat(3, minmax(0, 1fr)); gap:10px 14px; padding-top:12px; }
      @media (max-width: 720px) { .lutlab-clone-row { grid-template-columns:1fr; } }
      .lutlab-clone-swatches { display:flex; align-items:center; gap:6px; flex-wrap:wrap; }
      .lutlab-clone-chip { display:inline-flex; align-items:center; gap:5px; padding:3px 8px; border-radius:999px;
        background:var(--inset,#0b0d12); border:1px solid rgba(255,255,255,0.10); font-family:var(--font-mono,monospace); font-size:10.5px; color:#d8dde8; }
      .lutlab-clone-dot { width:10px; height:10px; border-radius:999px; border:1px solid rgba(255,255,255,0.22); }
      @media (prefers-reduced-motion: reduce) { .lutlab-wipe-handle { transition:none; } }
    `;
    document.head.appendChild(style);
  }

  function getSessionToken() {
    const meta = document.querySelector('meta[name="hub-session-token"]');
    return meta ? (meta.getAttribute("content") || "") : "";
  }


  /* ── REAL-TONE MELANIN (MST 1-10) EXPOSURE & LOOK SIMULATOR ENGINE ──── */

  const MELANIN_MST_SCALE = [
    { id: "mst1",  num: 1,  label: "MST 1",  name: "Light Ivory",     hex: "#f6ede4", rgb: [246, 237, 228], band: "MST 1–4", ire709: "64–74 IRE", slog3: "55–62%", keyGain: 1.00 },
    { id: "mst2",  num: 2,  label: "MST 2",  name: "Fair Porcelain",  hex: "#f3e7db", rgb: [243, 231, 219], band: "MST 1–4", ire709: "64–74 IRE", slog3: "55–62%", keyGain: 0.96 },
    { id: "mst3",  num: 3,  label: "MST 3",  name: "Warm Light",      hex: "#f7ead0", rgb: [247, 234, 208], band: "MST 1–4", ire709: "64–74 IRE", slog3: "55–62%", keyGain: 0.92 },
    { id: "mst4",  num: 4,  label: "MST 4",  name: "Light Beige",     hex: "#eadaba", rgb: [234, 218, 186], band: "MST 1–4", ire709: "64–74 IRE", slog3: "55–62%", keyGain: 0.88 },
    { id: "mst5",  num: 5,  label: "MST 5",  name: "Medium Warm",     hex: "#d7bd96", rgb: [215, 189, 150], band: "MST 5–7", ire709: "38–50 IRE", slog3: "40–48%", keyGain: 0.82 },
    { id: "mst6",  num: 6,  label: "MST 6",  name: "Medium Tan",      hex: "#a07e56", rgb: [160, 126,  86], band: "MST 5–7", ire709: "38–50 IRE", slog3: "40–48%", keyGain: 0.78 },
    { id: "mst7",  num: 7,  label: "MST 7",  name: "Warm Chestnut",   hex: "#825c43", rgb: [130,  92,  67], band: "MST 5–7", ire709: "38–50 IRE", slog3: "40–48%", keyGain: 0.76 },
    { id: "mst8",  num: 8,  label: "MST 8",  name: "Deep Umber",      hex: "#604134", rgb: [ 96,  65,  52], band: "MST 8–10", ire709: "22–38 IRE", slog3: "28–40%", keyGain: 0.80 },
    { id: "mst9",  num: 9,  label: "MST 9",  name: "Rich Mahogany",   hex: "#3a312a", rgb: [ 58,  49,  42], band: "MST 8–10", ire709: "22–38 IRE", slog3: "28–40%", keyGain: 0.92 },
    { id: "mst10", num: 10, label: "MST 10", name: "Deep Espresso",   hex: "#292420", rgb: [ 41,  36,  32], band: "MST 8–10", ire709: "22–38 IRE", slog3: "28–40%", keyGain: 1.05 },
  ];

  // Exact MLTN_BAND_RGB8 & thresholds matching tools/src/melanin_tone_core.h
  const MELANIN_FC_BANDS = [
    { id: "crush",   label: "Shadow Crush",  r709: "< 18",   slog3: "< 24%",  rgb: [0x5B, 0x0A, 0x91], hex: "#5b0a91" },
    { id: "floor",   label: "Floor Guard",   r709: "18–22",  slog3: "24–28%", rgb: [0x2D, 0x2A, 0xC8], hex: "#2d2ac8" },
    { id: "mst8_10", label: "MST 8–10 Key",  r709: "22–38",  slog3: "28–40%", rgb: [0xC8, 0x78, 0x28], hex: "#c87828" },
    { id: "mst5_7",  label: "MST 5–7 Key",   r709: "38–50",  slog3: "40–48%", rgb: [0xEA, 0xB8, 0x30], hex: "#eab830" },
    { id: "sheen",   label: "Specular Sheen",r709: "50–64",  slog3: "48–55%", rgb: [0xF2, 0xA2, 0xB8], hex: "#f2a2b8" },
    { id: "mst1_4",  label: "MST 1–4 Key",   r709: "64–74",  slog3: "55–62%", rgb: [0xFF, 0xD4, 0xA8], hex: "#ffd4a8" },
    { id: "context", label: "Context Luma",  r709: "74–94",  slog3: "62–90%", rgb: [0x80, 0x80, 0x80], hex: "#808080" },
    { id: "clip",    label: "Highlight Clip",r709: "> 94",   slog3: "> 90%",  rgb: [0xE8, 0x18, 0x28], hex: "#e81828" },
  ];

  // Exact grading specs matched to tools/sooc_recipe_studio.py & melanin_tone_core.h
  const MELANIN_LOOK_SPECS = {
    stock_neutral: { label: "Stock Neutral", note: "Unmodified reference signal (0 grade)" },
    mst_false_color: { label: "MST 1–10 False Color", note: "Inclusive exposure zone map (Rec.709 / S-Log3)" },
    melanin_luminous_500t: {
      label: "Melanin Luminous 500T",
      note: "Vision3 500T shadow richness · LED olive neutralizer · golden cheekbone roll-off",
      exposure_ev: 0.04, contrast: 0.10, shadow_lift: 0.0, highlight_rolloff: 0.34,
      warmth: 0.06, tint_gm: 0.03, saturation: 1.04, color_chrome_strength: 0.30,
      hi_tint: [0.014, 0.008, -0.012],
      cm: [[1.03, -0.01, -0.02], [-0.01, 0.99, 0.02], [-0.02, 0.02, 1.00]],
      anti_green_shadow: 0.85, specular_amber_sheen: 0.70, mixed_tone_balance: 0.20,
    },
    deep_umber_portra: {
      label: "Deep Umber Portra",
      note: "Warm sunlit MST 6–10 undertone separation · clean mid-shadow contrast · zero ash",
      exposure_ev: 0.10, contrast: 0.06, shadow_lift: 0.0, highlight_rolloff: 0.38,
      warmth: 0.09, tint_gm: 0.025, saturation: 1.03, color_chrome_strength: 0.25,
      hi_tint: [0.016, 0.010, -0.012],
      cm: [[1.04, -0.01, -0.03], [-0.01, 1.00, 0.01], [-0.02, 0.02, 1.00]],
      anti_green_shadow: 0.70, specular_amber_sheen: 0.50, mixed_tone_balance: 0.35,
    },
    mixed_tone_balanced: {
      label: "Mixed-Tone Balanced",
      note: "Dual-slope DR balance for MST 1–3 & MST 8–10 together · lifts deep skin without black wash",
      exposure_ev: 0.0, contrast: -0.04, shadow_lift: 0.0, highlight_rolloff: 0.52,
      warmth: 0.04, tint_gm: 0.02, saturation: 0.99, color_chrome_strength: 0.20,
      hi_tint: [0.008, 0.004, -0.006],
      cm: [[1.02, -0.01, -0.01], [-0.01, 0.995, 0.015], [-0.01, 0.01, 1.00]],
      anti_green_shadow: 0.65, specular_amber_sheen: 0.40, mixed_tone_balance: 0.90,
    },
    studio_velvet_no_ash: {
      label: "Studio Velvet No-Ash",
      note: "Sculptural studio depth for MST 7–10 · zero green/gray chalk · luminous golden sheen",
      exposure_ev: 0.02, contrast: 0.16, shadow_lift: 0.0, highlight_rolloff: 0.30,
      warmth: 0.04, tint_gm: 0.04, saturation: 1.05, color_chrome_strength: 0.55,
      hi_tint: [0.012, 0.006, -0.010],
      cm: [[1.03, -0.02, -0.01], [-0.01, 0.98, 0.03], [-0.01, 0.01, 1.00]],
      anti_green_shadow: 0.95, specular_amber_sheen: 0.60, mixed_tone_balance: 0.0,
    },
  };

  function melaninLinToSrgb(c) {
    const x = clamp01(c);
    return x <= 0.0031308 ? 12.92 * x : 1.055 * Math.pow(x, 1.0 / 2.4) - 0.055;
  }

  function melaninFilmicCurve(xIn, contrast, shadowLift, rolloff) {
    const x = clamp01(xIn);
    const pivot = 0.44;
    const slope = Math.max(0.45, 1.0 + contrast * 1.15);
    let y = x <= pivot
      ? pivot * Math.pow(x / pivot, slope)
      : 1.0 - (1.0 - pivot) * Math.pow((1.0 - x) / (1.0 - pivot), slope);
    if (rolloff > 0 && y > 0.65) {
      const ex = (y - 0.65) / 0.35;
      const k = 1.0 + rolloff * 1.8;
      const comp = (ex * k) / (1.0 + ex * (k - 1.0));
      y = 0.65 + 0.35 * (0.35 * ex + 0.65 * comp);
    }
    if (shadowLift > 0) y = shadowLift + y * (1.0 - shadowLift);
    return clamp01(y);
  }

  function classifyMstBandIdx(ire10, isSlog3) {
    if (isSlog3) {
      if (ire10 < 240) return 0;
      if (ire10 < 280) return 1;
      if (ire10 < 400) return 2;
      if (ire10 < 480) return 3;
      if (ire10 < 550) return 4;
      if (ire10 < 620) return 5;
      if (ire10 <= 900) return 6;
      return 7;
    }
    if (ire10 < 180) return 0;
    if (ire10 < 220) return 1;
    if (ire10 < 380) return 2;
    if (ire10 < 500) return 3;
    if (ire10 < 640) return 4;
    if (ire10 < 740) return 5;
    if (ire10 <= 940) return 6;
    return 7;
  }

  function evalMelaninLookRgb(rDisp, gDisp, bDisp, lookId, spaceMode) {
    const isSlog3 = spaceMode === "slog3";
    if (lookId === "stock_neutral") {
      return [clamp01(rDisp), clamp01(gDisp), clamp01(bDisp)];
    }
    if (lookId === "mst_false_color") {
      const y = 0.2126 * rDisp + 0.7152 * gDisp + 0.0722 * bDisp;
      const bandIdx = classifyMstBandIdx(Math.round(clamp01(y) * 1000), isSlog3);
      if (bandIdx === 6) {
        const gMono = clamp01(y * 0.82);
        return [gMono, gMono, gMono];
      }
      const c = MELANIN_FC_BANDS[bandIdx].rgb;
      return [c[0] / 255, c[1] / 255, c[2] / 255];
    }

    // If input is S-Log3 encoded, decode to display Rec.709 first via filmic OETF before applying Melanin grade
    let r = rDisp, g = gDisp, b = bDisp;
    if (isSlog3) {
      const rl = slog3ToLin(r);
      const gl = slog3ToLin(g);
      const bl = slog3ToLin(b);
      const tone = (v) => bt709Oetf(v / Math.pow(1.0 + Math.pow(Math.max(0, v), 1.45), 1.0 / 1.45));
      r = tone(rl * 1.15);
      g = tone(gl * 1.15);
      b = tone(bl * 1.15);
    }

    const gp = MELANIN_LOOK_SPECS[lookId];
    if (!gp || !gp.cm) return [clamp01(r), clamp01(g), clamp01(b)];

    const expGain = Math.pow(2.0, gp.exposure_ev);
    const wR = 1.0 + gp.warmth * 0.42 + gp.tint_gm * 0.16;
    const wG = 1.0 - gp.tint_gm * 0.24;
    const wB = 1.0 - gp.warmth * 0.46 + gp.tint_gm * 0.16;
    const lr = Math.max(0, srgbToLin(r) * expGain * wR);
    const lg = Math.max(0, srgbToLin(g) * expGain * wG);
    const lb = Math.max(0, srgbToLin(b) * expGain * wB);

    const m = gp.cm;
    const mr = Math.max(0, m[0][0] * lr + m[0][1] * lg + m[0][2] * lb);
    const mg = Math.max(0, m[1][0] * lr + m[1][1] * lg + m[1][2] * lb);
    const mb = Math.max(0, m[2][0] * lr + m[2][1] * lg + m[2][2] * lb);

    let pr = melaninLinToSrgb(Math.min(1.0, mr));
    let pg = melaninLinToSrgb(Math.min(1.0, mg));
    let pb = melaninLinToSrgb(Math.min(1.0, mb));

    let luma = 0.2126 * pr + 0.7152 * pg + 0.0722 * pb;
    const dr = pr - luma, dg = pg - luma, db = pb - luma;
    if (gp.color_chrome_strength > 0) {
      const sat = Math.sqrt(dr * dr + dg * dg + db * db);
      if (sat > 0.12) {
        const satEx = Math.min(1.0, (sat - 0.12) / 0.55);
        const midBell = Math.max(0.0, 1.0 - Math.pow((luma - 0.50) / 0.48, 2));
        luma = Math.max(0.0, luma - 0.16 * gp.color_chrome_strength * satEx * satEx * midBell);
      }
    }
    pr = clamp01(luma + dr * gp.saturation);
    pg = clamp01(luma + dg * gp.saturation);
    pb = clamp01(luma + db * gp.saturation);

    pr = melaninFilmicCurve(pr, gp.contrast, gp.shadow_lift, gp.highlight_rolloff);
    pg = melaninFilmicCurve(pg, gp.contrast, gp.shadow_lift, gp.highlight_rolloff);
    pb = melaninFilmicCurve(pb, gp.contrast, gp.shadow_lift, gp.highlight_rolloff);

    const lOut = 0.2126 * pr + 0.7152 * pg + 0.0722 * pb;
    const hiW = Math.pow(Math.max(0.0, (lOut - 0.45) / 0.55), 1.5);
    pr = clamp01(pr + hiW * gp.hi_tint[0]);
    pg = clamp01(pg + hiW * gp.hi_tint[1]);
    pb = clamp01(pb + hiW * gp.hi_tint[2]);

    let yCur = 0.2126 * pr + 0.7152 * pg + 0.0722 * pb;
    if (gp.mixed_tone_balance > 0 && yCur > 0 && yCur < 1) {
      const mbv = gp.mixed_tone_balance;
      let yNew = yCur + 0.22 * mbv * yCur * Math.pow(1.0 - yCur, 2);
      if (yCur > 0.54) {
        const hiU = (yCur - 0.54) / 0.46;
        yNew -= 0.14 * mbv * hiU * (1.0 - hiU);
      }
      yNew = clamp01(yNew);
      const sc = Math.max(0.70, Math.min(1.35, yNew / Math.max(yCur, 1e-4)));
      pr = clamp01(pr * sc);
      pg = clamp01(pg * sc);
      pb = clamp01(pb * sc);
      yCur = 0.2126 * pr + 0.7152 * pg + 0.0722 * pb;
    }

    if (gp.anti_green_shadow > 0 && yCur > 0.01 && yCur < 0.54) {
      const shEnv = yCur <= 0.35 ? 1.0 : clamp01((0.54 - yCur) / 0.19);
      const blkFade = clamp01((yCur - 0.01) / 0.03);
      const gRef = 0.54 * pr + 0.46 * pb;
      const gExc = pg - gRef;
      if (gExc > 0 && pr >= 0.85 * pb) {
        const wWarm = clamp01((pr - pb + 0.10) / 0.25);
        const dgAdj = gExc * gp.anti_green_shadow * shEnv * blkFade * wWarm * 0.62;
        pg = clamp01(pg - dgAdj);
        pr = clamp01(pr + 0.55 * dgAdj);
        pb = clamp01(pb - 0.10 * dgAdj);
      }
    }

    if (gp.specular_amber_sheen > 0 && yCur > 0.48 && yCur < 1.0 && pr > pb + 0.005 && pg >= pb) {
      const rb = pr - pb;
      const ratioRg = (pr - pg) / (rb + 0.01);
      if (ratioRg >= -0.05 && ratioRg <= 0.85) {
        const wHue = ratioRg < 0.25
          ? clamp01((ratioRg + 0.05) / 0.30)
          : ratioRg <= 0.60
          ? 1.0
          : clamp01((0.85 - ratioRg) / 0.25);
        const chroma = rb / (pr + 0.04);
        const wChr = clamp01((chroma - 0.05) / 0.20);
        const tHi = (yCur - 0.48) / 0.52;
        const bell = tHi * (1.0 - tHi);
        const warmK = 0.16 * gp.specular_amber_sheen * wHue * wChr * bell;
        pr = clamp01(pr + warmK * (1.0 - pr));
        pg = clamp01(pg + 0.40 * warmK * (1.0 - pg));
        pb = clamp01(pb - 0.60 * warmK);
      }
    }
    return [pr, pg, pb];
  }

  function renderMelaninPreviewCanvas(canvas, mstId, spaceMode, lookId) {
    const W = canvas.width;
    const H = canvas.height;
    const ctx = canvas.getContext("2d");
    const img = ctx.createImageData(W, H);
    const out = img.data;
    const isSlog3 = spaceMode === "slog3";
    const isMixed = mstId === "mixed";
    const selTone = MELANIN_MST_SCALE.find((t) => t.id === mstId) || MELANIN_MST_SCALE[7];

    const encodeLinearToSpace = (rl, gl, bl) => {
      if (isSlog3) {
        return [
          clamp01(linToSlog3(Math.max(0, rl))),
          clamp01(linToSlog3(Math.max(0, gl))),
          clamp01(linToSlog3(Math.max(0, bl))),
        ];
      }
      return [bt709Oetf(rl), bt709Oetf(gl), bt709Oetf(bl)];
    };

    const skinAlbedo = (tone) => [
      srgbToLin(tone.rgb[0] / 255),
      srgbToLin(tone.rgb[1] / 255),
      srgbToLin(tone.rgb[2] / 255),
    ];

    const portraits = isMixed
      ? [
          { cx: 108, cy: 112, rx: 56, ry: 68, tone: MELANIN_MST_SCALE[1] },
          { cx: 244, cy: 112, rx: 56, ry: 68, tone: MELANIN_MST_SCALE[8] },
        ]
      : [{ cx: 176, cy: 112, rx: 68, ry: 82, tone: selTone }];

    const stageW = 352;
    const keySamples = [];
    const shadowSamples = [];
    const sheenSamples = [];

    const lightDir = [-0.52, -0.44, 0.73];
    const fillDir = [0.68, 0.12, 0.72];
    const halfSpec = [-0.28, -0.26, 0.92];
    const hLen = Math.hypot(halfSpec[0], halfSpec[1], halfSpec[2]);
    halfSpec[0] /= hLen; halfSpec[1] /= hLen; halfSpec[2] /= hLen;

    for (let y = 0; y < H; y++) {
      const fy = y / H;
      for (let x = 0; x < W; x++) {
        let rl = 0.025, gl = 0.028, bl = 0.036;
        let isPortraitFace = false;

        if (x < stageW) {
          // Studio dark backdrop with soft key vignette
          const fx = x / stageW;
          const vig = Math.max(0.25, 1.0 - 0.55 * Math.hypot(fx - 0.42, fy - 0.44));
          const bg = 0.018 + 0.042 * vig;
          rl = bg * 0.95; gl = bg * 0.98; bl = bg * 1.08;

          // Subtle 18% neutral gray reference card at bottom-left of portrait stage
          if (x >= 12 && x < 54 && y >= H - 30 && y < H - 10) {
            rl = 0.18; gl = 0.18; bl = 0.18;
          }

          for (let pIdx = 0; pIdx < portraits.length; pIdx++) {
            const pt = portraits[pIdx];
            const alb = skinAlbedo(pt.tone);
            const ex = (x - pt.cx) / pt.rx;
            const ey = (y - pt.cy) / pt.ry;
            const r2 = ex * ex + ey * ey;

            // Neck & shoulders silhouette beneath head
            const shY = (y - (pt.cy + pt.ry * 0.78)) / (pt.ry * 0.85);
            const shX = (x - pt.cx) / (pt.rx * 1.48);
            const inShoulder = shY > 0 && (shX * shX + (shY - 0.55) * (shY - 0.55) * 0.65) <= 1.0;

            if (r2 <= 1.0) {
              const nz = Math.sqrt(Math.max(0.0, 1.0 - r2));
              const nx = ex;
              const ny = ey;
              const ndl = Math.max(0, nx * lightDir[0] + ny * lightDir[1] + nz * lightDir[2]);
              const ndf = Math.max(0, nx * fillDir[0] + ny * fillDir[1] + nz * fillDir[2]);
              const rim = Math.pow(1.0 - nz, 3.0) * Math.max(0, nx * 0.8 + 0.25);
              // Cheekbone & brow specular sheen (physical Fresnel reflection on melanin skin)
              const ndh = Math.max(0, nx * halfSpec[0] + ny * halfSpec[1] + nz * halfSpec[2]);
              const specPow = pt.tone.num >= 7 ? 20.0 : 28.0;
              const specAmp = pt.tone.num >= 7 ? 0.34 : 0.20;
              const spec = Math.pow(ndh, specPow) * specAmp;

              // Shared studio exposure: subtle LED green tint in deep shadows so anti-green LUTs show real cleanup
              const expMul = isMixed ? 0.86 : pt.tone.keyGain * 0.88;
              const diff = (0.09 + 0.92 * ndl + 0.18 * ndf) * expMul;
              const ledGreenCast = (1.0 - ndl) * 0.045;
              rl = alb[0] * diff + spec * 1.02 + rim * 0.14;
              gl = alb[1] * diff * (1.0 + ledGreenCast) + spec * 0.98 + rim * 0.13;
              bl = alb[2] * diff * 0.97 + spec * 0.92 + rim * 0.12;
              isPortraitFace = true;
            } else if (inShoulder) {
              const shDiff = 0.06 + 0.14 * Math.max(0, 0.5 - shX * 0.5);
              rl = shDiff * 0.88; gl = shDiff * 0.90; bl = shDiff * 0.98;
            }
          }
        } else {
          // Right column: Top 10-step tonal ramp for active MST + Bottom 10 MST 1-10 swatches
          const rx = x - stageW;
          const rw = W - stageW;
          if (rx < 6) {
            rl = 0.01; gl = 0.012; bl = 0.016;
          } else if (y >= 16 && y < 120) {
            // Continuous 10-step exposure ramp (-3.2 EV .. +1.6 EV) in selected skin tone
            const stepFrac = clamp01((rx - 10) / Math.max(1, rw - 20));
            const stepIdx = Math.min(9, Math.floor(stepFrac * 10));
            const ev = -3.0 + stepIdx * 0.52;
            const gain = Math.pow(2.0, ev) * (isMixed ? 0.85 : selTone.keyGain * 0.85);
            const alb = skinAlbedo(isMixed ? MELANIN_MST_SCALE[8] : selTone);
            const specAdd = stepIdx >= 8 ? (stepIdx - 7) * 0.16 : 0;
            rl = alb[0] * gain + specAdd;
            gl = alb[1] * gain * (stepIdx <= 2 ? 1.04 : 1.0) + specAdd * 0.96;
            bl = alb[2] * gain + specAdd * 0.90;
          } else if (y >= 138 && y < 224) {
            // All 10 Monk Skin Tone Scale (MST 1..10) live-processed swatch bars
            const swFrac = clamp01((rx - 10) / Math.max(1, rw - 20));
            const swIdx = Math.min(9, Math.floor(swFrac * 10));
            const tSpec = MELANIN_MST_SCALE[swIdx];
            const alb = skinAlbedo(tSpec);
            const g = 0.86;
            rl = alb[0] * g;
            gl = alb[1] * g;
            bl = alb[2] * g;
          } else {
            rl = 0.014; gl = 0.016; bl = 0.022;
          }
        }

        const enc = encodeLinearToSpace(rl, gl, bl);
        const graded = evalMelaninLookRgb(enc[0], enc[1], enc[2], lookId, spaceMode);

        if (isPortraitFace && ((x + y) & 3) === 0) {
          // Measure output luma on non-false-color modes, or input signal luma on False Color mode
          const refRgb = lookId === "mst_false_color" ? enc : graded;
          const ire = Math.round((0.2126 * refRgb[0] + 0.7152 * refRgb[1] + 0.0722 * refRgb[2]) * 100);
          keySamples.push(ire);
          if (ire < 26) shadowSamples.push(ire);
          if (ire > 46) sheenSamples.push(ire);
        }

        const off = (y * W + x) * 4;
        out[off]     = Math.max(0, Math.min(255, Math.round(graded[0] * 255)));
        out[off + 1] = Math.max(0, Math.min(255, Math.round(graded[1] * 255)));
        out[off + 2] = Math.max(0, Math.min(255, Math.round(graded[2] * 255)));
        out[off + 3] = 255;
      }
    }

    ctx.putImageData(img, 0, 0);

    // Crisp vector labels on canvas
    ctx.save();
    ctx.font = '600 10px ui-monospace, "SF Mono", Menlo, Consolas, monospace';
    ctx.fillStyle = "rgba(238,240,244,0.85)";
    ctx.fillText(
      isMixed ? "TWO-SHOT · MST 2 + MST 9" : `${selTone.label} · ${selTone.name.toUpperCase()}`,
      12,
      18
    );
    ctx.fillStyle = "rgba(154,162,178,0.85)";
    ctx.fillText("18% GRAY", 12, H - 34);
    ctx.fillText("EXPOSURE RAMP (-3.0 → +1.7 EV)", stageW + 10, 12);
    ctx.fillText("MST 1 → 10 LIVE SWATCHES", stageW + 10, 134);

    // Highlight active swatch(es) in the MST 1..10 live strip
    const swW = (W - stageW - 20) / 10;
    const activeNums = isMixed ? [2, 9] : [selTone.num];
    ctx.strokeStyle = "#eab072";
    ctx.lineWidth = 2;
    for (const num of activeNums) {
      const sx = stageW + 10 + (num - 1) * swW;
      ctx.strokeRect(sx + 1, 139, Math.max(4, swW - 2), 84);
    }
    ctx.restore();

    keySamples.sort((a, b) => a - b);
    const pctAt = (arr, frac) => (arr.length ? arr[Math.min(arr.length - 1, Math.floor(arr.length * frac))] : 0);
    return {
      p05: pctAt(keySamples, 0.05),
      p50: pctAt(keySamples, 0.50),
      p95: pctAt(keySamples, 0.95),
    };
  }

  async function initSpectralLutLab(hooks) {
    const h = hooks || {};
    const mount =
      h.mount ||
      document.getElementById("lut-lab-mount") ||
      document.getElementById("lut-lab-root");
    if (!mount) return null;

    injectStyles();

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
      forge: {
        title: "Custom Cinema Look",
        exposure_ev: 0.0,
        contrast: 1.0,
        saturation: 1.0,
        warmth: 0.0,
        tint: 0.0,
        lift_r: 0.0,
        lift_g: 0.0,
        lift_b: 0.0,
        gain_r: 1.0,
        gain_g: 1.0,
        gain_b: 1.0,
        filmic_rolloff: 0.0,
        print_density: 0.0,
      },
      exportSize: 33,
      targetSlot: 1,
      wipeFrac: 0.50,
      sourceMode: "sample", // "sample" | "procedural" | "custom" | "camera"
      scopeMode: "off",         // "off" | "waveform" | "parade" | "vectorscope" | "elzone"
      desqueeze: 1.0,           // 1.0 | 1.33 | 1.5 | 1.6 | 1.8 | 2.0
      ghostMode: "off",         // "off" | "onion" | "split" | "diff"
      refFrame: null,           // Uint8ClampedArray (FRAME_W * FRAME_H * 4) or null
      customLut: null,          // { size, title, lut } when user previews uploaded .cube
      customRawRgba: null,
      convertInputToSlog3: true,
      slog3Source: generateProceduralCinemaFrame(FRAME_W, FRAME_H),
      liveScratchSlog3: new Uint8ClampedArray(FRAME_W * FRAME_H * 4),
      gradedBuffer: new Uint8ClampedArray(FRAME_W * FRAME_H * 4),
      lut17: null,
      rafPending: false,
      liveRafId: null,
      mediaStream: null,
      selectedDeviceId: "",
      fpsEma: 60.0,
      lastFrameTs: 0,
      dirtyLut: true,
    };

    const elSwatchesHtml = [
      ["#3b1d8a", "-5"], ["#1d4ed8", "-4"], ["#06b6d4", "-2"], ["#10b981", "-1"],
      ["#808080", "0"],  ["#a3e635", "+1"], ["#facc15", "+2"], ["#f97316", "+3"],
      ["#ef4444", "+4"], ["#f8fafc", "CL"],
    ]
      .map(([bg, lbl]) => `<span class="lutlab-el-swatch" style="background:${bg}">${lbl}</span>`)
      .join("");

    mount.innerHTML = `
      <div class="surface-card padded-card lutlab-shell">
        <div class="lutlab-top-strip">
          <p class="card-sub" id="lab-recipe-tagline">Drop a still or .cube onto the monitor, or connect USB-C / HDMI.</p>
          <div class="lutlab-top-meta">
            <span class="lutlab-status" id="lab-status">Ready · 0 NAND writes</span>
            <span class="mono-quiet" id="lab-space-badge">S-Log3 → Rec.709 · ${ENGINE_VERSION}</span>
          </div>
        </div>

        <div id="lab-cam-error" class="lutlab-cam-notice hidden" role="alert"></div>

        <!-- Full-Width Monitor Stage + Optional Side Scope (Starts Off) -->
        <div class="lutlab-monitor-row scope-off" id="lab-monitor-row">
          <div class="lutlab-stage-wrap">
            <div class="lutlab-canvas-stage">
              <div class="lutlab-canvas-box" id="lab-canvas-box" aria-label="Director's Monitor preview canvas. Drop a photo or drag the split wipe handle.">
                <canvas id="lab-preview-canvas" class="lutlab-canvas" width="${FRAME_W}" height="${FRAME_H}"></canvas>
                <div class="lutlab-crosshair" aria-hidden="true"></div>
                <div id="lab-wipe-line" class="lutlab-wipe-line" style="left:50%"></div>
                <div id="lab-wipe-handle" class="lutlab-wipe-handle" style="left:50%" role="slider" tabindex="0"
                     aria-label="Before and after split wipe" aria-valuemin="0" aria-valuemax="100" aria-valuenow="50">↔</div>
                <span class="lutlab-pill lutlab-pill-left" id="lab-before-pill">S-Log3 Input</span>
                <span class="lutlab-pill lutlab-pill-right" id="lab-after-pill">Open Filmic Rolloff</span>
                <span class="lutlab-spot-hud" id="lab-spot-hud">SPOT 41 IRE · 0.0 EV</span>
              </div>
            </div>
          </div>

          <!-- Side-by-Side Live Browser Cinema Scope Panel (Opens when Scope != Off) -->
          <div class="lutlab-scope-panel hidden" id="lab-scope-panel">
            <div class="lutlab-scope-head">
              <span class="lutlab-scope-title" id="lab-scope-title">RGB Parade</span>
              <span class="mono-quiet" id="lab-scope-readout">R·G·B Live</span>
            </div>
            <canvas id="lab-scope-canvas" class="lutlab-scope-canvas" width="276" height="220" aria-label="Real-Time Browser Cinema Scope"></canvas>
            <div id="lab-el-legend" class="lutlab-el-legend hidden" aria-label="EL Zone stop scale">${elSwatchesHtml}</div>
            <div style="display:flex;justify-content:space-between;font-size:11px;color:var(--ink-subtle,#788194);">
              <span id="lab-scope-foot-left">100% / 90% / 50% / 18% IRE</span>
              <span id="lab-scope-foot-right" class="mono-quiet">60fps Canvas</span>
            </div>
          </div>
        </div>

        <!-- ONE Minimal Primary Control Bar: Source · Scope · Look · Compact Drawer Toggles -->
        <div class="monitor-bar" role="toolbar" aria-label="Director's Monitor primary controls">
          <div class="monitor-bar-group">
            <div class="lutlab-seg" role="group" aria-label="Video source">
              <button type="button" class="lutlab-seg-btn active" data-src="sample">Demo</button>
              <button type="button" class="lutlab-seg-btn" data-src="procedural">Chart</button>
              <button type="button" class="lutlab-seg-btn" data-src="custom">Still</button>
              <button type="button" class="lutlab-seg-btn" data-src="camera" id="lab-live-cam-btn">Connect camera</button>
            </div>
            <select id="lab-cam-select" class="lutlab-cam-select hidden" aria-label="Select USB-C UVC or HDMI capture device"></select>
            <button type="button" id="lab-cam-stop-btn" class="btn-ghost btn-sm danger hidden">Stop Live</button>
          </div>

          <div class="monitor-bar-group">
            <label class="monitor-inline-field" for="lab-scope-select">
              <span class="lutlab-tool-lbl">Scope</span>
              <select id="lab-scope-select" class="monitor-select" aria-label="Real-time cinema scope">
                <option value="off" selected>Off</option>
                <option value="waveform">Luma Waveform</option>
                <option value="parade">RGB Parade</option>
                <option value="vectorscope">Vectorscope</option>
                <option value="elzone">EL Zone</option>
              </select>
            </label>

            <label class="monitor-inline-field" for="lab-recipe">
              <span class="lutlab-tool-lbl">Look</span>
              <select id="lab-recipe" class="monitor-select monitor-look-select" aria-label="Spectral look preset"></select>
            </label>
          </div>

          <div class="monitor-bar-group" aria-label="Monitor tool drawers">
            <button type="button" class="monitor-drawer-btn" data-drawer-toggle="lab-overlays-drawer" aria-expanded="false" aria-controls="lab-overlays-drawer">Framing</button>
            <button type="button" class="monitor-drawer-btn" data-drawer-toggle="lab-forge-deck" aria-expanded="false" aria-controls="lab-forge-deck">Look Forge</button>
            <button type="button" class="monitor-drawer-btn" data-drawer-toggle="lab-still-cloner-deck" aria-expanded="false" aria-controls="lab-still-cloner-deck">Match still</button>
            <button type="button" class="monitor-drawer-btn" data-drawer-toggle="lab-melanin-drawer" aria-expanded="false" aria-controls="lab-melanin-drawer">Skin tones</button>
            <button type="button" class="monitor-drawer-btn" data-drawer-toggle="drawer-sooc-recipes" aria-expanded="false" aria-controls="drawer-sooc-recipes">Film recipes</button>
          </div>
        </div>

        <!-- Drawer 1 (Collapsed): Overlays, Anamorphic De-Squeeze, Continuity Ghost & Input -->
        <details class="monitor-drawer" id="lab-overlays-drawer">
          <summary class="monitor-drawer-summary">
            <span class="monitor-drawer-title">
              <span>Framing and input</span>
              <span class="monitor-drawer-sub">De-squeeze, reference frames and custom LUTs</span>
            </span>
            <span class="monitor-drawer-right">
              <span class="mono-quiet" id="lab-perf-badge">17³ Tetrahedral · 1.0× · 50% wipe</span>
              <span class="monitor-drawer-chev" aria-hidden="true">›</span>
            </span>
          </summary>
          <div class="monitor-drawer-body">
            <div class="lutlab-toolbar">
              <div class="lutlab-tool-group">
                <span class="lutlab-tool-lbl">De-Squeeze</span>
                <div class="lutlab-seg" role="radiogroup" aria-label="Anamorphic de-squeeze ratio">
                  <button type="button" class="lutlab-seg-btn active" data-dsq="1">1.0×</button>
                  <button type="button" class="lutlab-seg-btn" data-dsq="1.33">1.33×</button>
                  <button type="button" class="lutlab-seg-btn" data-dsq="1.5">1.5×</button>
                  <button type="button" class="lutlab-seg-btn" data-dsq="1.6">1.6×</button>
                  <button type="button" class="lutlab-seg-btn" data-dsq="1.8">1.8×</button>
                  <button type="button" class="lutlab-seg-btn" data-dsq="2">2.0×</button>
                </div>
              </div>

              <div class="lutlab-tool-group">
                <span class="lutlab-tool-lbl">Scope</span>
                <div class="lutlab-seg" role="radiogroup" aria-label="Scope quick selector">
                  <button type="button" class="lutlab-seg-btn active" data-scope="off">Off</button>
                  <button type="button" class="lutlab-seg-btn" data-scope="waveform">Waveform</button>
                  <button type="button" class="lutlab-seg-btn" data-scope="parade">Parade</button>
                  <button type="button" class="lutlab-seg-btn" data-scope="vectorscope">Vector</button>
                  <button type="button" class="lutlab-seg-btn" data-scope="elzone">EL Zone</button>
                </div>
              </div>
            </div>

            <div class="lutlab-toolbar">
              <div class="lutlab-tool-group">
                <span class="lutlab-tool-lbl">Continuity Ghost</span>
                <button type="button" id="lab-ghost-grab" class="btn-secondary btn-sm">Grab Ref Frame</button>
                <button type="button" id="lab-ghost-clear" class="btn-ghost btn-sm hidden">Clear Ref</button>
                <div class="lutlab-seg" role="radiogroup" aria-label="Continuity ghost overlay mode">
                  <button type="button" class="lutlab-seg-btn active" data-ghost="off">Off</button>
                  <button type="button" class="lutlab-seg-btn" data-ghost="onion">Onion 40%</button>
                  <button type="button" class="lutlab-seg-btn" data-ghost="split">Split Wipe</button>
                  <button type="button" class="lutlab-seg-btn" data-ghost="diff">Edge Diff</button>
                </div>
              </div>

              <div class="lutlab-tool-group">
                <input type="file" id="lab-img-input" accept="image/png,image/jpeg,image/webp" hidden />
                <input type="file" id="lab-cube-input" accept=".cube,.CUBE" hidden />
                <button type="button" id="lab-load-img-btn" class="btn-secondary btn-sm">Upload Still</button>
                <button type="button" id="lab-load-cube-btn" class="btn-ghost btn-sm">Preview Custom .cube</button>
                <button type="button" id="lab-clear-cube-btn" class="btn-ghost btn-sm hidden">Back to Spectral</button>
                <label class="mini-check" id="lab-srgb-wrap" style="display:none;font-size:12px;">
                  <input type="checkbox" id="lab-srgb-conv" checked />
                  <span>Convert sRGB → S-Log3</span>
                </label>
              </div>
            </div>
          </div>
        </details>

        <!-- Drawer 2 (Collapsed): Cinema Look Forge, Wratten B&W Gallery & Camera Push -->
        <details class="monitor-drawer lutlab-forge-deck" id="lab-forge-deck">
          <summary class="lutlab-forge-summary">
            <span class="lutlab-forge-title">
              <span>Cinema Look Forge</span>
              <span class="lutlab-forge-pill">${ENGINE_VERSION} · 33³ → 48,128 B IPSX</span>
            </span>
            <span class="monitor-drawer-right">
              <span class="mono-quiet" id="lab-forge-summary-state">Grade, preview and export a look</span>
              <span class="monitor-drawer-chev" aria-hidden="true">›</span>
            </span>
          </summary>
          <div class="lutlab-forge-body">
            <div class="lutlab-forge-grid" id="lab-forge-sliders"></div>
            <div class="lutlab-forge-actions">
              <input type="text" id="lab-forge-title" class="lutlab-forge-name" maxlength="32"
                     value="Custom Cinema Look" placeholder="Custom Look name" aria-label="Custom Look Forge title" />
              <button type="button" id="lab-forge-reset-btn" class="btn-ghost btn-sm">Reset</button>
              <button type="button" id="lab-forge-download-btn" class="btn-secondary btn-sm">Download 33³ .cube</button>
              <button type="button" id="lab-forge-push-btn" class="btn-primary btn-sm">Push Custom Look to Camera Slot</button>
              <span class="lutlab-forge-meta" id="lab-forge-meta">0 NAND · IPSX 20³ Ready</span>
            </div>

            <div class="lutlab-wratten-section">
              <span class="lutlab-tool-lbl">Wratten B&amp;W &amp; Exposure Gallery</span>
              <div class="lutlab-wratten-gallery" id="lab-wratten-gallery" role="group" aria-label="Wratten B&W and exposure presets">
                <button type="button" class="lutlab-wratten-chip" data-wratten="mono_25a_red">25A Red B&amp;W</button>
                <button type="button" class="lutlab-wratten-chip" data-wratten="mono_21_orange">21 Orange B&amp;W</button>
                <button type="button" class="lutlab-wratten-chip" data-wratten="mono_8_yellow">8 K2 Yellow B&amp;W</button>
                <button type="button" class="lutlab-wratten-chip" data-wratten="mono_11_green">11 Green B&amp;W</button>
                <button type="button" class="lutlab-wratten-chip" data-wratten="zone_system_ix">Zone System I–X</button>
                <button type="button" class="lutlab-wratten-chip" data-wratten="raw_headroom">14-Bit RAW Headroom</button>
              </div>
            </div>

            <details class="monitor-subdrawer" id="lab-spectral-fine-drawer">
              <summary class="monitor-subdrawer-summary">
                <span>Spectral Fine-Tune Sliders (10 Controls)</span>
                <span class="monitor-drawer-chev" aria-hidden="true">›</span>
              </summary>
              <div class="monitor-subdrawer-body">
                <div class="lutlab-slider-grid" id="lab-sliders"></div>
                <div style="display:flex;justify-content:flex-end;">
                  <button type="button" id="lab-reset-btn" class="btn-ghost btn-sm">Reset Spectral Controls</button>
                </div>
              </div>
            </details>

            <div class="lutlab-export-bar">
              <div class="lutlab-size-group" role="radiogroup" aria-label="Export LUT grid size">
                <button type="button" class="lutlab-size-btn" data-size="17">17³</button>
                <button type="button" class="lutlab-size-btn active" data-size="33">33³</button>
                <button type="button" class="lutlab-size-btn" data-size="65">65³</button>
              </div>
              <button type="button" id="lab-download-btn" class="btn-secondary btn-sm">Download .cube (33³)</button>

              <select id="lab-slot-select" class="lutlab-slot-select" aria-label="Camera RAM MLUT Slot"></select>
              <button type="button" id="lab-push-hw-btn" class="btn-primary btn-sm">Push to Camera HW Slot 1–16</button>
              <button type="button" id="lab-gen-load-btn" class="btn-ghost btn-sm">Load into Pusher</button>
            </div>
          </div>
        </details>

        <!-- Drawer 3 (Collapsed): Reference Movie-Still -> 48 KB IPSX LUT Cloner -->
        <details class="monitor-drawer lutlab-forge-deck" id="lab-still-cloner-deck">
          <summary class="lutlab-forge-summary">
            <span class="lutlab-forge-title">
              <span>Create a LUT from a still</span>
              <span class="lutlab-forge-pill">OKLab · 123° Skin Protect</span>
            </span>
            <span class="monitor-drawer-right">
              <span class="mono-quiet" id="lab-clone-summary">Match colors from a reference frame</span>
              <span class="monitor-drawer-chev" aria-hidden="true">›</span>
            </span>
          </summary>
          <div class="lutlab-forge-body">
            <div class="lutlab-clone-row">
              <label class="lutlab-slider-row">
                <span class="lutlab-slider-head"><span>Input Space</span><span class="lutlab-slider-val">Sony MLUT</span></span>
                <select id="lab-clone-space" class="text-input">
                  <option value="slog3_sgamut3cine" selected>S-Log3 / S-Gamut3.Cine (Live IPSX)</option>
                  <option value="rec709">Rec.709 / sRGB</option>
                </select>
              </label>
              <label class="lutlab-slider-row">
                <span class="lutlab-slider-head"><span>Grade Strength</span><span class="lutlab-slider-val" id="lab-clone-str-v">80%</span></span>
                <input type="range" class="lutlab-range" id="lab-clone-str" min="0.1" max="1.0" step="0.05" value="0.80" />
              </label>
              <label class="lutlab-slider-row">
                <span class="lutlab-slider-head"><span>123° Skin Protect</span><span class="lutlab-slider-val" id="lab-clone-skin-v">90%</span></span>
                <input type="range" class="lutlab-range" id="lab-clone-skin" min="0.0" max="1.0" step="0.05" value="0.90" />
              </label>
            </div>
            <div id="lab-clone-palette" class="lutlab-clone-swatches hidden" aria-label="Extracted movie-still OKLab palette"></div>
            <div class="lutlab-forge-actions">
              <input type="file" id="lab-clone-file" accept="image/png,image/jpeg,image/webp,image/bmp,.ppm" hidden />
              <input type="text" id="lab-clone-title" class="lutlab-forge-name" maxlength="32"
                     value="Still_Clone_33" placeholder="Cloned LUT name" aria-label="Cloned LUT title" />
              <button type="button" id="lab-clone-pick-btn" class="btn-secondary btn-sm">Pick Movie Still…</button>
              <button type="button" id="lab-clone-run-btn" class="btn-primary btn-sm" disabled>Clone → 33³ + 48 KB IPSX</button>
              <button type="button" id="lab-clone-dl-cube" class="btn-ghost btn-sm hidden">Download .cube</button>
              <button type="button" id="lab-clone-dl-ipsx" class="btn-ghost btn-sm hidden">Download .ipsx</button>
              <span class="lutlab-forge-meta" id="lab-clone-meta">Local only · 0 cloud uploads</span>
            </div>
          </div>
        </details>

        <!-- Drawer 4 (Collapsed): Real-Tone Melanin (MST 1-10) Exposure & Look Preview -->
        <details class="monitor-drawer lutlab-melanin-drawer" id="lab-melanin-drawer">
          <summary class="monitor-drawer-summary">
            <span class="monitor-drawer-title">
              <span title="Real-Tone Melanin (MST 1–10) Exposure &amp; Look Preview">Skin tone preview</span>
              <span class="monitor-drawer-sub">Monk Skin Tone Scale, false color and looks</span>
            </span>
            <span class="monitor-drawer-right">
              <span class="mono-quiet tabular" id="lab-melanin-summary-badge">MST 8 · 22–38 IRE</span>
              <span class="monitor-drawer-chev" aria-hidden="true">›</span>
            </span>
          </summary>
          <div class="monitor-drawer-body">
            <div class="melanin-controls-top">
              <div class="melanin-mst-strip" id="lab-melanin-mst-strip" role="radiogroup" aria-label="Monk Skin Tone Scale MST 1 to 10 and Mixed-Tone Two-Shot"></div>
            </div>

            <div class="melanin-controls-bar">
              <div class="lutlab-tool-group">
                <span class="lutlab-tool-lbl">Signal</span>
                <div class="lutlab-seg" role="radiogroup" aria-label="Melanin preview color space">
                  <button type="button" class="lutlab-seg-btn active" data-melanin-space="rec709">Rec.709</button>
                  <button type="button" class="lutlab-seg-btn" data-melanin-space="slog3">S-Log3</button>
                </div>
              </div>

              <div class="lutlab-tool-group">
                <span class="lutlab-tool-lbl">Look</span>
                <div class="lutlab-seg melanin-look-seg" role="radiogroup" aria-label="Melanin look preset">
                  <button type="button" class="lutlab-seg-btn" data-melanin-look="stock_neutral">Stock Neutral</button>
                  <button type="button" class="lutlab-seg-btn" data-melanin-look="mst_false_color">MST 1–10 False Color</button>
                  <button type="button" class="lutlab-seg-btn active" data-melanin-look="melanin_luminous_500t">Melanin Luminous 500T</button>
                  <button type="button" class="lutlab-seg-btn" data-melanin-look="deep_umber_portra">Deep Umber Portra</button>
                  <button type="button" class="lutlab-seg-btn" data-melanin-look="mixed_tone_balanced">Mixed-Tone Balanced</button>
                  <button type="button" class="lutlab-seg-btn" data-melanin-look="studio_velvet_no_ash">Studio Velvet No-Ash</button>
                </div>
              </div>
            </div>

            <div class="melanin-stage-grid">
              <div class="melanin-canvas-wrap">
                <canvas id="lab-melanin-canvas" class="melanin-canvas" width="560" height="240" aria-label="Procedural Monk Skin Tone portrait and exposure ramp simulator"></canvas>
                <div class="melanin-canvas-foot">
                  <span id="lab-melanin-look-note" class="melanin-look-note">Vision3 500T shadow richness · LED olive neutralizer · golden cheekbone roll-off</span>
                  <span id="lab-melanin-space-pill" class="mono-quiet tabular">Rec.709 · 0 External Assets</span>
                </div>
              </div>

              <div class="melanin-metrics-col" aria-live="polite">
                <div class="melanin-kpi">
                  <span class="melanin-kpi-lbl">Target Key Band</span>
                  <span class="melanin-kpi-val tabular" id="lab-melanin-kpi-target">22–38 IRE</span>
                  <span class="melanin-kpi-sub" id="lab-melanin-kpi-tone">MST 8 · Deep Umber</span>
                </div>
                <div class="melanin-kpi">
                  <span class="melanin-kpi-lbl">Shadow-Crush Floor</span>
                  <span class="melanin-kpi-val tabular" id="lab-melanin-kpi-floor">&lt; 18 IRE</span>
                  <span class="melanin-kpi-sub tabular" id="lab-melanin-kpi-guard">Floor Guard: 18–22 IRE</span>
                </div>
                <div class="melanin-kpi">
                  <span class="melanin-kpi-lbl">Specular Sheen Zone</span>
                  <span class="melanin-kpi-val tabular" id="lab-melanin-kpi-sheen">50–64 IRE</span>
                  <span class="melanin-kpi-sub tabular" id="lab-melanin-kpi-clip">Clip Alarm: &gt; 94 IRE</span>
                </div>
                <div class="melanin-kpi">
                  <span class="melanin-kpi-lbl">Simulated Spot Readout</span>
                  <span class="melanin-kpi-val tabular" id="lab-melanin-kpi-spot">p05 18 · p50 32 · p95 56</span>
                  <span class="melanin-kpi-sub">Live canvas portrait telemetry</span>
                </div>
              </div>
            </div>

            <div class="melanin-fc-legend" id="lab-melanin-fc-legend" aria-label="MST 1-10 False Color exposure bands"></div>
          </div>
        </details>
      </div>
    `;

    // Offscreen elements for zero-allocation WebRTC live video frame sampling
    const liveVideo = document.createElement("video");
    liveVideo.playsInline = true;
    liveVideo.muted = true;
    liveVideo.autoplay = true;
    const videoOffCanvas = document.createElement("canvas");
    videoOffCanvas.width = FRAME_W;
    videoOffCanvas.height = FRAME_H;
    const videoOffCtx = videoOffCanvas.getContext("2d", { willReadFrequently: true });

    // Populate 11 recipes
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
        state.customLut = null;
        clearCubeBtn.classList.add("hidden");
        state.dirtyLut = true;
        scheduleRender();
      });
      sliderEls[s.key] = { inp, valEl, spec: s };
      sliderWrap.appendChild(row);
    }

    // Build Wave 31 Cinema Look Forge interactive sliders
    const forgeSliderSpecs = [
      { key: "exposure_ev",    label: "Exposure EV",         min: -2.0, max: 2.0,   step: 0.05, def: 0.0, fmt: (v) => `${v >= 0 ? "+" : ""}${v.toFixed(2)} EV` },
      { key: "contrast",       label: "Contrast",            min:  0.6, max: 1.6,   step: 0.02, def: 1.0, fmt: (v) => `${v.toFixed(2)}×` },
      { key: "saturation",     label: "Saturation",          min:  0.0, max: 1.8,   step: 0.02, def: 1.0, fmt: (v) => `${Math.round(v * 100)}%` },
      { key: "warmth",         label: "Warmth",              min: -50,  max: 50,    step: 1,    def: 0,   fmt: (v) => `${v >= 0 ? "+" : ""}${Math.round(v)}` },
      { key: "tint",           label: "Tint",                min: -50,  max: 50,    step: 1,    def: 0,   fmt: (v) => `${v >= 0 ? "+" : ""}${Math.round(v)}` },
      { key: "filmic_rolloff", label: "Filmic Roll-Off",     min:  0,   max: 100,   step: 1,    def: 0,   fmt: (v) => `${Math.round(v)}%` },
      { key: "print_density",  label: "2383 Print Density",  min:  0,   max: 100,   step: 1,    def: 0,   fmt: (v) => `${Math.round(v)}%` },
    ];
    const forgeWrap = mount.querySelector("#lab-forge-sliders");
    const forgeTitleInp = mount.querySelector("#lab-forge-title");
    const forgeMetaEl = mount.querySelector("#lab-forge-meta");
    const forgeSummaryEl = mount.querySelector("#lab-forge-summary-state");
    const forgeSliderEls = {};

    function isForgeActive() {
      return (
        Math.abs(state.forge.exposure_ev) > 1e-6 ||
        Math.abs(state.forge.contrast - 1.0) > 1e-6 ||
        Math.abs(state.forge.saturation - 1.0) > 1e-6 ||
        Math.abs(state.forge.warmth) > 1e-6 ||
        Math.abs(state.forge.tint) > 1e-6 ||
        Math.abs(state.forge.filmic_rolloff) > 1e-6 ||
        Math.abs(state.forge.print_density) > 1e-6
      );
    }

    function updateForgeSummary() {
      if (!forgeSummaryEl) return;
      if (isForgeActive()) {
        forgeSummaryEl.textContent = `Active Grade · EV ${state.forge.exposure_ev >= 0 ? "+" : ""}${state.forge.exposure_ev.toFixed(1)} · Con ${state.forge.contrast.toFixed(2)} · 2383 ${Math.round(state.forge.print_density)}%`;
      } else {
        forgeSummaryEl.textContent = "Real-Time Grading Deck · Live Scopes";
      }
    }

    for (const s of forgeSliderSpecs) {
      const row = document.createElement("label");
      row.className = "lutlab-slider-row";
      row.innerHTML = `
        <span class="lutlab-slider-head">
          <span>${s.label}</span>
          <span class="lutlab-slider-val" id="lab-fv-${s.key}">${s.fmt(s.def)}</span>
        </span>
        <input type="range" class="lutlab-range" id="lab-fin-${s.key}"
               min="${s.min}" max="${s.max}" step="${s.step}" value="${s.def}" />
      `;
      const inp = row.querySelector("input");
      const valEl = row.querySelector(".lutlab-slider-val");
      inp.addEventListener("input", () => {
        const v = Number(inp.value);
        state.forge[s.key] = v;
        valEl.textContent = s.fmt(v);
        state.customLut = null;
        clearCubeBtn.classList.add("hidden");
        state.dirtyLut = true;
        updateForgeSummary();
        updateRecipeHeader();
        scheduleRender();
      });
      forgeSliderEls[s.key] = { inp, valEl, spec: s };
      forgeWrap.appendChild(row);
    }
    forgeTitleInp.addEventListener("input", () => {
      state.forge.title = forgeTitleInp.value.trim() || "Custom Cinema Look";
    });

    const previewCanvas = mount.querySelector("#lab-preview-canvas");
    const previewCtx = previewCanvas.getContext("2d");
    const reusableOutImg = previewCtx.createImageData(FRAME_W, FRAME_H);
    const scopeCanvas = mount.querySelector("#lab-scope-canvas");
    const scopeCtx = scopeCanvas.getContext("2d");
    const reusableScopeImg = scopeCtx.createImageData(scopeCanvas.width, scopeCanvas.height);

    const monitorRow = mount.querySelector("#lab-monitor-row");
    const scopePanel = mount.querySelector("#lab-scope-panel");
    const scopeTitle = mount.querySelector("#lab-scope-title");
    const scopeReadout = mount.querySelector("#lab-scope-readout");
    const scopeFootLeft = mount.querySelector("#lab-scope-foot-left");
    const scopeFootRight = mount.querySelector("#lab-scope-foot-right");
    const elLegend = mount.querySelector("#lab-el-legend");
    const canvasBox = mount.querySelector("#lab-canvas-box");
    const wipeLine = mount.querySelector("#lab-wipe-line");
    const wipeHandle = mount.querySelector("#lab-wipe-handle");
    const beforePill = mount.querySelector("#lab-before-pill");
    const afterPill = mount.querySelector("#lab-after-pill");
    const spotHud = mount.querySelector("#lab-spot-hud");
    const taglineEl = mount.querySelector("#lab-recipe-tagline");
    const perfBadge = mount.querySelector("#lab-perf-badge");
    const statusEl = mount.querySelector("#lab-status");
    const camErrEl = mount.querySelector("#lab-cam-error");
    const camSelect = mount.querySelector("#lab-cam-select");
    const camStopBtn = mount.querySelector("#lab-cam-stop-btn");
    const liveCamBtn = mount.querySelector("#lab-live-cam-btn");
    const clearCubeBtn = mount.querySelector("#lab-clear-cube-btn");
    const ghostClearBtn = mount.querySelector("#lab-ghost-clear");
    const srgbWrap = mount.querySelector("#lab-srgb-wrap");
    const srgbConvCb = mount.querySelector("#lab-srgb-conv");
    const tmpRgb = new Float32Array(3);

    function showCamError(msg) {
      if (!msg) {
        camErrEl.classList.add("hidden");
        camErrEl.textContent = "";
      } else {
        camErrEl.textContent = msg;
        camErrEl.classList.remove("hidden");
      }
    }

    function updateSourceButtons() {
      for (const b of mount.querySelectorAll("[data-src]")) {
        const isCur = b.dataset.src === state.sourceMode;
        b.classList.toggle("active", isCur);
        b.setAttribute("aria-pressed", String(isCur));
        if (b.dataset.src === "camera") {
          b.classList.toggle("live-on", Boolean(state.mediaStream));
        }
      }
      srgbWrap.style.display = ["sample", "procedural"].includes(state.sourceMode) ? "none" : "inline-flex";
      camStopBtn.classList.toggle("hidden", !state.mediaStream);
      camSelect.classList.toggle("hidden", !state.mediaStream || camSelect.options.length === 0);
    }

    function updateDesqueezeLayout() {
      const baseAspect = 16 / 9;
      const effAspect = baseAspect * state.desqueeze;
      canvasBox.style.aspectRatio = effAspect.toFixed(4);
    }

    function updateRecipeHeader() {
      if (state.customLut) {
        afterPill.textContent = `Custom .cube: ${state.customLut.title}`;
        taglineEl.textContent = `Previewing custom ${state.customLut.size}³ .cube table live in Director's Monitor`;
        return;
      }
      const rSpec = RECIPES[state.params.recipe];
      if (rSpec) {
        afterPill.textContent = rSpec.label;
        taglineEl.textContent = rSpec.tagline;
      }
    }

    function stopLiveCamera() {
      if (state.liveRafId !== null) {
        cancelAnimationFrame(state.liveRafId);
        state.liveRafId = null;
      }
      if (state.mediaStream) {
        try {
          for (const track of state.mediaStream.getTracks()) {
            track.stop();
          }
        } catch {
          /* ignore track stop errors */
        }
        state.mediaStream = null;
      }
      liveVideo.srcObject = null;
      if (state.sourceMode === "camera") {
        state.sourceMode = "procedural";
        state.slog3Source = generateProceduralCinemaFrame(FRAME_W, FRAME_H);
      }
      updateSourceButtons();
    }

    async function refreshCameraDevices() {
      if (!navigator.mediaDevices || typeof navigator.mediaDevices.enumerateDevices !== "function") return;
      try {
        const devs = await navigator.mediaDevices.enumerateDevices();
        const vids = devs.filter((d) => d.kind === "videoinput");
        camSelect.innerHTML = "";
        vids.forEach((d, idx) => {
          const opt = document.createElement("option");
          opt.value = d.deviceId;
          opt.textContent = d.label || `Capture Device ${idx + 1}`;
          camSelect.appendChild(opt);
        });
        if (state.selectedDeviceId) camSelect.value = state.selectedDeviceId;
        camSelect.classList.toggle("hidden", !state.mediaStream || vids.length === 0);
      } catch {
        /* ignore enumerateDevices failures */
      }
    }

    async function startLiveCamera(deviceId) {
      showCamError("");
      if (!navigator.mediaDevices || typeof navigator.mediaDevices.getUserMedia !== "function") {
        showCamError(
          "Live USB-C UVC / HDMI camera capture requires browser WebRTC getUserMedia support (unavailable in this context)."
        );
        updateSourceButtons();
        return false;
      }
      // Cleanly release any previous stream first
      if (state.mediaStream) {
        for (const t of state.mediaStream.getTracks()) t.stop();
        state.mediaStream = null;
      }
      if (state.liveRafId !== null) {
        cancelAnimationFrame(state.liveRafId);
        state.liveRafId = null;
      }

      const videoConstraints = {
        width: { ideal: 1280 },
        height: { ideal: 720 },
        frameRate: { ideal: 60 },
      };
      if (deviceId) {
        videoConstraints.deviceId = { exact: deviceId };
      }

      try {
        statusEl.textContent = "Opening USB-C UVC / HDMI capture feed…";
        const stream = await navigator.mediaDevices.getUserMedia({ video: videoConstraints, audio: false });
        state.mediaStream = stream;
        state.sourceMode = "camera";
        const activeTrack = stream.getVideoTracks()[0];
        if (activeTrack && activeTrack.getSettings) {
          state.selectedDeviceId = activeTrack.getSettings().deviceId || deviceId || "";
        }
        liveVideo.srcObject = stream;
        await liveVideo.play().catch(() => {});
        await refreshCameraDevices();
        updateSourceButtons();
        statusEl.textContent = "Live UVC / HDMI camera feed active (60fps Director's Monitor).";
        state.lastFrameTs = performance.now();
        runLiveCameraLoop();
        return true;
      } catch (err) {
        const name = err?.name || "";
        let friendly = "Could not open camera feed.";
        if (name === "NotAllowedError" || name === "PermissionDeniedError") {
          friendly = "Camera permission was denied. Allow camera access in your browser to stream Sony UVC / HDMI capture.";
        } else if (name === "NotFoundError" || name === "DevicesNotFoundError") {
          friendly = "No USB-C UVC or HDMI capture camera detected. Connect a7C II in USB Streaming mode or an HDMI capture dongle.";
        } else if (name === "NotReadableError") {
          friendly = "Camera device is already in use by another application. Close other video apps and try again.";
        }
        showCamError(friendly);
        statusEl.textContent = "Camera unavailable — staying on Test Chart.";
        stopLiveCamera();
        scheduleRender();
        return false;
      }
    }

    function sampleLiveVideoFrame() {
      if (!state.mediaStream || liveVideo.readyState < 2 || !videoOffCtx) return false;
      videoOffCtx.drawImage(liveVideo, 0, 0, FRAME_W, FRAME_H);
      const raw = videoOffCtx.getImageData(0, 0, FRAME_W, FRAME_H).data;
      if (state.convertInputToSlog3) {
        convertSrgbBufferToSlog3(raw, state.liveScratchSlog3);
        state.slog3Source = state.liveScratchSlog3;
      } else {
        state.liveScratchSlog3.set(raw);
        state.slog3Source = state.liveScratchSlog3;
      }
      return true;
    }

    function runLiveCameraLoop() {
      if (!state.mediaStream || state.sourceMode !== "camera") {
        state.liveRafId = null;
        return;
      }
      const now = performance.now();
      if (state.lastFrameTs > 0) {
        const instFps = 1000 / Math.max(1, now - state.lastFrameTs);
        state.fpsEma = state.fpsEma * 0.85 + instFps * 0.15;
      }
      state.lastFrameTs = now;
      if (sampleLiveVideoFrame()) {
        renderFrame();
      }
      state.liveRafId = requestAnimationFrame(runLiveCameraLoop);
    }

    function renderActiveScope(srcSlog3, graded) {
      const mode = state.scopeMode;
      const isOff = mode === "off";
      monitorRow.classList.toggle("scope-off", isOff);
      scopePanel.classList.toggle("hidden", isOff);
      elLegend.classList.toggle("hidden", mode !== "elzone");
      if (isOff) return;

      if (mode === "waveform") {
        scopeTitle.textContent = "Luma Waveform";
        const res = renderLumaWaveform(scopeCanvas, graded, FRAME_W, FRAME_H, reusableScopeImg);
        scopeReadout.textContent = `Clip >95: ${res.clipPct.toFixed(1)}%`;
        scopeFootLeft.textContent = "Rec.709 Y · 0–100% IRE";
      } else if (mode === "parade") {
        scopeTitle.textContent = "RGB Parade";
        renderRgbParade(scopeCanvas, graded, FRAME_W, FRAME_H, reusableScopeImg);
        scopeReadout.textContent = "R · G · B Live";
        scopeFootLeft.textContent = "100% / 90% / 50% / 18% IRE";
      } else if (mode === "vectorscope") {
        scopeTitle.textContent = "Vectorscope";
        renderVectorscope(scopeCanvas, graded, FRAME_W, FRAME_H, reusableScopeImg);
        scopeReadout.textContent = "BT.709 Cb/Cr · I-Line";
        scopeFootLeft.textContent = "75% / 100% Chroma Targets";
      } else if (mode === "elzone") {
        scopeTitle.textContent = "EL Zone False Color";
        renderElZoneFalseColor(scopeCanvas, srcSlog3, FRAME_W, FRAME_H, reusableScopeImg);
        scopeReadout.textContent = "S-Log3 Stops (18% = 0 EV)";
        scopeFootLeft.textContent = "-5 EV Violet → +5 EV Clip";
      }
      scopeFootRight.textContent = state.mediaStream
        ? `LIVE ${Math.min(60, Math.round(state.fpsEma))} fps`
        : "60fps Canvas";
    }

    function renderFrame() {
      state.rafPending = false;
      const t0 = performance.now();

      let activeLut;
      let activeLutSize;
      if (state.customLut) {
        activeLut = state.customLut.lut;
        activeLutSize = state.customLut.size;
      } else {
        if (state.dirtyLut || !state.lut17) {
          state.lut17 = buildLut3D(state.params, 17, state.forge);
          state.dirtyLut = false;
        }
        activeLut = state.lut17;
        activeLutSize = 17;
      }

      const src = state.slog3Source;
      const graded = state.gradedBuffer;
      const disp = reusableOutImg.data;
      const inv255 = 1.0 / 255.0;
      const ghost = state.refFrame ? state.ghostMode : "off";
      const ref = state.refFrame;
      const showWipe = ghost === "off" || ghost === "split";
      const splitX = Math.round(state.wipeFrac * FRAME_W);

      for (let y = 0; y < FRAME_H; y++) {
        const rowBase = y * FRAME_W;
        for (let x = 0; x < FRAME_W; x++) {
          const i = (rowBase + x) * 4;
          tetrahedralLookup(activeLut, activeLutSize, src[i] * inv255, src[i + 1] * inv255, src[i + 2] * inv255, tmpRgb, 0);
          const gr = tmpRgb[0] <= 0 ? 0 : (tmpRgb[0] >= 1 ? 255 : (tmpRgb[0] * 255.0 + 0.5) | 0);
          const gg = tmpRgb[1] <= 0 ? 0 : (tmpRgb[1] >= 1 ? 255 : (tmpRgb[1] * 255.0 + 0.5) | 0);
          const gb = tmpRgb[2] <= 0 ? 0 : (tmpRgb[2] >= 1 ? 255 : (tmpRgb[2] * 255.0 + 0.5) | 0);
          graded[i] = gr; graded[i + 1] = gg; graded[i + 2] = gb; graded[i + 3] = 255;

          if (ghost === "onion") {
            // 40% locked Ref + 60% Live Graded
            disp[i]     = (ref[i] * 102 + gr * 154) >> 8;
            disp[i + 1] = (ref[i + 1] * 102 + gg * 154) >> 8;
            disp[i + 2] = (ref[i + 2] * 102 + gb * 154) >> 8;
            disp[i + 3] = 255;
          } else if (ghost === "split") {
            if (x < splitX) {
              disp[i] = ref[i]; disp[i + 1] = ref[i + 1]; disp[i + 2] = ref[i + 2]; disp[i + 3] = 255;
            } else {
              disp[i] = gr; disp[i + 1] = gg; disp[i + 2] = gb; disp[i + 3] = 255;
            }
          } else if (ghost === "diff") {
            // Edge-Diff alignment heatmap: pure black when aligned, amber/cyan glow on shift
            const dr = gr > ref[i] ? gr - ref[i] : ref[i] - gr;
            const dg = gg > ref[i + 1] ? gg - ref[i + 1] : ref[i + 1] - gg;
            const db = gb > ref[i + 2] ? gb - ref[i + 2] : ref[i + 2] - gb;
            const delta = Math.min(255, ((dr + dg + db) * 4) / 3);
            if (delta < 8) {
              disp[i] = 0; disp[i + 1] = 0; disp[i + 2] = 0; disp[i + 3] = 255;
            } else {
              disp[i]     = Math.min(255, (delta * 1.15) | 0);
              disp[i + 1] = Math.min(255, (delta * 0.72) | 0);
              disp[i + 2] = Math.min(255, (255 - delta * 0.45) * (delta / 255) | 0);
              disp[i + 3] = 255;
            }
          } else {
            // Classic Before (S-Log3 Input) / After (Graded) split-wipe
            if (x < splitX) {
              disp[i] = src[i]; disp[i + 1] = src[i + 1]; disp[i + 2] = src[i + 2]; disp[i + 3] = 255;
            } else {
              disp[i] = gr; disp[i + 1] = gg; disp[i + 2] = gb; disp[i + 3] = 255;
            }
          }
        }
      }

      previewCtx.putImageData(reusableOutImg, 0, 0);
      renderActiveScope(src, graded);

      // Update Center Spot IRE / S-Log3 Stop Meter pill
      const spot = computeCenterSpotIre(src, graded, FRAME_W, FRAME_H);
      const stopSign = spot.stops >= 0 ? "+" : "";
      spotHud.textContent = `SPOT ${spot.ire} IRE · ${stopSign}${spot.stops.toFixed(1)} EV${spot.clip ? " · CLIP!" : ""}`;
      spotHud.classList.toggle("clip", spot.clip);

      // Update wipe overlays & labels
      wipeLine.classList.toggle("hidden", !showWipe);
      wipeHandle.classList.toggle("hidden", !showWipe);
      beforePill.textContent =
        ghost === "split"
          ? "Ref Frame (Locked)"
          : ghost === "onion"
          ? "Onion 40% + Live"
          : ghost === "diff"
          ? "Edge Diff (Black = Aligned)"
          : "S-Log3 Input";

      const pct = Math.round(state.wipeFrac * 100);
      wipeLine.style.left = `${pct}%`;
      wipeHandle.style.left = `${pct}%`;
      wipeHandle.setAttribute("aria-valuenow", String(pct));
      const dt = performance.now() - t0;
      const dsqTxt = `${state.desqueeze.toFixed(state.desqueeze === 1 ? 1 : 2).replace(/0$/, "")}×`;
      const fpsTxt = state.mediaStream ? ` · LIVE ${Math.min(60, Math.round(state.fpsEma))} fps` : "";
      perfBadge.textContent = `${activeLutSize}³ Tetrahedral · ${dt.toFixed(1)} ms · ${dsqTxt}${fpsTxt}`;
    }

    function scheduleRender() {
      if (!state.rafPending) {
        state.rafPending = true;
        requestAnimationFrame(renderFrame);
      }
    }

    // Video Source Switcher
    for (const btn of mount.querySelectorAll("[data-src]")) {
      btn.addEventListener("click", () => {
        const nextSrc = btn.dataset.src;
        showCamError("");
        if (nextSrc === "camera") {
          void startLiveCamera(state.selectedDeviceId || undefined);
          return;
        }
        stopLiveCamera();
        if (nextSrc === "sample") {
          state.sourceMode = "sample";
          state.slog3Source = demoFrame || generateProceduralCinemaFrame(FRAME_W, FRAME_H);
          statusEl.textContent = demoFrame ? "Sample still" : "Loading sample…";
          updateSourceButtons();
          scheduleRender();
        } else if (nextSrc === "procedural") {
          state.sourceMode = "procedural";
          state.slog3Source = generateProceduralCinemaFrame(FRAME_W, FRAME_H);
          statusEl.textContent = "S-Log3 test chart";
          updateSourceButtons();
          scheduleRender();
        } else if (nextSrc === "custom") {
          if (state.customRawRgba) {
            state.sourceMode = "custom";
            refreshCustomSource();
            updateSourceButtons();
          } else {
            imgInput.click();
          }
        }
      });
    }

    camStopBtn.addEventListener("click", () => {
      stopLiveCamera();
      statusEl.textContent = "Live camera stopped (tracks released).";
      scheduleRender();
    });

    camSelect.addEventListener("change", () => {
      state.selectedDeviceId = camSelect.value;
      if (state.mediaStream) {
        void startLiveCamera(state.selectedDeviceId);
      }
    });

    // Cinema Scope Switcher (synced between primary bar select & Overlays drawer pills)
    const scopeSel = mount.querySelector("#lab-scope-select");
    function setScopeMode(mode) {
      state.scopeMode = mode || "off";
      if (scopeSel && scopeSel.value !== state.scopeMode) {
        scopeSel.value = state.scopeMode;
      }
      for (const b of mount.querySelectorAll("[data-scope]")) {
        b.classList.toggle("active", b.dataset.scope === state.scopeMode);
      }
      scheduleRender();
    }
    if (scopeSel) {
      scopeSel.addEventListener("change", () => setScopeMode(scopeSel.value));
    }
    for (const btn of mount.querySelectorAll("[data-scope]")) {
      btn.addEventListener("click", () => setScopeMode(btn.dataset.scope));
    }

    // Compact Primary Bar Drawer Toggle Buttons (synced with <details> elements)
    const drawerButtons = Array.from(mount.querySelectorAll("[data-drawer-toggle]"));
    function syncDrawerButton(drawerId) {
      const el = document.getElementById(drawerId);
      const isOpen = Boolean(el && el.open);
      for (const b of drawerButtons) {
        if (b.dataset.drawerToggle === drawerId) {
          b.classList.toggle("active", isOpen);
          b.setAttribute("aria-expanded", String(isOpen));
        }
      }
    }
    for (const btn of drawerButtons) {
      const targetId = btn.dataset.drawerToggle;
      const drawerEl = document.getElementById(targetId);
      if (drawerEl && !drawerEl.dataset.monitorToggleWired) {
        drawerEl.dataset.monitorToggleWired = "1";
        drawerEl.addEventListener("toggle", () => syncDrawerButton(targetId));
      }
      btn.addEventListener("click", () => {
        const el = document.getElementById(targetId);
        if (!el) return;
        el.open = !el.open;
        syncDrawerButton(targetId);
        if (el.open && typeof el.scrollIntoView === "function") {
          el.scrollIntoView({ behavior: "smooth", block: "nearest" });
        }
      });
      syncDrawerButton(targetId);
    }

    // Wratten B&W & Exposure Gallery quick chips
    function syncWrattenChips() {
      for (const chip of mount.querySelectorAll("[data-wratten]")) {
        chip.classList.toggle("active", !state.customLut && chip.dataset.wratten === state.params.recipe);
      }
    }
    for (const chip of mount.querySelectorAll("[data-wratten]")) {
      chip.addEventListener("click", () => {
        const id = chip.dataset.wratten;
        if (!RECIPES[id]) return;
        state.params.recipe = id;
        recipeSel.value = id;
        state.customLut = null;
        clearCubeBtn.classList.add("hidden");
        state.dirtyLut = true;
        syncWrattenChips();
        updateRecipeHeader();
        scheduleRender();
      });
    }

    // Anamorphic De-Squeeze Switcher
    for (const btn of mount.querySelectorAll("[data-dsq]")) {
      btn.addEventListener("click", () => {
        state.desqueeze = Number(btn.dataset.dsq) || 1.0;
        for (const b of mount.querySelectorAll("[data-dsq]")) {
          b.classList.toggle("active", b === btn);
        }
        updateDesqueezeLayout();
        scheduleRender();
      });
    }

    // Continuity Ghost Reference Grab & Mode Switcher
    function setGhostMode(mode) {
      if (mode !== "off" && !state.refFrame) {
        // Auto-grab current graded frame if user clicks a ghost mode before pressing Grab Ref
        state.refFrame = new Uint8ClampedArray(state.gradedBuffer);
        ghostClearBtn.classList.remove("hidden");
        statusEl.textContent = "Reference frame locked automatically for Continuity Ghost.";
      }
      state.ghostMode = mode;
      for (const b of mount.querySelectorAll("[data-ghost]")) {
        b.classList.toggle("active", b.dataset.ghost === mode);
      }
      scheduleRender();
    }

    mount.querySelector("#lab-ghost-grab").addEventListener("click", () => {
      state.refFrame = new Uint8ClampedArray(state.gradedBuffer);
      ghostClearBtn.classList.remove("hidden");
      if (state.ghostMode === "off") {
        setGhostMode("onion");
      } else {
        scheduleRender();
      }
      statusEl.textContent = "Reference frame grabbed for Continuity Ghost (Onion / Wipe / Edge Diff).";
    });

    ghostClearBtn.addEventListener("click", () => {
      state.refFrame = null;
      state.ghostMode = "off";
      ghostClearBtn.classList.add("hidden");
      for (const b of mount.querySelectorAll("[data-ghost]")) {
        b.classList.toggle("active", b.dataset.ghost === "off");
      }
      statusEl.textContent = "Reference frame cleared.";
      scheduleRender();
    });

    for (const btn of mount.querySelectorAll("[data-ghost]")) {
      btn.addEventListener("click", () => setGhostMode(btn.dataset.ghost));
    }

    // Recipe selector change
    recipeSel.addEventListener("change", () => {
      state.params.recipe = recipeSel.value;
      state.customLut = null;
      clearCubeBtn.classList.add("hidden");
      state.dirtyLut = true;
      syncWrattenChips();
      updateRecipeHeader();
      scheduleRender();
    });

    // Split-wipe pointer drag + keyboard support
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

    // Drag-and-drop & file-picker user still + custom .cube preview loader
    const imgInput = mount.querySelector("#lab-img-input");
    const cubeInput = mount.querySelector("#lab-cube-input");

    function refreshCustomSource() {
      if (!state.customRawRgba) return;
      state.slog3Source = state.convertInputToSlog3
        ? convertSrgbBufferToSlog3(state.customRawRgba)
        : new Uint8ClampedArray(state.customRawRgba);
      scheduleRender();
    }

    function readFrame(img) {
      const off = document.createElement("canvas");
      off.width = FRAME_W;
      off.height = FRAME_H;
      const octx = off.getContext("2d");
      const scale = Math.max(FRAME_W / img.width, FRAME_H / img.height);
      const dw = img.width * scale;
      const dh = img.height * scale;
      octx.fillStyle = "#090b10";
      octx.fillRect(0, 0, FRAME_W, FRAME_H);
      octx.drawImage(img, (FRAME_W - dw) * 0.5, (FRAME_H - dh) * 0.5, dw, dh);
      return octx.getImageData(0, 0, FRAME_W, FRAME_H).data;
    }

    // The sample goes through the same LUT, split wipe and scopes as imported stills.
    let demoFrame = null;
    const sample = new Image();
    sample.onload = () => {
      demoFrame = convertSrgbBufferToSlog3(readFrame(sample));
      if (state.sourceMode !== "sample") return;
      state.slog3Source = demoFrame;
      statusEl.textContent = "Sample still";
      scheduleRender();
    };
    sample.onerror = () => {
      if (state.sourceMode === "sample") mount.querySelector('[data-src="procedural"]').click();
      mount.querySelector('[data-src="sample"]').disabled = true;
    };
    sample.src = "/valley.webp";

    function loadImageFile(file) {
      if (!file || !file.type.startsWith("image/")) return;
      stopLiveCamera();
      const url = URL.createObjectURL(file);
      const img = new Image();
      img.onload = () => {
        state.customRawRgba = readFrame(img);
        state.sourceMode = "custom";
        updateSourceButtons();
        refreshCustomSource();
        statusEl.textContent = `Loaded still frame: ${file.name}`;
        URL.revokeObjectURL(url);
      };
      img.onerror = () => {
        statusEl.textContent = "Could not decode image file.";
        URL.revokeObjectURL(url);
      };
      img.src = url;
    }

    function loadCustomCubeText(text, filename) {
      const parsed = parseCubeToFloatLut(text);
      if (!parsed) {
        statusEl.textContent = "Invalid .cube file (expected 17³ or 33³ Adobe 3D LUT).";
        return false;
      }
      state.customLut = parsed;
      clearCubeBtn.classList.remove("hidden");
      updateRecipeHeader();
      scheduleRender();
      if (typeof h.onCubeGenerated === "function") {
        h.onCubeGenerated(text, filename || `${parsed.title}.cube`);
      }
      statusEl.textContent = `Previewing custom ${parsed.size}³ .cube: ${parsed.title}`;
      return true;
    }

    mount.querySelector("#lab-load-img-btn").addEventListener("click", () => imgInput.click());
    imgInput.addEventListener("change", () => {
      if (imgInput.files && imgInput.files[0]) loadImageFile(imgInput.files[0]);
    });
    mount.querySelector("#lab-load-cube-btn").addEventListener("click", () => cubeInput.click());
    cubeInput.addEventListener("change", async () => {
      const f = cubeInput.files?.[0];
      if (!f) return;
      loadCustomCubeText(await f.text(), f.name);
    });
    clearCubeBtn.addEventListener("click", () => {
      state.customLut = null;
      clearCubeBtn.classList.add("hidden");
      state.dirtyLut = true;
      updateRecipeHeader();
      scheduleRender();
    });

    canvasBox.addEventListener("dragover", (e) => {
      e.preventDefault();
      canvasBox.classList.add("drag-over");
    });
    canvasBox.addEventListener("dragleave", () => canvasBox.classList.remove("drag-over"));
    canvasBox.addEventListener("drop", async (e) => {
      e.preventDefault();
      canvasBox.classList.remove("drag-over");
      const file = e.dataTransfer?.files?.[0];
      if (!file) return;
      if (file.name.toLowerCase().endsWith(".cube")) {
        loadCustomCubeText(await file.text(), file.name);
      } else {
        loadImageFile(file);
      }
    });
    srgbConvCb.addEventListener("change", () => {
      state.convertInputToSlog3 = Boolean(srgbConvCb.checked);
      if (state.sourceMode === "custom") refreshCustomSource();
    });

    // Cleanly release WebRTC camera tracks when switching tabs or unloading page
    window.addEventListener("hub:viewchange", (ev) => {
      if (ev.detail?.viewId !== "luts" && state.mediaStream) {
        stopLiveCamera();
      }
    });
    window.addEventListener("pagehide", stopLiveCamera);
    window.addEventListener("beforeunload", stopLiveCamera);

    // Reset sliders
    mount.querySelector("#lab-reset-btn").addEventListener("click", () => {
      state.customLut = null;
      clearCubeBtn.classList.add("hidden");
      for (const s of sliderSpecs) {
        state.params[s.key] = s.def;
        const { inp, valEl } = sliderEls[s.key];
        inp.value = String(s.def);
        valEl.textContent = (s.signed && s.def >= 0 ? "+" : "") + s.def.toFixed(2);
      }
      state.dirtyLut = true;
      updateRecipeHeader();
      scheduleRender();
    });

    function buildForgePayload() {
      return {
        base_recipe: state.params.recipe,
        title: (forgeTitleInp?.value || state.forge.title || "Custom Cinema Look").trim().slice(0, 32),
        size: 33,
        exposure_ev: Number((state.params.exposure_ev + state.forge.exposure_ev).toFixed(3)),
        contrast: state.forge.contrast,
        saturation: state.forge.saturation,
        warmth: state.forge.warmth,
        tint: state.forge.tint,
        lift_r: state.forge.lift_r,
        lift_g: state.forge.lift_g,
        lift_b: state.forge.lift_b,
        gain_r: state.forge.gain_r,
        gain_g: state.forge.gain_g,
        gain_b: state.forge.gain_b,
        filmic_rolloff: state.forge.filmic_rolloff,
        print_density: state.forge.print_density,
      };
    }

    mount.querySelector("#lab-forge-reset-btn").addEventListener("click", () => {
      state.customLut = null;
      clearCubeBtn.classList.add("hidden");
      for (const s of forgeSliderSpecs) {
        state.forge[s.key] = s.def;
        const { inp, valEl } = forgeSliderEls[s.key];
        inp.value = String(s.def);
        valEl.textContent = s.fmt(s.def);
      }
      state.dirtyLut = true;
      updateForgeSummary();
      updateRecipeHeader();
      scheduleRender();
      forgeMetaEl.textContent = "Look Forge reset · IPSX 20³ Ready";
    });

    function authPostHeaders() {
      const headers = { "Content-Type": "application/json" };
      const tok = h.token || h.sessionToken || getSessionToken();
      if (tok) headers["X-Hub-Token"] = tok;
      return headers;
    }

    async function parseJsonSafe(res) {
      try {
        return await res.json();
      } catch {
        return { error: `HTTP ${res.status}` };
      }
    }

    function triggerDownloadBlob(blob, filename) {
      const url = URL.createObjectURL(blob);
      const a = document.createElement("a");
      a.href = url;
      a.download = filename;
      document.body.appendChild(a);
      a.click();
      a.remove();
      setTimeout(() => URL.revokeObjectURL(url), 1000);
    }

    mount.querySelector("#lab-forge-download-btn").addEventListener("click", async () => {
      forgeMetaEl.textContent = "Compiling 33³ .cube + IPSX check…";
      statusEl.textContent = "Compiling Cinema Look Forge 33³ .cube…";
      try {
        const res = await fetch("/api/luts/forge-compile", {
          method: "POST",
          headers: authPostHeaders(),
          body: JSON.stringify(buildForgePayload()),
        });
        const data = await parseJsonSafe(res);
        if (!res.ok || !data.valid) throw new Error(data.error || "Look Forge compile failed");
        const blob = new Blob([data.cube_text], { type: "text/plain;charset=utf-8" });
        triggerDownloadBlob(blob, data.filename);
        if (typeof h.onCubeGenerated === "function") {
          h.onCubeGenerated(data.cube_text, data.filename, data.inspection);
        }
        const shortSha = String(data.sha256 || "").slice(0, 12);
        forgeMetaEl.textContent = `33³ Ready · ${data.ipsx_bytes.toLocaleString()} B IPSX · sha256:${shortSha}`;
        statusEl.textContent = `Downloaded ${data.filename} (${data.ipsx_bytes.toLocaleString()} B IPSX verified)`;
      } catch (err) {
        forgeMetaEl.textContent = String(err.message || err);
        statusEl.textContent = String(err.message || err);
        if (typeof h.onError === "function") h.onError(String(err.message || err));
      }
    });

    mount.querySelector("#lab-forge-push-btn").addEventListener("click", async () => {
      const slot = state.targetSlot;
      forgeMetaEl.textContent = `Compiling 33³ → Slot ${String(slot).padStart(2, "0")} (48,128 B IPSX)…`;
      statusEl.textContent = `Pushing Custom Look Forge grade to Camera Slot ${String(slot).padStart(2, "0")}…`;
      try {
        const payload = {
          ...buildForgePayload(),
          slot,
          name: (forgeTitleInp?.value || state.forge.title || "Custom Cinema Look").trim().slice(0, 32),
          go: true,
          disp_lut: true,
          usb_send: Boolean(h.liveUsb),
        };
        const res = await fetch("/api/luts/forge-push", {
          method: "POST",
          headers: authPostHeaders(),
          body: JSON.stringify(payload),
        });
        const data = await parseJsonSafe(res);
        if (!res.ok) throw new Error(data.error || `Look Forge push failed (HTTP ${res.status})`);
        if (typeof h.onJobStarted === "function") h.onJobStarted(data);
        const shortSha = String(data.forge_sha256 || "").slice(0, 12);
        forgeMetaEl.textContent = `Slot ${String(slot).padStart(2, "0")} Queued · 48,128 B IPSX · ${shortSha}`;
        statusEl.textContent = `Look Forge pushed to Slot ${String(slot).padStart(2, "0")} (0 NAND writes)`;
      } catch (err) {
        forgeMetaEl.textContent = String(err.message || err);
        statusEl.textContent = String(err.message || err);
        if (typeof h.onError === "function") h.onError(String(err.message || err));
      }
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
        headers: authPostHeaders(),
        body: JSON.stringify(payload),
      });
      const data = await parseJsonSafe(r);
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
        triggerDownloadBlob(blob, data.filename);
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
        const headers = authPostHeaders();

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
        const pushData = await parseJsonSafe(pushRes);
        if (!pushRes.ok) throw new Error(pushData.error || `Push failed (HTTP ${pushRes.status})`);
        if (typeof h.onJobStarted === "function") h.onJobStarted(pushData);
        statusEl.textContent = `Pushed Slot ${String(slot).padStart(2, "0")} '${dispName}' (${hwSize}³ → 20³ IPSX)`;
      } catch (err) {
        statusEl.textContent = String(err.message || err);
        if (typeof h.onError === "function") h.onError(String(err.message || err));
      }
    });

    // ── Wave 32 Reference Movie-Still -> 48 KB IPSX LUT Cloner Wiring ────
    const cloneFileIn = mount.querySelector("#lab-clone-file");
    const clonePickBtn = mount.querySelector("#lab-clone-pick-btn");
    const cloneRunBtn = mount.querySelector("#lab-clone-run-btn");
    const cloneDlCubeBtn = mount.querySelector("#lab-clone-dl-cube");
    const cloneDlIpsxBtn = mount.querySelector("#lab-clone-dl-ipsx");
    const cloneMetaEl = mount.querySelector("#lab-clone-meta");
    const cloneSummaryEl = mount.querySelector("#lab-clone-summary");
    const clonePalEl = mount.querySelector("#lab-clone-palette");
    const cloneStrInp = mount.querySelector("#lab-clone-str");
    const cloneSkinInp = mount.querySelector("#lab-clone-skin");
    const cloneState = { imageB64: null, fileName: "", lastResult: null };

    cloneStrInp.addEventListener("input", () => {
      mount.querySelector("#lab-clone-str-v").textContent = `${Math.round(Number(cloneStrInp.value) * 100)}%`;
    });
    cloneSkinInp.addEventListener("input", () => {
      mount.querySelector("#lab-clone-skin-v").textContent = `${Math.round(Number(cloneSkinInp.value) * 100)}%`;
    });

    function fileToPngBase64(file) {
      return new Promise((resolve, reject) => {
        const lower = (file.name || "").toLowerCase();
        if (lower.endsWith(".png") || lower.endsWith(".bmp") || lower.endsWith(".ppm")) {
          const reader = new FileReader();
          reader.onload = () => {
            const bytes = new Uint8Array(reader.result);
            let bin = "";
            for (let i = 0; i < bytes.length; i++) bin += String.fromCharCode(bytes[i]);
            resolve(btoa(bin));
          };
          reader.onerror = () => reject(new Error("Could not read still file."));
          reader.readAsArrayBuffer(file);
          return;
        }
        const url = URL.createObjectURL(file);
        const img = new Image();
        img.onload = () => {
          const maxDim = 960;
          const sc = Math.min(1, maxDim / Math.max(img.width || 1, img.height || 1));
          const cv = document.createElement("canvas");
          cv.width = Math.max(16, Math.round(img.width * sc));
          cv.height = Math.max(16, Math.round(img.height * sc));
          cv.getContext("2d").drawImage(img, 0, 0, cv.width, cv.height);
          const dataUrl = cv.toDataURL("image/png");
          URL.revokeObjectURL(url);
          resolve(dataUrl.split(",")[1] || "");
        };
        img.onerror = () => {
          URL.revokeObjectURL(url);
          reject(new Error("Could not decode image file."));
        };
        img.src = url;
      });
    }

    clonePickBtn.addEventListener("click", () => cloneFileIn.click());
    cloneFileIn.addEventListener("change", async () => {
      const f = cloneFileIn.files?.[0];
      if (!f) return;
      cloneMetaEl.textContent = `Preparing ${f.name}…`;
      try {
        cloneState.imageB64 = await fileToPngBase64(f);
        cloneState.fileName = f.name;
        const cleanStem = f.name.replace(/\.[^.]+$/, "").replace(/[^A-Za-z0-9_-]+/g, "_").slice(0, 28) || "Still_Clone";
        mount.querySelector("#lab-clone-title").value = cleanStem;
        cloneRunBtn.disabled = false;
        cloneMetaEl.textContent = `Ready: ${f.name}`;
        cloneSummaryEl.textContent = `Loaded ${f.name} · Click Clone to synthesize`;
      } catch (err) {
        cloneMetaEl.textContent = String(err.message || err);
      }
    });

    cloneRunBtn.addEventListener("click", async () => {
      if (!cloneState.imageB64) return;
      cloneRunBtn.disabled = true;
      cloneMetaEl.textContent = "Cloning OKLab grade → 33³ .cube + 48,128 B IPSX…";
      try {
        const res = await fetch("/api/still-to-lut", {
          method: "POST",
          headers: authPostHeaders(),
          body: JSON.stringify({
            image_b64: cloneState.imageB64,
            title: (mount.querySelector("#lab-clone-title").value || "Still_Clone_33").trim().slice(0, 32),
            size: 33,
            input_space: mount.querySelector("#lab-clone-space").value || "slog3_sgamut3cine",
            strength: Number(cloneStrInp.value) || 0.80,
            skin_protect: Number(cloneSkinInp.value) || 0.90,
          }),
        });
        const data = await parseJsonSafe(res);
        if (!res.ok || !data.valid) throw new Error(data.error || `HTTP ${res.status}`);
        cloneState.lastResult = data;
        loadCustomCubeText(data.cube_text, data.filename);
        cloneDlCubeBtn.classList.remove("hidden");
        cloneDlIpsxBtn.classList.remove("hidden");

        const pal = data.palette || {};
        const hexes = Array.isArray(pal.hex) ? pal.hex : [];
        clonePalEl.textContent = "";
        for (const rawHex of hexes) {
          const hx = String(rawHex ?? "").trim();
          if (!/^#[0-9a-fA-F]{6}$/.test(hx)) continue;
          const chip = document.createElement("span");
          chip.className = "lutlab-clone-chip";
          const dot = document.createElement("span");
          dot.className = "lutlab-clone-dot";
          dot.style.background = hx;
          const label = document.createElement("span");
          label.textContent = hx;
          chip.appendChild(dot);
          chip.appendChild(label);
          clonePalEl.appendChild(chip);
        }
        const wb = pal.wb_shift_hint?.sony_wb_grid ? ` · WB ${String(pal.wb_shift_hint.sony_wb_grid)}` : "";
        const harm = pal.dominant_harmony ? String(pal.dominant_harmony) : "OKLab";
        const metaSpan = document.createElement("span");
        metaSpan.className = "mono-quiet";
        metaSpan.textContent = `${harm}${wb}`;
        clonePalEl.appendChild(metaSpan);
        clonePalEl.classList.remove("hidden");

        const shortSha = String(data.ipsx_sha256 || "").slice(0, 12);
        cloneMetaEl.textContent = `48,128 B IPSX verified · sha256:${shortSha}`;
        cloneSummaryEl.textContent = `Cloned '${data.title}' · Previewing live in Director's Monitor`;
        statusEl.textContent = `Cloned ${data.filename} (${data.ipsx_bytes.toLocaleString()} B IPSX ready for Slot 1–16)`;
      } catch (err) {
        cloneMetaEl.textContent = String(err.message || err);
        if (typeof h.onError === "function") h.onError(String(err.message || err));
      } finally {
        cloneRunBtn.disabled = false;
      }
    });

    cloneDlCubeBtn.addEventListener("click", () => {
      const d = cloneState.lastResult;
      if (!d) return;
      const blob = new Blob([d.cube_text], { type: "text/plain;charset=utf-8" });
      triggerDownloadBlob(blob, d.filename);
    });

    cloneDlIpsxBtn.addEventListener("click", () => {
      const d = cloneState.lastResult;
      if (!d || !d.ipsx_b64) return;
      const rawStr = atob(d.ipsx_b64);
      const buf = new Uint8Array(rawStr.length);
      for (let i = 0; i < rawStr.length; i++) buf[i] = rawStr.charCodeAt(i);
      const blob = new Blob([buf], { type: "application/octet-stream" });
      triggerDownloadBlob(blob, d.ipsx_filename || "still_clone_ipsx.bin");
    });


    // ── Interactive Real-Tone Melanin (MST 1-10) Exposure & Look Preview Wiring ──
    const melaninState = {
      mstId: "mst8",
      space: "rec709",
      look: "melanin_luminous_500t",
    };
    const melaninStrip = mount.querySelector("#lab-melanin-mst-strip");
    const melaninCanvas = mount.querySelector("#lab-melanin-canvas");
    const melaninFcLegend = mount.querySelector("#lab-melanin-fc-legend");
    const melaninSummaryBadge = mount.querySelector("#lab-melanin-summary-badge");
    const melaninLookNote = mount.querySelector("#lab-melanin-look-note");
    const melaninSpacePill = mount.querySelector("#lab-melanin-space-pill");
    const melaninKpiTarget = mount.querySelector("#lab-melanin-kpi-target");
    const melaninKpiTone = mount.querySelector("#lab-melanin-kpi-tone");
    const melaninKpiFloor = mount.querySelector("#lab-melanin-kpi-floor");
    const melaninKpiGuard = mount.querySelector("#lab-melanin-kpi-guard");
    const melaninKpiSheen = mount.querySelector("#lab-melanin-kpi-sheen");
    const melaninKpiClip = mount.querySelector("#lab-melanin-kpi-clip");
    const melaninKpiSpot = mount.querySelector("#lab-melanin-kpi-spot");

    function renderMelaninMstButtons() {
      if (!melaninStrip) return;
      melaninStrip.innerHTML = "";
      for (const t of MELANIN_MST_SCALE) {
        const btn = document.createElement("button");
        btn.type = "button";
        const active = melaninState.mstId === t.id;
        btn.className = "melanin-mst-btn" + (active ? " active" : "");
        btn.setAttribute("role", "radio");
        btn.setAttribute("aria-checked", String(active));
        btn.dataset.mstId = t.id;
        btn.title = `${t.label} · ${t.name} (${t.hex})`;
        const dot = document.createElement("span");
        dot.className = "melanin-mst-swatch";
        dot.style.background = t.hex;
        const lbl = document.createElement("span");
        lbl.className = "melanin-swatch-num tabular";
        lbl.textContent = String(t.num);
        btn.appendChild(dot);
        btn.appendChild(lbl);
        btn.addEventListener("click", () => {
          melaninState.mstId = t.id;
          renderMelaninSimulator();
        });
        melaninStrip.appendChild(btn);
      }
      const mixBtn = document.createElement("button");
      mixBtn.type = "button";
      const mixActive = melaninState.mstId === "mixed";
      mixBtn.className = "melanin-mst-btn melanin-mst-mixed" + (mixActive ? " active" : "");
      mixBtn.setAttribute("role", "radio");
      mixBtn.setAttribute("aria-checked", String(mixActive));
      mixBtn.dataset.mstId = "mixed";
      const d1 = document.createElement("span");
      d1.className = "melanin-mst-swatch";
      d1.style.background = "linear-gradient(135deg, #f3e7db 50%, #3a312a 50%)";
      const ml = document.createElement("span");
      ml.className = "melanin-swatch-num";
      ml.textContent = "Mixed Two-Shot";
      mixBtn.appendChild(d1);
      mixBtn.appendChild(ml);
      mixBtn.addEventListener("click", () => {
        melaninState.mstId = "mixed";
        renderMelaninSimulator();
      });
      melaninStrip.appendChild(mixBtn);
    }

    function renderMelaninFcLegend() {
      if (!melaninFcLegend) return;
      const isSlog3 = melaninState.space === "slog3";
      melaninFcLegend.innerHTML = "";
      for (const b of MELANIN_FC_BANDS) {
        const chip = document.createElement("span");
        chip.className = "melanin-fc-chip";
        const sw = document.createElement("span");
        sw.className = "melanin-fc-dot";
        sw.style.background = b.hex;
        const txt = document.createElement("span");
        txt.className = "tabular";
        txt.textContent = `${b.label} ${isSlog3 ? b.slog3 : b.r709}`;
        chip.appendChild(sw);
        chip.appendChild(txt);
        melaninFcLegend.appendChild(chip);
      }
    }

    function renderMelaninSimulator() {
      renderMelaninMstButtons();
      renderMelaninFcLegend();
      const isSlog3 = melaninState.space === "slog3";
      const isMixed = melaninState.mstId === "mixed";
      const tone = MELANIN_MST_SCALE.find((t) => t.id === melaninState.mstId) || MELANIN_MST_SCALE[7];
      const lookSpec = MELANIN_LOOK_SPECS[melaninState.look] || MELANIN_LOOK_SPECS.melanin_luminous_500t;

      for (const b of mount.querySelectorAll("[data-melanin-space]")) {
        b.classList.toggle("active", b.dataset.melaninSpace === melaninState.space);
      }
      for (const b of mount.querySelectorAll("[data-melanin-look]")) {
        b.classList.toggle("active", b.dataset.melaninLook === melaninState.look);
      }

      const unit = isSlog3 ? "%" : " IRE";
      const targetBand = isMixed
        ? (isSlog3 ? "28–40% / 55–62%" : "22–38 / 64–74 IRE")
        : (isSlog3 ? tone.slog3 : tone.ire709);

      if (melaninSummaryBadge) {
        melaninSummaryBadge.textContent = `${isMixed ? "Mixed MST 2+9" : tone.label} · ${targetBand}`;
      }
      if (melaninKpiTarget) melaninKpiTarget.textContent = targetBand;
      if (melaninKpiTone) melaninKpiTone.textContent = isMixed ? "MST 2 Porcelain + MST 9 Mahogany" : `${tone.label} · ${tone.name} (${tone.band})`;
      if (melaninKpiFloor) melaninKpiFloor.textContent = isSlog3 ? "< 24%" : "< 18 IRE";
      if (melaninKpiGuard) melaninKpiGuard.textContent = isSlog3 ? "Floor Guard: 24–28%" : "Floor Guard: 18–22 IRE";
      if (melaninKpiSheen) melaninKpiSheen.textContent = isSlog3 ? "48–55%" : "50–64 IRE";
      if (melaninKpiClip) melaninKpiClip.textContent = isSlog3 ? "Clip Alarm: > 90%" : "Clip Alarm: > 94 IRE";
      if (melaninLookNote) melaninLookNote.textContent = lookSpec.note || lookSpec.label;
      if (melaninSpacePill) melaninSpacePill.textContent = `${isSlog3 ? "S-Log3 (41% 18%G)" : "Rec.709 BT.1886"} · ${lookSpec.label}`;

      if (melaninCanvas) {
        const stats = renderMelaninPreviewCanvas(melaninCanvas, melaninState.mstId, melaninState.space, melaninState.look);
        if (melaninKpiSpot) {
          melaninKpiSpot.textContent = `p05 ${stats.p05}${unit} · p50 ${stats.p50}${unit} · p95 ${stats.p95}${unit}`;
        }
      }
    }

    for (const b of mount.querySelectorAll("[data-melanin-space]")) {
      b.addEventListener("click", () => {
        melaninState.space = b.dataset.melaninSpace || "rec709";
        renderMelaninSimulator();
      });
    }
    for (const b of mount.querySelectorAll("[data-melanin-look]")) {
      b.addEventListener("click", () => {
        melaninState.look = b.dataset.melaninLook || "stock_neutral";
        renderMelaninSimulator();
      });
    }
    renderMelaninSimulator();

    updateSourceButtons();
    updateDesqueezeLayout();
    syncWrattenChips();
    updateRecipeHeader();
    renderFrame();
    return { state, renderFrame, stopLiveCamera, loadCustomCubeText };
  }

  root.SpectralLutEngine = {
    ENGINE_VERSION,
    RECIPES,
    evalRecipeRgb,
    applyLookForgeRgb,
    buildLut3D,
    tetrahedralLookup,
    generateProceduralCinemaFrame,
    lin709ToSlog3U8,
    parseCubeToFloatLut,
    computeCenterSpotIre,
    renderLumaWaveform,
    renderRgbParade,
    renderVectorscope,
    MELANIN_MST_SCALE,
    evalMelaninLookRgb,
    renderElZoneFalseColor,
  };
  root.initSpectralLutLab = initSpectralLutLab;
})(typeof window !== "undefined" ? window : globalThis);
