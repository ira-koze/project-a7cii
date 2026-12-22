/*
 * test_live_halation_neon.c — Exhaustive Unit Test, HUD Integrity Verifier,
 *                             Cross-ISA Checksum Parity Harness, Frame Dumper &
 *                             Cortex-A53 Benchmark for live_halation_neon.c.
 */
#define _POSIX_C_SOURCE 200809L
#include "live_halation_neon.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static uint32_t fnv1a_32(const void *data, size_t len) {
    const uint8_t *p = (const uint8_t *)data;
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < len; ++i) {
        h ^= (uint32_t)p[i];
        h *= 16777619u;
    }
    return h;
}

static inline uint8_t clamp_u8(int32_t v) {
    if (v < 0) return 0u;
    if (v > 255) return 255u;
    return (uint8_t)v;
}

/* Integer integer-sqrt for deterministic procedural test scene generation */
static uint32_t isqrt_u32(uint32_t n) {
    uint32_t x = n;
    uint32_t y = (x + 1u) >> 1;
    while (y < x) {
        x = y;
        y = (x + n / x) >> 1;
    }
    return x;
}

/*
 * Generate high-contrast cinema test scene in 320x180 packed UYVY (and an exact
 * upscaled 640x480 RGB888 background so we can render realistic composited PNGs).
 */
static void synth_cinema_scene(uint8_t *uyvy_320x180, uint8_t *bg_rgb_640x480) {
    memset(bg_rgb_640x480, 0, LH_OUT_W * LH_OUT_H * 3u);

    for (uint32_t y = 0u; y < LH_SRC_H; ++y) {
        for (uint32_t x = 0u; x < LH_SRC_W; x += 2u) {
            uint8_t ys[2];
            int32_t u_acc = 0, v_acc = 0;

            for (uint32_t k = 0u; k < 2u; ++k) {
                uint32_t sx = x + k; /* 0..319 */
                uint32_t sy = y;     /* 0..179 */

                /* Moody twilight blue-teal street backdrop (Y = 14..32) */
                int32_t Y = 14 + (int32_t)((sy * 18u) / LH_SRC_H);
                int32_t U = 142;
                int32_t V = 114;

                /* Horizon building silhouettes for depth */
                if (sy > 95u && sy < 152u) {
                    if ((sx >= 15u && sx < 78u) || (sx >= 225u && sx < 305u)) {
                        Y = 18;
                        U = 136;
                        V = 120;
                    }
                }

                /* Midtone portrait / skin-tone shaded sphere @ (cx=165, cy=105, r=38) */
                {
                    int32_t dx = (int32_t)sx - 165;
                    int32_t dy = (int32_t)sy - 105;
                    int32_t d2 = dx * dx + dy * dy;
                    if (d2 <= 38 * 38) {
                        uint32_t dz = isqrt_u32((uint32_t)(38 * 38 - d2));
                        /* Key light from upper-left (-0.45, -0.45, +0.77) */
                        int32_t dot = (-dx * 45 - dy * 45 + (int32_t)dz * 77) / 38;
                        if (dot < 0) dot = 0;
                        Y = 48 + (dot * 145) / 100;
                        if (Y > 196) Y = 196;
                        U = 116; /* subtle warm skin/amber bias */
                        V = 140;
                    }
                }

                /* 10-step grayscale calibration strip @ y=158..173 (tests Y=8 shadow to Y=250 highlight) */
                if (sy >= 158u && sy <= 173u && sx >= 10u && sx < 310u) {
                    static const uint8_t steps[10] = { 8u, 16u, 36u, 68u, 104u, 128u, 156u, 188u, 224u, 250u };
                    uint32_t idx = (sx - 10u) / 30u;
                    if (idx > 9u) idx = 9u;
                    Y = (int32_t)steps[idx];
                    U = 128;
                    V = 128;
                }

                /* Specular #1: Tungsten streetlamp bulb @ (cx=55, cy=72, r=7) */
                {
                    int32_t dx = (int32_t)sx - 55;
                    int32_t dy = (int32_t)sy - 72;
                    int32_t d2 = dx * dx + dy * dy;
                    if (d2 <= 49) {
                        Y = 254;
                        U = 112;
                        V = 138;
                    } else if (d2 <= 100) {
                        int32_t glow = 228 - (d2 - 49) * 3;
                        if (glow > Y) { Y = glow; U = 116; V = 136; }
                    }
                }

                /* Specular #2: Cinema neon marquee bar @ x=104..134, y=46..54 */
                if (sx >= 104u && sx <= 134u && sy >= 46u && sy <= 54u) {
                    Y = 253;
                    U = 124;
                    V = 132;
                }

                /* Specular #3: Dual headlights @ (252, 102) and (284, 102), r=5 */
                for (int32_t h = 0; h < 2; ++h) {
                    int32_t cx = (h == 0) ? 252 : 284;
                    int32_t dx = (int32_t)sx - cx;
                    int32_t dy = (int32_t)sy - 102;
                    int32_t d2 = dx * dx + dy * dy;
                    if (d2 <= 25) {
                        Y = 255;
                        U = 126;
                        V = 130;
                    } else if (d2 <= 56) {
                        int32_t glow = 232 - (d2 - 25) * 4;
                        if (glow > Y) { Y = glow; U = 126; V = 130; }
                    }
                }

                ys[k] = clamp_u8(Y);
                u_acc += U;
                v_acc += V;
            }

            uint8_t u8 = clamp_u8(u_acc >> 1);
            uint8_t v8 = clamp_u8(v_acc >> 1);
            uint32_t off = y * (LH_SRC_W * 2u) + x * 2u;
            uyvy_320x180[off + 0u] = u8;
            uyvy_320x180[off + 1u] = ys[0];
            uyvy_320x180[off + 2u] = v8;
            uyvy_320x180[off + 3u] = ys[1];
        }
    }

    /* Convert 320x180 UYVY -> 640x360 BT.709 RGB888 inside 640x480 letterbox for visual preview */
    for (uint32_t vy = 0u; vy < LH_ACTIVE_H; ++vy) {
        uint32_t sy = vy >> 1;
        uint32_t oy = LH_ACTIVE_Y0 + vy;
        for (uint32_t vx = 0u; vx < LH_OUT_W; ++vx) {
            uint32_t sx = vx >> 1;
            uint32_t pair = (sx & ~1u);
            uint32_t off  = sy * (LH_SRC_W * 2u) + pair * 2u;
            int32_t U = (int32_t)uyvy_320x180[off + 0u] - 128;
            int32_t V = (int32_t)uyvy_320x180[off + 2u] - 128;
            int32_t Y = (int32_t)uyvy_320x180[off + ((sx & 1u) ? 3u : 1u)];
            int32_t R = Y + ((V * 403) >> 8);
            int32_t G = Y - ((U *  48 + V * 120) >> 8);
            int32_t B = Y + ((U * 475) >> 8);
            uint32_t po = (oy * LH_OUT_W + vx) * 3u;
            bg_rgb_640x480[po + 0u] = clamp_u8(R);
            bg_rgb_640x480[po + 1u] = clamp_u8(G);
            bg_rgb_640x480[po + 2u] = clamp_u8(B);
        }
    }
}

static void draw_rect_rgba4444(uint16_t *ov, uint32_t x0, uint32_t y0, uint32_t w, uint32_t h, uint16_t col) {
    for (uint32_t y = y0; y < y0 + h && y < LH_OUT_H; ++y) {
        for (uint32_t x = x0; x < x0 + w && x < LH_OUT_W; ++x) {
            ov[y * LH_OUT_W + x] = col;
        }
    }
}

/*
 * Synthesize realistic camera HUD RGBA4444 overlay with:
 *   - Opaque telemetry bars & icons (da == 0xF)
 *   - Anti-aliased edges / drop shadows (0 < da < 0xF) directly overlapping halation & grain!
 *   - Transparent active video viewport (da == 0)
 */
static void synth_hud_overlay(uint16_t *ov_640x480) {
    memset(ov_640x480, 0, LH_OUT_W * LH_OUT_H * sizeof(uint16_t));

    const uint16_t c_white   = lh_pack_rgba4444(15u, 15u, 15u, 15u);
    const uint16_t c_amber   = lh_pack_rgba4444(15u, 11u,  2u, 15u);
    const uint16_t c_red     = lh_pack_rgba4444(15u,  2u,  2u, 15u);
    const uint16_t c_green   = lh_pack_rgba4444( 3u, 14u,  5u, 15u);
    const uint16_t c_aa_hi   = lh_pack_rgba4444(14u, 14u, 14u,  9u);
    const uint16_t c_aa_mid  = lh_pack_rgba4444(12u, 12u, 12u,  5u);
    const uint16_t c_aa_dark = lh_pack_rgba4444( 1u,  1u,  1u,  7u);

    /* Top & bottom letterbox telemetry pills (outside active 60..420 viewport) */
    draw_rect_rgba4444(ov_640x480,  20u,  16u,  18u, 18u, c_red);    /* REC dot */
    draw_rect_rgba4444(ov_640x480,  48u,  18u,  86u, 14u, c_white);  /* 4K 60p pill */
    draw_rect_rgba4444(ov_640x480, 520u,  18u,  96u, 14u, c_amber);  /* Battery/Mode pill */
    draw_rect_rgba4444(ov_640x480,  24u, 442u, 110u, 16u, c_white);  /* 1/120  F1.4 */
    draw_rect_rgba4444(ov_640x480, 160u, 442u,  90u, 16u, c_amber);  /* ISO 800 */
    draw_rect_rgba4444(ov_640x480, 490u, 442u, 126u, 16u, c_white);  /* 500T LIVE */

    /* Active viewport corner brackets (opaque + AA border pixels!) */
    /* Top-left bracket near tungsten streetlamp halo */
    draw_rect_rgba4444(ov_640x480,  40u,  84u,  36u,  3u, c_white);
    draw_rect_rgba4444(ov_640x480,  40u,  87u,  36u,  1u, c_aa_dark);
    draw_rect_rgba4444(ov_640x480,  40u,  84u,   3u, 36u, c_white);
    draw_rect_rgba4444(ov_640x480,  43u,  87u,   1u, 33u, c_aa_dark);

    /* Top-right bracket */
    draw_rect_rgba4444(ov_640x480, 564u,  84u,  36u,  3u, c_white);
    draw_rect_rgba4444(ov_640x480, 597u,  84u,   3u, 36u, c_white);

    /* Center AF crosshair directly over midtone portrait sphere (tests grain + AA!) */
    draw_rect_rgba4444(ov_640x480, 310u, 239u,  20u,  2u, c_white);
    draw_rect_rgba4444(ov_640x480, 310u, 238u,  20u,  1u, c_aa_mid);
    draw_rect_rgba4444(ov_640x480, 310u, 241u,  20u,  1u, c_aa_hi);
    draw_rect_rgba4444(ov_640x480, 319u, 230u,   2u, 20u, c_white);

    /* Focus-box icon overlapping streetlamp halation edge (x=88..136, y=178..214) */
    draw_rect_rgba4444(ov_640x480,  88u, 178u,  48u,  2u, c_green);
    draw_rect_rgba4444(ov_640x480,  88u, 212u,  48u,  2u, c_green);
    draw_rect_rgba4444(ov_640x480,  88u, 178u,   2u, 36u, c_green);
    draw_rect_rgba4444(ov_640x480, 134u, 178u,   2u, 36u, c_green);
    draw_rect_rgba4444(ov_640x480,  90u, 180u,  44u,  1u, c_aa_hi);   /* AA inner edge */
    draw_rect_rgba4444(ov_640x480,  90u, 211u,  44u,  1u, c_aa_mid);  /* AA inner edge */

    /* Right-side audio meter overlapping headlight halo (x=606..622, y=230..360) */
    for (uint32_t bar = 0u; bar < 10u; ++bar) {
        uint32_t y = 348u - bar * 11u;
        uint16_t col = (bar < 6u) ? c_green : ((bar < 8u) ? c_amber : c_red);
        draw_rect_rgba4444(ov_640x480, 606u, y, 14u, 7u, col);
        draw_rect_rgba4444(ov_640x480, 605u, y,  1u, 7u, c_aa_dark);
    }
}

/* Flatten RGBA4444 overlay over RGB888 video background -> RGB888 file for PNG export */
static void dump_composited_rgb888(const char *path, const uint8_t *bg_rgb, const uint16_t *ov_rgba4444) {
    FILE *f = fopen(path, "wb");
    if (!f) {
        fprintf(stderr, "ERROR: cannot open %s for writing\n", path);
        exit(2);
    }
    static uint8_t out_rgb[LH_OUT_W * LH_OUT_H * 3u];
    for (uint32_t i = 0u; i < LH_OUT_W * LH_OUT_H; ++i) {
        uint16_t p = ov_rgba4444[i];
        uint32_t a4 = lh_rgba4444_a(p);
        uint32_t br = bg_rgb[i * 3u + 0u];
        uint32_t bg = bg_rgb[i * 3u + 1u];
        uint32_t bb = bg_rgb[i * 3u + 2u];
        if (a4 == 0u) {
            out_rgb[i * 3u + 0u] = (uint8_t)br;
            out_rgb[i * 3u + 1u] = (uint8_t)bg;
            out_rgb[i * 3u + 2u] = (uint8_t)bb;
        } else {
            uint32_t r8 = lh_rgba4444_r(p) * 17u;
            uint32_t g8 = lh_rgba4444_g(p) * 17u;
            uint32_t b8 = lh_rgba4444_b(p) * 17u;
            uint32_t inv = 15u - a4;
            out_rgb[i * 3u + 0u] = (uint8_t)((r8 * a4 + br * inv + 7u) / 15u);
            out_rgb[i * 3u + 1u] = (uint8_t)((g8 * a4 + bg * inv + 7u) / 15u);
            out_rgb[i * 3u + 2u] = (uint8_t)((b8 * a4 + bb * inv + 7u) / 15u);
        }
    }
    if (fwrite(out_rgb, 1u, sizeof(out_rgb), f) != sizeof(out_rgb)) {
        fprintf(stderr, "ERROR: short write to %s\n", path);
        fclose(f);
        exit(2);
    }
    fclose(f);
}

/* Dump an opaque-HUD diff visualization (black = identical, bright magenta = any corruption) */
static void dump_hud_diff_rgb888(const char *path, const uint16_t *hud_base, const uint16_t *ov_after) {
    FILE *f = fopen(path, "wb");
    if (!f) {
        fprintf(stderr, "ERROR: cannot open %s for writing\n", path);
        exit(2);
    }
    static uint8_t out_rgb[LH_OUT_W * LH_OUT_H * 3u];
    for (uint32_t i = 0u; i < LH_OUT_W * LH_OUT_H; ++i) {
        uint16_t b = hud_base[i];
        uint16_t a = ov_after[i];
        uint32_t da = lh_rgba4444_a(b);
        if (da == 0xFu) {
            if (b != a) {
                /* Corrupt opaque HUD pixel -> bright red/magenta alarm */
                out_rgb[i * 3u + 0u] = 255u;
                out_rgb[i * 3u + 1u] = 0u;
                out_rgb[i * 3u + 2u] = 255u;
            } else {
                /* Preserved opaque HUD pixel -> clean mint green confirmation */
                out_rgb[i * 3u + 0u] = 36u;
                out_rgb[i * 3u + 1u] = 220u;
                out_rgb[i * 3u + 2u] = 110u;
            }
        } else if (da > 0u) {
            /* Anti-aliased HUD edge -> cyan highlight */
            out_rgb[i * 3u + 0u] = 40u;
            out_rgb[i * 3u + 1u] = 190u;
            out_rgb[i * 3u + 2u] = 240u;
        } else {
            /* Active FX energy intensity in dark blue-gray */
            uint32_t fa = lh_rgba4444_a(a);
            out_rgb[i * 3u + 0u] = (uint8_t)(fa * 14u);
            out_rgb[i * 3u + 1u] = (uint8_t)(fa * 5u);
            out_rgb[i * 3u + 2u] = (uint8_t)(fa * 3u);
        }
    }
    if (fwrite(out_rgb, 1u, sizeof(out_rgb), f) != sizeof(out_rgb)) {
        fclose(f);
        exit(2);
    }
    fclose(f);
}

static uint64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

int main(int argc, char **argv) {
    const char *dump_dir = (argc > 1) ? argv[1] : NULL;

    static lh_state_t st;
    static uint8_t  uyvy[LH_SRC_W * LH_SRC_H * 2u];
    static uint8_t  bg_rgb[LH_OUT_W * LH_OUT_H * 3u];
    static uint16_t hud_base[LH_OUT_W * LH_OUT_H];
    static uint16_t ov[LH_OUT_W * LH_OUT_H];
    static uint16_t ov_nohud[LH_OUT_W * LH_OUT_H];

    lh_init(&st, 0x35A7C201u);
    synth_cinema_scene(uyvy, bg_rgb);
    synth_hud_overlay(hud_base);

    /* --- Test 1: Grain tile statistics (zero-mean & band-pass autocorrelation) --- */
    int64_t sum = 0;
    int64_t sum_sq = 0;
    int64_t adj_prod = 0;
    for (uint32_t y = 0u; y < LH_GRAIN_SIZE; ++y) {
        for (uint32_t x = 0u; x < LH_GRAIN_SIZE; ++x) {
            int32_t v  = (int32_t)st.grain_tile[y * LH_GRAIN_SIZE + x];
            int32_t vx = (int32_t)st.grain_tile[y * LH_GRAIN_SIZE + ((x + 1u) & LH_GRAIN_MASK)];
            sum      += v;
            sum_sq   += (int64_t)v * v;
            adj_prod += (int64_t)v * vx;
        }
    }
    double mean = (double)sum / (double)(LH_GRAIN_SIZE * LH_GRAIN_SIZE);
    double corr1 = (sum_sq > 0) ? ((double)adj_prod / (double)sum_sq) : 0.0;
    if (mean < -2.0 || mean > 2.0) {
        fprintf(stderr, "FAIL: grain tile DC mean=%.3f out of [-2, 2]\n", mean);
        return 1;
    }
    if (corr1 < 0.45 || corr1 > 0.85) {
        fprintf(stderr, "FAIL: grain tile 1-px autocorrelation=%.3f not in [0.45, 0.85]\n", corr1);
        return 1;
    }
    printf("TEST 1 PASS: grain_tile 128x128 mean=%.3f, r(1px)=%.3f (band-pass halide clump verified)\n", mean, corr1);

    /* --- Test 2: All 7 presets — OFF untouched, 0 opaque HUD corruption, exact AA Porter-Duff, letterbox untouched --- */
    static const char *preset_names[LH_PRESET_COUNT] = {
        "OFF", "HALATION_250D", "HALATION_800T", "GRAIN_250D", "GRAIN_500T", "CINEMA_FULL", "CINEMA_NIGHT"
    };

    uint32_t opaque_hud_total = 0u;
    uint32_t aa_hud_total     = 0u;
    for (uint32_t i = 0u; i < LH_OUT_W * LH_OUT_H; ++i) {
        uint32_t da = lh_rgba4444_a(hud_base[i]);
        if (da == 0xFu) opaque_hud_total++;
        else if (da > 0u) aa_hud_total++;
    }

    for (int p = 0; p < (int)LH_PRESET_COUNT; ++p) {
        lh_config_t cfg = lh_config_for_preset((lh_preset_t)p);

        /* Render onto HUD buffer AND onto blank buffer to cross-check exact AA Porter-Duff math */
        memcpy(ov, hud_base, sizeof(ov));
        memset(ov_nohud, 0, sizeof(ov_nohud));
        lh_render_frame(&st, &cfg, uyvy, LH_SRC_W * 2u, ov, 7u);
        lh_render_frame(&st, &cfg, uyvy, LH_SRC_W * 2u, ov_nohud, 7u);

        uint32_t opaque_corrupt = 0u;
        uint32_t aa_mismatch    = 0u;
        uint32_t lb_corrupt     = 0u;
        uint32_t fx_nonzero     = 0u;

        for (uint32_t y = 0u; y < LH_OUT_H; ++y) {
            for (uint32_t x = 0u; x < LH_OUT_W; ++x) {
                uint32_t idx = y * LH_OUT_W + x;
                uint16_t b = hud_base[idx];
                uint16_t a = ov[idx];
                uint16_t f = ov_nohud[idx];
                uint32_t da = lh_rgba4444_a(b);

                if (p == LH_PRESET_OFF && a != b) {
                    fprintf(stderr, "FAIL: OFF preset mutated pixel (%u,%u)\n", x, y);
                    return 1;
                }
                if (y < LH_ACTIVE_Y0 || y >= LH_ACTIVE_Y0 + LH_ACTIVE_H) {
                    if (a != b) lb_corrupt++;
                }
                if (da == 0xFu) {
                    if (a != b) opaque_corrupt++;
                } else if (da > 0u) {
                    uint16_t ref = lh_composite_under_hud_rgba4444(b, f);
                    if (a != ref) aa_mismatch++;
                } else {
                    if (a != f) {
                        fprintf(stderr, "FAIL: transparent viewport mismatch preset=%d (%u,%u)\n", p, x, y);
                        return 1;
                    }
                    if (lh_rgba4444_a(a) > 0u) fx_nonzero++;
                }
            }
        }
        if (opaque_corrupt != 0u || aa_mismatch != 0u || lb_corrupt != 0u) {
            fprintf(stderr, "FAIL: preset %s opaque_corrupt=%u aa_mismatch=%u lb_corrupt=%u\n",
                    preset_names[p], opaque_corrupt, aa_mismatch, lb_corrupt);
            return 1;
        }
        uint32_t csum = fnv1a_32(ov, sizeof(ov));
        printf("TEST 2.%d PASS: preset=%-13s fx_px=%6u opaque_corrupt=0/%u aa_mismatch=0/%u lb_corrupt=0 fnv32=0x%08x\n",
               p, preset_names[p], fx_nonzero, opaque_hud_total, aa_hud_total, csum);

        /* Optional raw RGB888 dumps for PNG generation */
        if (dump_dir) {
            char path[512];
            if (p == LH_PRESET_OFF) {
                snprintf(path, sizeof(path), "%s/01_scene_before.rgb", dump_dir);
                dump_composited_rgb888(path, bg_rgb, ov);
            } else if (p == LH_PRESET_HALATION_800T) {
                snprintf(path, sizeof(path), "%s/02_halation_800t.rgb", dump_dir);
                dump_composited_rgb888(path, bg_rgb, ov);
            } else if (p == LH_PRESET_GRAIN_500T) {
                snprintf(path, sizeof(path), "%s/03_grain_500t.rgb", dump_dir);
                dump_composited_rgb888(path, bg_rgb, ov);
            } else if (p == LH_PRESET_CINEMA_FULL) {
                snprintf(path, sizeof(path), "%s/04_cinema_full.rgb", dump_dir);
                dump_composited_rgb888(path, bg_rgb, ov);
                snprintf(path, sizeof(path), "%s/06_hud_diff_zero.rgb", dump_dir);
                dump_hud_diff_rgb888(path, hud_base, ov);
            } else if (p == LH_PRESET_CINEMA_NIGHT) {
                snprintf(path, sizeof(path), "%s/05_cinema_night.rgb", dump_dir);
                dump_composited_rgb888(path, bg_rgb, ov);
            }
        }
    }

    /* --- Test 3: Wide-radius (24..36 px) crimson-amber halation & core attenuation check --- */
    {
        lh_config_t cfg = lh_config_for_preset(LH_PRESET_HALATION_800T);
        memset(ov_nohud, 0, sizeof(ov_nohud));
        lh_render_frame(&st, &cfg, uyvy, LH_SRC_W * 2u, ov_nohud, 0u);

        /* Streetlamp bulb is at source (55, 72) -> output (110, 60 + 144 = 204), radius ~14 px */
        /* Check dark surround ring at distance 20..30 px from bulb center (e.g., x=136, y=204 -> dx=26 px!) */
        uint32_t ring_alpha_sum = 0u, ring_cnt = 0u, ring_bad_color = 0u;
        for (uint32_t y = 196u; y <= 212u; ++y) {
            for (uint32_t x = 132u; x <= 144u; ++x) {
                uint16_t p = ov_nohud[y * LH_OUT_W + x];
                uint32_t a4 = lh_rgba4444_a(p);
                if (a4 > 0u) {
                    if (!(lh_rgba4444_r(p) > lh_rgba4444_g(p) && lh_rgba4444_b(p) == 0u)) {
                        ring_bad_color++;
                    }
                }
                ring_alpha_sum += a4;
                ring_cnt++;
            }
        }
        /* Check core center (x=108..112, y=202..206) has strictly lower halo alpha than inner surround ring! */
        uint32_t core_alpha_sum = 0u, core_cnt = 0u;
        for (uint32_t y = 202u; y <= 206u; ++y) {
            for (uint32_t x = 108u; x <= 112u; ++x) {
                core_alpha_sum += lh_rgba4444_a(ov_nohud[y * LH_OUT_W + x]);
                core_cnt++;
            }
        }
        double ring_avg = (double)ring_alpha_sum / (double)ring_cnt;
        double core_avg = (double)core_alpha_sum / (double)core_cnt;
        if (ring_avg < 1.5 || ring_bad_color != 0u) {
            fprintf(stderr, "FAIL: halation ring @ 22..34px avg_a=%.2f bad_color=%u\n", ring_avg, ring_bad_color);
            return 1;
        }
        if (!(core_avg < ring_avg)) {
            fprintf(stderr, "FAIL: core attenuation did not attenuate core (core=%.2f vs ring=%.2f)\n", core_avg, ring_avg);
            return 1;
        }
        printf("TEST 3 PASS: halation 800T 22..34px ring avg_a=%.2f (R>G>B==0), core_a=%.2f < ring_a (clean bulb core!)\n",
               ring_avg, core_avg);
    }

    /* --- Test 4: Grain midtone bell (0 in Y<20 & Y>236, peak in midtones) & 24 fps cadence shift --- */
    {
        lh_config_t cfg = lh_config_for_preset(LH_PRESET_GRAIN_500T);
        memset(ov_nohud, 0, sizeof(ov_nohud));
        lh_render_frame(&st, &cfg, uyvy, LH_SRC_W * 2u, ov_nohud, 0u);

        /* Step 0 of calibration strip (Y=8): output x=26..66, y=60+320..340 (strictly inside step 0!) */
        uint32_t black_grain = 0u;
        for (uint32_t y = 382u; y <= 400u; ++y) {
            for (uint32_t x = 28u; x <= 68u; ++x) {
                if (lh_rgba4444_a(ov_nohud[y * LH_OUT_W + x]) != 0u) black_grain++;
            }
        }
        /* Step 9 of calibration strip (Y=250): output x=566..610, y=382..400 */
        uint32_t white_grain = 0u;
        for (uint32_t y = 382u; y <= 400u; ++y) {
            for (uint32_t x = 568u; x <= 608u; ++x) {
                if (lh_rgba4444_a(ov_nohud[y * LH_OUT_W + x]) != 0u) white_grain++;
            }
        }
        /* Step 5 of calibration strip (Y=128 mid-gray): output x=328..372, y=382..400 */
        uint32_t mid_grain = 0u, mid_pos = 0u, mid_neg = 0u, mid_total = 0u;
        for (uint32_t y = 382u; y <= 400u; ++y) {
            for (uint32_t x = 328u; x <= 372u; ++x) {
                uint16_t p = ov_nohud[y * LH_OUT_W + x];
                uint32_t a4 = lh_rgba4444_a(p);
                mid_total++;
                if (a4 > 0u) {
                    mid_grain++;
                    if (lh_rgba4444_r(p) > 0u) mid_pos++;
                    else mid_neg++;
                }
            }
        }
        uint32_t f0_hash = fnv1a_32(ov_nohud, sizeof(ov_nohud));
        memset(ov_nohud, 0, sizeof(ov_nohud));
        lh_render_frame(&st, &cfg, uyvy, LH_SRC_W * 2u, ov_nohud, 1u);
        uint32_t f1_hash = fnv1a_32(ov_nohud, sizeof(ov_nohud));

        if (black_grain != 0u || white_grain != 0u) {
            fprintf(stderr, "FAIL: grain leaked into crushed blacks (%u) or clipped whites (%u)\n",
                    black_grain, white_grain);
            return 1;
        }
        double duty = 100.0 * (double)mid_grain / (double)mid_total;
        if (duty < 10.0 || duty > 75.0 || mid_pos == 0u || mid_neg == 0u) {
            fprintf(stderr, "FAIL: midtone grain duty=%.1f%% pos=%u neg=%u\n", duty, mid_pos, mid_neg);
            return 1;
        }
        if (f0_hash == f1_hash) {
            fprintf(stderr, "FAIL: 24fps frame drift produced identical grain frame!\n");
            return 1;
        }
        printf("TEST 4 PASS: grain midtone-bell black=0 white=0 mid_duty=%.1f%% (bright=%u dark=%u) frame0=0x%08x != frame1=0x%08x\n",
               duty, mid_pos, mid_neg, f0_hash, f1_hash);
    }

    /* --- Test 5: 30-frame Cinema Full throughput benchmark --- */
    {
        lh_config_t cfg = lh_config_for_preset(LH_PRESET_CINEMA_FULL);
        const uint32_t N_FRAMES = 30u;
        uint64_t t0 = now_ns();
        for (uint32_t f = 0u; f < N_FRAMES; ++f) {
            memcpy(ov, hud_base, sizeof(ov));
            lh_render_frame(&st, &cfg, uyvy, LH_SRC_W * 2u, ov, f);
        }
        uint64_t dt_ns = now_ns() - t0;
        double ms_per_frame = (double)dt_ns / (double)N_FRAMES / 1e6;
        printf("TEST 5 BENCH: Cinema Full (Halation + 35mm Grain + HUD Composite) x %u frames = %.3f ms/frame (%.1f fps)\n",
               N_FRAMES, ms_per_frame, ms_per_frame > 0.0 ? (1000.0 / ms_per_frame) : 0.0);
    }

    printf("ALL LIVE_HALATION_NEON TESTS PASSED!\n");
    return 0;
}
