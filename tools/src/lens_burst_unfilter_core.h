/*
 * lens_burst_unfilter_core.h -- Wave 45 Zero-BKID Opt-In 3rd-Party Lens
 *                               Unfilter (0xC000) + 12-Bit E-Shutter Continuous
 *                               Burst Uncap (`lens_burst_unfilter_c2_v1`)
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01, CXD90057 CP + IMX710)
 *
 * Pure integer, freestanding, zero-FP transactional CP RAM state machine shared
 * identically between Host x86_64 tests, WSL2 QEMU AArch64 tests, and the
 * freestanding ARMv8.0-A L37 PIC runtime block.
 *
 * Wave 45 Zero-BKID-Mirror Architecture (0 touches to 0x01AC5644..0x01AC5743!):
 *   1. 3rd-Party Lens Filter (`cp_Mount_IsModelIdFiltered` @ 0x00A98FE8 / getter 0x00A9902A):
 *      - Line A: 0x01211300 (64 B), byte +0x17 = 0x01211317 (`bypass_mode`: 0=stock, 2=Sony
 *        built-in bypass branch `0x00A99002: cbnz r2, #0xA99028`, leaving active flag = 0).
 *      - Line B: 0x01B1AD00 (64 B), byte +0x1D = 0x01B1AD1D (`filtered_flag`: 0=unfiltered).
 *   2. 12-Bit E-Shutter Continuous Burst (`CaptureUtilityCommon_GetContInterval` @ 0x004A0264):
 *      - Instead of mutating `0x01AC56D6..0x01AC56D7` inside User-Backup BKID mirror
 *        `0x01AC5644..0x01AC5743`, populates an unbacked 64-byte volatile CP BOOT RAM shadow
 *        pointer table + interval bytes at `0x00115900..0x0011593F`:
 *          * `+0x00..+0x07` (`r6 == 0`, E-Shutter Hi+ `r5=0,1`): `0x00115920`, `0x00115921`
 *          * `+0x08..+0x1F` (`r6 == 1..3`, Mech/EFCS/Flash): stock pointers untouched
 *          * `+0x20..+0x21`: `[target_ms, target_ms]` (`83` ms = 12.05 fps or `67` ms = 14.93 fps)
 *          * `+0x24..+0x27`: `'LBUF'` (`0x4655424C`) volatile tag
 *        and redirects the two CP `.text` `Hi+` table base loads in `CaptureUtilityCommon`:
 *          * Line T1: `0x004A0340` (+0x38..+0x3F = `0x004A0378`: `movw/movt r0, 0x0110F588 -> 0x00115900`)
 *          * Line T2: `0x004A0400` (+0x0A..+0x11 = `0x004A040A`: `movw/movt r0, 0x0110F588 -> 0x00115900`)
 *        followed by CP L1 I-cache + branch-predictor invalidation (`ICIALLUIS + BPIALLIS`).
 *      - On Mode 0 ("Off"), Mode 1 ("3rd-Party Unfilt"), and Level 38 Put-Back, restores exact
 *        stock `.text` lines `0x004A0340` & `0x004A0400` FIRST, flushes CP I-cache, and zeroes
 *        `0x00115900..0x0011593F` LAST!
 *
 * Strict Safety: 0 NVRAM, 0 BKID RAM touches, 0 NAND, 0 paid licenses, 0 AP RX cave,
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
#define LBU_MODE_OFF               0u /* Restore exact stock bytes on all CP lines   */
#define LBU_MODE_UNFILT_ONLY       1u /* 0xC000 3rd-party lens unfilter only         */
#define LBU_MODE_ESHUT_12FPS       2u /* 12-bit E-Shutter Hi+ 83 ms (12.05 fps) only */
#define LBU_MODE_ESHUT_15FPS       3u /* 12-bit E-Shutter Hi+ 67 ms (14.93 fps) only */
#define LBU_MODE_UNFILT_15FPS      4u /* 0xC000 unfilter + 15 fps 12-bit E-Shutter   */
#define LBU_NCHOICES               5u

/* Strictly fenced 64-byte aligned CP RAM cache lines (Ver. 2.01 cpapp-b.bin; 0 BKID overlap!) */
#define LBU_CP_LINE_BYPASS_ADDR    0x01211300ULL /* +0x17 = 0x01211317 (.data, 0 BKID) */
#define LBU_CP_LINE_BYPASS_OFF     0x17u
#define LBU_CP_LINE_FILT_ADDR      0x01B1AD00ULL /* +0x1D = 0x01B1AD1D (unbacked .bss, 0 BKID) */
#define LBU_CP_LINE_FILT_OFF       0x1Du

#define LBU_CP_LINE_CAVE_ADDR      0x00115900ULL /* 64 B unbacked volatile BOOT RAM shadow table */
#define LBU_CP_CAVE_MS0_VA         0x00115920u
#define LBU_CP_CAVE_MS1_VA         0x00115921u
#define LBU_CP_CAVE_MS0_OFF        0x20u
#define LBU_CP_CAVE_MS1_OFF        0x21u
#define LBU_CP_CAVE_MAGIC_OFF      0x24u

#define LBU_CP_LINE_TEXT1_ADDR     0x004A0340ULL /* +0x38..+0x3F = 0x004A0378 movw/movt r0 */
#define LBU_CP_TEXT1_OFF           0x38u
#define LBU_CP_LINE_TEXT2_ADDR     0x004A0400ULL /* +0x0A..+0x11 = 0x004A040A movw/movt r0 */
#define LBU_CP_TEXT2_OFF           0x0Au
#define LBU_CP_TEXT_PATCH_LEN      8u

/* Stock read-only pointers for r6 = 1..3 (Mech / EFCS / Flash Hi+, never written!) */
#define LBU_STOCK_MECH_PTR0        0x01AC56E6u
#define LBU_STOCK_MECH_PTR1        0x01AC56E7u
#define LBU_STOCK_EFCS_PTR0        0x01AC56F6u
#define LBU_STOCK_EFCS_PTR1        0x01AC56F7u
#define LBU_STOCK_FLASH_PTR0       0x01AC5706u
#define LBU_STOCK_FLASH_PTR1       0x01AC5707u

/* Forbidden User-Backup BKID mirror range (0x01AC5644..0x01AC5743): hard fence against any touch! */
#define LBU_FORBIDDEN_BKID_LO      0x01AC5644ULL
#define LBU_FORBIDDEN_BKID_HI      0x01AC5744ULL

/* CP RAM values */
#define LBU_BYPASS_ON_VAL          2u   /* hits `0x00A99002: cbnz r2, #0xA99028` */
#define LBU_STOCK_ESHUT_MS0        100u /* Ver. 2.01 stock E-Shutter Hi+ (10.0 fps) */
#define LBU_STOCK_ESHUT_MS1        166u /* Ver. 2.01 stock Uncomp RAW Hi+ (6.0 fps) */
#define LBU_ESHUT_12FPS_MS         83u  /* 1000 / 83 = 12.05 fps */
#define LBU_ESHUT_15FPS_MS         67u  /* 1000 / 67 = 14.93 fps */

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

/* Verified Ver. 2.01 8-byte Thumb-2 instructions @ 0x004A0378 & 0x004A040A:
 *   Stock:   4f f2 88 50  c0 f2 10 10   (movw r0, #0xf588; movt r0, #0x0110)
 *   Patched: 45 f6 00 10  c0 f2 11 00   (movw r0, #0x5900; movt r0, #0x0011) */
static const lbu_u8 LBU_STOCK_MOV_F588[8] = {
    0x4Fu, 0xF2u, 0x88u, 0x50u, 0xC0u, 0xF2u, 0x10u, 0x10u
};
static const lbu_u8 LBU_PATCH_MOV_5900[8] = {
    0x45u, 0xF6u, 0x00u, 0x10u, 0xC0u, 0xF2u, 0x11u, 0x00u
};

typedef struct lbu_dma_ops {
    int  (*read_line)(void *ctx, lbu_u64 cp_addr, lbu_u8 out64[64]);
    int  (*write_line_verify)(void *ctx, lbu_u64 cp_addr, const lbu_u8 in64[64]);
    void (*flush_icache)(void *ctx);
} lbu_dma_ops_t;

typedef struct lbu_state {
    lbu_u32 cur_mode;        /* 0..4 */
    lbu_u32 snap_valid;      /* 1 once live boot lines are snapshotted & verified */
    lbu_u32 saved_packed;    /* b0=bypass(0x01211317), b1=filt(0x01B1AD1D), b2=100, b3=166 */
    lbu_u32 active_packed;   /* current active packed (bypass, filt, ms0, ms1) */
    lbu_u32 hook_installed;  /* 1 while 0x004A0378 & 0x004A040A point to 0x00115900 */
    lbu_u32 ok_cnt;
    lbu_u32 fail_cnt;
    lbu_u32 rollback_cnt;
    lbu_u32 dma_reads;
    lbu_u32 dma_writes;
    lbu_u32 icache_flushes;
    lbu_u32 last_err;
} lbu_state_t;

static inline lbu_u32 lbu_pack4(lbu_u8 b0, lbu_u8 b1, lbu_u8 b2, lbu_u8 b3) {
    return (lbu_u32)b0 | ((lbu_u32)b1 << 8u) | ((lbu_u32)b2 << 16u) | ((lbu_u32)b3 << 24u);
}

static inline lbu_u8 lbu_b0(lbu_u32 p) { return (lbu_u8)(p & 0xFFu); }
static inline lbu_u8 lbu_b1(lbu_u32 p) { return (lbu_u8)((p >> 8u) & 0xFFu); }
static inline lbu_u8 lbu_b2(lbu_u32 p) { return (lbu_u8)((p >> 16u) & 0xFFu); }
static inline lbu_u8 lbu_b3(lbu_u32 p) { return (lbu_u8)((p >> 24u) & 0xFFu); }

static inline void lbu_wr32_le(lbu_u8 *p, lbu_u32 v) {
    p[0] = (lbu_u8)(v & 0xFFu);
    p[1] = (lbu_u8)((v >> 8u) & 0xFFu);
    p[2] = (lbu_u8)((v >> 16u) & 0xFFu);
    p[3] = (lbu_u8)((v >> 24u) & 0xFFu);
}

static inline int lbu_eq_n(const lbu_u8 *a, const lbu_u8 *b, lbu_u32 n) {
    for (lbu_u32 i = 0u; i < n; i++) {
        if (a[i] != b[i]) return 0;
    }
    return 1;
}

static inline int lbu_is_zero64(const lbu_u8 b[64]) {
    for (lbu_u32 i = 0u; i < 64u; i++) {
        if (b[i] != 0u) return 0;
    }
    return 1;
}

static inline int lbu_cp_line_allowed(lbu_u64 cp_addr) {
    if (cp_addr + 64ULL > LBU_FORBIDDEN_BKID_LO && cp_addr < LBU_FORBIDDEN_BKID_HI) {
        return 0;
    }
    return (cp_addr == LBU_CP_LINE_BYPASS_ADDR ||
            cp_addr == LBU_CP_LINE_FILT_ADDR   ||
            cp_addr == LBU_CP_LINE_CAVE_ADDR   ||
            cp_addr == LBU_CP_LINE_TEXT1_ADDR  ||
            cp_addr == LBU_CP_LINE_TEXT2_ADDR) ? 1 : 0;
}

static inline int lbu_mode_wants_unfilter(lbu_u32 mode) {
    return (mode == LBU_MODE_UNFILT_ONLY || mode == LBU_MODE_UNFILT_15FPS) ? 1 : 0;
}

static inline int lbu_mode_wants_burst(lbu_u32 mode) {
    return (mode == LBU_MODE_ESHUT_12FPS || mode == LBU_MODE_ESHUT_15FPS || mode == LBU_MODE_UNFILT_15FPS) ? 1 : 0;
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

static inline void lbu_build_cave64(lbu_u8 out64[64], int active, lbu_u8 ms0, lbu_u8 ms1) {
    volatile lbu_u8 *vo = (volatile lbu_u8 *)out64;
    for (lbu_u32 i = 0u; i < 64u; i++) vo[i] = 0u;
    if (!active) return;
    lbu_wr32_le(out64 + 0x00u, LBU_CP_CAVE_MS0_VA);
    lbu_wr32_le(out64 + 0x04u, LBU_CP_CAVE_MS1_VA);
    lbu_wr32_le(out64 + 0x08u, LBU_STOCK_MECH_PTR0);
    lbu_wr32_le(out64 + 0x0Cu, LBU_STOCK_MECH_PTR1);
    lbu_wr32_le(out64 + 0x10u, LBU_STOCK_EFCS_PTR0);
    lbu_wr32_le(out64 + 0x14u, LBU_STOCK_EFCS_PTR1);
    lbu_wr32_le(out64 + 0x18u, LBU_STOCK_FLASH_PTR0);
    lbu_wr32_le(out64 + 0x1Cu, LBU_STOCK_FLASH_PTR1);
    out64[LBU_CP_CAVE_MS0_OFF] = ms0;
    out64[LBU_CP_CAVE_MS1_OFF] = ms1;
    lbu_wr32_le(out64 + LBU_CP_CAVE_MAGIC_OFF, LBU_MAGIC);
}

/*
 * Exact integer model of Sony Ver. 2.01 `CaptureUtilityNextCapExclusion` (`0x00FC4E46`):
 *   remain_ms = Max(interval_ms, shutter_ms, imager_readout_ms, flash_comm_ms)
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
 * Transactional 5-line coherent CP RAM RMW + readback-verify + automatic rollback (ZERO BKID RAM touches!):
 *  - Reads Line A (0x01211300), Line B (0x01B1AD00), Cave (0x00115900), and CP .text Lines T1/T2
 *    (0x004A0340 & 0x004A0400).
 *  - Pre-flight sanity-checks exact Ver. 2.01 stock 8-byte movw/movt instructions at 0x004A0378 and
 *    0x004A040A and verifies Cave 0x00115900 is 64 zero bytes before first install.
 *  - Safe ordering:
 *      * Enabling unfilter:  write Line A (bypass=2) FIRST, then Line B (filt=0) SECOND.
 *      * Disabling unfilter: restore Line B (filt=saved) FIRST, then Line A (bypass=saved) SECOND.
 *      * Enabling burst:     write Cave (0x00115900) FIRST, then .text T1 & T2 LAST + I-cache flush.
 *      * Disabling burst:    restore .text T1 & T2 FIRST + I-cache flush, then zero Cave LAST.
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

    lbu_u8 orig_a[64], orig_b[64], orig_cave[64], orig_t1[64], orig_t2[64];
    lbu_u8 next_a[64], next_b[64], next_cave[64], next_t1[64], next_t2[64];

    if (!ops->read_line(ctx, LBU_CP_LINE_BYPASS_ADDR, orig_a)) {
        st->last_err = LBU_ERR_DMA_RD; st->fail_cnt++; return LBU_ERR_DMA_RD;
    }
    st->dma_reads++;
    if (!ops->read_line(ctx, LBU_CP_LINE_FILT_ADDR, orig_b)) {
        st->last_err = LBU_ERR_DMA_RD; st->fail_cnt++; return LBU_ERR_DMA_RD;
    }
    st->dma_reads++;
    if (!ops->read_line(ctx, LBU_CP_LINE_CAVE_ADDR, orig_cave)) {
        st->last_err = LBU_ERR_DMA_RD; st->fail_cnt++; return LBU_ERR_DMA_RD;
    }
    st->dma_reads++;
    if (!ops->read_line(ctx, LBU_CP_LINE_TEXT1_ADDR, orig_t1)) {
        st->last_err = LBU_ERR_DMA_RD; st->fail_cnt++; return LBU_ERR_DMA_RD;
    }
    st->dma_reads++;
    if (!ops->read_line(ctx, LBU_CP_LINE_TEXT2_ADDR, orig_t2)) {
        st->last_err = LBU_ERR_DMA_RD; st->fail_cnt++; return LBU_ERR_DMA_RD;
    }
    st->dma_reads++;

    int t1_is_stock = lbu_eq_n(orig_t1 + LBU_CP_TEXT1_OFF, LBU_STOCK_MOV_F588, LBU_CP_TEXT_PATCH_LEN);
    int t1_is_patch = lbu_eq_n(orig_t1 + LBU_CP_TEXT1_OFF, LBU_PATCH_MOV_5900, LBU_CP_TEXT_PATCH_LEN);
    int t2_is_stock = lbu_eq_n(orig_t2 + LBU_CP_TEXT2_OFF, LBU_STOCK_MOV_F588, LBU_CP_TEXT_PATCH_LEN);
    int t2_is_patch = lbu_eq_n(orig_t2 + LBU_CP_TEXT2_OFF, LBU_PATCH_MOV_5900, LBU_CP_TEXT_PATCH_LEN);

    lbu_u8 cur_b0 = orig_a[LBU_CP_LINE_BYPASS_OFF];
    lbu_u8 cur_b1 = orig_b[LBU_CP_LINE_FILT_OFF];

    lbu_u32 saved = st->saved_packed;
    if (!st->snap_valid) {
        /* Pre-flight guard: both .text sites MUST hold exact Ver. 2.01 stock movw/movt and cave MUST be all-zero! */
        if (!t1_is_stock || !t2_is_stock || !lbu_is_zero64(orig_cave)) {
            st->last_err = LBU_ERR_SANITY;
            st->fail_cnt++;
            return LBU_ERR_SANITY;
        }
        saved = lbu_pack4(cur_b0, cur_b1, (lbu_u8)LBU_STOCK_ESHUT_MS0, (lbu_u8)LBU_STOCK_ESHUT_MS1);
        st->saved_packed = saved;
        st->snap_valid   = 1u;
    } else {
        if (!(t1_is_stock || t1_is_patch) || !(t2_is_stock || t2_is_patch)) {
            st->last_err = LBU_ERR_SANITY;
            st->fail_cnt++;
            return LBU_ERR_SANITY;
        }
    }

    lbu_u8 want_bypass = 0u, want_filt = 0u, want_ms0 = 0u, want_ms1 = 0u;
    lbu_compute_targets(mode, saved, &want_bypass, &want_filt, &want_ms0, &want_ms1);
    int want_burst = lbu_mode_wants_burst(mode);

    lbu_copy64(next_a, orig_a);
    lbu_copy64(next_b, orig_b);
    lbu_copy64(next_t1, orig_t1);
    lbu_copy64(next_t2, orig_t2);
    next_a[LBU_CP_LINE_BYPASS_OFF] = want_bypass;
    next_b[LBU_CP_LINE_FILT_OFF]   = want_filt;
    lbu_build_cave64(next_cave, want_burst, want_ms0, want_ms1);

    const lbu_u8 *want_mov = want_burst ? LBU_PATCH_MOV_5900 : LBU_STOCK_MOV_F588;
    for (lbu_u32 i = 0u; i < LBU_CP_TEXT_PATCH_LEN; i++) {
        next_t1[LBU_CP_TEXT1_OFF + i] = want_mov[i];
        next_t2[LBU_CP_TEXT2_OFF + i] = want_mov[i];
    }

    int dirty_a    = (want_bypass != cur_b0) ? 1 : 0;
    int dirty_b    = (want_filt   != cur_b1) ? 1 : 0;
    int dirty_cave = !lbu_eq_n(next_cave, orig_cave, 64u);
    int dirty_t1   = !lbu_eq_n(next_t1, orig_t1, 64u);
    int dirty_t2   = !lbu_eq_n(next_t2, orig_t2, 64u);

    int wrote_a = 0, wrote_b = 0, wrote_cave = 0, wrote_t1 = 0, wrote_t2 = 0;

    if (lbu_mode_wants_unfilter(mode)) {
        /* Enable unfilter: Line A (bypass=2) FIRST, then Line B (filt=0) SECOND */
        if (dirty_a) {
            if (!ops->write_line_verify(ctx, LBU_CP_LINE_BYPASS_ADDR, next_a)) goto fail_rb;
            st->dma_writes++; wrote_a = 1;
        }
        if (dirty_b) {
            if (!ops->write_line_verify(ctx, LBU_CP_LINE_FILT_ADDR, next_b)) goto fail_rb;
            st->dma_writes++; wrote_b = 1;
        }
    } else {
        /* Disable unfilter: restore Line B (filt=saved) FIRST, then Line A (bypass=saved) SECOND */
        if (dirty_b) {
            if (!ops->write_line_verify(ctx, LBU_CP_LINE_FILT_ADDR, next_b)) goto fail_rb;
            st->dma_writes++; wrote_b = 1;
        }
        if (dirty_a) {
            if (!ops->write_line_verify(ctx, LBU_CP_LINE_BYPASS_ADDR, next_a)) goto fail_rb;
            st->dma_writes++; wrote_a = 1;
        }
    }

    if (want_burst) {
        /* Enable/update burst: populate Cave (0x00115900) FIRST, then redirect .text T1 & T2 LAST! */
        if (dirty_cave) {
            if (!ops->write_line_verify(ctx, LBU_CP_LINE_CAVE_ADDR, next_cave)) goto fail_rb;
            st->dma_writes++; wrote_cave = 1;
        }
        if (dirty_t1) {
            if (!ops->write_line_verify(ctx, LBU_CP_LINE_TEXT1_ADDR, next_t1)) goto fail_rb;
            st->dma_writes++; wrote_t1 = 1;
        }
        if (dirty_t2) {
            if (!ops->write_line_verify(ctx, LBU_CP_LINE_TEXT2_ADDR, next_t2)) goto fail_rb;
            st->dma_writes++; wrote_t2 = 1;
        }
        if ((wrote_t1 || wrote_t2) && ops->flush_icache) {
            ops->flush_icache(ctx);
            st->icache_flushes++;
        }
    } else {
        /* Disable burst: restore stock .text T1 & T2 FIRST, flush I-cache, then zero Cave LAST! */
        if (dirty_t1) {
            if (!ops->write_line_verify(ctx, LBU_CP_LINE_TEXT1_ADDR, next_t1)) goto fail_rb;
            st->dma_writes++; wrote_t1 = 1;
        }
        if (dirty_t2) {
            if (!ops->write_line_verify(ctx, LBU_CP_LINE_TEXT2_ADDR, next_t2)) goto fail_rb;
            st->dma_writes++; wrote_t2 = 1;
        }
        if ((wrote_t1 || wrote_t2) && ops->flush_icache) {
            ops->flush_icache(ctx);
            st->icache_flushes++;
        }
        if (dirty_cave) {
            if (!ops->write_line_verify(ctx, LBU_CP_LINE_CAVE_ADDR, next_cave)) goto fail_rb;
            st->dma_writes++; wrote_cave = 1;
        }
    }

    st->cur_mode       = mode;
    st->hook_installed = (lbu_u32)want_burst;
    st->active_packed  = lbu_pack4(want_bypass, want_filt, want_ms0, want_ms1);
    st->last_err       = LBU_ERR_OK;
    st->ok_cnt++;
    return LBU_ERR_OK;

fail_rb:
    if (wrote_t2) {
        (void)ops->write_line_verify(ctx, LBU_CP_LINE_TEXT2_ADDR, orig_t2);
        st->rollback_cnt++;
    }
    if (wrote_t1) {
        (void)ops->write_line_verify(ctx, LBU_CP_LINE_TEXT1_ADDR, orig_t1);
        st->rollback_cnt++;
    }
    if ((wrote_t1 || wrote_t2) && ops->flush_icache) {
        ops->flush_icache(ctx);
    }
    if (wrote_cave) {
        (void)ops->write_line_verify(ctx, LBU_CP_LINE_CAVE_ADDR, orig_cave);
        st->rollback_cnt++;
    }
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
