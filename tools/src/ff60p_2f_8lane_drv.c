/*
 * ff60p_2f_8lane_drv.c — Gate 2F v2 Native-0x0821 Dual-Core 8-Lane 3-Profile FF 50p/60p Thumb-2 driver core
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) cpapp-b.bin RX cave 0x00c2f5c0..0x00c2fc40 (1664 B)
 */
#include "ff60p_2f_8lane_drv.h"

#define VA_PTR(t, a) ((t *)(uintptr_t)(a))
typedef void (*build_rec_fn_t)(void *dp, const void *info, const void *hv, uint32_t idx, void *rec0, void *rec1);

#define CP_DMB() __asm__ volatile("dmb ish" ::: "memory")

/* Single out-of-line W15_ADDR_STATE (0x00117140) getter: all flags (+0..+7) and pointers (+8..+44)
 * are reachable via 2-byte Thumb-1 ldr/ldrb/strb instructions! */
__attribute__((noinline))
static struct w15_drv_state *w15_st(void) {
    struct w15_drv_state *p;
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
static void w15_memcpy(uint8_t *dst, const uint8_t *src, uint32_t n) {
    while (n--) *dst++ = *src++;
}

__attribute__((noinline))
static void w15_apply_delta(uint32_t *dst, uint32_t delta_va) {
    const volatile uint32_t *p = VA_PTR(const volatile uint32_t, delta_va);
    for (uint32_t n = *p++; n--; p += 2) {
        dst[p[0]] = p[1];
    }
}

/* Returns 0=OFF, 1=P0(16:9), 2=P1A(3:2 OG), 3=P2A(2.40:1). */
__attribute__((noinline))
static uint32_t w15_decode_mode(const struct w15_drv_state *st) {
    uint32_t d = *VA_PTR(const volatile uint32_t, st->reg_va) - st->reg_off_magic;
    return (d <= 3u) ? d : 1u;
}

__attribute__((noinline))
static void w15_set_nocache(struct w15_drv_state *st, uint32_t ticks) {
    st->nocache_ticks = ticks;
    *VA_PTR(volatile uint8_t, st->cc_nocache_va) = ticks ? 1u : 0u;
    CP_DMB();
}

/* Commit active_ff (1=Stock, 2=FF) + ZPD_OPB[24] atomically; pulse 0x01210F4A ONLY when active_ff or
 * active_prof actually changes (4 VD ticks -> auto-clears to 0 in w15_slvsec_hold so steady-state 60p
 * and Stills 0x5002 run 100% stock cached with 0 per-frame CamNrv 3DNR / CamCore thrashing!). */
__attribute__((noinline))
static void w15_commit_active(struct w15_drv_state *st, uint32_t mode) {
    uint8_t old_af   = st->active_ff;
    uint8_t old_prof = st->active_prof;
    uint8_t af       = mode ? 2u : 1u;
    uint8_t np       = mode ? (uint8_t)(mode - 1u) : old_prof;
    st->active_prof  = np;
    st->active_ff    = af;
    *VA_PTR(volatile uint16_t, st->zpd_0821_va) = mode ? (uint16_t)W15_ZPD_FF_5002 : (uint16_t)W15_ZPD_STOCK_0821;
    if (old_af != af || old_prof != np) {
        w15_set_nocache(st, 4u);
    } else {
        CP_DMB();
    }
}

/* Unified gate: is_spi==0 -> active_ff; is_spi==1 -> last_spi_ff (tramp_vt1c -> UpdateSlvsec pad!). */
__attribute__((noinline))
uint32_t w15_gate(uint32_t is_spi) {
    struct w15_drv_state *st = w15_st();
    uint32_t m = w15_decode_mode(st);
    if (is_spi) {
        uint32_t sf = st->last_spi_ff;
        return sf ? (sf == 2u) : (m != 0u);
    }
    uint32_t af = st->active_ff;
    if (af == 1u || (!af && !m)) return 0u;
    if (m && !(st->slvsec_pending_restart | st->camcore_pending_sync)) {
        w15_commit_active(st, m);
        if (!af) st->active_ff = 0u; /* keep cold until MainTick/WriteSpi commits */
    }
    return 1u;
}

__attribute__((noinline))
void *w15_sync_shadow(const uint32_t *orig_dp) {
    struct w15_drv_state *st = w15_st();
    uint8_t *rec_ff          = VA_PTR(uint8_t, st->rec_ff);
    uint32_t bidx   = (st->active_prof == 1u) ? 1u : 0u;
    uint32_t key    = 0x80u + ((((const uint8_t *)orig_dp)[0x0cu] & 1u) << 1) + bidx;
    if (st->synced_key == (uint8_t)key &&
        *(const volatile uint16_t *)(const void *)(rec_ff + 0x66u) == (bidx ? 2328u : 1972u)) {
        return rec_ff;
    }

    w15_memcpy((uint8_t *)st->shadow_dp, VA_PTR(const uint8_t, st->shadow_tmpl_va + (bidx ? 72u : 0u)), 0x48u);
    w15_memcpy((uint8_t *)st->shadow_dp, (const uint8_t *)orig_dp, 0x14u);
    st->shadow_dp[6]  = orig_dp[6];
    st->shadow_dp[16] = orig_dp[16];

    const uint8_t *imx = VA_PTR(const uint8_t, *VA_PTR(const volatile uint32_t, st->live_imx_va));
    const void *info   = imx ? (const void *)(imx + 0x54cu) : (const void *)((const uint8_t *)orig_dp - 0x140u);
    uint32_t hv_va     = st->hv_pal_va - ((key & 2u) ? 0u : 24u);
    build_rec_fn_t fn  = (build_rec_fn_t)(uintptr_t)(*(const volatile uint32_t *)&st->build_rec_fn);
    fn(st->shadow_dp, info, VA_PTR(const void, hv_va), W15_IDX_0821, rec_ff, (void *)0);
    ((volatile uint8_t *)rec_ff)[0x118u] = imx ? ((const volatile uint8_t *)imx)[0x667u] : 0u;
    if (bidx) {
        *(volatile uint16_t *)(void *)(rec_ff + 6u) = 0x101bu; /* 2 * (27/32) = 27/16 V-sampling ratio for 2x2 binned 3:2 OG */
    }
    CP_DMB();
    st->synced_key = (uint8_t)key;
    return rec_ff;
}

__attribute__((noinline))
void *w15_dfe_common(void *unused, uint32_t r1, const uint32_t *mode_p, uint8_t *out_24b) {
    (void)unused;
    if (r1 || !mode_p || *mode_p != W15_TARGET_MODE_ID) return (void *)0;
    struct w15_drv_state *st = w15_st();
    uint32_t imx = *VA_PTR(const volatile uint32_t, st->live_imx_va);
    if (!imx) return (void *)0;
    const uint32_t *orig_dp = *(uint32_t *const volatile *)(uintptr_t)(imx + 0x684u);
    if (!orig_dp || !w15_gate(0u)) return (void *)0;
    w15_sync_shadow(orig_dp);
    if (out_24b) w15_memcpy(out_24b, (const uint8_t *)st->dfe_entry_ff, 24u);
    return (void *)st->dfe_entry_ff;
}

__attribute__((noinline))
static void w15_write_spi_load(struct w15_drv_state *st, uint32_t want_ff) {
    const uint8_t *col = (want_ff == 2u) ? ((const uint8_t *)st + 0xc0u) : (const uint8_t *)0;
    const uint8_t *row = VA_PTR(const uint8_t, st->spi_tbl_va);
    for (uint32_t n = W15_SPI_ROWS; n--; row += 0x18u) {
        *VA_PTR(uint8_t, *(const uint32_t *)(const void *)row) = col ? *col++ : row[4u + W15_SPI_COL_0821];
    }
    st->last_spi_ff = (uint8_t)want_ff;
    CP_DMB();
}

__attribute__((noinline))
uint32_t w15_write_spi_dispatch(uint32_t idx) {
    struct w15_drv_state *st = w15_st();
    st->slvsec_pending_restart = 0u;
    st->camcore_pending_sync   = 0u;
    uint32_t is23 = (idx == W15_IDX_0821);
    uint32_t m = is23 ? w15_decode_mode(st) : 0u;
    if (m) {
        w15_commit_active(st, m);
        w15_write_spi_load(st, 2u);
        return 1u;
    }
    st->active_ff   = (uint8_t)is23;
    st->last_spi_ff = (uint8_t)is23;
    if (is23) *VA_PTR(volatile uint16_t, st->zpd_0821_va) = (uint16_t)W15_ZPD_STOCK_0821;
    w15_set_nocache(st, 0u);
    return 0u;
}

__attribute__((noinline))
uint32_t w15_is_col_changed(void *unused, const uint8_t *p_b, const uint8_t *p_a) {
    (void)unused;
    struct w15_drv_state *st = w15_st();
    uint32_t a = *p_a, b = *p_b;
    if (a == W15_IDX_0821 || b == W15_IDX_0821) {
        uint32_t want = w15_decode_mode(st) ? 2u : 1u;
        uint32_t prev = st->last_spi_ff;
        if (!prev) prev = 1u;
        if (a == b) return (prev != want);
        if ((want | prev) > 1u) return 1u;
    }
    const uint32_t *col_tbl = VA_PTR(const uint32_t, st->col_tbl_va);
    return (col_tbl[a] != col_tbl[b]);
}

__attribute__((noinline))
uint32_t w15_slvsec_hold(const uint8_t *imx) {
    const volatile uint32_t *m = (const volatile uint32_t *)(const void *)(imx + 0x534u);
    uint32_t m0 = m[0], m1 = m[1];
    struct w15_drv_state *st = w15_st();
    if (m0 != m1) {
        if (m0 != W15_TARGET_MODE_ID) {
            st->last_slvsec_ff = 0u;
            w15_set_nocache(st, 0u);
        }
        st->slvsec_pending_restart = 0u;
        st->camcore_pending_sync   = 0u;
        return 1u;
    }
    if (m0 != W15_TARGET_MODE_ID || m1 != m[2] || (st->slvsec_pending_restart | imx[0x681u])) {
        return 0u;
    }
    if (st->camcore_pending_sync) {
        if (--st->camcore_pending_sync == 0u) w15_commit_active(st, 0u);
        return 0u;
    }

    uint32_t mode     = w15_decode_mode(st);
    uint32_t want_tag = mode ? 2u : 1u;
    uint32_t spi_tag  = st->last_spi_ff;
    if (!spi_tag) spi_tag = 1u;
    if (!st->active_ff) st->active_ff = (uint8_t)spi_tag;

    if (mode) w15_commit_active(st, mode);
    if (spi_tag != want_tag) {
        if (!mode) st->camcore_pending_sync = 2u;
        w15_write_spi_load(st, want_tag);
        spi_tag = want_tag;
    } else {
        uint32_t nt = st->nocache_ticks;
        if (nt) w15_set_nocache(st, nt - 1u);
    }
    uint32_t slv_tag = st->last_slvsec_ff;
    if (!slv_tag) slv_tag = 1u;
    if (spi_tag != slv_tag) {
        st->slvsec_pending_restart = 1u;
        return 1u;
    }
    return 0u;
}

__attribute__((noinline))
uint32_t w15_slvsec_restart(uint8_t *imx) {
    const volatile uint32_t *m = (const volatile uint32_t *)(const void *)(imx + 0x534u);
    uint32_t m0 = m[0], m1 = m[1], do_rst = 0u;
    if (imx[0x681u]) {
        imx[0x681u] = 0u;
        do_rst = 1u;
    } else if (m0 == m1 && m1 != m[2]) {
        do_rst = 1u;
    }
    if (m0 == W15_TARGET_MODE_ID) {
        struct w15_drv_state *st = w15_st();
        do_rst |= st->slvsec_pending_restart;
        if (do_rst) {
            st->slvsec_pending_restart = 0u;
            uint32_t sf = st->last_spi_ff;
            st->last_slvsec_ff = sf ? (uint8_t)sf : 1u;
        }
    }
    return do_rst;
}

__attribute__((noinline))
static struct w15_drv_state *w15_ensure_cc(void) {
    struct w15_drv_state *st = w15_st();
    uint8_t want_key = (st->active_prof == 1u) ? 2u : 1u;
    if (st->cc_unpacked_key == want_key) return st;

    uint32_t cpsr = irq_save();
    uint8_t cur = st->cc_unpacked_key;
    if (cur != want_key) {
        if (!cur) {
            const struct w15_unpack_job *j = VA_PTR(const struct w15_unpack_job, st->jobs_va);
            for (uint32_t i = 4u; i--; j++) {
                uint8_t *dst = VA_PTR(uint8_t, j->dst_va);
                w15_memcpy(dst, VA_PTR(const uint8_t, j->src_va), j->len);
                w15_apply_delta((uint32_t *)(void *)dst, j->delta_va);
            }
        }
        if (cur || want_key == 2u) {
            const struct w15_profile_desc *ov =
                ((const struct w15_profile_desc *)((const uint8_t *)st - 0xf8u)) + (want_key == 2u ? 1u : 2u);
            uint8_t *cc_l = VA_PTR(uint8_t, st->cc_head_l);
            w15_apply_delta((uint32_t *)(void *)cc_l,           ov->cc_delta_l);
            w15_apply_delta((uint32_t *)(void *)(cc_l + 3000u), ov->cc_delta_r);
        }
        CP_DMB();
        st->cc_unpacked_key = want_key;
    }
    irq_restore(cpsr);
    return st;
}

__attribute__((noinline))
uint32_t w15_get_cc(const uint8_t *req, uint32_t is_zaf) {
    uint32_t off;
    if (is_zaf) {
        if (*(const uint16_t *)(const void *)(req + 8u) || req[10u] > 1u) return 0u;
        off = 0x2000u + (req[10u] ? 624u : 0u);
    } else {
        uint32_t side = *(const uint32_t *)(const void *)(req + 8u);
        if (*(const uint16_t *)(const void *)(req + 12u) || (side != 0x0eu && side != 0x1au)) return 0u;
        off = (side == 0x1au) ? 3000u : 0u;
    }
    return w15_ensure_cc()->cc_head_l + off;
}
