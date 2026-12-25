/*
 * ibis_assist_core.h — Clean-Room Pure-Integer Handheld IBIS Stability Assist +
 *                      Transient 1.5 s Zoom Focal-Length Telemetry Pill
 *                      (`ibis_assist_c2_v1`, Project a7C II v33.0)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53)
 *
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Verified Ver. 2.01 CP IBIS Telemetry (100% READ-ONLY via DMMCP + DMYL, 0 CP Patches!):
 *   - 0x01A0850C (u16): IBIS mode/status word; +0x2A (0x01A08536, u8) stroke saturation margin
 *     (`stroke_limit = (1 << 11) - margin = 2048 - margin`, proven at cpapp-b 0x00abfb26..56 & 0x00a6a4c4)
 *   - 0x0206C458 (Axis 0 X/Pitch) & 0x0206C700 (Axis 1 Y/Yaw, stride 0x2A8):
 *       +0x00 (s16) zero-centered Hall displacement, +0xD4 (s32) fused stroke,
 *       +0x188 (u32) hardware saturation flag, +0x190 (u8) monotonic tick counter
 *   - 0x01A0B80C (Axis 2 Roll): +0x00 (s16) zero-centered Hall Roll displacement, +0x04 (s32) scaled stroke
 *
 * Strictly freestanding C11:
 *   - 0 FP/SIMD, 0 libc, 0 heap, 0 ADRP, 0 ARMv8.1 LSE, 0 CP writes, 0 NVRAM, 0 NAND, 0 B RX cave.
 *   - Porter-Duff UNDER compositing strictly inside Sony HUD safe zone (`y = 48..bh-48`).
 */
#ifndef WAVE33_IBIS_ASSIST_CORE_H
#define WAVE33_IBIS_ASSIST_CORE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef uint8_t  ib_u8;
typedef int8_t   ib_i8;
typedef uint16_t ib_u16;
typedef int16_t  ib_i16;
typedef uint32_t ib_u32;
typedef int32_t  ib_i32;
#ifndef HOST_TEST
typedef unsigned long      ib_u64;
typedef long               ib_i64;
#else
typedef uint64_t           ib_u64;
typedef int64_t            ib_i64;
#endif

/* Reserved Wave 33 UXMB v1 source ID */
#ifndef UX_SRC_IBIS_ASSIST
#define UX_SRC_IBIS_ASSIST         39u
#endif

/* Standardized 0-cave peer compositor identity (Claimed #130: leaf 0x05AB8B50, didx=0x02A6) */
#define IBIS_MAGIC                 0x53494249u /* 'IBIS' */
#define IBIS_VERSION               1u
#define IBIS_NROWS                 4u
#define IBIS_LEAF_VA               0x05AB8B50ULL
#define IBIS_PEER_DATA_OFF         0x0080u

/* Verified Ver. 2.01 CP RAM read-only IBIS telemetry addresses (cpapp-b.bin base 0x00108000) */
#define CP_IBIS_CFG_DMA_BASE       0x01A08500ULL /* 64 B aligned read covering 0x01A0850C..0x01A08538 */
#define CP_IBIS_CFG_DMA_LEN        64u
#define CP_IBIS_CFG_MODE_OFF       0x0Cu         /* 0x01A0850C u16: SteadyShot mode word */
#define CP_IBIS_CFG_MARGIN_OFF     0x36u         /* 0x01A08536 u8 : Hall stroke margin */

#define CP_IBIS_ROLL_DMA_BASE      0x01A0B800ULL /* 64 B aligned read covering 0x01A0B80C..0x01A0B814 */
#define CP_IBIS_ROLL_DMA_LEN       64u
#define CP_IBIS_ROLL_HALL_OFF      0x0Cu         /* 0x01A0B80C s16: zero-centered Hall Roll */
#define CP_IBIS_ROLL_SCALED_OFF    0x10u         /* 0x01A0B810 s32: scaled Roll stroke */

#define CP_IBIS_XY_DMA_BASE        0x0206C440ULL /* 1,152 B aligned read covering Axis 0 + Axis 1 */
#define CP_IBIS_XY_DMA_LEN         1152u
#define CP_IBIS_AX0_OFF            0x18u         /* 0x0206C458 = Base + 0x18 */
#define CP_IBIS_AX1_OFF            0x2C0u        /* 0x0206C700 = Base + 0x18 + 0x2A8 */
#define CP_IBIS_AX_HALL_OFF        0x00u         /* s16: zero-centered Hall displacement */
#define CP_IBIS_AX_FUSED_OFF       0xD4u         /* s32: fused displacement */
#define CP_IBIS_AX_SAT_OFF         0x188u        /* u32: hardware saturation flag */
#define CP_IBIS_AX_TICK_OFF        0x190u        /* u8 : monotonic CP tick */

#define IBIS_HALL_FULL_SCALE       2048u         /* 1 << 11 (cpapp-b 0x00a6a4c4 returns 11) */
#define IBIS_ZONE_GREEN_MAX        65u           /* Green  <= 65% */
#define IBIS_ZONE_YELLOW_MAX       90u           /* Yellow 66..90%, Red > 90% */
#define IBIS_ZOOM_PILL_MS          1500u         /* 1.5 s transient Zoom Focal-Length pill */
#define IBIS_TICK_MS               16u           /* ~60 Hz damped stability sampling */

/* 4 Menu Modes on exclusive dead donor leaf 0x05AB8B50 (aliases 2744..2747) */
typedef enum {
    IBIS_MODE_OFF       = 0, /* Row 0 (2744): "Off" */
    IBIS_MODE_AUTO_15   = 1, /* Row 1 (2745): "Auto <=1/15s" */
    IBIS_MODE_ALWAYS_ON = 2, /* Row 2 (2746): "Always On" */
    IBIS_MODE_ZOOM_ONLY = 3, /* Row 3 (2747): "Zoom Pill Only" */
    IBIS_MODE_COUNT     = 4
} ibis_mode_t;

typedef enum {
    IBIS_ZONE_GREEN  = 0,
    IBIS_ZONE_YELLOW = 1,
    IBIS_ZONE_RED    = 2
} ibis_zone_t;

/* Raw parsed CP Hall-sensor telemetry sample (read-only DMA) */
typedef struct {
    ib_i16 hall_x;
    ib_i16 hall_y;
    ib_i16 hall_roll;
    ib_u16 mode_word;
    ib_u32 stroke_limit; /* 2048 - margin */
    ib_u32 sat_x;
    ib_u32 sat_y;
    ib_u8  tick_x;
    ib_u8  tick_y;
    ib_u8  valid;
    ib_u8  pad0;
} ibis_cp_raw_t;

/* 60 Hz damped filter + transient zoom-pill state */
typedef struct {
    ib_i32 x_q8;          /* damped normalized X in [-25600..+25600] (-100%..+100% Q8) */
    ib_i32 y_q8;          /* damped normalized Y in [-25600..+25600] */
    ib_i32 roll_q8;       /* damped normalized Roll in [-25600..+25600] */
    ib_u32 util_q8;       /* damped stroke utilization [0..25600] (0..100% Q8) */
    ib_u32 util_pct;      /* rounded 0..100% */
    ib_u32 zone;          /* IBIS_ZONE_GREEN / YELLOW / RED */
    ib_u32 hw_sat;        /* 1 if CP hardware saturation bit triggered */
    ib_u32 ibis_visible;  /* 1 if IBIS stability meter should draw this frame */

    ib_u32 zoom_inited;
    ib_u32 last_focal_mm; /* last observed focal length in whole mm */
    ib_u32 pill_focal_mm; /* focal length shown in transient pill */
    ib_i32 zoom_dir;      /* +1 tele, -1 wide, 0 neutral */
    ib_u64 pill_until_ms; /* monotonic expiry timestamp (1500 ms window) */
    ib_u32 zoom_visible;  /* 1 while transient 1.5 s zoom pill active */
    ib_u32 zoom_rem_pct;  /* 0..100 remaining countdown progress */
    ib_u32 zoom_triggers;
} ibis_filter_t;

/* Clean 64-byte Peer Telemetry Block at H.data + 0x0080 (IBIS_PEER_DATA_OFF) */
typedef struct {
    ib_u32 magic;         /* +0x00: IBIS_MAGIC ('IBIS') */
    ib_u32 version;       /* +0x04: 1u */
    ib_u32 mode;          /* +0x08: ibis_mode_t (0..3) */
    ib_u32 util_pct;      /* +0x0c: 0..100 damped stroke headroom used */
    ib_u32 zone;          /* +0x10: 0=Green, 1=Yellow, 2=Red */
    ib_i16 norm_x_pct;    /* +0x14: -100..+100 damped X */
    ib_i16 norm_y_pct;    /* +0x16: -100..+100 damped Y */
    ib_i16 norm_roll_pct; /* +0x18: -100..+100 damped Roll */
    ib_u16 hw_sat;        /* +0x1a: 1 if CP hardware sat flag set */
    ib_u32 ibis_visible;  /* +0x1c: 1 when stability gauge active */
    ib_u32 zoom_visible;  /* +0x20: 1 during transient 1.5 s zoom pill */
    ib_u32 zoom_mm;       /* +0x24: integer focal length mm (e.g. 35, 70) */
    ib_u32 zoom_rem_pct;  /* +0x28: 0..100 remaining pill lifetime */
    ib_u32 shutter_num;   /* +0x2c: latest AP shutter numerator */
    ib_u32 shutter_den;   /* +0x30: latest AP shutter denominator */
    ib_u32 seq;           /* +0x34: monotonic publish counter */
    ib_u32 reserved[2];   /* +0x38..+0x3f */
} ibis_peer_snap_t;

_Static_assert(sizeof(ibis_peer_snap_t) == 0x40u, "ibis_peer_snap_t must be 64 bytes");
_Static_assert(__builtin_offsetof(ibis_peer_snap_t, magic)        == 0x00u, "peer.magic");
_Static_assert(__builtin_offsetof(ibis_peer_snap_t, util_pct)     == 0x0cu, "peer.util_pct");
_Static_assert(__builtin_offsetof(ibis_peer_snap_t, zone)         == 0x10u, "peer.zone");
_Static_assert(__builtin_offsetof(ibis_peer_snap_t, ibis_visible) == 0x1cu, "peer.ibis_visible");
_Static_assert(__builtin_offsetof(ibis_peer_snap_t, zoom_visible) == 0x20u, "peer.zoom_visible");
_Static_assert(__builtin_offsetof(ibis_peer_snap_t, zoom_mm)      == 0x24u, "peer.zoom_mm");

/* =========================================================================
 * 1. Pure-Integer Fixed-Point & CP Struct Decoders (0 FP!)
 * ========================================================================= */
static inline ib_u16 ib_rd16_le(const ib_u8 *p) { return (ib_u16)p[0] | ((ib_u16)p[1] << 8u); }
static inline ib_u32 ib_rd32_le(const ib_u8 *p) {
    return (ib_u32)p[0] | ((ib_u32)p[1] << 8u) | ((ib_u32)p[2] << 16u) | ((ib_u32)p[3] << 24u);
}

static inline ib_u32 ibis_isqrt_u32(ib_u32 v) {
    ib_u32 res = 0u, bit = 1u << 30u;
    while (bit > v) bit >>= 2u;
    while (bit != 0u) {
        if (v >= res + bit) { v -= res + bit; res = (res >> 1u) + bit; }
        else res >>= 1u;
        bit >>= 2u;
    }
    return res;
}

static inline ib_u32 ibis_abs_i32(ib_i32 v) {
    return (v < 0) ? ((ib_u32)(-(v + 1)) + 1u) : (ib_u32)v;
}

/* Decode Ver. 2.01 CP IBIS telemetry from the 3 read-only DMA buffers */
static inline void ibis_decode_cp_buffers(const ib_u8 cfg_buf[CP_IBIS_CFG_DMA_LEN],
                                          const ib_u8 xy_buf[CP_IBIS_XY_DMA_LEN],
                                          const ib_u8 roll_buf[CP_IBIS_ROLL_DMA_LEN],
                                          ibis_cp_raw_t *out) {
    out->mode_word = ib_rd16_le(cfg_buf + CP_IBIS_CFG_MODE_OFF);
    ib_u32 margin  = (ib_u32)cfg_buf[CP_IBIS_CFG_MARGIN_OFF];
    ib_u32 lim     = (margin < 1536u) ? (IBIS_HALL_FULL_SCALE - margin) : 512u;
    if (lim < 512u) lim = 512u;
    out->stroke_limit = lim;

    const ib_u8 *ax0 = xy_buf + CP_IBIS_AX0_OFF;
    const ib_u8 *ax1 = xy_buf + CP_IBIS_AX1_OFF;
    out->hall_x    = (ib_i16)ib_rd16_le(ax0 + CP_IBIS_AX_HALL_OFF);
    out->hall_y    = (ib_i16)ib_rd16_le(ax1 + CP_IBIS_AX_HALL_OFF);
    out->sat_x     = (ib_rd32_le(ax0 + CP_IBIS_AX_SAT_OFF) != 0u) ? 1u : 0u;
    out->sat_y     = (ib_rd32_le(ax1 + CP_IBIS_AX_SAT_OFF) != 0u) ? 1u : 0u;
    out->tick_x    = ax0[CP_IBIS_AX_TICK_OFF];
    out->tick_y    = ax1[CP_IBIS_AX_TICK_OFF];
    out->hall_roll = (ib_i16)ib_rd16_le(roll_buf + CP_IBIS_ROLL_HALL_OFF);
    out->valid     = 1u;
    out->pad0      = 0u;
}

/* Auto-show shutter speed gate: strictly active at shutter <= 1/15 s (sn / sd >= 1 / 15 -> sn*15 >= sd) */
static inline ib_u32 ibis_shutter_is_slow(ib_u32 sn, ib_u32 sd) {
    if (sn == 0u || sd == 0u) return 0u;
    return ((ib_u64)sn * 15ULL >= (ib_u64)sd) ? 1u : 0u;
}

/* Classify utilization into exact Green (<=65%), Yellow (66..90%), Red (>90%) zones */
static inline ib_u32 ibis_classify_zone(ib_u32 util_pct) {
    if (util_pct <= IBIS_ZONE_GREEN_MAX)  return (ib_u32)IBIS_ZONE_GREEN;
    if (util_pct <= IBIS_ZONE_YELLOW_MAX) return (ib_u32)IBIS_ZONE_YELLOW;
    return (ib_u32)IBIS_ZONE_RED;
}

static inline ib_i32 ibis_clamp_pct_q8(ib_i32 v) {
    if (v >  25600) return  25600;
    if (v < -25600) return -25600;
    return v;
}

/* Update 60 Hz damped IBIS stroke headroom + 1.5 s transient Zoom Focal-Length pill */
static inline void ibis_filter_step(ibis_filter_t *f, ib_u32 mode, ib_u64 now_ms,
                                    ib_u32 shut_num, ib_u32 shut_den, ib_u32 focal_mm_x10,
                                    const ibis_cp_raw_t *cp) {
    /* 1. Transient 1.5 s Zoom Focal-Length Pill (active in modes 1, 2, 3) */
    if (mode != (ib_u32)IBIS_MODE_OFF && focal_mm_x10 >= 40u && focal_mm_x10 <= 20000u) {
        ib_u32 mm = (focal_mm_x10 + 5u) / 10u;
        if (!f->zoom_inited) {
            f->zoom_inited   = 1u;
            f->last_focal_mm = mm;
            f->pill_focal_mm = mm;
        } else if (mm != f->last_focal_mm) {
            f->zoom_dir      = (mm > f->last_focal_mm) ? 1 : -1;
            f->last_focal_mm = mm;
            f->pill_focal_mm = mm;
            f->pill_until_ms = now_ms + (ib_u64)IBIS_ZOOM_PILL_MS;
            f->zoom_triggers++;
        }
    }
    if (mode != (ib_u32)IBIS_MODE_OFF && f->pill_until_ms > now_ms) {
        ib_u64 rem = f->pill_until_ms - now_ms;
        f->zoom_visible = 1u;
        f->zoom_rem_pct = (ib_u32)((rem * 100ULL) / (ib_u64)IBIS_ZOOM_PILL_MS);
        if (f->zoom_rem_pct > 100u) f->zoom_rem_pct = 100u;
    } else {
        f->zoom_visible = 0u;
        f->zoom_rem_pct = 0u;
    }

    /* 2. IBIS stability gauge visibility gate */
    ib_u32 want_ibis = 0u;
    if (mode == (ib_u32)IBIS_MODE_ALWAYS_ON) want_ibis = 1u;
    else if (mode == (ib_u32)IBIS_MODE_AUTO_15) want_ibis = ibis_shutter_is_slow(shut_num, shut_den);
    f->ibis_visible = want_ibis;

    if (!want_ibis || !cp || !cp->valid) {
        if (!want_ibis) {
            f->x_q8 = 0; f->y_q8 = 0; f->roll_q8 = 0;
            f->util_q8 = 0u; f->util_pct = 0u;
            f->zone = (ib_u32)IBIS_ZONE_GREEN; f->hw_sat = 0u;
        }
        return;
    }

    ib_u32 lim = (cp->stroke_limit >= 512u) ? cp->stroke_limit : IBIS_HALL_FULL_SCALE;
    ib_i32 nx_q8 = ibis_clamp_pct_q8(((ib_i32)cp->hall_x    * 25600) / (ib_i32)lim);
    ib_i32 ny_q8 = ibis_clamp_pct_q8(((ib_i32)cp->hall_y    * 25600) / (ib_i32)lim);
    ib_i32 nr_q8 = ibis_clamp_pct_q8(((ib_i32)cp->hall_roll * 25600) / (ib_i32)lim);

    ib_u32 ax = ibis_abs_i32((ib_i32)cp->hall_x);
    ib_u32 ay = ibis_abs_i32((ib_i32)cp->hall_y);
    ib_u32 ar = ibis_abs_i32((ib_i32)cp->hall_roll);
    ib_u32 rad = ibis_isqrt_u32(ax * ax + ay * ay);
    ib_u32 peak_counts = (rad > ar) ? rad : ar;
    ib_u32 raw_util_q8 = (peak_counts * 25600u + (lim >> 1u)) / lim;
    if (raw_util_q8 > 25600u || cp->sat_x || cp->sat_y) raw_util_q8 = 25600u;

    /* 60 Hz critically damped asymmetric EMA: fast attack (1/3), smooth release (1/6) */
    f->x_q8    += (nx_q8 - f->x_q8) / 3;
    f->y_q8    += (ny_q8 - f->y_q8) / 3;
    f->roll_q8 += (nr_q8 - f->roll_q8) / 4;

    if (raw_util_q8 >= f->util_q8) {
        f->util_q8 += (raw_util_q8 - f->util_q8 + 1u) / 3u;
    } else {
        f->util_q8 -= (f->util_q8 - raw_util_q8 + 2u) / 6u;
    }
    if (f->util_q8 > 25600u) f->util_q8 = 25600u;

    f->util_pct = (f->util_q8 + 128u) >> 8u;
    if (f->util_pct > 100u) f->util_pct = 100u;
    f->hw_sat = (cp->sat_x || cp->sat_y) ? 1u : 0u;
    f->zone   = ibis_classify_zone(f->util_pct);
}

/* =========================================================================
 * 2. Porter-Duff UNDER OffBitmap Renderer (640x480 LCD & 1024x768 EVF Safe!)
 * ========================================================================= */
static inline ib_u16 ib_under_rgba4444(ib_u16 dst, ib_u16 src) {
    ib_u32 sa = (ib_u32)(src & 0xFu);
    if (sa == 0u) return dst;
    ib_u32 da = (ib_u32)(dst & 0xFu);
    if (da == 0u) return src;
    if (da == 15u) return dst;
    ib_u32 inv = 15u - da;
    ib_u32 wd = da * 15u, ws = sa * inv, oa = wd + ws;
    if (oa == 0u) return 0u;
    ib_u32 h = oa >> 1u;
    ib_u32 r = (((dst >> 12u) & 0xFu) * wd + ((src >> 12u) & 0xFu) * ws + h) / oa;
    ib_u32 g = (((dst >>  8u) & 0xFu) * wd + ((src >>  8u) & 0xFu) * ws + h) / oa;
    ib_u32 b = (((dst >>  4u) & 0xFu) * wd + ((src >>  4u) & 0xFu) * ws + h) / oa;
    ib_u32 a = (oa + 7u) / 15u;
    if (r > 15u) r = 15u; if (g > 15u) g = 15u; if (b > 15u) b = 15u; if (a > 15u) a = 15u;
    return (ib_u16)((r << 12u) | (g << 8u) | (b << 4u) | a);
}

static inline ib_u32 ib_under_abgr8888(ib_u32 dst, ib_u16 src) {
    ib_u32 sa4 = (ib_u32)(src & 0xFu);
    if (sa4 == 0u) return dst;
    ib_u32 da = (dst >> 24u) & 0xFFu;
    if (da == 255u) return dst;
    ib_u32 sr = ((ib_u32)((src >> 12u) & 0xFu)) * 17u;
    ib_u32 sg = ((ib_u32)((src >>  8u) & 0xFu)) * 17u;
    ib_u32 sb = ((ib_u32)((src >>  4u) & 0xFu)) * 17u;
    ib_u32 sa = sa4 * 17u;
    if (da == 0u) return (sa << 24u) | (sb << 16u) | (sg << 8u) | sr;
    ib_u32 inv = 255u - da;
    ib_u32 wd = da * 255u, ws = sa * inv, oa = wd + ws;
    if (oa == 0u) return 0u;
    ib_u32 h = oa >> 1u;
    ib_u32 r = ((dst & 0xFFu) * wd + sr * ws + h) / oa;
    ib_u32 g = (((dst >> 8u) & 0xFFu) * wd + sg * ws + h) / oa;
    ib_u32 b = (((dst >> 16u) & 0xFFu) * wd + sb * ws + h) / oa;
    ib_u32 a = (oa + 127u) / 255u;
    if (r > 255u) r = 255u; if (g > 255u) g = 255u; if (b > 255u) b = 255u; if (a > 255u) a = 255u;
    return (a << 24u) | (b << 16u) | (g << 8u) | r;
}

static inline void ib_put_px(void *dst, ib_u32 bw, ib_u32 bh, ib_u32 rowpx, ib_u32 fmt,
                             ib_i32 x, ib_i32 y, ib_u16 px16) {
    if (x < 0 || y < 0 || (ib_u32)x >= bw || (ib_u32)y >= bh) return;
    ib_u32 top_lim = (bh >= 460u) ? 48u : 24u;
    ib_u32 bot_lim = (bh >= 460u) ? (bh - 48u) : (bh - 24u);
    if ((ib_u32)y < top_lim || (ib_u32)y >= bot_lim) return;
    if (fmt == 1u) {
        ib_u16 *p = (ib_u16 *)dst + (ib_u32)y * rowpx + (ib_u32)x;
        *p = ib_under_rgba4444(*p, px16);
    } else if (fmt == 2u) {
        ib_u32 *p = (ib_u32 *)dst + (ib_u32)y * rowpx + (ib_u32)x;
        *p = ib_under_abgr8888(*p, px16);
    }
}

static inline ib_u32 ib_glyph_idx(char ch) {
    ib_u8 c = (ib_u8)ch;
    if (c >= (ib_u8)'0' && c <= (ib_u8)'9') return 1u + (ib_u32)(c - (ib_u8)'0');
    if (c == (ib_u8)'I') return 11u;
    if (c == (ib_u8)'B') return 12u;
    if (c == (ib_u8)'S') return 13u;
    if (c == (ib_u8)'Z') return 14u;
    if (c == (ib_u8)'O') return 15u;
    if (c == (ib_u8)'M') return 16u;
    if (c == (ib_u8)'%') return 17u;
    if (c == (ib_u8)'+') return 18u;
    if (c == (ib_u8)'-') return 19u;
    return 0u;
}

static inline void ib_draw_text(void *dst, ib_u32 bw, ib_u32 bh, ib_u32 rowpx, ib_u32 fmt,
                                ib_i32 x0, ib_i32 y0, const char *s, ib_u16 col16) {
    static const ib_u8 k_font[20][7] = {
        { 0x00,0x00,0x00,0x00,0x00,0x00,0x00 }, /* 0: ' ' */
        { 0x0E,0x11,0x13,0x15,0x19,0x11,0x0E }, /* 1: '0' */
        { 0x04,0x0C,0x04,0x04,0x04,0x04,0x0E }, /* 2: '1' */
        { 0x0E,0x11,0x01,0x06,0x08,0x10,0x1F }, /* 3: '2' */
        { 0x0E,0x11,0x01,0x06,0x01,0x11,0x0E }, /* 4: '3' */
        { 0x02,0x06,0x0A,0x12,0x1F,0x02,0x02 }, /* 5: '4' */
        { 0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E }, /* 6: '5' */
        { 0x06,0x08,0x10,0x1E,0x11,0x11,0x0E }, /* 7: '6' */
        { 0x1F,0x01,0x02,0x04,0x08,0x08,0x08 }, /* 8: '7' */
        { 0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E }, /* 9: '8' */
        { 0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C }, /* 10: '9' */
        { 0x0E,0x04,0x04,0x04,0x04,0x04,0x0E }, /* 11: 'I' */
        { 0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E }, /* 12: 'B' */
        { 0x0E,0x11,0x10,0x0E,0x01,0x11,0x0E }, /* 13: 'S' */
        { 0x1F,0x01,0x02,0x04,0x08,0x10,0x1F }, /* 14: 'Z' */
        { 0x0E,0x11,0x11,0x11,0x11,0x11,0x0E }, /* 15: 'O' */
        { 0x11,0x1B,0x15,0x15,0x11,0x11,0x11 }, /* 16: 'M' */
        { 0x19,0x1A,0x02,0x04,0x08,0x0B,0x13 }, /* 17: '%' */
        { 0x00,0x04,0x04,0x1F,0x04,0x04,0x00 }, /* 18: '+' */
        { 0x00,0x00,0x00,0x1F,0x00,0x00,0x00 }  /* 19: '-' */
    };
    ib_i32 cx = x0;
    for (ib_u32 i = 0u; s[i] != '\0' && i < 24u; i++, cx += 6) {
        ib_u32 gi = ib_glyph_idx(s[i]);
        for (ib_u32 r = 0u; r < 7u; r++) {
            ib_u8 bits = k_font[gi][r];
            for (ib_u32 c = 0u; c < 5u; c++) {
                if ((bits & (0x10u >> c)) != 0u) {
                    ib_put_px(dst, bw, bh, rowpx, fmt, cx + (ib_i32)c, y0 + (ib_i32)r, col16);
                }
            }
        }
    }
}

static inline void ib_u32_to_str(char *dst, ib_u32 v, const char *suf) {
    char tmp[12]; ib_u32 n = 0u, p = 0u;
    if (v == 0u) tmp[n++] = '0';
    else while (v > 0u && n < 10u) { tmp[n++] = (char)('0' + (v % 10u)); v /= 10u; }
    while (n > 0u) dst[p++] = tmp[--n];
    while (suf && *suf) dst[p++] = *suf++;
    dst[p] = '\0';
}

/* Render IBIS Stability Widget (lower-left safe zone) + Transient 1.5 s Zoom Pill (top-center safe zone) */
static inline ib_u32 ibis_draw_offbitmap(void *dst, ib_u32 bw, ib_u32 bh, ib_u32 rowpx, ib_u32 fmt,
                                         const ibis_peer_snap_t *st) {
    if (!dst || !st || bw < 320u || bh < 240u || rowpx < bw || (fmt != 1u && fmt != 2u)) return 0u;
    if (!st->ibis_visible && !st->zoom_visible) return 0u;

    const ib_u16 k_glass = 0x111Cu;
    const ib_u16 k_white = 0xFFFFu;
    const ib_u16 k_dim   = 0x666Bu;
    const ib_u16 k_zone_col[3] = {
        0x1ECFu, /* Green  <= 65% (#10C890) */
        0xFA2Fu, /* Yellow 66..90% (#F5A623) */
        0xF35Fu  /* Red    >  90% (#F43F5E) */
    };

    /* 1. Damped IBIS Stroke Headroom Widget (compact lower-left card: x=18..146, y=bh-106..bh-60) */
    if (st->ibis_visible) {
        ib_u32 z = (st->zone <= 2u) ? st->zone : 2u;
        ib_u16 acc = k_zone_col[z];
        ib_i32 bx0 = 18;
        ib_i32 by0 = (bh >= 460u) ? ((ib_i32)bh - 106) : ((ib_i32)bh - 74);
        ib_i32 bw_box = 128, bh_box = 44;

        for (ib_i32 dy = 0; dy < bh_box; dy++) {
            for (ib_i32 dx = 0; dx < bw_box; dx++) {
                if ((dy == 0 || dy == bh_box - 1) && (dx == 0 || dx == bw_box - 1)) continue;
                int border = (dy == 0 || dy == bh_box - 1 || dx == 0 || dx == bw_box - 1);
                ib_put_px(dst, bw, bh, rowpx, fmt, bx0 + dx, by0 + dy, border ? acc : k_glass);
            }
        }
        /* Left 34x34 2D Hall crosshair box centered at (cx, cy) */
        ib_i32 cx = bx0 + 22, cy = by0 + 22;
        for (ib_i32 k = -15; k <= 15; k++) {
            ib_put_px(dst, bw, bh, rowpx, fmt, cx + k, cy, k_dim);
            ib_put_px(dst, bw, bh, rowpx, fmt, cx, cy + k, k_dim);
            ib_put_px(dst, bw, bh, rowpx, fmt, cx + k, cy - 15, k_dim);
            ib_put_px(dst, bw, bh, rowpx, fmt, cx + k, cy + 15, k_dim);
            ib_put_px(dst, bw, bh, rowpx, fmt, cx - 15, cy + k, k_dim);
            ib_put_px(dst, bw, bh, rowpx, fmt, cx + 15, cy + k, k_dim);
        }
        /* 65% safe inner reference box (+/- 10 px) */
        for (ib_i32 k = -10; k <= 10; k++) {
            ib_put_px(dst, bw, bh, rowpx, fmt, cx + k, cy - 10, 0x1869u);
            ib_put_px(dst, bw, bh, rowpx, fmt, cx + k, cy + 10, 0x1869u);
            ib_put_px(dst, bw, bh, rowpx, fmt, cx - 10, cy + k, 0x1869u);
            ib_put_px(dst, bw, bh, rowpx, fmt, cx + 10, cy + k, 0x1869u);
        }
        /* Live damped XY displacement dot (5x5 cross) */
        ib_i32 px = cx + ((ib_i32)st->norm_x_pct * 14) / 100;
        ib_i32 py = cy + ((ib_i32)st->norm_y_pct * 14) / 100;
        for (ib_i32 dy = -2; dy <= 2; dy++) {
            for (ib_i32 dx = -2; dx <= 2; dx++) {
                if (dx * dx + dy * dy <= 5) {
                    ib_put_px(dst, bw, bh, rowpx, fmt, px + dx, py + dy, acc);
                }
            }
        }
        /* Right half: "IBIS" + "XX%" + stroke bar */
        ib_draw_text(dst, bw, bh, rowpx, fmt, bx0 + 46, by0 + 7, "IBIS", k_white);
        char ptxt[12];
        ib_u32_to_str(ptxt, (st->util_pct <= 100u) ? st->util_pct : 100u, "%");
        ib_draw_text(dst, bw, bh, rowpx, fmt, bx0 + 82, by0 + 7, ptxt, acc);

        ib_i32 bar_x = bx0 + 46, bar_y = by0 + 22, bar_w = 72, bar_h = 8;
        ib_i32 fill_w = (ib_i32)(((st->util_pct <= 100u ? st->util_pct : 100u) * (ib_u32)bar_w) / 100u);
        for (ib_i32 dy = 0; dy < bar_h; dy++) {
            for (ib_i32 dx = 0; dx < bar_w; dx++) {
                ib_u16 c = (dx < fill_w) ? acc : 0x222Au;
                ib_put_px(dst, bw, bh, rowpx, fmt, bar_x + dx, bar_y + dy, c);
            }
        }
        /* 65% and 90% hairline tick marks on bar */
        for (ib_i32 dy = -1; dy <= bar_h; dy++) {
            ib_put_px(dst, bw, bh, rowpx, fmt, bar_x + (bar_w * 65) / 100, bar_y + dy, k_white);
            ib_put_px(dst, bw, bh, rowpx, fmt, bar_x + (bar_w * 90) / 100, bar_y + dy, k_white);
        }
    }

    /* 2. Transient 1.5 s Zoom Focal-Length Pill (top-center safe zone y = 54..74) */
    if (st->zoom_visible && st->zoom_mm >= 4u && st->zoom_mm <= 2000u) {
        char ztxt[20];
        ztxt[0] = 'Z'; ztxt[1] = 'O'; ztxt[2] = 'O'; ztxt[3] = 'M'; ztxt[4] = ' ';
        ib_u32_to_str(ztxt + 5, st->zoom_mm, "MM");
        ib_u32 n = 0u; while (ztxt[n]) n++;
        ib_u32 pw = n * 6u + 16u, ph = 20u;
        ib_i32 px0 = (ib_i32)((bw - pw) / 2u);
        ib_i32 py0 = (bh >= 460u) ? 54 : 28;
        ib_u16 zacc = 0x3CEFu; /* Crisp Cinema Cyan */
        ib_u32 prog_w = (pw > 4u) ? (((pw - 4u) * st->zoom_rem_pct) / 100u) : 0u;
        for (ib_u32 dy = 0u; dy < ph; dy++) {
            for (ib_u32 dx = 0u; dx < pw; dx++) {
                if ((dy == 0u || dy == ph - 1u) && (dx == 0u || dx == pw - 1u)) continue;
                int border = (dy == 0u || dy == ph - 1u || dx == 0u || dx == pw - 1u);
                ib_u16 c = border ? zacc : k_glass;
                if (dy == ph - 2u && dx >= 2u && dx < 2u + prog_w) c = zacc;
                ib_put_px(dst, bw, bh, rowpx, fmt, px0 + (ib_i32)dx, py0 + (ib_i32)dy, c);
            }
        }
        ib_draw_text(dst, bw, bh, rowpx, fmt, px0 + 8, py0 + 6, ztxt, k_white);
    }

    return 1u;
}

#ifdef __cplusplus
}
#endif

#endif /* WAVE33_IBIS_ASSIST_CORE_H */
