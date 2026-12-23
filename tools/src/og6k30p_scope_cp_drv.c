/*
 * og6k30p_scope_cp_drv.c — Wave 31 Track 1: True 12-Bit Unbinned 6K (5760x2400) 2.40:1 @ 29.97p CP Driver
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) cpapp-b.bin RX cave 0x00c2f400..0x00c2fd80
 *
 * Key silicon invariants:
 *   1. Strictly isolated to NTSC 29.97p 4K (0x0880 && orig_dp[0x0c] == 0 && reg != OFF);
 *      PAL 25p (orig_dp[0x0c] == 1), NTSC 23.98p (0x08c0), 59.94p (0x0821), 1080p, S&Q/TL & Stills stay 100% stock.
 *   2. Zero static hooks outside cp_wake_heal_lab_c2_v1 WH_LAB_HOOKS[48]:
 *      - Dynamic 4-scaler-unit promotion happens cleanly inside k6_mode_commit_hook (via 0x0098b072, IN WH_LAB_HOOKS[48]!)
 *        by updating fp (r11) from 3 -> 4 ONLY when lr == 0x00b2a3b7 && mode_id == 0x0880 && fp == 3 && NTSC active!
 *      - *(u8*)0x01a533b4 stays 0 (100% stock) FOREVER -> mathematically impossible to hit Mode/GetInfo.cpp:1184!
 *      - DMM Row 241 (0x025b8670/74 -> 0x43f key 0x5f2) and Stream-0 4K YC pool (0x01a531cc: 0x43f <-> 0x2d9) are
 *        managed dynamically on Cortex-R5 -> 100% self-healing after Suspend-to-RAM Wake-Heal & clean L17 putback!
 *   3. 0 B .data / .bss / .rodata; 0 non-stack ldrd/strd; 0 FP/VFP; 0 writes to Wake-Heal receipt 0x00117380..BF.
 */
#include "og6k30p_scope_cp_drv.h"

#define VA_PTR(t, a) ((t *)(uintptr_t)(a))
typedef void (*build_rec_fn_t)(void *dp, const void *info, const void *hv, uint32_t idx, void *rec0, void *rec1);
#define CP_DMB() __asm__ volatile("dmb ish" ::: "memory")

__attribute__((noinline))
static struct k6_drv_state *k6_st(void) {
    struct k6_drv_state *p;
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
static void k6_memcpy(uint8_t *dst, const uint8_t *src, uint32_t n) {
    while (n--) *dst++ = *src++;
}

__attribute__((noinline))
static void k6_apply_delta(uint32_t *dst, uint32_t delta_va) {
    const volatile uint32_t *p = VA_PTR(const volatile uint32_t, delta_va);
    for (uint32_t n = *p++; n--; p += 2) {
        dst[p[0]] = p[1];
    }
}

__attribute__((noinline))
uint32_t k6_is_ntsc_enabled(void) {
    const struct k6_drv_state *st = k6_st();
    if (*VA_PTR(const volatile uint32_t, st->reg_va) == st->reg_off_magic) return 0u;
    uint32_t imx = *VA_PTR(const volatile uint32_t, st->live_imx_va);
    if (!imx) return 0u;
    uint32_t orig_dp = *VA_PTR(const volatile uint32_t, imx + 0x684u);
    if (!orig_dp) return 0u;
    return ((*VA_PTR(const volatile uint8_t, orig_dp + 0x0cu) & 1u) == 0u) ? 1u : 0u;
}

/* Dynamically ensure DMM Row 241 maps 0x43f -> key 0x5f2 (30.82 MB x 6 units) and toggle Stream-0 4K YC pool. */
__attribute__((noinline))
void k6_set_yc_pool(uint32_t on_6k) {
    if (on_6k) {
        if (*VA_PTR(const volatile uint32_t, K6_DMM_KEYLIST_5F2) == K6_DMM_KEY_5F2 &&
            *VA_PTR(const volatile uint32_t, K6_DMM_ROW241_ID_VA) == K6_DMM_ID_446) {
            *VA_PTR(volatile uint32_t, K6_DMM_ROW241_KL_VA) = K6_DMM_KEYLIST_5F2;
            CP_DMB();
            *VA_PTR(volatile uint32_t, K6_DMM_ROW241_ID_VA) = K6_YC_POOL_6K;
            CP_DMB();
        }
        *VA_PTR(volatile uint32_t, K6_YC_POOL_4K_VA) = K6_YC_POOL_6K;
    } else {
        *VA_PTR(volatile uint32_t, K6_YC_POOL_4K_VA) = K6_YC_POOL_STOCK;
    }
    CP_DMB();
}

__attribute__((noinline))
void k6_set_evf_and_yc(uint32_t on) {
    *VA_PTR(volatile uint32_t, K6_ADDR_EVF_OG_REG) = on ? K6_EVF_MODE_SCOPE : 0u;
    k6_set_yc_pool(on);
}

/*
 * Hooked at 0x0098b072 (WH_LAB_HOOKS[48] span {0x0098b070, 8}):
 * Called from 0x00b2a3b2 (lr == 0x00b2a3b7) inside ModeInfo setup 0x00b2a374 right AFTER 0x004c0dbc
 * returned scaler_units in fp (r11) and right BEFORE 0x00b2a47e stores [r6, #0xc] = fp and 0x00b2a5e2
 * registers 0x004be1a5 (Stream-0 YC pool loader).
 *
 * Returns updated fp (4 for active NTSC 0x0880 Dual-Core 4K, else original cur_fp unchanged).
 */
__attribute__((noinline))
uint32_t k6_mode_commit_hook(uint32_t mode_id, uint32_t caller_lr, uint32_t cur_fp) {
    if (caller_lr != K6_MODE_COMMIT_LR) return cur_fp;
    if (mode_id == K6_TARGET_MODE_ID && cur_fp == 3u && k6_is_ntsc_enabled()) {
        k6_set_yc_pool(1u);
        return 4u;
    }
    k6_set_yc_pool(0u);
    return cur_fp;
}

__attribute__((noinline))
static void k6_set_nocache(struct k6_drv_state *st, uint32_t ticks) {
    st->nocache_ticks = (uint8_t)ticks;
    *VA_PTR(volatile uint8_t, st->cc_nocache_va) = ticks ? 1u : 0u;
    CP_DMB();
}

__attribute__((noinline))
static void k6_commit_active(struct k6_drv_state *st, uint32_t on) {
    uint8_t old_af = st->active_k6;
    uint8_t af     = on ? 2u : 1u;
    st->active_k6  = af;
    *VA_PTR(volatile uint16_t, st->zpd_0880_va) = on ? (uint16_t)K6_ZPD_ACTIVE : (uint16_t)K6_ZPD_STOCK_0880;
    k6_set_evf_and_yc(on);
    if (old_af != af) {
        k6_set_nocache(st, 4u);
    } else {
        CP_DMB();
    }
}

__attribute__((noinline))
uint32_t k6_gate(uint32_t is_spi) {
    struct k6_drv_state *st = k6_st();
    uint32_t want = k6_is_ntsc_enabled();
    if (is_spi) {
        uint32_t sf = st->last_spi_k6;
        return sf ? (sf == 2u) : want;
    }
    uint32_t af = st->active_k6;
    if (af == 1u) {
        if (!want) return 0u;
        if (!(st->slvsec_pending_restart | (uint8_t)st->camcore_pending_sync)) {
            k6_commit_active(st, 1u);
            return 1u;
        }
        return 0u;
    }
    if (!af && !want) return 0u;
    if (want && !(st->slvsec_pending_restart | (uint8_t)st->camcore_pending_sync)) {
        k6_commit_active(st, 1u);
        if (!af) st->active_k6 = 0u;
    }
    return want ? 1u : (af == 2u);
}

__attribute__((noinline))
void *k6_sync_shadow(const uint32_t *orig_dp) {
    struct k6_drv_state *st = k6_st();
    uint8_t *rec_ff = VA_PTR(uint8_t, st->rec_ff);
    uint32_t is_pal = ((const uint8_t *)orig_dp)[0x0cu] & 1u;
    uint32_t key    = 0x80u + (is_pal << 1);
    if (st->synced_key == (uint8_t)key &&
        *(const volatile uint16_t *)(const void *)(rec_ff + 0x66u) == (uint16_t)K6_EXPECTED_ACT_H) {
        return rec_ff;
    }

    k6_memcpy((uint8_t *)(uintptr_t)st->shadow_dp, VA_PTR(const uint8_t, st->shadow_tmpl_va), 0x48u);
    k6_memcpy((uint8_t *)(uintptr_t)st->shadow_dp, (const uint8_t *)orig_dp, 0x14u);
    st->shadow_dp[6]  = orig_dp[6];
    st->shadow_dp[16] = orig_dp[16];

    const uint8_t *imx = VA_PTR(const uint8_t, *VA_PTR(const volatile uint32_t, st->live_imx_va));
    const void *info   = imx ? (const void *)(imx + 0x54cu) : (const void *)((const uint8_t *)orig_dp - 0x140u);
    uint32_t hv_va     = st->hv_ntsc_va + (is_pal ? 24u : 0u);
    build_rec_fn_t fn  = (build_rec_fn_t)(uintptr_t)(st->build_rec_fn);
    fn((void *)(uintptr_t)st->shadow_dp, info, VA_PTR(const void, hv_va), K6_IDX_0880, rec_ff, (void *)0);
    ((volatile uint8_t *)rec_ff)[0x118u] = imx ? ((const volatile uint8_t *)imx)[0x667u] : 0u;
    /* Note: 12-bit unbinned 7008x2880 -> 5760x2400 keeps stock 1:1 V-sampling ratio (rec_ff+6 = 0x0101). */
    CP_DMB();
    st->synced_key = (uint8_t)key;
    return rec_ff;
}

__attribute__((noinline))
void *k6_dfe_common(void *unused, uint32_t r1, const uint32_t *mode_p, uint8_t *out_24b) {
    (void)unused;
    if (r1 || !mode_p || *mode_p != K6_TARGET_MODE_ID) return (void *)0;
    struct k6_drv_state *st = k6_st();
    uint32_t imx = *VA_PTR(const volatile uint32_t, st->live_imx_va);
    if (!imx) return (void *)0;
    const uint32_t *orig_dp = *(uint32_t *const volatile *)(uintptr_t)(imx + 0x684u);
    if (!orig_dp || !k6_gate(0u)) return (void *)0;
    k6_sync_shadow(orig_dp);
    if (out_24b) k6_memcpy(out_24b, (const uint8_t *)(uintptr_t)st->dfe_entry_ff, 24u);
    return (void *)(uintptr_t)st->dfe_entry_ff;
}

__attribute__((noinline))
static void k6_write_spi_load(struct k6_drv_state *st, uint32_t want_tag) {
    const uint8_t *col = (want_tag == 2u) ? ((const uint8_t *)st + 0xc0u) : (const uint8_t *)0;
    const uint8_t *row = VA_PTR(const uint8_t, st->spi_tbl_va);
    for (uint32_t n = K6_SPI_ROWS; n--; row += 0x18u) {
        *VA_PTR(uint8_t, *(const uint32_t *)(const void *)row) = col ? *col++ : row[4u + K6_SPI_COL_0880];
    }
    st->last_spi_k6 = (uint8_t)want_tag;
    CP_DMB();
}

__attribute__((noinline))
uint32_t k6_write_spi_dispatch(uint32_t idx) {
    struct k6_drv_state *st = k6_st();
    st->slvsec_pending_restart = 0u;
    st->camcore_pending_sync   = 0u;
    uint32_t is9 = (idx == K6_IDX_0880);
    uint32_t on  = is9 ? k6_is_ntsc_enabled() : 0u;
    if (on) {
        k6_commit_active(st, 1u);
        k6_write_spi_load(st, 2u);
        return 1u;
    }
    st->active_k6   = (uint8_t)is9;
    st->last_spi_k6 = (uint8_t)is9;
    if (is9) *VA_PTR(volatile uint16_t, st->zpd_0880_va) = (uint16_t)K6_ZPD_STOCK_0880;
    k6_set_evf_and_yc(0u);
    k6_set_nocache(st, 0u);
    return 0u;
}

__attribute__((noinline))
uint32_t k6_is_col_changed(void *unused, const uint8_t *p_b, const uint8_t *p_a) {
    (void)unused;
    struct k6_drv_state *st = k6_st();
    uint32_t a = *p_a, b = *p_b;
    if (a == K6_IDX_0880 || b == K6_IDX_0880) {
        uint32_t want = k6_is_ntsc_enabled() ? 2u : 1u;
        uint32_t prev = st->last_spi_k6;
        if (!prev) prev = 1u;
        if (a == b) return (prev != want);
        if ((want | prev) > 1u) return 1u;
    }
    const uint32_t *col_tbl = VA_PTR(const uint32_t, st->col_tbl_va);
    return (col_tbl[a] != col_tbl[b]);
}

__attribute__((noinline))
uint32_t k6_slvsec_hold(const uint8_t *imx) {
    const volatile uint32_t *m = (const volatile uint32_t *)(const void *)(imx + 0x534u);
    uint32_t m0 = m[0], m1 = m[1];
    struct k6_drv_state *st = k6_st();
    if (m0 != m1) {
        if (m0 != K6_TARGET_MODE_ID) {
            st->last_slvsec_k6 = 0u;
            k6_set_evf_and_yc(0u);
            k6_set_nocache(st, 0u);
        }
        st->slvsec_pending_restart = 0u;
        st->camcore_pending_sync   = 0u;
        return 1u;
    }
    if (m0 != K6_TARGET_MODE_ID || m1 != m[2] || (st->slvsec_pending_restart | imx[0x681u])) {
        return 0u;
    }
    if (st->camcore_pending_sync) {
        if (--st->camcore_pending_sync == 0u) k6_commit_active(st, 0u);
        return 0u;
    }

    uint32_t on       = k6_is_ntsc_enabled();
    uint32_t want_tag = on ? 2u : 1u;
    uint32_t spi_tag  = st->last_spi_k6;
    if (!spi_tag) spi_tag = 1u;
    if (!st->active_k6) st->active_k6 = (uint8_t)spi_tag;

    if (on) k6_commit_active(st, 1u);
    if (spi_tag != want_tag) {
        if (!on) st->camcore_pending_sync = 2u;
        k6_write_spi_load(st, want_tag);
        spi_tag = want_tag;
    } else {
        uint32_t nt = st->nocache_ticks;
        if (nt) k6_set_nocache(st, nt - 1u);
    }
    uint32_t slv_tag = st->last_slvsec_k6;
    if (!slv_tag) slv_tag = 1u;
    if (spi_tag != slv_tag) {
        st->slvsec_pending_restart = 1u;
        return 1u;
    }
    return 0u;
}

__attribute__((noinline))
uint32_t k6_slvsec_restart(uint8_t *imx) {
    const volatile uint32_t *m = (const volatile uint32_t *)(const void *)(imx + 0x534u);
    uint32_t m0 = m[0], m1 = m[1], do_rst = 0u;
    if (imx[0x681u]) {
        imx[0x681u] = 0u;
        do_rst = 1u;
    } else if (m0 == m1 && m1 != m[2]) {
        do_rst = 1u;
    }
    if (m0 == K6_TARGET_MODE_ID) {
        struct k6_drv_state *st = k6_st();
        do_rst |= st->slvsec_pending_restart;
        if (do_rst) {
            st->slvsec_pending_restart = 0u;
            uint32_t sf = st->last_spi_k6;
            st->last_slvsec_k6 = sf ? (uint8_t)sf : 1u;
        }
    }
    return do_rst;
}

__attribute__((noinline))
static struct k6_drv_state *k6_ensure_cc(void) {
    struct k6_drv_state *st = k6_st();
    if (st->cc_unpacked) return st;

    uint32_t cpsr = irq_save();
    if (!st->cc_unpacked) {
        const struct k6_unpack_job *j = VA_PTR(const struct k6_unpack_job, st->jobs_va);
        for (uint32_t i = 4u; i--; j++) {
            uint8_t *dst = VA_PTR(uint8_t, j->dst_va);
            k6_memcpy(dst, VA_PTR(const uint8_t, j->src_va), j->len);
            k6_apply_delta((uint32_t *)(void *)dst, j->delta_va);
        }
        CP_DMB();
        st->cc_unpacked = 1u;
    }
    irq_restore(cpsr);
    return st;
}

__attribute__((noinline))
uint32_t k6_get_cc(const uint8_t *req, uint32_t is_zaf) {
    uint32_t off;
    if (is_zaf) {
        if (*(const uint16_t *)(const void *)(req + 8u) || req[10u] > 1u) return 0u;
        off = 0x2000u + (req[10u] ? 624u : 0u);
    } else {
        uint32_t side = *(const uint32_t *)(const void *)(req + 8u);
        if (*(const uint16_t *)(const void *)(req + 12u) || (side != 0x0eu && side != 0x1au)) return 0u;
        off = (side == 0x1au) ? 3000u : 0u;
    }
    return k6_ensure_cc()->cc_head_l + off;
}
