/*
 * scope120p_cp_drv.c — Wave 22 Non-Licensed 100% Full-Frame 2x2-Binned 2.40:1 CinemaScope @ 119.88p / 100p
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) cpapp-b.bin RX cave 0x00c2f5c0..0x00c2fc40 (1664 B)
 *
 * Design invariants:
 *   - 0 B .data / .bss / .rodata; all state in Boot RW RAM 0x00117000..0x00123000
 *   - 0 non-stack ldrd/strd (Strongly-Ordered AlignmentFault safe)
 *   - 0 .rodata writes (ZPD_OPB relocated to RW 0x00117400)
 *   - Strictly isolated to XAVC S HD 120p/100p via st->in_120p; Stills, 24p/30p/60p & S35 HD 60p stay 100% stock!
 */
#include "scope120p_cp_drv.h"

#define VA_PTR(t, a) ((t *)(uintptr_t)(a))
typedef void (*build_rec_fn_t)(void *dp, const void *info, const void *hv, uint32_t idx, void *rec0, void *rec1);
#define CP_DMB() __asm__ volatile("dmb ish" ::: "memory")

__attribute__((noinline))
static struct s120_drv_state *s120_st(void) {
    struct s120_drv_state *p;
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
static void s120_memcpy(uint8_t *dst, const uint8_t *src, uint32_t n) {
    while (n--) *dst++ = *src++;
}

__attribute__((noinline))
static void s120_apply_delta(uint32_t *dst, uint32_t delta_va) {
    const volatile uint32_t *p = VA_PTR(const volatile uint32_t, delta_va);
    for (uint32_t n = *p++; n--; p += 2) {
        dst[p[0]] = p[1];
    }
}

__attribute__((noinline))
uint32_t s120_reg_enabled(void) {
    const struct s120_drv_state *st = s120_st();
    return (*VA_PTR(const volatile uint32_t, st->reg_va) != st->reg_off_magic) ? 1u : 0u;
}

/* Called by 120p/60p selector hooks to track whether 0x0b21 belongs to 120p/100p Scope or Stock S35 HD 60p. */
__attribute__((noinline))
uint32_t s120_set_in_120p(uint32_t want) {
    struct s120_drv_state *st = s120_st();
    uint32_t on = (want && s120_reg_enabled()) ? 1u : 0u;
    st->in_120p = (uint8_t)on;
    CP_DMB();
    return on;
}

__attribute__((noinline))
static uint32_t s120_want_active(const struct s120_drv_state *st) {
    return (st->in_120p && (*VA_PTR(const volatile uint32_t, st->reg_va) != st->reg_off_magic)) ? 1u : 0u;
}

__attribute__((noinline))
static void s120_set_nocache(struct s120_drv_state *st, uint32_t ticks) {
    st->nocache_ticks = (uint8_t)ticks;
    *VA_PTR(volatile uint8_t, st->cc_nocache_va) = ticks ? 1u : 0u;
    CP_DMB();
}

__attribute__((noinline))
static void s120_commit_active(struct s120_drv_state *st, uint32_t on) {
    uint8_t old_af = st->active_120p;
    uint8_t af     = on ? 2u : 1u;
    st->active_120p = af;
    *VA_PTR(volatile uint16_t, st->zpd_0b21_va) = on ? (uint16_t)S120_ZPD_VROI_61 : (uint16_t)S120_ZPD_STOCK_0B21;
    if (old_af != af) {
        s120_set_nocache(st, 4u);
    } else {
        CP_DMB();
    }
}

/* is_spi==0 -> active_120p (CamCore/DrvParam/Dfe/rate-class); is_spi==1 -> last_spi_120p (UpdateSlvsec pad!). */
__attribute__((noinline))
uint32_t s120_gate(uint32_t is_spi) {
    struct s120_drv_state *st = s120_st();
    uint32_t want = s120_want_active(st);
    if (is_spi) {
        uint32_t sf = st->last_spi_120p;
        return sf ? (sf == 2u) : want;
    }
    uint32_t af = st->active_120p;
    if (af == 1u) {
        if (!want) return 0u;
        /* 0x0b21 switched from Stock S35 HD 60p -> 120p Scope before WriteSpi ran! */
        if (!(st->slvsec_pending_restart | (uint8_t)st->camcore_pending_sync)) {
            s120_commit_active(st, 1u);
            return 1u;
        }
        return 0u;
    }
    if (!af && !want) return 0u;
    if (want && !(st->slvsec_pending_restart | (uint8_t)st->camcore_pending_sync)) {
        s120_commit_active(st, 1u);
        if (!af) st->active_120p = 0u;
    }
    return want ? 1u : (af == 2u);
}

__attribute__((noinline))
void *s120_sync_shadow(const uint32_t *orig_dp) {
    struct s120_drv_state *st = s120_st();
    uint8_t *rec_ff = VA_PTR(uint8_t, st->rec_ff);
    uint32_t is_pal = ((const uint8_t *)orig_dp)[0x0cu] & 1u;
    uint32_t key    = 0x80u + (is_pal << 1);
    if (st->synced_key == (uint8_t)key &&
        *(const volatile uint16_t *)(const void *)(rec_ff + 0x66u) == 1460u) {
        return rec_ff;
    }

    s120_memcpy((uint8_t *)(uintptr_t)st->shadow_dp, VA_PTR(const uint8_t, st->shadow_tmpl_va), 0x48u);
    s120_memcpy((uint8_t *)(uintptr_t)st->shadow_dp, (const uint8_t *)orig_dp, 0x14u);
    st->shadow_dp[6]  = orig_dp[6];
    st->shadow_dp[16] = orig_dp[16];

    const uint8_t *imx = VA_PTR(const uint8_t, *VA_PTR(const volatile uint32_t, st->live_imx_va));
    const void *info   = imx ? (const void *)(imx + 0x54cu) : (const void *)((const uint8_t *)orig_dp - 0x140u);
    uint32_t hv_va     = st->hv_pal_va - (is_pal ? 0u : 24u);
    build_rec_fn_t fn  = (build_rec_fn_t)(uintptr_t)(st->build_rec_fn);
    fn((void *)(uintptr_t)st->shadow_dp, info, VA_PTR(const void, hv_va), S120_IDX_0B21, rec_ff, (void *)0);
    ((volatile uint8_t *)rec_ff)[0x118u] = imx ? ((const volatile uint8_t *)imx)[0x667u] : 0u;
    CP_DMB();
    st->synced_key = (uint8_t)key;
    return rec_ff;
}

__attribute__((noinline))
void *s120_dfe_common(void *unused, uint32_t r1, const uint32_t *mode_p, uint8_t *out_24b) {
    (void)unused;
    if (r1 || !mode_p || *mode_p != S120_TARGET_MODE_ID) return (void *)0;
    struct s120_drv_state *st = s120_st();
    uint32_t imx = *VA_PTR(const volatile uint32_t, st->live_imx_va);
    if (!imx) return (void *)0;
    const uint32_t *orig_dp = *(uint32_t *const volatile *)(uintptr_t)(imx + 0x684u);
    if (!orig_dp || !s120_gate(0u)) return (void *)0;
    s120_sync_shadow(orig_dp);
    if (out_24b) s120_memcpy(out_24b, (const uint8_t *)(uintptr_t)st->dfe_entry_ff, 24u);
    return (void *)(uintptr_t)st->dfe_entry_ff;
}

__attribute__((noinline))
static void s120_write_spi_load(struct s120_drv_state *st, uint32_t want_tag) {
    const uint8_t *col = (want_tag == 2u) ? ((const uint8_t *)st + 0xc0u) : (const uint8_t *)0;
    const uint8_t *row = VA_PTR(const uint8_t, st->spi_tbl_va);
    for (uint32_t n = S120_SPI_ROWS; n--; row += 0x18u) {
        *VA_PTR(uint8_t, *(const uint32_t *)(const void *)row) = col ? *col++ : row[4u + S120_SPI_COL_0B21];
    }
    st->last_spi_120p = (uint8_t)want_tag;
    CP_DMB();
}

__attribute__((noinline))
uint32_t s120_write_spi_dispatch(uint32_t idx) {
    struct s120_drv_state *st = s120_st();
    st->slvsec_pending_restart = 0u;
    st->camcore_pending_sync   = 0u;
    uint32_t is26 = (idx == S120_IDX_0B21);
    uint32_t on   = is26 ? s120_want_active(st) : 0u;
    if (on) {
        s120_commit_active(st, 1u);
        s120_write_spi_load(st, 2u);
        return 1u;
    }
    st->active_120p   = (uint8_t)is26;
    st->last_spi_120p = (uint8_t)is26;
    if (is26) *VA_PTR(volatile uint16_t, st->zpd_0b21_va) = (uint16_t)S120_ZPD_STOCK_0B21;
    s120_set_nocache(st, 0u);
    return 0u;
}

__attribute__((noinline))
uint32_t s120_is_col_changed(void *unused, const uint8_t *p_b, const uint8_t *p_a) {
    (void)unused;
    struct s120_drv_state *st = s120_st();
    uint32_t a = *p_a, b = *p_b;
    if (a == S120_IDX_0B21 || b == S120_IDX_0B21) {
        uint32_t want = s120_want_active(st) ? 2u : 1u;
        uint32_t prev = st->last_spi_120p;
        if (!prev) prev = 1u;
        if (a == b) return (prev != want);
        if ((want | prev) > 1u) return 1u;
    }
    const uint32_t *col_tbl = VA_PTR(const uint32_t, st->col_tbl_va);
    return (col_tbl[a] != col_tbl[b]);
}

__attribute__((noinline))
uint32_t s120_slvsec_hold(const uint8_t *imx) {
    const volatile uint32_t *m = (const volatile uint32_t *)(const void *)(imx + 0x534u);
    uint32_t m0 = m[0], m1 = m[1];
    struct s120_drv_state *st = s120_st();
    if (m0 != m1) {
        if (m0 != S120_TARGET_MODE_ID) {
            st->last_slvsec_120p = 0u;
            s120_set_nocache(st, 0u);
        }
        st->slvsec_pending_restart = 0u;
        st->camcore_pending_sync   = 0u;
        return 1u;
    }
    if (m0 != S120_TARGET_MODE_ID || m1 != m[2] || (st->slvsec_pending_restart | imx[0x681u])) {
        return 0u;
    }
    if (st->camcore_pending_sync) {
        if (--st->camcore_pending_sync == 0u) s120_commit_active(st, 0u);
        return 0u;
    }

    uint32_t on       = s120_want_active(st);
    uint32_t want_tag = on ? 2u : 1u;
    uint32_t spi_tag  = st->last_spi_120p;
    if (!spi_tag) spi_tag = 1u;
    if (!st->active_120p) st->active_120p = (uint8_t)spi_tag;

    if (on) s120_commit_active(st, 1u);
    if (spi_tag != want_tag) {
        if (!on) st->camcore_pending_sync = 2u;
        s120_write_spi_load(st, want_tag);
        spi_tag = want_tag;
    } else {
        uint32_t nt = st->nocache_ticks;
        if (nt) s120_set_nocache(st, nt - 1u);
    }
    uint32_t slv_tag = st->last_slvsec_120p;
    if (!slv_tag) slv_tag = 1u;
    if (spi_tag != slv_tag) {
        st->slvsec_pending_restart = 1u;
        return 1u;
    }
    return 0u;
}

__attribute__((noinline))
uint32_t s120_slvsec_restart(uint8_t *imx) {
    const volatile uint32_t *m = (const volatile uint32_t *)(const void *)(imx + 0x534u);
    uint32_t m0 = m[0], m1 = m[1], do_rst = 0u;
    if (imx[0x681u]) {
        imx[0x681u] = 0u;
        do_rst = 1u;
    } else if (m0 == m1 && m1 != m[2]) {
        do_rst = 1u;
    }
    if (m0 == S120_TARGET_MODE_ID) {
        struct s120_drv_state *st = s120_st();
        do_rst |= st->slvsec_pending_restart;
        if (do_rst) {
            st->slvsec_pending_restart = 0u;
            uint32_t sf = st->last_spi_120p;
            st->last_slvsec_120p = sf ? (uint8_t)sf : 1u;
        }
    }
    return do_rst;
}

__attribute__((noinline))
static struct s120_drv_state *s120_ensure_cc(void) {
    struct s120_drv_state *st = s120_st();
    if (st->cc_unpacked) return st;

    uint32_t cpsr = irq_save();
    if (!st->cc_unpacked) {
        const struct s120_unpack_job *j = VA_PTR(const struct s120_unpack_job, st->jobs_va);
        for (uint32_t i = 4u; i--; j++) {
            uint8_t *dst = VA_PTR(uint8_t, j->dst_va);
            s120_memcpy(dst, VA_PTR(const uint8_t, j->src_va), j->len);
            s120_apply_delta((uint32_t *)(void *)dst, j->delta_va);
        }
        CP_DMB();
        st->cc_unpacked = 1u;
    }
    irq_restore(cpsr);
    return st;
}

__attribute__((noinline))
uint32_t s120_get_cc(const uint8_t *req, uint32_t is_zaf) {
    uint32_t off;
    if (is_zaf) {
        if (*(const uint16_t *)(const void *)(req + 8u) || req[10u] > 1u) return 0u;
        off = 0x2000u + (req[10u] ? 624u : 0u);
    } else {
        uint32_t side = *(const uint32_t *)(const void *)(req + 8u);
        if (*(const uint16_t *)(const void *)(req + 12u) || (side != 0x0eu && side != 0x1au)) return 0u;
        off = (side == 0x1au) ? 3000u : 0u;
    }
    return s120_ensure_cc()->cc_head_l + off;
}
