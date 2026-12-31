/*
 * low_rs_cp_drv.c — Wave 46 Live-Toggleable Zero-Crop Full-Frame Low Rolling Shutter CP Engine (low_rs_cp_c2_v1)
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) cpapp-b.bin
 *   RX Cave : 0x00C2F400..0x00C2FD80 (2,432 B budget; strictly < 0x00C2FD80 for @rs-gyro-isp / af_spot / evffill)
 *   RW RAM  : 0x00117000..0x00123000 (strictly skips Wake-Heal receipt 0x00117380..0x001173BF!)
 *
 * Control Mailbox @ 0x00117000 (u32 LE, default-OFF at L16 load):
 *   0x4C525330 ('LRS0') : OFF — 100% stock Sony readout across all modes
 *   0x4C525331 ('LRS1') : ON  — Zero-Crop FF 4K 9.75-9.79 ms (0x08c0 23.98p, 0x0880 25p/29.97p, 0x0821 50p/59.94p)
 *                               + Zero-Crop FF HD 6.50-6.52 ms (0x0b20 25/30/50/60p, 0x0bc0 23.98p)
 *   0x46460001          : ON alias (ff60p_menu compatibility); all other values fail-safe to OFF.
 *
 * Managed Slots (0..4):
 *   slot 0: idx=9  (0x0880) -> FF 4K 25p PAL / 29.97p NTSC (LRS_TAG_4K: MS=0x08 8L 3504x1972 -> 4336x2438 -> 3840x2160)
 *   slot 1: idx=10 (0x08c0) -> FF 4K 23.98p NTSC           (LRS_TAG_4K: MS=0x08 8L 3504x1972 -> 4336x2438 -> 3840x2160)
 *   slot 2: idx=23 (0x0821) -> FF 4K 50p PAL / 59.94p NTSC (LRS_TAG_4K when in_5060p==1; APS-C 25/30p stays 100% Stock!)
 *   slot 3: idx=12 (0x0b20) -> FF HD 25/30/50/60p          (LRS_TAG_HD: stock col 7 MS=0x13 11b 2334x1314, stock 2160x1218 LRC!)
 *   slot 4: idx=13 (0x0bc0) -> FF HD 23.98p NTSC           (LRS_TAG_HD: stock col 7 MS=0x13 11b 2334x1314, stock 2160x1218 LRC!)
 *
 * Strictly volatile RAM-only: 0 BKID mirror writes, 0 NVRAM/NAND writes, 0 paid licenses, 0 overclock.
 */
#include <stdint.h>

#define LRS_REG_VA             0x00117000u
#define LRS_REG_OFF            0x4C525330u /* 'LRS0' */
#define LRS_REG_ON             0x4C525331u /* 'LRS1' */
#define LRS_REG_FF60P_ALIAS    0x46460001u /* ff60p_menu compat ON alias */

#define LRS_ADDR_STATE         0x00117140u /* 0xb8 B -> 0x001171f8 */
#define LRS_ADDR_SPI_4K        0x00117220u /* 129 B + 3 pad = 132 B -> 0x001172a4 */
#define LRS_ADDR_JOBS          0x001172B0u /* 4 x 16 = 64 B -> 0x001172f0 (< 0x00117380!) */
/* 0x00117380..0x001173BF strictly RESERVED/ZERO for Wake-Heal receipt! */
#define LRS_ADDR_ZPD_OPB       0x00117400u /* 31 x 8 = 248 B relocated RW copy of 0x00DEE6B4 */
#define LRS_ADDR_BUNDLES       0x00117500u /* 5 x 0x150 = 1,680 B -> 0x00117b90 */
#define LRS_ADDR_DFE_BASE      0x00117BA0u /* 5 x 24 = 120 B -> 0x00117c18 (< 0x00117d80!) */
/* Runtime-unpacked scratch strictly inside 0x00118000..0x0011CEFF (skipped by Wake-Heal scanner!) */
#define LRS_ADDR_REC_BASE      0x00118000u /* 5 x 0x170 = 1,840 B -> 0x00118730 */
#define LRS_ADDR_CC_4K         0x00118800u /* L(3000)+R(3000)+ZN(624)+ZA(624) = 7,248 B -> 0x0011a450 */
#define LRS_ADDR_DELTAS        0x0011CF00u /* Static RLE delta streams (< 0x00123000) */

#define LRS_BUNDLE_STRIDE      0x150u
#define LRS_REC_STRIDE         0x170u
#define LRS_DFE_STRIDE         24u
#define LRS_SPI_ROWS           129u
#define LRS_NJOBS              4u
#define LRS_NSLOTS             5u

#define LRS_TAG_COLD           0u
#define LRS_TAG_STOCK          1u
#define LRS_TAG_4K             2u
#define LRS_TAG_HD             3u

#define VA_PTR(t, a) ((t *)(uintptr_t)(a))
#define CP_DMB() __asm__ volatile("dmb ish" ::: "memory")

typedef void (*build_rec_fn_t)(void *dp, const void *info, const void *hv, uint32_t idx, void *rec0, void *rec1);

struct lrs_unpack_job {
    volatile uint32_t src_va;
    volatile uint32_t dst_va;
    volatile uint32_t len;
    volatile uint32_t delta_va;
};

struct lrs_drv_state {
    volatile uint32_t reg_va;            /* +0x00: 0x00117000 */
    volatile uint32_t reg_on_magic;      /* +0x04: 0x4C525331 ('LRS1') */
    volatile uint32_t reg_alias_magic;   /* +0x08: 0x46460001 */
    volatile uint32_t live_imx_va;       /* +0x0c: 0x018AEB8C */
    volatile uint32_t cc_nocache_va;     /* +0x10: 0x01210F4A */
    volatile uint32_t zpd_base_va;       /* +0x14: 0x00117400 */
    volatile uint32_t spi_tbl_va;        /* +0x18: 0x010FDCB0 */
    volatile uint32_t col_tbl_va;        /* +0x1c: 0x010FE8E0 */
    volatile uint32_t build_rec_fn;      /* +0x20: 0x0039C469 */
    volatile uint32_t bundles_va;        /* +0x24: 0x00117500 */
    volatile uint32_t dfe_base_va;       /* +0x28: 0x00117BA0 */
    volatile uint32_t rec_base_va;       /* +0x2c: 0x00118000 */
    volatile uint32_t jobs_va;           /* +0x30: 0x001172B0 */
    volatile uint32_t cc_4k_va;          /* +0x34: 0x00118800 */
    volatile uint32_t spi_4k_va;         /* +0x38: 0x00117220 */
    uint16_t slot_mode[LRS_NSLOTS];      /* +0x3c..+0x45: {0x0880, 0x08C0, 0x0821, 0x0B20, 0x0BC0} */
    uint16_t pad_align;                  /* +0x46..+0x47 */
    uint8_t  slot_idx[LRS_NSLOTS];       /* +0x48..+0x4c: {9, 10, 23, 12, 13} */
    uint8_t  zpd_off[LRS_NSLOTS];        /* +0x4d..+0x51: {0x54, 0x5c, 0xc4, 0x6c, 0x74} */
    uint8_t  zpd_stock[LRS_NSLOTS];      /* +0x52..+0x56: {3, 3, 7, 4, 4} */
    uint8_t  zpd_lrs[LRS_NSLOTS];        /* +0x57..+0x5b: {2, 2, 2, 4, 4} */
    uint32_t pad_dp_align;               /* +0x5c..+0x5f: ensures shadow_dp @ +0x60 is 8B-aligned for ldrd! */
    uint32_t shadow_dp[18];              /* +0x60..+0xa7 (72 B scratch dp, 8-byte aligned!) */
    volatile uint8_t  in_5060p;          /* +0xa8: init=1; cleared to 0 by APS-C 4K 25/30p selector */
    volatile uint8_t  cc_unpacked;       /* +0xa9 */
    volatile uint8_t  nocache_ticks;     /* +0xaa */
    volatile uint8_t  slvsec_pending_restart; /* +0xab */
    volatile uint8_t  camcore_pending_sync;   /* +0xac */
    volatile uint8_t  active_slot;       /* +0xad: 0..4 or 0xff */
    volatile uint8_t  active_tag;        /* +0xae: 0=cold, 1=stock, 2=4K, 3=HD */
    volatile uint8_t  last_spi_tag;      /* +0xaf: 0=cold, 1=stock, 2=4K, 3=HD */
    volatile uint8_t  last_slvsec_tag;   /* +0xb0: 0=cold, 1=stock, 2=4K, 3=HD */
    volatile uint8_t  synced_key[LRS_NSLOTS]; /* +0xb1..+0xb5 */
    uint8_t  pad0[2];                    /* +0xb6..+0xb7 */
};

_Static_assert(sizeof(struct lrs_unpack_job) == 16u, "unpack_job must be 16 B");
_Static_assert((__builtin_offsetof(struct lrs_drv_state, shadow_dp) & 7u) == 0u, "shadow_dp must be 8B-aligned for Cortex-R5 ldrd");
_Static_assert(sizeof(struct lrs_drv_state) == 0xb8u, "lrs_drv_state size check");

__attribute__((noinline))
static struct lrs_drv_state *lrs_st(void) {
    struct lrs_drv_state *p;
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
static void lrs_memcpy(uint8_t *dst, const uint8_t *src, uint32_t n) {
    while (n--) *dst++ = *src++;
}

__attribute__((noinline))
static void lrs_set_nocache(struct lrs_drv_state *st, uint32_t ticks) {
    st->nocache_ticks = (uint8_t)ticks;
    *VA_PTR(volatile uint8_t, st->cc_nocache_va) = ticks ? 1u : 0u;
    CP_DMB();
}

__attribute__((noinline))
void lrs_set_in_5060p(uint32_t want) {
    struct lrs_drv_state *st = lrs_st();
    if (st->in_5060p != (uint8_t)want) {
        st->in_5060p = (uint8_t)want;
        if (st->active_slot == 2u) {
            st->active_tag           = LRS_TAG_COLD;
            st->camcore_pending_sync = 0u;
        }
        CP_DMB();
    }
}

__attribute__((noinline))
static uint32_t lrs_reg_on(const struct lrs_drv_state *st) {
    uint32_t v = *VA_PTR(const volatile uint32_t, st->reg_va);
    return (v == st->reg_on_magic || v == st->reg_alias_magic) ? 1u : 0u;
}

/* Prefer firmware-proven orig_dp[0x0c] (via caller or imx+0x684), fallback to imx[0x667]. */
__attribute__((noinline))
static uint32_t lrs_is_pal(const struct lrs_drv_state *st, const uint32_t *orig_dp) {
    if (orig_dp) return ((const uint8_t *)orig_dp)[0x0cu] & 1u;
    uint32_t imx = *VA_PTR(const volatile uint32_t, st->live_imx_va);
    if (!imx) return 0u;
    uint32_t dp = *VA_PTR(const volatile uint32_t, imx + 0x684u);
    return *VA_PTR(const volatile uint8_t, dp ? (dp + 0x0cu) : (imx + 0x667u)) & 1u;
}

__attribute__((noinline))
static uint32_t lrs_mode_to_slot(const struct lrs_drv_state *st, uint32_t mode_id) {
    for (uint32_t i = 0u; i < LRS_NSLOTS; i++) {
        if (st->slot_mode[i] == mode_id) return i;
    }
    return LRS_NSLOTS;
}

__attribute__((noinline))
static uint32_t lrs_idx_to_slot(const struct lrs_drv_state *st, uint32_t idx) {
    for (uint32_t i = 0u; i < LRS_NSLOTS; i++) {
        if (st->slot_idx[i] == idx) return i;
    }
    return LRS_NSLOTS;
}

/* Returns 0 if unmanaged, LRS_TAG_STOCK(1) if managed+OFF/APS-C, else LRS_TAG_4K(2) or LRS_TAG_HD(3). */
__attribute__((noinline))
static uint32_t lrs_slot_want(const struct lrs_drv_state *st, uint32_t slot) {
    if (slot >= LRS_NSLOTS) return 0u;
    if (!lrs_reg_on(st) || (slot == 2u && !st->in_5060p)) return LRS_TAG_STOCK;
    return (slot <= 2u) ? LRS_TAG_4K : LRS_TAG_HD;
}

__attribute__((noinline))
static void lrs_sync_zpd(const struct lrs_drv_state *st, uint32_t slot, uint32_t tag) {
    if (slot < LRS_NSLOTS) {
        *VA_PTR(volatile uint16_t, st->zpd_base_va + st->zpd_off[slot]) =
            (tag >= LRS_TAG_4K) ? (uint16_t)st->zpd_lrs[slot] : (uint16_t)st->zpd_stock[slot];
    }
}

__attribute__((noinline))
static void lrs_commit(struct lrs_drv_state *st, uint32_t slot, uint32_t tag) {
    uint8_t old_t = st->active_tag;
    uint8_t old_s = st->active_slot;
    st->active_slot = (uint8_t)slot;
    st->active_tag  = (uint8_t)tag;
    lrs_sync_zpd(st, slot, tag);
    if (old_t != (uint8_t)tag || old_s != (uint8_t)slot) {
        lrs_set_nocache(st, 4u);
    } else {
        CP_DMB();
    }
}

/* Unified gate returning LRS_TAG_4K / LRS_TAG_HD when active, or 0 for stock passthrough.
 * is_spi==1 (vt1c -> UpdateSlvsec) tracks last_spi_tag so SLVS-EC pad always matches live SPI! */
__attribute__((noinline))
static uint32_t lrs_gate(struct lrs_drv_state *st, uint32_t slot, uint32_t is_spi) {
    uint32_t want = lrs_slot_want(st, slot);
    if (!want) return 0u;
    uint32_t same = (st->active_slot == slot);
    if (is_spi) {
        uint32_t sf = same ? st->last_spi_tag : LRS_TAG_COLD;
        uint32_t t  = sf ? sf : want;
        return (t >= LRS_TAG_4K) ? t : 0u;
    }
    uint32_t at = same ? st->active_tag : LRS_TAG_COLD;
    if (at == LRS_TAG_STOCK || (!at && want == LRS_TAG_STOCK)) return 0u;
    if (want >= LRS_TAG_4K && !(st->slvsec_pending_restart | st->camcore_pending_sync)) {
        lrs_sync_zpd(st, slot, want);
        if (at) st->active_tag = (uint8_t)want;
    }
    uint32_t eff = at ? at : want;
    return (eff >= LRS_TAG_4K) ? eff : 0u;
}

__attribute__((noinline))
static void *lrs_sync_shadow(struct lrs_drv_state *st, const uint32_t *orig_dp, uint32_t slot) {
    uint32_t is_pal = lrs_is_pal(st, orig_dp);
    uint32_t key    = (slot << 2) | (is_pal << 1) | 1u;
    uint8_t *rec    = VA_PTR(uint8_t, st->rec_base_va + slot * LRS_REC_STRIDE);
    uint16_t exp_h  = (slot <= 2u) ? 1972u : 1314u;

    if (st->synced_key[slot] == (uint8_t)key &&
        *(const volatile uint16_t *)(const void *)(rec + 0x66u) == exp_h) {
        return rec;
    }

    uint32_t bva = st->bundles_va + slot * LRS_BUNDLE_STRIDE;
    lrs_memcpy((uint8_t *)(uintptr_t)st->shadow_dp, VA_PTR(const uint8_t, bva + 0x108u), 0x48u);
    lrs_memcpy((uint8_t *)(uintptr_t)st->shadow_dp, (const uint8_t *)orig_dp, 0x14u);
    st->shadow_dp[6]  = orig_dp[6];
    st->shadow_dp[16] = orig_dp[16];

    const uint8_t *imx = VA_PTR(const uint8_t, *VA_PTR(const volatile uint32_t, st->live_imx_va));
    const void *info   = imx ? (const void *)(imx + 0x54cu) : (const void *)((const uint8_t *)orig_dp - 0x140u);
    ((build_rec_fn_t)(uintptr_t)(st->build_rec_fn))(
        (void *)(uintptr_t)st->shadow_dp, info, VA_PTR(const void, bva + (is_pal ? 0x70u : 0x58u)),
        st->slot_idx[slot], rec, (void *)0);
    ((volatile uint8_t *)rec)[0x118u] = imx ? ((const volatile uint8_t *)imx)[0x667u] : (uint8_t)is_pal;
    CP_DMB();
    st->synced_key[slot] = (uint8_t)key;
    return rec;
}

__attribute__((noinline))
void *lrs_vt_dispatch(const uint32_t *orig_dp, uint32_t idx, uint32_t sub, uint32_t kind) {
    if (sub) return (void *)0;
    struct lrs_drv_state *st = lrs_st();
    uint32_t slot = lrs_idx_to_slot(st, idx);
    if (!lrs_gate(st, slot, (kind == 1u) ? 1u : 0u)) return (void *)0;
    if (kind <= 1u) return lrs_sync_shadow(st, orig_dp, slot);
    uint32_t bva = st->bundles_va + slot * LRS_BUNDLE_STRIDE;
    return VA_PTR(void, bva + ((kind == 2u) ? (lrs_is_pal(st, orig_dp) ? 0x70u : 0x58u) : 0x30u));
}

__attribute__((noinline))
uint32_t lrs_otp_skip(uint32_t idx) {
    struct lrs_drv_state *st = lrs_st();
    return lrs_gate(st, lrs_idx_to_slot(st, idx), 0u) != 0u;
}

__attribute__((noinline))
uint32_t lrs_is_apsc_ff(void) {
    struct lrs_drv_state *st = lrs_st();
    return (lrs_slot_want(st, 2u) == LRS_TAG_4K && !st->camcore_pending_sync) ? 1u : 0u;
}

__attribute__((noinline))
static void lrs_write_spi_tag(struct lrs_drv_state *st, uint32_t slot, uint32_t tag) {
    const uint8_t *col = (tag == LRS_TAG_4K) ? VA_PTR(const uint8_t, st->spi_4k_va) : (const uint8_t *)0;
    uint32_t use_col   = (tag == LRS_TAG_HD) ? 7u : VA_PTR(const uint32_t, st->col_tbl_va)[st->slot_idx[slot]];
    const uint8_t *row = VA_PTR(const uint8_t, st->spi_tbl_va);
    for (uint32_t n = LRS_SPI_ROWS; n--; row += 0x18u) {
        *VA_PTR(uint8_t, *(const uint32_t *)(const void *)row) = col ? *col++ : row[4u + use_col];
    }
    st->last_spi_tag = (uint8_t)tag;
    CP_DMB();
}

__attribute__((noinline))
uint32_t lrs_write_spi_dispatch(uint32_t idx) {
    struct lrs_drv_state *st = lrs_st();
    st->slvsec_pending_restart = 0u;
    st->camcore_pending_sync   = 0u;
    uint32_t slot = lrs_idx_to_slot(st, idx);
    uint32_t want = lrs_slot_want(st, slot);
    if (want >= LRS_TAG_4K) {
        lrs_commit(st, slot, want);
        lrs_write_spi_tag(st, slot, want);
        return 1u;
    }
    if (slot < LRS_NSLOTS) {
        st->active_slot  = (uint8_t)slot;
        st->active_tag   = LRS_TAG_STOCK;
        st->last_spi_tag = LRS_TAG_STOCK;
        lrs_sync_zpd(st, slot, LRS_TAG_STOCK);
    } else {
        st->active_slot  = 0xFFu;
        st->active_tag   = LRS_TAG_COLD;
        st->last_spi_tag = LRS_TAG_COLD;
    }
    lrs_set_nocache(st, 0u);
    return 0u;
}

__attribute__((noinline))
uint32_t lrs_is_col_changed(void *unused, const uint8_t *p_b, const uint8_t *p_a) {
    (void)unused;
    struct lrs_drv_state *st = lrs_st();
    uint32_t a = *p_a, b = *p_b;
    uint32_t sa = lrs_idx_to_slot(st, a);
    uint32_t sb = lrs_idx_to_slot(st, b);
    uint32_t wa = lrs_slot_want(st, sa);
    uint32_t wb = lrs_slot_want(st, sb);
    if (a == b) {
        if (sa >= LRS_NSLOTS) return 0u;
        uint32_t prev = (st->active_slot == sa && st->last_spi_tag) ? st->last_spi_tag : LRS_TAG_STOCK;
        return (prev != wa) ? 1u : 0u;
    }
    if (wa >= LRS_TAG_4K || wb >= LRS_TAG_4K || st->last_spi_tag >= LRS_TAG_4K) return 1u;
    const uint32_t *col_tbl = VA_PTR(const uint32_t, st->col_tbl_va);
    return (col_tbl[a] != col_tbl[b]) ? 1u : 0u;
}

__attribute__((noinline))
uint32_t lrs_slvsec_hold(const uint8_t *imx) {
    const volatile uint32_t *m = (const volatile uint32_t *)(const void *)(imx + 0x534u);
    uint32_t m0 = m[0], m1 = m[1];
    struct lrs_drv_state *st = lrs_st();
    uint32_t slot = lrs_mode_to_slot(st, m0);

    if (m0 != m1) {
        if (slot >= LRS_NSLOTS) {
            st->last_slvsec_tag = LRS_TAG_COLD;
            lrs_set_nocache(st, 0u);
        }
        st->slvsec_pending_restart = 0u;
        st->camcore_pending_sync   = 0u;
        return 1u;
    }
    if (slot >= LRS_NSLOTS || m1 != m[2] || (st->slvsec_pending_restart | imx[0x681u])) return 0u;

    if (st->camcore_pending_sync) {
        if (--st->camcore_pending_sync == 0u) lrs_commit(st, slot, LRS_TAG_STOCK);
        return 0u;
    }

    uint32_t want = lrs_slot_want(st, slot);
    if (st->active_slot != slot) {
        st->active_slot     = (uint8_t)slot;
        st->active_tag      = LRS_TAG_STOCK;
        st->last_spi_tag    = LRS_TAG_STOCK;
        st->last_slvsec_tag = LRS_TAG_STOCK;
    }
    uint32_t spi_tag = st->last_spi_tag ? st->last_spi_tag : LRS_TAG_STOCK;
    if (!st->active_tag) st->active_tag = (uint8_t)spi_tag;

    if (want >= LRS_TAG_4K) lrs_commit(st, slot, want);
    if (spi_tag != want) {
        if (want == LRS_TAG_STOCK) st->camcore_pending_sync = 2u;
        lrs_write_spi_tag(st, slot, want);
        spi_tag = want;
    } else if (st->nocache_ticks) {
        lrs_set_nocache(st, st->nocache_ticks - 1u);
    }

    uint32_t slv_tag = st->last_slvsec_tag ? st->last_slvsec_tag : LRS_TAG_STOCK;
    if (spi_tag != slv_tag) {
        st->slvsec_pending_restart = 1u;
        return 1u;
    }
    return 0u;
}

__attribute__((noinline))
uint32_t lrs_slvsec_restart(uint8_t *imx) {
    const volatile uint32_t *m = (const volatile uint32_t *)(const void *)(imx + 0x534u);
    uint32_t m0 = m[0], m1 = m[1], do_rst = 0u;
    if (imx[0x681u]) { imx[0x681u] = 0u; do_rst = 1u; }
    else if (m0 == m1 && m1 != m[2]) do_rst = 1u;
    struct lrs_drv_state *st = lrs_st();
    if (lrs_mode_to_slot(st, m0) < LRS_NSLOTS) {
        do_rst |= st->slvsec_pending_restart;
        if (do_rst) {
            st->slvsec_pending_restart = 0u;
            uint32_t sf = st->last_spi_tag;
            st->last_slvsec_tag = sf ? (uint8_t)sf : LRS_TAG_STOCK;
        }
    }
    return do_rst;
}

/* Intercepts ONLY LRS_TAG_4K (0x0880, 0x08c0, 0x0821). LRS_TAG_HD (0x0b20/0x0bc0) returns 0
 * so Sony's stock ROM 0x00D5AAF8 (2160x1218 EIS-ready LRC!) & 0x00D6C240/0x00D6C4B0 stay active! */
__attribute__((noinline))
uint32_t lrs_get_cc(const uint8_t *req, uint32_t is_zaf) {
    struct lrs_drv_state *st = lrs_st();
    uint32_t slot = lrs_mode_to_slot(st, *(const uint32_t *)(const void *)req);
    if (lrs_gate(st, slot, 0u) != LRS_TAG_4K) return 0u;

    uint32_t off;
    if (is_zaf) {
        if (*(const uint16_t *)(const void *)(req + 8u) || req[10u] > 1u) return 0u;
        off = 6000u + (req[10u] ? 624u : 0u);
    } else {
        uint32_t side = *(const uint32_t *)(const void *)(req + 8u);
        if (*(const uint16_t *)(const void *)(req + 12u) || (side != 0x0eu && side != 0x1au)) return 0u;
        off = (side == 0x1au) ? 3000u : 0u;
    }

    const volatile uint32_t *cc_sig = VA_PTR(const volatile uint32_t, st->cc_4k_va) + 1u;
    if (!st->cc_unpacked || *cc_sig == 0u) {
        uint32_t cpsr = irq_save();
        if (!st->cc_unpacked || *cc_sig == 0u) {
            const struct lrs_unpack_job *j = VA_PTR(const struct lrs_unpack_job, st->jobs_va);
            for (uint32_t i = LRS_NJOBS; i--; j++) {
                uint8_t *dst = VA_PTR(uint8_t, j->dst_va);
                lrs_memcpy(dst, VA_PTR(const uint8_t, j->src_va), j->len);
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
    return st->cc_4k_va + off;
}

__attribute__((noinline))
void *lrs_dfe_common(void *unused, uint32_t r1, const uint32_t *mode_p, uint8_t *out_24b) {
    (void)unused;
    if (r1 || !mode_p) return (void *)0;
    struct lrs_drv_state *st = lrs_st();
    uint32_t slot = lrs_mode_to_slot(st, *mode_p);
    if (!lrs_gate(st, slot, 0u)) return (void *)0;
    uint32_t imx = *VA_PTR(const volatile uint32_t, st->live_imx_va);
    const uint32_t *orig_dp = imx ? *(uint32_t *const volatile *)(uintptr_t)(imx + 0x684u) : (const uint32_t *)0;
    if (!orig_dp) return (void *)0;
    lrs_sync_shadow(st, orig_dp, slot);
    uint32_t dfe_va = st->dfe_base_va + slot * LRS_DFE_STRIDE;
    if (out_24b) lrs_memcpy(out_24b, VA_PTR(const uint8_t, dfe_va), LRS_DFE_STRIDE);
    return VA_PTR(void, dfe_va);
}

/* =========================================================================
 * Compact ARMv7-R Thumb-2 Trampolines (linked into .text.tramps)
 * ========================================================================= */
__asm__(
".syntax unified\n"
".thumb\n"
".section .text.tramps, \"ax\", %progbits\n"

".thumb_func\n"
"vt_common:\n"
"    push    {r0, r1, r2, r12, lr}\n"
"    bl      lrs_vt_dispatch\n"
"    cmp     r0, #0\n"
"    it      ne\n"
"    strne   r0, [sp, #0]\n"
"    pop     {r0, r1, r2, r12, pc}\n"

".global tramp_vt18\n"
".thumb_func\n"
"tramp_vt18:\n"
"    mov     r12, lr\n"
"    movs    r3, #0\n"
"    bl      vt_common\n"
"    mov     lr, r12\n"
"    it      ne\n"
"    bxne    lr\n"
"    mov     r3, r0\n"
"    movs    r0, #0\n"
"    b.w     sym_vt18_cont\n"

".global tramp_vt1c\n"
".thumb_func\n"
"tramp_vt1c:\n"
"    mov     r12, lr\n"
"    movs    r3, #1\n"
"    bl      vt_common\n"
"    mov     lr, r12\n"
"    it      ne\n"
"    bxne    lr\n"
"    mov     r3, r0\n"
"    movw    r0, #0xac7c\n"
"    b.w     sym_vt1c_cont\n"

".global tramp_vt20\n"
".thumb_func\n"
"tramp_vt20:\n"
"    mov     r12, lr\n"
"    movs    r3, #2\n"
"    bl      vt_common\n"
"    mov     lr, r12\n"
"    it      ne\n"
"    bxne    lr\n"
"    mov     r3, r0\n"
"    movw    r0, #0xaf5c\n"
"    b.w     sym_vt20_cont\n"

".global tramp_vt24\n"
".thumb_func\n"
"tramp_vt24:\n"
"    mov     r12, lr\n"
"    movs    r3, #3\n"
"    bl      vt_common\n"
"    mov     lr, r12\n"
"    it      ne\n"
"    bxne    lr\n"
"    mov     r3, r0\n"
"    movw    r0, #0xaf8c\n"
"    b.w     sym_vt24_cont\n"

".global tramp_otp_hv\n"
".thumb_func\n"
"tramp_otp_hv:\n"
"    push    {r0, r1, r2, r3, lr}\n"
"    mov     r0, r1\n"
"    bl      lrs_otp_skip\n"
"    cmp     r0, #0\n"
"    pop     {r0, r1, r2, r3, lr}\n"
"    it      ne\n"
"    bxne    lr\n"
"    push    {r4, r5, r6, r7, lr}\n"
"    add     r7, sp, #0xc\n"
"    b.w     sym_otp_hv_cont\n"

".global tramp_write_spi\n"
".thumb_func\n"
"tramp_write_spi:\n"
"    push    {r0, r1, r2, r3, lr}\n"
"    mov     r0, r1\n"
"    bl      lrs_write_spi_dispatch\n"
"    cmp     r0, #0\n"
"    pop     {r0, r1, r2, r3, lr}\n"
"    it      ne\n"
"    bxne    lr\n"
"    movw    r0, #0xdcb0\n"
"    movt    r0, #0x010f\n"
"    b.w     sym_write_spi_cont\n"

".global tramp_is_apsc\n"
".thumb_func\n"
"tramp_is_apsc:\n"
"    movw    r1, #0x0821\n"
"    cmp     r0, r1\n"
"    bne     1f\n"
"    push    {r0, r2, r3, lr}\n"
"    bl      lrs_is_apsc_ff\n"
"    cmp     r0, #0\n"
"    pop     {r0, r2, r3, lr}\n"
"    beq     1f\n"
"    movs    r0, #0\n"
"    bx      lr\n"
"1:\n"
"    mov     r1, r0\n"
"    cmp.w   r1, #0x4000\n"
"    b.w     sym_is_apsc_cont\n"

".thumb_func\n"
"cc_common:\n"
"    push    {r0, r1, r2, r12, lr}\n"
"    bl      lrs_get_cc\n"
"    cmp     r0, #0\n"
"    it      ne\n"
"    strne   r0, [sp, #0]\n"
"    pop     {r0, r1, r2, r12, pc}\n"

".global tramp_cc_head\n"
".thumb_func\n"
"tramp_cc_head:\n"
"    mov     r12, lr\n"
"    movs    r1, #0\n"
"    bl      cc_common\n"
"    mov     lr, r12\n"
"    it      ne\n"
"    bxne    lr\n"
"    ldr     r1, [r0]\n"
"    movw    r2, #0x5020\n"
"    b.w     sym_cc_head_cont\n"

".global tramp_cc_zaf\n"
".thumb_func\n"
"tramp_cc_zaf:\n"
"    mov     r12, lr\n"
"    movs    r1, #1\n"
"    bl      cc_common\n"
"    mov     lr, r12\n"
"    it      ne\n"
"    bxne    lr\n"
"    ldr     r1, [r0]\n"
"    movw    r2, #0x501f\n"
"    b.w     sym_cc_zaf_cont\n"

".global tramp_dfe_get\n"
".thumb_func\n"
"tramp_dfe_get:\n"
"    cbz     r3, 1f\n"
"    push    {r0, r1, r2, r3, lr}\n"
"    bl      lrs_dfe_common\n"
"    cmp     r0, #0\n"
"    pop     {r0, r1, r2, r3, lr}\n"
"    beq     1f\n"
"    movs    r0, #0\n"
"    bx      lr\n"
"1:\n"
"    push    {r4, r5, r7, lr}\n"
"    add     r7, sp, #8\n"
"    b.w     sym_dfe_get_cont\n"

".global tramp_dfe_ptr\n"
".thumb_func\n"
"tramp_dfe_ptr:\n"
"    push    {r0, r1, r2, r3, lr}\n"
"    movs    r3, #0\n"
"    bl      lrs_dfe_common\n"
"    cmp     r0, #0\n"
"    it      ne\n"
"    strne   r0, [sp, #0]\n"
"    pop     {r0, r1, r2, r3, lr}\n"
"    it      ne\n"
"    bxne    lr\n"
"    push    {r7, lr}\n"
"    mov     r7, sp\n"
"    b.w     sym_dfe_ptr_cont\n"

".thumb_func\n"
"sel_common:\n"
"    push    {r0, r2, r3, ip, lr}\n"
"    mov     r0, r1\n"
"    bl      lrs_set_in_5060p\n"
"    pop     {r0, r2, r3, ip, lr}\n"
"    movw    r1, #0x0821\n"
"    movw    r6, #0x0821\n"
"    bx      lr\n"

".global tramp_sel_50p_a\n"
".thumb_func\n"
"tramp_sel_50p_a:\n"
"    movs    r1, #1\n"
"    bl      sel_common\n"
"    b.w     sym_sel_50p_a_cont\n"

".global tramp_sel_50p_b\n"
".thumb_func\n"
"tramp_sel_50p_b:\n"
"    movs    r1, #1\n"
"    bl      sel_common\n"
"    b.w     sym_sel_50p_b_cont\n"

".global tramp_sel_25p_a\n"
".thumb_func\n"
"tramp_sel_25p_a:\n"
"    movs    r1, #0\n"
"    bl      sel_common\n"
"    b.w     sym_sel_25p_a_cont\n"

".global tramp_sel_25p_b\n"
".thumb_func\n"
"tramp_sel_25p_b:\n"
"    movs    r1, #0\n"
"    bl      sel_common\n"
"    b.w     sym_sel_25p_b_cont\n"
);
