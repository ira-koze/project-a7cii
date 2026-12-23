/*
 * og1080_hfr_cp_drv.c — Wave 29 Fix: Non-Licensed 1080p 3:2 Open Gate @ 50p / 59.94p / 100p PAL
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) cpapp-b.bin RX cave 0x00c2f400..0x00c2fe20
 *
 * Design invariants:
 *   - 0 B .data / .bss / .rodata; all state in Boot RW RAM 0x00117000..0x00123000
 *   - 0 non-stack ldrd/strd (Strongly-Ordered AlignmentFault safe)
 *   - 0 .rodata writes (ZPD_OPB relocated to RW 0x00117400)
 *   - 0x0b20 active ONLY for 50p/59.94p HD (in_hfr_b20==1); 25p/30p/24p HD stay 100% Stock!
 *   - 0x0ae0 active STRICTLY ONLY for 100p PAL (orig_dp[0x0c]==1); 119.88p NTSC stays 100% Stock 16:9!
 *   - Wave 29 Fixes:
 *       1. og10_is_pal() checks firmware-proven orig_dp[0x0c] via *(u32*)(imx+0x684) (SetPalMode @ 0x0098d8ce /
 *          GetHV @ 0x0098cdd2) instead of Stills 0xa000 adjust byte imx+0x667!
 *       2. Dynamic evffill_c2_v1 LiveView 3:2 coupling via OG_MODE_REG_CP (0x00115780).
 */
#include "og1080_hfr_cp_drv.h"

#define VA_PTR(t, a) ((t *)(uintptr_t)(a))
typedef void (*build_rec_fn_t)(void *dp, const void *info, const void *hv, uint32_t idx, void *rec0, void *rec1);
#define CP_DMB() __asm__ volatile("dmb ish" ::: "memory")

__attribute__((noinline))
static struct og10_drv_state *og10_st(void) {
    struct og10_drv_state *p;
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
static void og10_memcpy(uint8_t *dst, const uint8_t *src, uint32_t n) {
    while (n--) *dst++ = *src++;
}

__attribute__((noinline))
static void og10_apply_delta(uint32_t *dst, uint32_t delta_va) {
    const volatile uint32_t *p = VA_PTR(const volatile uint32_t, delta_va);
    for (uint32_t n = *p++; n--; p += 2) {
        dst[p[0]] = p[1];
    }
}

__attribute__((noinline))
uint32_t og10_reg_enabled(void) {
    const struct og10_drv_state *st = og10_st();
    return (*VA_PTR(const volatile uint32_t, st->reg_va) != st->reg_off_magic) ? 1u : 0u;
}

__attribute__((noinline))
uint32_t og10_is_pal_enabled(void) {
    const struct og10_drv_state *st = og10_st();
    if (*VA_PTR(const volatile uint32_t, st->reg_va) == st->reg_off_magic) return 0u;
    uint32_t imx = *VA_PTR(const volatile uint32_t, st->live_imx_va);
    if (!imx) return 0u;
    uint32_t orig_dp = *VA_PTR(const volatile uint32_t, imx + 0x684u);
    if (!orig_dp) return 0u;
    return (*VA_PTR(const volatile uint8_t, orig_dp + 0x0cu) & 1u);
}

__attribute__((noinline))
void og10_set_evf_aspect(uint32_t on) {
    *VA_PTR(volatile uint32_t, OG10_ADDR_EVF_OG_REG) = on ? OG10_EVF_MODE_ON : 0u;
    CP_DMB();
}

__attribute__((noinline))
uint32_t og10_set_in_hfr_b20(uint32_t want) {
    struct og10_drv_state *st = og10_st();
    uint32_t on = (want && og10_reg_enabled()) ? 1u : 0u;
    st->in_hfr_b20 = (uint8_t)on;
    CP_DMB();
    return on;
}

__attribute__((noinline))
static uint32_t og10_want_idx(const struct og10_drv_state *st, uint32_t idx) {
    if (*VA_PTR(const volatile uint32_t, st->reg_va) == st->reg_off_magic) return 0u;
    if (idx == OG10_IDX_0B20) return st->in_hfr_b20 ? 1u : 0u;
    if (idx == OG10_IDX_0AE0) return og10_is_pal_enabled();
    return 0u;
}

__attribute__((noinline))
static void og10_set_nocache(struct og10_drv_state *st, uint32_t ticks) {
    st->nocache_ticks = (uint8_t)ticks;
    *VA_PTR(volatile uint8_t, st->cc_nocache_va) = ticks ? 1u : 0u;
    CP_DMB();
}

__attribute__((noinline))
static void og10_commit_active(struct og10_drv_state *st, uint32_t idx, uint32_t on) {
    volatile uint8_t *af_p = (idx == OG10_IDX_0AE0) ? &st->active_ae0 : &st->active_b20;
    uint32_t zpd_va        = (idx == OG10_IDX_0AE0) ? st->zpd_0ae0_va : st->zpd_0b20_va;
    uint8_t old_af = *af_p;
    uint8_t af     = on ? 2u : 1u;
    *af_p = af;
    *VA_PTR(volatile uint16_t, zpd_va) = on ? (uint16_t)OG10_ZPD_3X3_OG : (uint16_t)OG10_ZPD_STOCK_HD;
    og10_set_evf_aspect(on);
    if (old_af != af) {
        og10_set_nocache(st, 4u);
    } else {
        CP_DMB();
    }
}

/* idx in {11 (0x0ae0), 12 (0x0b20)}; is_spi==0 -> active CamCore/DrvParam; is_spi==1 -> last_spi */
__attribute__((noinline))
uint32_t og10_gate(uint32_t idx, uint32_t is_spi) {
    struct og10_drv_state *st = og10_st();
    uint32_t want = og10_want_idx(st, idx);
    volatile uint8_t *af_p = (idx == OG10_IDX_0AE0) ? &st->active_ae0 : &st->active_b20;
    volatile uint8_t *sf_p = (idx == OG10_IDX_0AE0) ? &st->last_spi_ae0 : &st->last_spi_b20;
    if (is_spi) {
        uint32_t sf = *sf_p;
        return sf ? (sf == 2u) : want;
    }
    uint32_t af = *af_p;
    if (af == 1u) {
        if (!want) return 0u;
        if (!(st->slvsec_pending_restart | st->camcore_pending_sync)) {
            og10_commit_active(st, idx, 1u);
            return 1u;
        }
        return 0u;
    }
    if (!af && !want) return 0u;
    if (want && !(st->slvsec_pending_restart | st->camcore_pending_sync)) {
        og10_commit_active(st, idx, 1u);
        if (!af) *af_p = 0u;
    }
    return want ? 1u : (af == 2u);
}

__attribute__((noinline))
void *og10_sync_shadow(const uint32_t *orig_dp, uint32_t idx) {
    struct og10_drv_state *st = og10_st();
    uint32_t is_ae0   = (idx == OG10_IDX_0AE0);
    uint8_t *rec_va   = VA_PTR(uint8_t, is_ae0 ? st->rec_ae0 : st->rec_b20);
    uint32_t bdl_va   = is_ae0 ? st->bundle_ae0_va : st->bundle_b20_va;
    volatile uint8_t *key_p = is_ae0 ? &st->synced_key_ae0 : &st->synced_key_b20;
    uint32_t is_pal   = ((const uint8_t *)orig_dp)[0x0cu] & 1u;
    uint32_t key      = 0x80u + (is_pal << 1);
    if (*key_p == (uint8_t)key &&
        *(const volatile uint16_t *)(const void *)(rec_va + 0x66u) == 1554u) {
        return rec_va;
    }

    og10_memcpy((uint8_t *)(uintptr_t)st->shadow_dp, VA_PTR(const uint8_t, bdl_va + 264u), 0x48u);
    og10_memcpy((uint8_t *)(uintptr_t)st->shadow_dp, (const uint8_t *)orig_dp, 0x14u);
    st->shadow_dp[6]  = orig_dp[6];
    st->shadow_dp[16] = orig_dp[16];

    const uint8_t *imx = VA_PTR(const uint8_t, *VA_PTR(const volatile uint32_t, st->live_imx_va));
    const void *info   = imx ? (const void *)(imx + 0x54cu) : (const void *)((const uint8_t *)orig_dp - 0x140u);
    uint32_t hv_va     = bdl_va + (is_pal ? 0x70u : 0x58u);
    build_rec_fn_t fn  = (build_rec_fn_t)(uintptr_t)(st->build_rec_fn);
    fn((void *)(uintptr_t)st->shadow_dp, info, VA_PTR(const void, hv_va), idx, rec_va, (void *)0);
    ((volatile uint8_t *)rec_va)[0x118u] = imx ? ((const volatile uint8_t *)imx)[0x667u] : 0u;
    CP_DMB();
    *key_p = (uint8_t)key;
    return rec_va;
}

__attribute__((noinline))
void *og10_vt20_ptr(const uint8_t *orig_dp, uint32_t idx) {
    struct og10_drv_state *st = og10_st();
    uint32_t bdl_va = (idx == OG10_IDX_0AE0) ? st->bundle_ae0_va : st->bundle_b20_va;
    uint32_t is_pal = orig_dp[0x0cu] & 1u;
    return VA_PTR(void, bdl_va + (is_pal ? 0x70u : 0x58u));
}

__attribute__((noinline))
void *og10_vt24_ptr(uint32_t idx) {
    struct og10_drv_state *st = og10_st();
    uint32_t bdl_va = (idx == OG10_IDX_0AE0) ? st->bundle_ae0_va : st->bundle_b20_va;
    return VA_PTR(void, bdl_va + 0x30u);
}

__attribute__((noinline))
void *og10_dfe_common(void *unused, uint32_t r1, const uint32_t *mode_p, uint8_t *out_24b) {
    (void)unused;
    if (r1 || !mode_p) return (void *)0;
    uint32_t mid = *mode_p;
    uint32_t idx;
    if (mid == OG10_MODE_0B20) idx = OG10_IDX_0B20;
    else if (mid == OG10_MODE_0AE0) idx = OG10_IDX_0AE0;
    else return (void *)0;

    struct og10_drv_state *st = og10_st();
    uint32_t imx = *VA_PTR(const volatile uint32_t, st->live_imx_va);
    if (!imx) return (void *)0;
    const uint32_t *orig_dp = *(uint32_t *const volatile *)(uintptr_t)(imx + 0x684u);
    if (!orig_dp || !og10_gate(idx, 0u)) return (void *)0;
    og10_sync_shadow(orig_dp, idx);
    const uint8_t *dfe = (idx == OG10_IDX_0AE0)
        ? (const uint8_t *)(uintptr_t)st->dfe_entry_ae0
        : (const uint8_t *)(uintptr_t)st->dfe_entry_b20;
    if (out_24b) og10_memcpy(out_24b, dfe, 24u);
    return (void *)(uintptr_t)dfe;
}

__attribute__((noinline))
static void og10_write_spi_load(struct og10_drv_state *st, uint32_t idx, uint32_t want_tag) {
    const uint8_t *col = (want_tag == 2u) ? ((const uint8_t *)st + 0x100u) : (const uint8_t *)0;
    uint32_t stock_col = (idx == OG10_IDX_0AE0) ? OG10_SPI_COL_0AE0 : OG10_SPI_COL_0B20;
    const uint8_t *row = VA_PTR(const uint8_t, st->spi_tbl_va);
    for (uint32_t n = OG10_SPI_ROWS; n--; row += 0x18u) {
        *VA_PTR(uint8_t, *(const uint32_t *)(const void *)row) = col ? *col++ : row[4u + stock_col];
    }
    if (idx == OG10_IDX_0AE0) st->last_spi_ae0 = (uint8_t)want_tag;
    else                      st->last_spi_b20 = (uint8_t)want_tag;
    CP_DMB();
}

__attribute__((noinline))
uint32_t og10_write_spi_dispatch(uint32_t idx) {
    struct og10_drv_state *st = og10_st();
    st->slvsec_pending_restart = 0u;
    st->camcore_pending_sync   = 0u;
    if (idx == OG10_IDX_0B20 || idx == OG10_IDX_0AE0) {
        if (og10_want_idx(st, idx)) {
            og10_commit_active(st, idx, 1u);
            og10_write_spi_load(st, idx, 2u);
            return 1u;
        }
        if (idx == OG10_IDX_0AE0) {
            st->active_ae0 = 1u; st->last_spi_ae0 = 1u;
            *VA_PTR(volatile uint16_t, st->zpd_0ae0_va) = (uint16_t)OG10_ZPD_STOCK_HD;
        } else {
            st->active_b20 = 1u; st->last_spi_b20 = 1u;
            *VA_PTR(volatile uint16_t, st->zpd_0b20_va) = (uint16_t)OG10_ZPD_STOCK_HD;
        }
        og10_set_evf_aspect(0u);
        og10_set_nocache(st, 0u);
        return 0u;
    }
    st->active_b20 = 0u; st->last_spi_b20 = 0u;
    st->active_ae0 = 0u; st->last_spi_ae0 = 0u;
    og10_set_evf_aspect(0u);
    og10_set_nocache(st, 0u);
    return 0u;
}

__attribute__((noinline))
uint32_t og10_is_col_changed(void *unused, const uint8_t *p_b, const uint8_t *p_a) {
    (void)unused;
    struct og10_drv_state *st = og10_st();
    uint32_t a = *p_a, b = *p_b;
    uint32_t a_tgt = (a == OG10_IDX_0B20 || a == OG10_IDX_0AE0);
    uint32_t b_tgt = (b == OG10_IDX_0B20 || b == OG10_IDX_0AE0);
    if (a_tgt || b_tgt) {
        if (a == b) {
            uint32_t want = og10_want_idx(st, a) ? 2u : 1u;
            uint32_t prev = (a == OG10_IDX_0AE0) ? st->last_spi_ae0 : st->last_spi_b20;
            if (!prev) prev = 1u;
            return (prev != want);
        }
        uint32_t wa = a_tgt ? (og10_want_idx(st, a) ? 2u : 1u) : 1u;
        uint32_t pb = b_tgt ? ((b == OG10_IDX_0AE0) ? st->last_spi_ae0 : st->last_spi_b20) : 1u;
        if (!pb) pb = 1u;
        if ((wa | pb) > 1u) return 1u;
    }
    const uint32_t *col_tbl = VA_PTR(const uint32_t, st->col_tbl_va);
    return (col_tbl[a] != col_tbl[b]);
}

__attribute__((noinline))
uint32_t og10_slvsec_hold(const uint8_t *imx) {
    const volatile uint32_t *m = (const volatile uint32_t *)(const void *)(imx + 0x534u);
    uint32_t m0 = m[0], m1 = m[1];
    struct og10_drv_state *st = og10_st();
    uint32_t is_tgt = (m0 == OG10_MODE_0B20 || m0 == OG10_MODE_0AE0);
    if (m0 != m1) {
        if (!is_tgt) {
            st->last_slvsec_tag = 0u;
            og10_set_evf_aspect(0u);
            og10_set_nocache(st, 0u);
        }
        st->slvsec_pending_restart = 0u;
        st->camcore_pending_sync   = 0u;
        return 1u;
    }
    if (!is_tgt || m1 != m[2] || (st->slvsec_pending_restart | imx[0x681u])) {
        return 0u;
    }
    uint32_t idx = (m0 == OG10_MODE_0AE0) ? OG10_IDX_0AE0 : OG10_IDX_0B20;
    if (st->camcore_pending_sync) {
        if (--st->camcore_pending_sync == 0u) og10_commit_active(st, idx, 0u);
        return 0u;
    }

    uint32_t on       = og10_want_idx(st, idx);
    uint32_t want_tag = on ? 2u : 1u;
    volatile uint8_t *af_p = (idx == OG10_IDX_0AE0) ? &st->active_ae0 : &st->active_b20;
    volatile uint8_t *sf_p = (idx == OG10_IDX_0AE0) ? &st->last_spi_ae0 : &st->last_spi_b20;
    uint32_t spi_tag  = *sf_p;
    if (!spi_tag) spi_tag = 1u;
    if (!*af_p) *af_p = (uint8_t)spi_tag;

    if (on) og10_commit_active(st, idx, 1u);
    if (spi_tag != want_tag) {
        if (!on) st->camcore_pending_sync = 2u;
        og10_write_spi_load(st, idx, want_tag);
        spi_tag = want_tag;
    } else {
        uint32_t nt = st->nocache_ticks;
        if (nt) og10_set_nocache(st, nt - 1u);
    }
    uint32_t slv_tag = st->last_slvsec_tag;
    if (!slv_tag) slv_tag = 1u;
    if (spi_tag != slv_tag) {
        st->slvsec_pending_restart = 1u;
        return 1u;
    }
    return 0u;
}

__attribute__((noinline))
uint32_t og10_slvsec_restart(uint8_t *imx) {
    const volatile uint32_t *m = (const volatile uint32_t *)(const void *)(imx + 0x534u);
    uint32_t m0 = m[0], m1 = m[1], do_rst = 0u;
    if (imx[0x681u]) {
        imx[0x681u] = 0u;
        do_rst = 1u;
    } else if (m0 == m1 && m1 != m[2]) {
        do_rst = 1u;
    }
    if (m0 == OG10_MODE_0B20 || m0 == OG10_MODE_0AE0) {
        struct og10_drv_state *st = og10_st();
        do_rst |= st->slvsec_pending_restart;
        if (do_rst) {
            st->slvsec_pending_restart = 0u;
            uint32_t sf = (m0 == OG10_MODE_0AE0) ? st->last_spi_ae0 : st->last_spi_b20;
            st->last_slvsec_tag = sf ? (uint8_t)sf : 1u;
        }
    }
    return do_rst;
}

__attribute__((noinline))
static struct og10_drv_state *og10_ensure_cc(void) {
    struct og10_drv_state *st = og10_st();
    if (st->cc_unpacked) return st;

    uint32_t cpsr = irq_save();
    if (!st->cc_unpacked) {
        const struct og10_unpack_job *j = VA_PTR(const struct og10_unpack_job, st->jobs_va);
        for (uint32_t i = 4u; i--; j++) {
            uint8_t *dst = VA_PTR(uint8_t, j->dst_va);
            og10_memcpy(dst, VA_PTR(const uint8_t, j->src_va), j->len);
            og10_apply_delta((uint32_t *)(void *)dst, j->delta_va);
        }
        CP_DMB();
        st->cc_unpacked = 1u;
    }
    irq_restore(cpsr);
    return st;
}

__attribute__((noinline))
uint32_t og10_get_cc(const uint8_t *req, uint32_t is_zaf) {
    uint32_t off;
    if (is_zaf) {
        if (*(const uint16_t *)(const void *)(req + 8u) || req[10u] > 1u) return 0u;
        off = 0x2000u + (req[10u] ? 624u : 0u);
    } else {
        uint32_t mid  = *(const uint32_t *)(const void *)req;
        uint32_t side = *(const uint32_t *)(const void *)(req + 8u);
        if (*(const uint16_t *)(const void *)(req + 12u) || side != 3u) return 0u;
        off = (mid == OG10_MODE_0AE0) ? 3000u : 0u;
    }
    return og10_ensure_cc()->cc_head_b20 + off;
}
