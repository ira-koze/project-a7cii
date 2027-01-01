/*
 * sq240p_cp_drv.c — Wave 32 Dual-Geometry True 200p PAL (8x) & 239.76p NTSC (10x) High-Speed V-ROI CP Driver
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) cpapp-b.bin RX cave 0x00c2f400..0x00c2fd80
 *
 * Geometries (Zero HMAX Overclock! 0E/0W Oracle PASS on BOTH! Supports Normal Movie + Conformed S&Q!):
 *   - NTSC 239.76p (is_pal == 0): SQ24-NTSC-235 (2.35:1 CinemaScope, 1410x598 -> 1280x544, r0005=0x05,
 *     stock 0x5021 ZAF (16,33,43) zaf_h=65, 100% stock H=357.5, V=840, T_ro=3.645/4.171 ms, +0.526 ms/+106L)
 *   - PAL  200.00p (is_pal == 1): SQ24-PAL-720P (16:9 720p, 1378x774 -> 1280x720, r0005=0x05,
 *     stock 0x5021 ZAF (16,33,43) zaf_h=65, 100% stock H=356.436, V=1010, T_ro=4.505/5.000 ms, +0.495 ms/+100L)
 *
 * Design invariants:
 *   - 0 B .data / .bss / .rodata; all state in Boot RW RAM 0x00117000..0x00123000
 *   - 0 non-stack ldrd/strd (Strongly-Ordered AlignmentFault safe), 0 VFP/FP
 *   - 0 .rodata writes (ZPD_OPB relocated to RW 0x00117400)
 *   - 0 writes to 0x00117380..bf (Wake-Heal receipt), 0x00c2ff00..3f (cold stub), or 0x01a533b4
 *   - Strictly isolated to native Single-Core 0x0ae0 (idx=11);
 *     0x0b20, 0x0bc0, 0x0880, 0x08c0, 0x0821, 0x0b21, 0x0ae1, Stills & Force-OFF stay 100% Stock!
 */
#include "sq240p_cp_drv.h"

#define VA_PTR(t, a) ((t *)(uintptr_t)(a))
typedef void (*build_rec_fn_t)(void *dp, const void *info, const void *hv, uint32_t idx, void *rec0, void *rec1);
#define CP_DMB() __asm__ volatile("dmb ish" ::: "memory")

__attribute__((noinline))
static struct sq24_drv_state *sq24_st(void) {
    struct sq24_drv_state *p;
    __asm__("movw %0, #0x7140\n\tmovt %0, #0x0011" : "=r"(p));
    return p;
}

static inline uint32_t irq_save(void) {
    uint32_t cpsr, tmp;
    __asm__ volatile(
        "mrs %0, cpsr\n\t"
        "orr %1, %0, #0x80\n\t"
        "msr cpsr_c, %1"
        : "=&r"(cpsr), "=&r"(tmp) :: "memory", "cc"
    );
    return cpsr;
}

static inline void irq_restore(uint32_t cpsr) {
    __asm__ volatile("msr cpsr_c, %0" :: "r"(cpsr) : "memory", "cc");
}

__attribute__((noinline))
static void sq24_memcpy(uint8_t *dst, const uint8_t *src, uint32_t n) {
    while (n--) *dst++ = *src++;
}

__attribute__((noinline))
static void sq24_apply_delta(uint32_t *dst, uint32_t delta_va) {
    const volatile uint32_t *p = VA_PTR(const volatile uint32_t, delta_va);
    for (uint32_t n = *p++; n--; p += 2) {
        dst[p[0]] = p[1];
    }
}

__attribute__((noinline))
static uint32_t sq24_is_pal(const struct sq24_drv_state *st, const uint32_t *orig_dp) {
    if (orig_dp) return ((const uint8_t *)orig_dp)[0x0cu] & 1u;
    uint32_t imx = *VA_PTR(const volatile uint32_t, st->live_imx_va);
    if (!imx) return 0u;
    uint32_t dp = *VA_PTR(const volatile uint32_t, imx + 0x684u);
    return *VA_PTR(const volatile uint8_t, dp ? (dp + 0x0cu) : (imx + 0x667u)) & 1u;
}

/* Returns 0 when OFF (Stock 120p/100p), 2 (SQ24_TAG_NTSC) on NTSC, 3 (SQ24_TAG_PAL) on PAL. */
__attribute__((noinline))
uint32_t sq24_live_mode(void) {
    const struct sq24_drv_state *st = sq24_st();
    if (*VA_PTR(const volatile uint32_t, st->reg_va) != st->reg_on_magic) return 0u;
    return sq24_is_pal(st, (const uint32_t *)0) ? SQ24_TAG_PAL : SQ24_TAG_NTSC;
}

__attribute__((noinline))
static uint32_t sq24_want_tag(const struct sq24_drv_state *st, const uint32_t *orig_dp) {
    if (*VA_PTR(const volatile uint32_t, st->reg_va) != st->reg_on_magic) return SQ24_TAG_STOCK;
    return sq24_is_pal(st, orig_dp) ? SQ24_TAG_PAL : SQ24_TAG_NTSC;
}

__attribute__((noinline))
static void sq24_clear_evf_og(void) {
    *VA_PTR(volatile uint32_t, SQ24_ADDR_EVF_OG_REG) = 0u;
    CP_DMB();
}

__attribute__((noinline))
static void sq24_set_nocache(struct sq24_drv_state *st, uint32_t ticks) {
    st->nocache_ticks = (uint8_t)ticks;
    *VA_PTR(volatile uint8_t, st->cc_nocache_va) = ticks ? 1u : 0u;
    CP_DMB();
}

__attribute__((noinline))
static void sq24_commit_active(struct sq24_drv_state *st, uint32_t tag) {
    uint8_t old_af = st->active_ae0;
    uint32_t on    = (tag >= SQ24_TAG_NTSC) ? 1u : 0u;
    st->active_ae0 = (uint8_t)tag;
    *VA_PTR(volatile uint16_t, st->zpd_0ae0_va) = on ? (uint16_t)SQ24_ZPD_ACTIVE : (uint16_t)SQ24_ZPD_STOCK_0AE0;
    sq24_clear_evf_og();
    if (old_af != (uint8_t)tag) {
        sq24_set_nocache(st, 4u);
    } else {
        CP_DMB();
    }
}

/* Returns 0 for stock, or active geometry tag (SQ24_TAG_NTSC=2 / SQ24_TAG_PAL=3).
 * is_spi==0 -> active_ae0 (CamCore/DrvParam/Dfe); is_spi==1 -> last_spi_ae0 (UpdateSlvsec). */
__attribute__((noinline))
uint32_t sq24_gate(uint32_t is_spi, const uint32_t *orig_dp) {
    struct sq24_drv_state *st = sq24_st();
    uint32_t want = sq24_want_tag(st, orig_dp);
    if (is_spi) {
        uint32_t sf = st->last_spi_ae0;
        uint32_t t  = sf ? sf : want;
        return (t >= SQ24_TAG_NTSC) ? t : 0u;
    }
    uint32_t af = st->active_ae0;
    if (af == SQ24_TAG_STOCK) {
        if (want == SQ24_TAG_STOCK) return 0u;
        if (!(st->slvsec_pending_restart | st->camcore_pending_sync)) {
            sq24_commit_active(st, want);
            return want;
        }
        return 0u;
    }
    if (!af && want == SQ24_TAG_STOCK) return 0u;
    if (want >= SQ24_TAG_NTSC && !(st->slvsec_pending_restart | st->camcore_pending_sync)) {
        sq24_commit_active(st, want);
        if (!af) st->active_ae0 = 0u;
        return want;
    }
    return (af >= SQ24_TAG_NTSC) ? af : 0u;
}

__attribute__((noinline))
void *sq24_sync_shadow(const uint32_t *orig_dp, uint32_t tag) {
    struct sq24_drv_state *st = sq24_st();
    uint8_t *rec_ae0 = VA_PTR(uint8_t, st->rec_ae0);
    uint32_t is_pal  = (tag == SQ24_TAG_PAL) ? 1u : 0u;
    uint32_t key     = 0x90u + (is_pal << 1);
    uint16_t exp_h   = is_pal ? (uint16_t)SQ24_EXP_H_PAL : (uint16_t)SQ24_EXP_H_NTSC;
    if (st->synced_key == (uint8_t)key &&
        *(const volatile uint16_t *)(const void *)(rec_ae0 + 0x66u) == exp_h) {
        return rec_ae0;
    }

    uint32_t bva = st->bundles_va + (is_pal ? SQ24_BUNDLE_STRIDE : 0u);
    sq24_memcpy((uint8_t *)(uintptr_t)st->shadow_dp, VA_PTR(const uint8_t, bva + 0x108u), 0x48u);
    sq24_memcpy((uint8_t *)(uintptr_t)st->shadow_dp, (const uint8_t *)orig_dp, 0x14u);
    st->shadow_dp[6]  = orig_dp[6];
    st->shadow_dp[16] = orig_dp[16];

    const uint8_t *imx = VA_PTR(const uint8_t, *VA_PTR(const volatile uint32_t, st->live_imx_va));
    const void *info   = imx ? (const void *)(imx + 0x54cu) : (const void *)((const uint8_t *)orig_dp - 0x140u);
    uint32_t hv_va     = bva + (is_pal ? 0x70u : 0x58u);
    build_rec_fn_t fn  = (build_rec_fn_t)(uintptr_t)(st->build_rec_fn);
    fn((void *)(uintptr_t)st->shadow_dp, info, VA_PTR(const void, hv_va), SQ24_IDX_0AE0, rec_ae0, (void *)0);
    ((volatile uint8_t *)rec_ae0)[0x118u] = imx ? ((const volatile uint8_t *)imx)[0x667u] : (uint8_t)is_pal;
    CP_DMB();
    st->synced_key = (uint8_t)key;
    return rec_ae0;
}

__attribute__((noinline))
void *sq24_dfe_common(void *unused, uint32_t r1, const uint32_t *mode_p, uint8_t *out_24b) {
    (void)unused;
    if (r1 || !mode_p || *mode_p != SQ24_TARGET_MODE_ID) return (void *)0;
    struct sq24_drv_state *st = sq24_st();
    uint32_t imx = *VA_PTR(const volatile uint32_t, st->live_imx_va);
    if (!imx) return (void *)0;
    const uint32_t *orig_dp = *(uint32_t *const volatile *)(uintptr_t)(imx + 0x684u);
    uint32_t tag = orig_dp ? sq24_gate(0u, orig_dp) : 0u;
    if (!tag) return (void *)0;
    sq24_sync_shadow(orig_dp, tag);
    if (out_24b) sq24_memcpy(out_24b, (const uint8_t *)(uintptr_t)st->dfe_entry_ae0, 24u);
    return (void *)(uintptr_t)st->dfe_entry_ae0;
}

__attribute__((noinline))
static void sq24_write_spi_load(struct sq24_drv_state *st, uint32_t want_tag) {
    const uint8_t *col = (want_tag == SQ24_TAG_NTSC) ? VA_PTR(const uint8_t, st->spi_ntsc_va)
                       : ((want_tag == SQ24_TAG_PAL) ? VA_PTR(const uint8_t, st->spi_pal_va) : (const uint8_t *)0);
    const uint8_t *row = VA_PTR(const uint8_t, st->spi_tbl_va);
    for (uint32_t n = SQ24_SPI_ROWS; n--; row += 0x18u) {
        *VA_PTR(uint8_t, *(const uint32_t *)(const void *)row) = col ? *col++ : row[4u + SQ24_SPI_COL_0AE0];
    }
    st->last_spi_ae0 = (uint8_t)want_tag;
    CP_DMB();
}

__attribute__((noinline))
uint32_t sq24_write_spi_dispatch(uint32_t idx) {
    struct sq24_drv_state *st = sq24_st();
    st->slvsec_pending_restart = 0u;
    st->camcore_pending_sync   = 0u;
    uint32_t is11 = (idx == SQ24_IDX_0AE0);
    uint32_t want = is11 ? sq24_want_tag(st, (const uint32_t *)0) : 0u;
    if (want >= SQ24_TAG_NTSC) {
        sq24_commit_active(st, want);
        sq24_write_spi_load(st, want);
        return 1u;
    }
    st->active_ae0   = (uint8_t)is11;
    st->last_spi_ae0 = (uint8_t)is11;
    if (is11) *VA_PTR(volatile uint16_t, st->zpd_0ae0_va) = (uint16_t)SQ24_ZPD_STOCK_0AE0;
    sq24_clear_evf_og();
    sq24_set_nocache(st, 0u);
    return 0u;
}

__attribute__((noinline))
uint32_t sq24_is_col_changed(void *unused, const uint8_t *p_b, const uint8_t *p_a) {
    (void)unused;
    struct sq24_drv_state *st = sq24_st();
    uint32_t a = *p_a, b = *p_b;
    if (a == SQ24_IDX_0AE0 || b == SQ24_IDX_0AE0) {
        uint32_t want = sq24_want_tag(st, (const uint32_t *)0);
        uint32_t prev = st->last_spi_ae0;
        if (!prev) prev = SQ24_TAG_STOCK;
        if (a == b) return (prev != want);
        if ((want | prev) > 1u) return 1u;
    }
    const uint32_t *col_tbl = VA_PTR(const uint32_t, st->col_tbl_va);
    return (col_tbl[a] != col_tbl[b]);
}

__attribute__((noinline))
uint32_t sq24_slvsec_hold(const uint8_t *imx) {
    const volatile uint32_t *m = (const volatile uint32_t *)(const void *)(imx + 0x534u);
    uint32_t m0 = m[0], m1 = m[1];
    struct sq24_drv_state *st = sq24_st();
    if (m0 != m1) {
        if (m0 != SQ24_TARGET_MODE_ID) {
            st->last_slvsec_ae0 = 0u;
            sq24_clear_evf_og();
            sq24_set_nocache(st, 0u);
        }
        st->slvsec_pending_restart = 0u;
        st->camcore_pending_sync   = 0u;
        return 1u;
    }
    if (m0 != SQ24_TARGET_MODE_ID || m1 != m[2] || (st->slvsec_pending_restart | imx[0x681u])) {
        return 0u;
    }
    if (st->camcore_pending_sync) {
        if (--st->camcore_pending_sync == 0u) sq24_commit_active(st, SQ24_TAG_STOCK);
        return 0u;
    }

    uint32_t want_tag = sq24_want_tag(st, (const uint32_t *)0);
    uint32_t spi_tag  = st->last_spi_ae0;
    if (!spi_tag) spi_tag = SQ24_TAG_STOCK;
    if (!st->active_ae0) st->active_ae0 = (uint8_t)spi_tag;

    if (want_tag >= SQ24_TAG_NTSC) sq24_commit_active(st, want_tag);
    if (spi_tag != want_tag) {
        if (want_tag == SQ24_TAG_STOCK) st->camcore_pending_sync = 2u;
        sq24_write_spi_load(st, want_tag);
        spi_tag = want_tag;
    } else {
        uint32_t nt = st->nocache_ticks;
        if (nt) sq24_set_nocache(st, nt - 1u);
    }
    uint32_t slv_tag = st->last_slvsec_ae0;
    if (!slv_tag) slv_tag = SQ24_TAG_STOCK;
    if (spi_tag != slv_tag) {
        st->slvsec_pending_restart = 1u;
        return 1u;
    }
    return 0u;
}

__attribute__((noinline))
uint32_t sq24_slvsec_restart(uint8_t *imx) {
    const volatile uint32_t *m = (const volatile uint32_t *)(const void *)(imx + 0x534u);
    uint32_t m0 = m[0], m1 = m[1], do_rst = 0u;
    if (imx[0x681u]) {
        imx[0x681u] = 0u;
        do_rst = 1u;
    } else if (m0 == m1 && m1 != m[2]) {
        do_rst = 1u;
    }
    if (m0 == SQ24_TARGET_MODE_ID) {
        struct sq24_drv_state *st = sq24_st();
        do_rst |= st->slvsec_pending_restart;
        if (do_rst) {
            st->slvsec_pending_restart = 0u;
            uint32_t sf = st->last_spi_ae0;
            st->last_slvsec_ae0 = sf ? (uint8_t)sf : (uint8_t)SQ24_TAG_STOCK;
        }
    }
    return do_rst;
}

__attribute__((noinline))
static struct sq24_drv_state *sq24_ensure_cc(void) {
    struct sq24_drv_state *st = sq24_st();
    if (st->cc_unpacked) return st;

    uint32_t cpsr = irq_save();
    if (!st->cc_unpacked) {
        const struct sq24_unpack_job *j = VA_PTR(const struct sq24_unpack_job, st->jobs_va);
        for (uint32_t i = SQ24_NJOBS; i--; j++) {
            uint8_t *dst = VA_PTR(uint8_t, j->dst_va);
            sq24_memcpy(dst, VA_PTR(const uint8_t, j->src_va), j->len);
            sq24_apply_delta((uint32_t *)(void *)dst, j->delta_va);
        }
        CP_DMB();
        st->cc_unpacked = 1u;
    }
    irq_restore(cpsr);
    return st;
}

__attribute__((noinline))
uint32_t sq24_get_cc(const uint8_t *req, uint32_t is_zaf, uint32_t tag) {
    uint32_t off;
    if (is_zaf) {
        if (*(const uint16_t *)(const void *)(req + 8u) || req[10u] > 1u) return 0u;
        off = SQ24_CC_ZAF_OFF + (req[10u] ? 624u : 0u);
    } else {
        uint32_t side = *(const uint32_t *)(const void *)(req + 8u);
        if (*(const uint16_t *)(const void *)(req + 12u) || side != 3u) return 0u;
        off = 0u;
    }
    uint32_t base = sq24_ensure_cc()->cc_ntsc;
    if (tag == SQ24_TAG_PAL) base += SQ24_CC_PAL_STRIDE;
    return base + off;
}
