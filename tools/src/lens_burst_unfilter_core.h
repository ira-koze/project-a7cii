/*
 * lens_burst_unfilter_core.h -- Wave 33 Deliverable 3: Opt-In 3rd-Party Lens
 *                               Unfilter (0xC000) + 12-Bit E-Shutter Continuous
 *                               Burst Uncap (`lens_burst_unfilter_c2_v1`)
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01, CXD90057 CP + IMX710)
 *
 * Pure integer, freestanding, zero-FP transactional CP RAM state machine shared
 * identically between Host x86_64 tests, WSL2 QEMU AArch64 tests, and the
 * freestanding ARMv8.0-A L37 PIC runtime block.
 *
 * Ver. 2.01 `cpapp-b.bin` Disassembly-Proven Volatile CP RAM Targets (0 B RX cave!):
 *   1. 3rd-Party Lens Filter (`cp_Mount_IsModelIdFiltered` @ 0x00A98FE8 / getter 0x00A9902A):
 *      - Line A: 0x01211300 (64 B), byte +0x17 = 0x01211317 (`bypass_mode`: 0=stock, 2=Sony
 *        built-in bypass branch `0x00A99002: cbnz r2, #0xA99028`, leaving active flag = 0).
 *      - Line B: 0x01B1AD00 (64 B), byte +0x1D = 0x01B1AD1D (`filtered_flag`: 0=unfiltered,
 *        read by all 12 callers of 0x00A9902A across E-mount capability scrubbers & AF-C
 *        burst/protocol feature gates 0x404E26, 0x407A22, 0xA92002, 0xA92176).
 *   2. 12-Bit E-Shutter Continuous Burst (`CaptureUtilityCommon` @ 0x004A0264 &
 *      `CaptureUtilityNextCapExclusion` @ 0x004AD080..0x004AD3E2):
 *      - Silicon Readout (`cpapp:0x00DEA154`, 72 MHz pixel/line clock):
 *          Mode [8] 0x00A100 (33 MP FF 12-bit Continuous): HMAX=488, VMAX=4894 -> 33.170 ms (30.15 fps)
 *          Mode [7] 0x00A000 (33 MP FF 14-bit Still):      HMAX=1042, VMAX=4894 -> 70.827 ms (14.12 fps)
 *      - Writable CP RAM Interval Table (ptr table @ 0x0110F588, populated from BK 0x000300AF):
 *          Line C: 0x01AC56C0 (64 B), bytes +0x16..+0x17 = 0x01AC56D6..0x01AC56D7
 *          (`r6 == 0` Electronic Shutter `Hi+` interval in ms, stock = 100 ms = 10.0 fps).
 *          Mechanical / EFCS / Flash (`r6 = 1..3`, 0x01AC56E6..0x01AC5707) NEVER TOUCHED!
 *      - Hardware Safety Floor (`0x00FC4E46`): Sony always enforces
 *          `remain_time = Max(interval_base, shutter_base, imager_base, strb_comm_base)`.
 *
 * Strict Safety: 0 NVRAM, 0 NAND, 0 paid licenses, 0 CP RX cave, 0 AP RX cave,
 * exact boot-byte snapshot + readback verify + rollback on partial DMA failure +
 * bit-exact restore on plain "Off" and Level 38 Put-Back!
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef LENS_BURST_UNFILTER_CORE_H
#define LENS_BURST_UNFILTER_CORE_H

typedef unsigned char      lbu_u8;
typedef unsigned short     lbu_u16;
typedef unsigned int       lbu_u32;
typedef unsigned long long lbu_u64;

/* Magic 'LBUF' (0x4655424C) */
#define LBU_MAGIC                  0x4655424Cu

/* Opt-in menu choices (Row 0 strictly plain "Off") */
#define LBU_MODE_OFF               0u /* Restore exact stock bytes on all 3 CP lines */
#define LBU_MODE_UNFILT_ONLY       1u /* 0xC000 3rd-party lens unfilter only         */
#define LBU_MODE_ESHUT_12FPS       2u /* 12-bit E-Shutter Hi+ 83 ms (12.05 fps) only */
#define LBU_MODE_ESHUT_15FPS       3u /* 12-bit E-Shutter Hi+ 67 ms (14.93 fps) only */
#define LBU_MODE_UNFILT_15FPS      4u /* 0xC000 unfilter + 15 fps 12-bit E-Shutter   */
#define LBU_NCHOICES               5u

/* Strictly fenced 64-byte aligned CP RAM cache lines (Ver. 2.01 cpapp-b.bin) */
#define LBU_CP_LINE_BYPASS_ADDR    0x01211300ULL /* +0x17 = 0x01211317 */
#define LBU_CP_LINE_BYPASS_OFF     0x17u
#define LBU_CP_LINE_FILT_ADDR      0x01B1AD00ULL /* +0x1D = 0x01B1AD1D */
#define LBU_CP_LINE_FILT_OFF       0x1Du
#define LBU_CP_LINE_BURST_ADDR     0x01AC56C0ULL /* +0x16..+0x17 = 0x01AC56D6..0x01AC56D7 */
#define LBU_CP_LINE_BURST_OFF0     0x16u
#define LBU_CP_LINE_BURST_OFF1     0x17u

/* CP RAM values */
#define LBU_BYPASS_ON_VAL          2u   /* hits `0x00A99002: cbnz r2, #0xA99028` */
#define LBU_ESHUT_12FPS_MS         83u  /* 1000 / 83 = 12.05 fps */
#define LBU_ESHUT_15FPS_MS         67u  /* 1000 / 67 = 14.93 fps */
#define LBU_STOCK_INTERVAL_MIN_MS  50u  /* plausibility guard before mutating Line C */
#define LBU_STOCK_INTERVAL_MAX_MS  250u

/* Error codes */
#define LBU_ERR_OK                 0u
#define LBU_ERR_ALIAS              1u
#define LBU_ERR_REC                2u
#define LBU_ERR_PLAYBACK           3u
#define LBU_ERR_SENCORE            4u
#define LBU_ERR_DMM                5u
#define LBU_ERR_DMA_RD             6u
#define LBU_ERR_DMA_WR             7u
#define LBU_ERR_SANITY             8u
#define LBU_ERR_BUSY               9u

/* IMX710 silicon constants (from Ver. 2.01 cpapp:0x00DEA154) */
#define LBU_IMX710_12BIT_READ_US   33170u /* 488 * 4894 / 72 MHz = 33.170 ms */
#define LBU_IMX710_14BIT_READ_US   70827u /* 1042 * 4894 / 72 MHz = 70.827 ms */

typedef struct lbu_dma_ops {
    int (*read_line)(void *ctx, lbu_u64 cp_addr, lbu_u8 out64[64]);
    int (*write_line_verify)(void *ctx, lbu_u64 cp_addr, const lbu_u8 in64[64]);
} lbu_dma_ops_t;

typedef struct lbu_state {
    lbu_u32 cur_mode;        /* 0..4 */
    lbu_u32 snap_valid;      /* 1 once live boot bytes are snapshotted */
    lbu_u32 saved_packed;    /* b0=bypass(0x01211317), b1=filt(0x01B1AD1D), b2=hi+0(0x01AC56D6), b3=hi+1(0x01AC56D7) */
    lbu_u32 active_packed;   /* current live packed bytes */
    lbu_u32 ok_cnt;
    lbu_u32 fail_cnt;
    lbu_u32 rollback_cnt;
    lbu_u32 dma_reads;
    lbu_u32 dma_writes;
    lbu_u32 last_err;
} lbu_state_t;

static inline lbu_u32 lbu_pack4(lbu_u8 b0, lbu_u8 b1, lbu_u8 b2, lbu_u8 b3) {
    return (lbu_u32)b0 | ((lbu_u32)b1 << 8u) | ((lbu_u32)b2 << 16u) | ((lbu_u32)b3 << 24u);
}

static inline lbu_u8 lbu_b0(lbu_u32 p) { return (lbu_u8)(p & 0xFFu); }
static inline lbu_u8 lbu_b1(lbu_u32 p) { return (lbu_u8)((p >> 8u) & 0xFFu); }
static inline lbu_u8 lbu_b2(lbu_u32 p) { return (lbu_u8)((p >> 16u) & 0xFFu); }
static inline lbu_u8 lbu_b3(lbu_u32 p) { return (lbu_u8)((p >> 24u) & 0xFFu); }

static inline int lbu_mode_wants_unfilter(lbu_u32 mode) {
    return (mode == LBU_MODE_UNFILT_ONLY || mode == LBU_MODE_UNFILT_15FPS) ? 1 : 0;
}

static inline lbu_u8 lbu_mode_burst_ms(lbu_u32 mode, lbu_u8 saved_ms) {
    if (mode == LBU_MODE_ESHUT_12FPS) return (lbu_u8)LBU_ESHUT_12FPS_MS;
    if (mode == LBU_MODE_ESHUT_15FPS || mode == LBU_MODE_UNFILT_15FPS) return (lbu_u8)LBU_ESHUT_15FPS_MS;
    return saved_ms;
}

static inline void lbu_compute_targets(lbu_u32 mode, lbu_u32 saved_packed,
                                       lbu_u8 *out_bypass, lbu_u8 *out_filt,
                                       lbu_u8 *out_ms0, lbu_u8 *out_ms1) {
    lbu_u8 sb = lbu_b0(saved_packed);
    lbu_u8 sf = lbu_b1(saved_packed);
    lbu_u8 s0 = lbu_b2(saved_packed);
    lbu_u8 s1 = lbu_b3(saved_packed);

    if (mode >= LBU_NCHOICES || mode == LBU_MODE_OFF) {
        *out_bypass = sb;
        *out_filt   = sf;
        *out_ms0    = s0;
        *out_ms1    = s1;
        return;
    }
    if (lbu_mode_wants_unfilter(mode)) {
        *out_bypass = (lbu_u8)LBU_BYPASS_ON_VAL;
        *out_filt   = 0u;
    } else {
        *out_bypass = sb;
        *out_filt   = sf;
    }
    *out_ms0 = lbu_mode_burst_ms(mode, s0);
    *out_ms1 = lbu_mode_burst_ms(mode, s1);
}

/*
 * Exact integer model of Sony Ver. 2.01 `CaptureUtilityNextCapExclusion` (`0x00FC4E46`):
 *   remain_ms = Max(interval_ms, shutter_ms, imager_readout_ms, flash_comm_ms)
 * Proves why lowering E-Shutter Hi+ interval to 83 ms / 67 ms safely unlocks 12-15 fps
 * on 12-bit continuous RAW/JPEG (33.17 ms readout + ~15 ms pipe = ~48 ms) while
 * automatically self-limiting in 14-bit RAW (70.83 ms readout) or slow shutter speeds.
 */
static inline lbu_u32 lbu_effective_interval_ms(lbu_u32 interval_ms, lbu_u32 shutter_ms,
                                                lbu_u32 imager_ms, lbu_u32 flash_ms) {
    lbu_u32 m = interval_ms;
    if (shutter_ms > m) m = shutter_ms;
    if (imager_ms  > m) m = imager_ms;
    if (flash_ms   > m) m = flash_ms;
    return m;
}

static inline lbu_u32 lbu_effective_fps_x10(lbu_u32 interval_ms, lbu_u32 shutter_ms,
                                            lbu_u32 imager_ms, lbu_u32 flash_ms) {
    lbu_u32 eff = lbu_effective_interval_ms(interval_ms, shutter_ms, imager_ms, flash_ms);
    if (eff == 0u) return 0u;
    return (10000u + eff / 2u) / eff;
}

/* Exact scalar 64-byte copy (prevents any SIMD vectorization in PIC builds) */
static inline void lbu_copy64(lbu_u8 *dst, const lbu_u8 *src) {
    volatile lbu_u8 *vd = (volatile lbu_u8 *)dst;
    for (lbu_u32 i = 0u; i < 64u; i++) vd[i] = src[i];
}

/*
 * Transactional 3-line coherent CP RAM RMW + readback-verify + automatic rollback:
 *  - Reads all 3 64-byte lines first.
 *  - Snapshots live stock bytes on first call before any mutation.
 *  - Sanity-checks Line C stock interval bytes (`50..250 ms`) before ever altering burst table.
 *  - Preserves all 63 neighbor bytes on Line A, all 63 neighbor bytes on Line B, and all 62
 *    neighbor bytes (incl. Mech/EFCS/Flash `0x01AC56E6..0x01AC56FF`) on Line C verbatim!
 *  - Safe ordering:
 *      * Enabling unfilter:  write Line A (bypass=2) FIRST, then Line B (filt=0) SECOND.
 *      * Disabling unfilter: restore Line B (filt=saved) FIRST, then Line A (bypass=saved) SECOND.
 *  - On any mid-transaction write/verify error, rolls back all previously mutated lines to
 *    their pre-transaction contents so CP RAM is never left half-applied!
 */
static inline lbu_u32 lbu_apply_tx(volatile lbu_state_t *st, lbu_u32 mode,
                                   const lbu_dma_ops_t *ops, void *ctx) {
    if (mode >= LBU_NCHOICES) {
        st->last_err = LBU_ERR_ALIAS;
        st->fail_cnt++;
        return LBU_ERR_ALIAS;
    }

    lbu_u8 orig_a[64], orig_b[64], orig_c[64];
    lbu_u8 next_a[64], next_b[64], next_c[64];

    if (!ops->read_line(ctx, LBU_CP_LINE_BYPASS_ADDR, orig_a)) {
        st->last_err = LBU_ERR_DMA_RD;
        st->fail_cnt++;
        return LBU_ERR_DMA_RD;
    }
    st->dma_reads++;
    if (!ops->read_line(ctx, LBU_CP_LINE_FILT_ADDR, orig_b)) {
        st->last_err = LBU_ERR_DMA_RD;
        st->fail_cnt++;
        return LBU_ERR_DMA_RD;
    }
    st->dma_reads++;
    if (!ops->read_line(ctx, LBU_CP_LINE_BURST_ADDR, orig_c)) {
        st->last_err = LBU_ERR_DMA_RD;
        st->fail_cnt++;
        return LBU_ERR_DMA_RD;
    }
    st->dma_reads++;

    lbu_u8 cur_b0 = orig_a[LBU_CP_LINE_BYPASS_OFF];
    lbu_u8 cur_b1 = orig_b[LBU_CP_LINE_FILT_OFF];
    lbu_u8 cur_b2 = orig_c[LBU_CP_LINE_BURST_OFF0];
    lbu_u8 cur_b3 = orig_c[LBU_CP_LINE_BURST_OFF1];

    /* Snapshot exact Ver. 2.01 live boot bytes on first transition */
    lbu_u32 saved = st->saved_packed;
    if (!st->snap_valid) {
        /* If mode touches burst table, verify live boot interval bytes are in sane [50..250 ms] */
        if (mode == LBU_MODE_ESHUT_12FPS || mode == LBU_MODE_ESHUT_15FPS || mode == LBU_MODE_UNFILT_15FPS) {
            if (cur_b2 < LBU_STOCK_INTERVAL_MIN_MS || cur_b2 > LBU_STOCK_INTERVAL_MAX_MS ||
                cur_b3 < LBU_STOCK_INTERVAL_MIN_MS || cur_b3 > LBU_STOCK_INTERVAL_MAX_MS) {
                st->last_err = LBU_ERR_SANITY;
                st->fail_cnt++;
                return LBU_ERR_SANITY;
            }
        }
        saved = lbu_pack4(cur_b0, cur_b1, cur_b2, cur_b3);
        st->saved_packed = saved;
        st->snap_valid   = 1u;
    } else if (mode == LBU_MODE_ESHUT_12FPS || mode == LBU_MODE_ESHUT_15FPS || mode == LBU_MODE_UNFILT_15FPS) {
        lbu_u8 s0 = lbu_b2(saved);
        lbu_u8 s1 = lbu_b3(saved);
        if (s0 < LBU_STOCK_INTERVAL_MIN_MS || s0 > LBU_STOCK_INTERVAL_MAX_MS ||
            s1 < LBU_STOCK_INTERVAL_MIN_MS || s1 > LBU_STOCK_INTERVAL_MAX_MS) {
            st->last_err = LBU_ERR_SANITY;
            st->fail_cnt++;
            return LBU_ERR_SANITY;
        }
    }

    lbu_u8 want_bypass = 0u, want_filt = 0u, want_ms0 = 0u, want_ms1 = 0u;
    lbu_compute_targets(mode, saved, &want_bypass, &want_filt, &want_ms0, &want_ms1);

    lbu_copy64(next_a, orig_a);
    lbu_copy64(next_b, orig_b);
    lbu_copy64(next_c, orig_c);
    next_a[LBU_CP_LINE_BYPASS_OFF] = want_bypass;
    next_b[LBU_CP_LINE_FILT_OFF]   = want_filt;
    next_c[LBU_CP_LINE_BURST_OFF0] = want_ms0;
    next_c[LBU_CP_LINE_BURST_OFF1] = want_ms1;

    int dirty_a = (want_bypass != cur_b0) ? 1 : 0;
    int dirty_b = (want_filt   != cur_b1) ? 1 : 0;
    int dirty_c = (want_ms0 != cur_b2 || want_ms1 != cur_b3) ? 1 : 0;

    int wrote_a = 0, wrote_b = 0;

    if (lbu_mode_wants_unfilter(mode)) {
        /* Enable unfilter: Line A (bypass=2) FIRST, then Line B (filt=0) SECOND */
        if (dirty_a) {
            if (!ops->write_line_verify(ctx, LBU_CP_LINE_BYPASS_ADDR, next_a)) goto fail_rb;
            st->dma_writes++;
            wrote_a = 1;
        }
        if (dirty_b) {
            if (!ops->write_line_verify(ctx, LBU_CP_LINE_FILT_ADDR, next_b)) goto fail_rb;
            st->dma_writes++;
            wrote_b = 1;
        }
    } else {
        /* Disable unfilter: restore Line B (filt=saved) FIRST, then Line A (bypass=saved) SECOND */
        if (dirty_b) {
            if (!ops->write_line_verify(ctx, LBU_CP_LINE_FILT_ADDR, next_b)) goto fail_rb;
            st->dma_writes++;
            wrote_b = 1;
        }
        if (dirty_a) {
            if (!ops->write_line_verify(ctx, LBU_CP_LINE_BYPASS_ADDR, next_a)) goto fail_rb;
            st->dma_writes++;
            wrote_a = 1;
        }
    }

    if (dirty_c) {
        if (!ops->write_line_verify(ctx, LBU_CP_LINE_BURST_ADDR, next_c)) goto fail_rb;
        st->dma_writes++;
    }

    st->cur_mode      = mode;
    st->active_packed = lbu_pack4(want_bypass, want_filt, want_ms0, want_ms1);
    st->last_err      = LBU_ERR_OK;
    st->ok_cnt++;
    return LBU_ERR_OK;

fail_rb:
    if (wrote_b) {
        (void)ops->write_line_verify(ctx, LBU_CP_LINE_FILT_ADDR, orig_b);
        st->rollback_cnt++;
    }
    if (wrote_a) {
        (void)ops->write_line_verify(ctx, LBU_CP_LINE_BYPASS_ADDR, orig_a);
        st->rollback_cnt++;
    }
    st->last_err = LBU_ERR_DMA_WR;
    st->fail_cnt++;
    return LBU_ERR_DMA_WR;
}

#endif /* LENS_BURST_UNFILTER_CORE_H */
