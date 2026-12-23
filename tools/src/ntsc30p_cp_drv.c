/*
 * ntsc30p_cp_drv.c — Wave 29 Fix: Positive-Margin 29.97p / 30p Silicon Lab CP Driver
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) cpapp-b.bin RX cave 0x00c2f400..0x00c2fe20
 *
 * Wave 29 Real-Silicon Root-Cause Fixes (CT6_20261223T150514Z_one_session_41steps):
 *   1. [OG4K] Write *(u16*)(rec_ff + 6u) = 0x101bu (27/16 V-sampling ratio) matching ff60p_2f_8lane_drv.c:123!
 *      Without 0x101bu, BuildRec left rec_ff+6 = 0x0102 (2/1), causing SyncRCCalc 0x004d491e -> 0x00b38d20 ->
 *      0x0013e950 to compute PAR_Q12 = (32/27)*4096 and vertically crop 4336x2438 3:2 LRC back to 16:9 EVERY frame!
 *   2. [OG4K + SCOPE12B] Fix n30_is_ntsc_enabled() to read firmware-proven orig_dp[0x0c] via *(u32*)(imx + 0x684u)
 *      (SetPalMode @ 0x0098d8ce / DrvParam::GetHV @ 0x0098cdd2) instead of Stills 0xa000 adjust byte imx + 0x667!
 *   3. [OG4K + SCOPE12B] Dynamically update OG_MODE_REG_CP (0x00115780) for evffill_c2_v1 LiveView framing
 *      (0x4F470001 = 3:2 for og30p_4k, 0x4F470005 = 2.4:1 for scope30p_12b; cleared to 0 whenever inactive).
 *
 * Design invariants:
 *   - 0 B .data / .bss / .rodata; all state in Boot RW RAM 0x00117000..0x00123000
 *   - 0 non-stack ldrd/strd (Strongly-Ordered AlignmentFault safe)
 *   - 0 .rodata writes (ZPD_OPB relocated to RW 0x00117400)
 *   - Strictly isolated to NTSC 29.97p 4K (0x0880 && orig_dp[0x0c] == 0 && reg != OFF);
 *     PAL 25p (orig_dp[0x0c] == 1), NTSC 23.98p (0x08c0), 59.94p (0x0821), HD & Stills 100% Stock!
 */
#include "ntsc30p_cp_drv.h"

#define VA_PTR(t, a) ((t *)(uintptr_t)(a))
typedef void (*build_rec_fn_t)(void *dp, const void *info, const void *hv, uint32_t idx, void *rec0, void *rec1);
#define CP_DMB() __asm__ volatile("dmb ish" ::: "memory")

__attribute__((noinline))
static struct n30_drv_state *n30_st(void) {
    struct n30_drv_state *p;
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
static void n30_memcpy(uint8_t *dst, const uint8_t *src, uint32_t n) {
    while (n--) *dst++ = *src++;
}

__attribute__((noinline))
static void n30_apply_delta(uint32_t *dst, uint32_t delta_va) {
    const volatile uint32_t *p = VA_PTR(const volatile uint32_t, delta_va);
    for (uint32_t n = *p++; n--; p += 2) {
        dst[p[0]] = p[1];
    }
}

__attribute__((noinline))
uint32_t n30_is_ntsc_enabled(void) {
    const struct n30_drv_state *st = n30_st();
    if (*VA_PTR(const volatile uint32_t, st->reg_va) == st->reg_off_magic) return 0u;
    uint32_t imx = *VA_PTR(const volatile uint32_t, st->live_imx_va);
    if (!imx) return 0u;
    uint32_t orig_dp = *VA_PTR(const volatile uint32_t, imx + 0x684u);
    if (!orig_dp) return 0u;
    return ((*VA_PTR(const volatile uint8_t, orig_dp + 0x0cu) & 1u) == 0u) ? 1u : 0u;
}

__attribute__((noinline))
void n30_set_evf_aspect(uint32_t on) {
    *VA_PTR(volatile uint32_t, N30_ADDR_EVF_OG_REG) = on ? N30_EVF_MODE_ON : 0u;
    CP_DMB();
}

__attribute__((noinline))
static void n30_set_nocache(struct n30_drv_state *st, uint32_t ticks) {
    st->nocache_ticks = (uint8_t)ticks;
    *VA_PTR(volatile uint8_t, st->cc_nocache_va) = ticks ? 1u : 0u;
    CP_DMB();
}

__attribute__((noinline))
static void n30_commit_active(struct n30_drv_state *st, uint32_t on) {
    uint8_t old_af = st->active_n30;
    uint8_t af     = on ? 2u : 1u;
    st->active_n30 = af;
    *VA_PTR(volatile uint16_t, st->zpd_0880_va) = on ? (uint16_t)N30_ZPD_ACTIVE : (uint16_t)N30_ZPD_STOCK_0880;
    n30_set_evf_aspect(on);
    if (old_af != af) {
        n30_set_nocache(st, 4u);
    } else {
        CP_DMB();
    }
}

/* is_spi==0 -> active_n30 (CamCore/DrvParam/Dfe); is_spi==1 -> last_spi_n30 (UpdateSlvsec pad=0x40 vs 0x20!). */
__attribute__((noinline))
uint32_t n30_gate(uint32_t is_spi) {
    struct n30_drv_state *st = n30_st();
    uint32_t want = n30_is_ntsc_enabled();
    if (is_spi) {
        uint32_t sf = st->last_spi_n30;
        return sf ? (sf == 2u) : want;
    }
    uint32_t af = st->active_n30;
    if (af == 1u) {
        if (!want) return 0u;
        if (!(st->slvsec_pending_restart | (uint8_t)st->camcore_pending_sync)) {
            n30_commit_active(st, 1u);
            return 1u;
        }
        return 0u;
    }
    if (!af && !want) return 0u;
    if (want && !(st->slvsec_pending_restart | (uint8_t)st->camcore_pending_sync)) {
        n30_commit_active(st, 1u);
        if (!af) st->active_n30 = 0u;
    }
    return want ? 1u : (af == 2u);
}

__attribute__((noinline))
void *n30_sync_shadow(const uint32_t *orig_dp) {
    struct n30_drv_state *st = n30_st();
    uint8_t *rec_ff = VA_PTR(uint8_t, st->rec_ff);
    uint32_t is_pal = ((const uint8_t *)orig_dp)[0x0cu] & 1u;
    uint32_t key    = 0x80u + (is_pal << 1);
    if (st->synced_key == (uint8_t)key &&
        *(const volatile uint16_t *)(const void *)(rec_ff + 0x66u) == (uint16_t)N30_EXPECTED_ACT_H) {
        return rec_ff;
    }

    n30_memcpy((uint8_t *)(uintptr_t)st->shadow_dp, VA_PTR(const uint8_t, st->shadow_tmpl_va), 0x48u);
    n30_memcpy((uint8_t *)(uintptr_t)st->shadow_dp, (const uint8_t *)orig_dp, 0x14u);
    st->shadow_dp[6]  = orig_dp[6];
    st->shadow_dp[16] = orig_dp[16];

    const uint8_t *imx = VA_PTR(const uint8_t, *VA_PTR(const volatile uint32_t, st->live_imx_va));
    const void *info   = imx ? (const void *)(imx + 0x54cu) : (const void *)((const uint8_t *)orig_dp - 0x140u);
    uint32_t hv_va     = st->hv_ntsc_va + (is_pal ? 24u : 0u);
    build_rec_fn_t fn  = (build_rec_fn_t)(uintptr_t)(st->build_rec_fn);
    fn((void *)(uintptr_t)st->shadow_dp, info, VA_PTR(const void, hv_va), N30_IDX_0880, rec_ff, (void *)0);
    ((volatile uint8_t *)rec_ff)[0x118u] = imx ? ((const volatile uint8_t *)imx)[0x667u] : 0u;
#ifndef NTSC30P_VARIANT_SCOPE12B
    *(volatile uint16_t *)(void *)(rec_ff + 6u) = 0x101bu; /* 2 * (27/32) = 27/16 V-sampling ratio for 2x2 binned 3:2 OG */
#endif
    CP_DMB();
    st->synced_key = (uint8_t)key;
    return rec_ff;
}

__attribute__((noinline))
void *n30_dfe_common(void *unused, uint32_t r1, const uint32_t *mode_p, uint8_t *out_24b) {
    (void)unused;
    if (r1 || !mode_p || *mode_p != N30_TARGET_MODE_ID) return (void *)0;
    struct n30_drv_state *st = n30_st();
    uint32_t imx = *VA_PTR(const volatile uint32_t, st->live_imx_va);
    if (!imx) return (void *)0;
    const uint32_t *orig_dp = *(uint32_t *const volatile *)(uintptr_t)(imx + 0x684u);
    if (!orig_dp || !n30_gate(0u)) return (void *)0;
    n30_sync_shadow(orig_dp);
    if (out_24b) n30_memcpy(out_24b, (const uint8_t *)(uintptr_t)st->dfe_entry_ff, 24u);
    return (void *)(uintptr_t)st->dfe_entry_ff;
}

__attribute__((noinline))
static void n30_write_spi_load(struct n30_drv_state *st, uint32_t want_tag) {
    const uint8_t *col = (want_tag == 2u) ? ((const uint8_t *)st + 0xc0u) : (const uint8_t *)0;
    const uint8_t *row = VA_PTR(const uint8_t, st->spi_tbl_va);
    for (uint32_t n = N30_SPI_ROWS; n--; row += 0x18u) {
        *VA_PTR(uint8_t, *(const uint32_t *)(const void *)row) = col ? *col++ : row[4u + N30_SPI_COL_0880];
    }
    st->last_spi_n30 = (uint8_t)want_tag;
    CP_DMB();
}

__attribute__((noinline))
uint32_t n30_write_spi_dispatch(uint32_t idx) {
    struct n30_drv_state *st = n30_st();
    st->slvsec_pending_restart = 0u;
    st->camcore_pending_sync   = 0u;
    uint32_t is9 = (idx == N30_IDX_0880);
    uint32_t on  = is9 ? n30_is_ntsc_enabled() : 0u;
    if (on) {
        n30_commit_active(st, 1u);
        n30_write_spi_load(st, 2u);
        return 1u;
    }
    st->active_n30   = (uint8_t)is9;
    st->last_spi_n30 = (uint8_t)is9;
    if (is9) *VA_PTR(volatile uint16_t, st->zpd_0880_va) = (uint16_t)N30_ZPD_STOCK_0880;
    n30_set_evf_aspect(0u);
    n30_set_nocache(st, 0u);
    return 0u;
}

__attribute__((noinline))
uint32_t n30_is_col_changed(void *unused, const uint8_t *p_b, const uint8_t *p_a) {
    (void)unused;
    struct n30_drv_state *st = n30_st();
    uint32_t a = *p_a, b = *p_b;
    if (a == N30_IDX_0880 || b == N30_IDX_0880) {
        uint32_t want = n30_is_ntsc_enabled() ? 2u : 1u;
        uint32_t prev = st->last_spi_n30;
        if (!prev) prev = 1u;
        if (a == b) return (prev != want);
        /* Force SPI rewrite between active 0x0880 and ANY stock peer (incl. 0x08c0 23.98p!) */
        if ((want | prev) > 1u) return 1u;
    }
    const uint32_t *col_tbl = VA_PTR(const uint32_t, st->col_tbl_va);
    return (col_tbl[a] != col_tbl[b]);
}

__attribute__((noinline))
uint32_t n30_slvsec_hold(const uint8_t *imx) {
    const volatile uint32_t *m = (const volatile uint32_t *)(const void *)(imx + 0x534u);
    uint32_t m0 = m[0], m1 = m[1];
    struct n30_drv_state *st = n30_st();
    if (m0 != m1) {
        if (m0 != N30_TARGET_MODE_ID) {
            st->last_slvsec_n30 = 0u;
            n30_set_evf_aspect(0u);
            n30_set_nocache(st, 0u);
        }
        st->slvsec_pending_restart = 0u;
        st->camcore_pending_sync   = 0u;
        return 1u;
    }
    if (m0 != N30_TARGET_MODE_ID || m1 != m[2] || (st->slvsec_pending_restart | imx[0x681u])) {
        return 0u;
    }
    if (st->camcore_pending_sync) {
        if (--st->camcore_pending_sync == 0u) n30_commit_active(st, 0u);
        return 0u;
    }

    uint32_t on       = n30_is_ntsc_enabled();
    uint32_t want_tag = on ? 2u : 1u;
    uint32_t spi_tag  = st->last_spi_n30;
    if (!spi_tag) spi_tag = 1u;
    if (!st->active_n30) st->active_n30 = (uint8_t)spi_tag;

    if (on) n30_commit_active(st, 1u);
    if (spi_tag != want_tag) {
        if (!on) st->camcore_pending_sync = 2u;
        n30_write_spi_load(st, want_tag);
        spi_tag = want_tag;
    } else {
        uint32_t nt = st->nocache_ticks;
        if (nt) n30_set_nocache(st, nt - 1u);
    }
    uint32_t slv_tag = st->last_slvsec_n30;
    if (!slv_tag) slv_tag = 1u;
    if (spi_tag != slv_tag) {
        st->slvsec_pending_restart = 1u;
        return 1u;
    }
    return 0u;
}

__attribute__((noinline))
uint32_t n30_slvsec_restart(uint8_t *imx) {
    const volatile uint32_t *m = (const volatile uint32_t *)(const void *)(imx + 0x534u);
    uint32_t m0 = m[0], m1 = m[1], do_rst = 0u;
    if (imx[0x681u]) {
        imx[0x681u] = 0u;
        do_rst = 1u;
    } else if (m0 == m1 && m1 != m[2]) {
        do_rst = 1u;
    }
    if (m0 == N30_TARGET_MODE_ID) {
        struct n30_drv_state *st = n30_st();
        do_rst |= st->slvsec_pending_restart;
        if (do_rst) {
            st->slvsec_pending_restart = 0u;
            uint32_t sf = st->last_spi_n30;
            st->last_slvsec_n30 = sf ? (uint8_t)sf : 1u;
        }
    }
    return do_rst;
}

__attribute__((noinline))
static struct n30_drv_state *n30_ensure_cc(void) {
    struct n30_drv_state *st = n30_st();
    if (st->cc_unpacked) return st;

    uint32_t cpsr = irq_save();
    if (!st->cc_unpacked) {
        const struct n30_unpack_job *j = VA_PTR(const struct n30_unpack_job, st->jobs_va);
        for (uint32_t i = 4u; i--; j++) {
            uint8_t *dst = VA_PTR(uint8_t, j->dst_va);
            n30_memcpy(dst, VA_PTR(const uint8_t, j->src_va), j->len);
            n30_apply_delta((uint32_t *)(void *)dst, j->delta_va);
        }
        CP_DMB();
        st->cc_unpacked = 1u;
    }
    irq_restore(cpsr);
    return st;
}

__attribute__((noinline))
uint32_t n30_get_cc(const uint8_t *req, uint32_t is_zaf) {
    uint32_t off;
    if (is_zaf) {
        if (*(const uint16_t *)(const void *)(req + 8u) || req[10u] > 1u) return 0u;
        off = 0x2000u + (req[10u] ? 624u : 0u);
    } else {
        uint32_t side = *(const uint32_t *)(const void *)(req + 8u);
        if (*(const uint16_t *)(const void *)(req + 12u) || (side != 0x0eu && side != 0x1au)) return 0u;
        off = (side == 0x1au) ? 3000u : 0u;
    }
    return n30_ensure_cc()->cc_head_l + off;
}
