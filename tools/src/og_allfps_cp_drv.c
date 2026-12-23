/*
 * og_allfps_cp_drv.c — Compact Data-Driven Wave 30 Unified All-FPS Open Gate Driver (og_allfps_cp_c2_v1)
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) cpapp-b.bin RX cave 0x00C2F400..0x00C2FD80 (2,432 B)
 */
#include "og_allfps_cp_drv.h"

#define VA_PTR(t, a) ((t *)(uintptr_t)(a))
#define CP_DMB() __asm__ volatile("dmb ish" ::: "memory")
typedef void (*build_rec_fn_t)(void *dp, const void *info, const void *hv, uint32_t idx, void *rec0, void *rec1);

__attribute__((noinline))
static struct allfps_drv_state *afps_st(void) {
    struct allfps_drv_state *p;
    __asm__("movw %0, #0x7140\n\tmovt %0, #0x0011" : "=r"(p));
    return p;
}

static inline uint32_t irq_save(void) {
    uint32_t cpsr, tmp;
    __asm__ volatile("mrs %0, cpsr\n\torr %1, %0, #0x80\n\tmsr cpsr_c, %1" : "=&r"(cpsr), "=&r"(tmp) :: "memory", "cc");
    return cpsr;
}

static inline void irq_restore(uint32_t cpsr) {
    __asm__ volatile("msr cpsr_c, %0" :: "r"(cpsr) : "memory", "cc");
}

__attribute__((noinline))
static void afps_memcpy(uint8_t *dst, const uint8_t *src, uint32_t n) {
    while (n--) *dst++ = *src++;
}

__attribute__((noinline))
static void afps_set_nocache(struct allfps_drv_state *st, uint32_t ticks) {
    st->nocache_ticks = (uint8_t)ticks;
    *VA_PTR(volatile uint8_t, st->cc_nocache_va) = ticks ? 1u : 0u;
    CP_DMB();
}

__attribute__((noinline))
uint32_t afps_reg_enabled(void) {
    const struct allfps_drv_state *st = afps_st();
    return (*VA_PTR(const volatile uint32_t, st->reg_va) != st->reg_off_magic) ? 1u : 0u;
}

__attribute__((noinline))
void afps_set_evf_aspect(uint32_t on) {
    const struct allfps_drv_state *st = afps_st();
    *VA_PTR(volatile uint32_t, st->evf_reg_va) = on ? AFPS_EVF_3X2 : 0u;
    CP_DMB();
}

__attribute__((noinline))
void afps_set_in_5060p(uint32_t want) {
    struct allfps_drv_state *st = afps_st();
    st->in_5060p = (uint8_t)want;
    CP_DMB();
}

/* Prefer firmware-proven orig_dp[0x0c] (via caller or imx+0x684), fallback to imx[0x667]. */
__attribute__((noinline))
static uint32_t afps_is_pal(const struct allfps_drv_state *st, const uint32_t *orig_dp) {
    if (orig_dp) return ((const uint8_t *)orig_dp)[0x0cu] & 1u;
    uint32_t imx = *VA_PTR(const volatile uint32_t, st->live_imx_va);
    if (!imx) return 0u;
    uint32_t dp = *VA_PTR(const volatile uint32_t, imx + 0x684u);
    return *VA_PTR(const volatile uint8_t, dp ? (dp + 0x0cu) : (imx + 0x667u)) & 1u;
}

/* Data-driven mode_id -> slot (0..3) or 4 if unmanaged. */
__attribute__((noinline))
static uint32_t afps_mode_to_slot(const struct allfps_drv_state *st, uint32_t mode_id) {
    for (uint32_t i = 0u; i < 4u; i++) {
        if (st->slot_mode[i] == mode_id) return i;
    }
    return 4u;
}

/* Contiguous idx (9,10,11 -> 0,1,2; 23 -> 3; else 4). */
__attribute__((noinline))
static uint32_t afps_idx_to_slot(uint32_t idx) {
    uint32_t d = idx - 9u;
    if (d <= 2u) return d;
    return (idx == AFPS_IDX_0821) ? 3u : 4u;
}

/* Resolve (slot 0..3, orig_dp) -> packed (bundle << 4) | eng; returns 0 if stock/inactive. */
__attribute__((noinline))
static uint32_t afps_resolve_slot(const struct allfps_drv_state *st, uint32_t slot, const uint32_t *orig_dp) {
    if (slot >= 4u || *VA_PTR(const volatile uint32_t, st->reg_va) == st->reg_off_magic) return 0u;
    if (slot == 0u) return afps_is_pal(st, orig_dp) ? ((1u << 4) | AFPS_ENG_A) : ((2u << 4) | AFPS_ENG_B);
    if (slot == 1u) return (0u << 4) | AFPS_ENG_A;
    if (slot == 2u) return (4u << 4) | AFPS_ENG_C;
    return st->in_5060p ? ((3u << 4) | AFPS_ENG_B) : 0u;
}

__attribute__((noinline))
static void afps_sync_zpd(struct allfps_drv_state *st, uint32_t slot, uint32_t eng) {
    if (slot < 4u) {
        *VA_PTR(volatile uint16_t, st->zpd_base_va + st->zpd_off[slot]) =
            (eng >= AFPS_ENG_B) ? 2u : (uint16_t)st->zpd_stock[slot];
    }
}

__attribute__((noinline))
static void afps_commit_eng(struct allfps_drv_state *st, uint32_t slot, uint32_t eng) {
    uint8_t old_e = st->active_eng;
    st->active_eng = (uint8_t)eng;
    afps_sync_zpd(st, slot, eng);
    afps_set_evf_aspect(eng != 0u);
    if (old_e != (uint8_t)eng) afps_set_nocache(st, 4u);
}

__attribute__((noinline))
static void *afps_sync_shadow(struct allfps_drv_state *st, const uint32_t *orig_dp, uint32_t slot, uint32_t res) {
    uint32_t eng    = res & 0x0Fu;
    uint32_t bidx   = res >> 4;
    uint32_t is_pal = afps_is_pal(st, orig_dp);
    uint32_t key    = (bidx << 2) | (is_pal << 1) | 1u;
    uint8_t *rec    = VA_PTR(uint8_t, st->rec_base_va + slot * AFPS_REC_STRIDE);

    if (st->synced_key[slot] == (uint8_t)key &&
        *(const volatile uint16_t *)(const void *)(rec + 0x66u) == st->eng_exp_h[eng]) {
        return rec;
    }

    uint32_t bva = st->bundles_va + bidx * AFPS_BUNDLE_STRIDE;
    afps_memcpy((uint8_t *)(uintptr_t)st->shadow_dp, VA_PTR(const uint8_t, bva + 0x108u), 0x48u);
    afps_memcpy((uint8_t *)(uintptr_t)st->shadow_dp, (const uint8_t *)orig_dp, 0x14u);
    st->shadow_dp[6]  = orig_dp[6];
    st->shadow_dp[16] = orig_dp[16];

    const uint8_t *imx = VA_PTR(const uint8_t, *VA_PTR(const volatile uint32_t, st->live_imx_va));
    const void *info   = imx ? (const void *)(imx + 0x54cu) : (const void *)((const uint8_t *)orig_dp - 0x140u);
    ((build_rec_fn_t)(uintptr_t)(st->build_rec_fn))(
        (void *)(uintptr_t)st->shadow_dp, info, VA_PTR(const void, bva + (is_pal ? 0x70u : 0x58u)),
        st->slot_idx[slot], rec, (void *)0);
    ((volatile uint8_t *)rec)[0x118u] = imx ? ((const volatile uint8_t *)imx)[0x667u] : (uint8_t)is_pal;
    uint16_t par = st->eng_par[eng];
    if (par) *(volatile uint16_t *)(void *)(rec + 6u) = par;
    CP_DMB();
    st->synced_key[slot] = (uint8_t)key;
    return rec;
}

__attribute__((noinline))
void *afps_vt_dispatch(const uint32_t *orig_dp, uint32_t idx, uint32_t sub, uint32_t kind) {
    if (sub) return (void *)0;
    struct allfps_drv_state *st = afps_st();
    uint32_t slot = afps_idx_to_slot(idx);
    uint32_t res  = afps_resolve_slot(st, slot, orig_dp);
    if (!res) return (void *)0;
    afps_sync_zpd(st, slot, res & 0x0Fu);
    if (kind <= 1u) return afps_sync_shadow(st, orig_dp, slot, res);
    uint32_t bva = st->bundles_va + (res >> 4) * AFPS_BUNDLE_STRIDE;
    return VA_PTR(void, bva + ((kind == 2u) ? (afps_is_pal(st, orig_dp) ? 0x70u : 0x58u) : 0x30u));
}

__attribute__((noinline))
uint32_t afps_otp_skip(uint32_t idx) {
    return afps_resolve_slot(afps_st(), afps_idx_to_slot(idx), (const uint32_t *)0) != 0u;
}

__attribute__((noinline))
static void afps_write_spi_eng(struct allfps_drv_state *st, uint32_t eng, uint32_t stock_col) {
    const uint8_t *col = (eng == AFPS_ENG_B) ? VA_PTR(const uint8_t, st->spi_b_va)
                       : ((eng == AFPS_ENG_C) ? VA_PTR(const uint8_t, st->spi_c_va) : (const uint8_t *)0);
    uint32_t use_col   = (eng == AFPS_ENG_A) ? 5u : stock_col;
    const uint8_t *row = VA_PTR(const uint8_t, st->spi_tbl_va);
    for (uint32_t n = AFPS_SPI_ROWS; n--; row += 0x18u) {
        *VA_PTR(uint8_t, *(const uint32_t *)(const void *)row) = col ? *col++ : row[4u + use_col];
    }
    st->last_spi_eng = (uint8_t)eng;
    CP_DMB();
}

__attribute__((noinline))
uint32_t afps_write_spi_dispatch(uint32_t idx) {
    struct allfps_drv_state *st = afps_st();
    st->slvsec_pending_restart = 0u;
    uint32_t slot = afps_idx_to_slot(idx);
    uint32_t eng  = afps_resolve_slot(st, slot, (const uint32_t *)0) & 0x0Fu;
    if (eng) {
        afps_commit_eng(st, slot, eng);
        afps_write_spi_eng(st, eng, 5u);
        return 1u;
    }
    afps_sync_zpd(st, slot, 0u);
    st->active_eng   = 0u;
    st->last_spi_eng = 0u;
    afps_set_evf_aspect(0u);
    afps_set_nocache(st, 0u);
    return 0u;
}

__attribute__((noinline))
uint32_t afps_is_col_changed(void *unused, const uint8_t *p_b, const uint8_t *p_a) {
    (void)unused;
    struct allfps_drv_state *st = afps_st();
    uint32_t a = *p_a, b = *p_b;
    uint32_t ea = afps_resolve_slot(st, afps_idx_to_slot(a), (const uint32_t *)0) & 0x0Fu;
    uint32_t eb = afps_resolve_slot(st, afps_idx_to_slot(b), (const uint32_t *)0) & 0x0Fu;
    if (a == b) return (ea | st->last_spi_eng) ? (st->last_spi_eng != ea) : 0u;
    if (ea | eb | st->last_spi_eng) return 1u;
    return (VA_PTR(const uint32_t, st->col_tbl_va)[a] != VA_PTR(const uint32_t, st->col_tbl_va)[b]);
}

__attribute__((noinline))
uint32_t afps_slvsec_hold(const uint8_t *imx) {
    const volatile uint32_t *m = (const volatile uint32_t *)(const void *)(imx + 0x534u);
    uint32_t m0 = m[0], m1 = m[1];
    struct allfps_drv_state *st = afps_st();
    uint32_t slot = afps_mode_to_slot(st, m0);
    uint32_t want_eng = afps_resolve_slot(st, slot, (const uint32_t *)0) & 0x0Fu;

    if (m0 != m1) {
        if (!want_eng) {
            st->last_slvsec_eng = 0u;
            afps_set_evf_aspect(0u);
            afps_set_nocache(st, 0u);
        }
        st->slvsec_pending_restart = 0u;
        return 1u;
    }
    if (slot >= 4u || m1 != m[2] || (st->slvsec_pending_restart | imx[0x681u])) return 0u;

    if (want_eng) {
        afps_commit_eng(st, slot, want_eng);
        if (st->last_spi_eng != want_eng) afps_write_spi_eng(st, want_eng, 5u);
        else if (st->nocache_ticks) afps_set_nocache(st, st->nocache_ticks - 1u);
    } else if (st->last_spi_eng) {
        afps_commit_eng(st, slot, 0u);
        afps_write_spi_eng(st, 0u, VA_PTR(const uint32_t, st->col_tbl_va)[st->slot_idx[slot]]);
    } else {
        return 0u;
    }
    if (st->last_slvsec_eng != want_eng) {
        st->slvsec_pending_restart = 1u;
        return 1u;
    }
    return 0u;
}

__attribute__((noinline))
uint32_t afps_slvsec_restart(uint8_t *imx) {
    const volatile uint32_t *m = (const volatile uint32_t *)(const void *)(imx + 0x534u);
    uint32_t m0 = m[0], m1 = m[1], do_rst = 0u;
    if (imx[0x681u]) { imx[0x681u] = 0u; do_rst = 1u; }
    else if (m0 == m1 && m1 != m[2]) do_rst = 1u;
    struct allfps_drv_state *st = afps_st();
    if (afps_mode_to_slot(st, m0) < 4u) {
        do_rst |= st->slvsec_pending_restart;
        if (do_rst) {
            st->slvsec_pending_restart = 0u;
            st->last_slvsec_eng = st->last_spi_eng;
        }
    }
    return do_rst;
}

__attribute__((noinline))
uint32_t afps_get_cc(const uint8_t *req, uint32_t is_zaf) {
    struct allfps_drv_state *st = afps_st();
    uint32_t eng = afps_resolve_slot(st, afps_mode_to_slot(st, *(const uint32_t *)(const void *)req), (const uint32_t *)0) & 0x0Fu;
    if (!eng) return 0u;

    uint32_t off;
    if (is_zaf) {
        if (*(const uint16_t *)(const void *)(req + 8u) || req[10u] > 1u) return 0u;
        off = ((eng == AFPS_ENG_C) ? 3000u : 6000u) + (req[10u] ? 624u : 0u);
    } else {
        uint32_t side = *(const uint32_t *)(const void *)(req + 8u);
        if (*(const uint16_t *)(const void *)(req + 12u)) return 0u;
        if (eng == AFPS_ENG_C) { if (side != 3u) return 0u; off = 0u; }
        else { if (side != 0x0eu && side != 0x1au) return 0u; off = (side == 0x1au) ? 3000u : 0u; }
    }
    if (!st->cc_unpacked) {
        uint32_t cpsr = irq_save();
        if (!st->cc_unpacked) {
            const struct allfps_unpack_job *j = VA_PTR(const struct allfps_unpack_job, st->jobs_va);
            for (uint32_t i = AFPS_NJOBS; i--; j++) {
                uint8_t *dst = VA_PTR(uint8_t, j->dst_va);
                afps_memcpy(dst, VA_PTR(const uint8_t, j->src_va), j->len);
                const volatile uint32_t *p = VA_PTR(const volatile uint32_t, j->delta_va);
                uint32_t hdr;
                while ((hdr = *p++) != 0u) {
                    uint32_t wi = hdr & 0xFFFFu, cnt = hdr >> 16;
                    while (cnt--) ((uint32_t *)(void *)dst)[wi++] = *p++;
                }
            }
            CP_DMB();
            st->cc_unpacked = 1u;
        }
        irq_restore(cpsr);
    }
    return st->cc_va[eng] + off;
}

__attribute__((noinline))
void *afps_dfe_common(void *unused, uint32_t r1, const uint32_t *mode_p, uint8_t *out_24b) {
    (void)unused;
    if (r1 || !mode_p) return (void *)0;
    struct allfps_drv_state *st = afps_st();
    uint32_t slot = afps_mode_to_slot(st, *mode_p);
    uint32_t imx  = *VA_PTR(const volatile uint32_t, st->live_imx_va);
    const uint32_t *orig_dp = imx ? *(uint32_t *const volatile *)(uintptr_t)(imx + 0x684u) : (const uint32_t *)0;
    uint32_t res = orig_dp ? afps_resolve_slot(st, slot, orig_dp) : 0u;
    if (!res) return (void *)0;
    afps_sync_zpd(st, slot, res & 0x0Fu);
    afps_sync_shadow(st, orig_dp, slot, res);
    uint32_t dfe_va = st->dfe_base_va + slot * AFPS_DFE_STRIDE;
    if (out_24b) afps_memcpy(out_24b, VA_PTR(const uint8_t, dfe_va), AFPS_DFE_STRIDE);
    return VA_PTR(void, dfe_va);
}

__attribute__((noinline))
uint32_t afps_stage2_ok(const uint8_t *sq_holder) {
    const uint8_t *p = *(const uint8_t *const *)(const void *)(sq_holder + 0x0cu);
    uint32_t sq = (*(const uint32_t *)(const void *)(p + 0xb98u)) & 7u;
    return (sq && !(sq & 1u)) ? 0u : afps_reg_enabled();
}

__attribute__((noinline))
uint32_t afps_syncrc_eval(const uint8_t *ctx, const uint8_t *sq_holder, uint32_t orig_wh) {
    uint32_t wh = orig_wh, evf = 0u;
    if (afps_stage2_ok(sq_holder)) {
        uint32_t fr = *(const uint32_t *)(const void *)(ctx + 0x88u);
        uint32_t sz = *(const uint32_t *)(const void *)(ctx + 0x94u);
        uint32_t ap = ctx[4u];
        if (sz == 3u && (fr <= 1u || (fr <= 3u && !ap))) { wh = (2560u << 16) | 3840u; evf = 1u; }
        else if (sz >= 4u && (fr - 5u) <= 1u && !ap)     { wh = (1280u << 16) | 1920u; evf = 1u; }
    }
    afps_set_evf_aspect(evf);
    return wh;
}

__attribute__((noinline))
void afps_aspect_eval(const uint8_t *ctx, const uint8_t *sq_holder, uint16_t *wh_pair) {
    if (*(const uint32_t *)(const void *)(ctx + 0x88u) - 5u > 1u ||
        *(const uint32_t *)(const void *)(ctx + 0x94u) < 4u ||
        *(const uint32_t *)(const void *)(ctx + 0x9cu) || ctx[4u] ||
        !afps_stage2_ok(sq_holder)) return;
    if (wh_pair[0] == 16u && wh_pair[1] == 9u) { wh_pair[0] = 3u; wh_pair[1] = 2u; }
    else wh_pair[1] = (uint16_t)(((uint32_t)wh_pair[1] * 32u + 13u) / 27u);
}
